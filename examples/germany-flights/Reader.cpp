#include <Reader.h>
#include <cmath>
#include <format>
#include <fstream>
#include <numbers>
#include <set>
#include <sstream>
#include <vector>

using namespace adapt::ive::plugin;
namespace
{
constexpr int MinutesPerDay = 24 * 60;
constexpr int MillisecondsPerMinute = 60000;
constexpr int FirstMinute = 7 * 60;

struct Point
{
	double x, y, z;
};

struct Observation
{
	int time;
	Point position;
};

struct Flight
{
	int id = 0;
	std::string origin, destination, callsign;
	std::vector<Observation> track;
};

Point Position(double latitude, double longitude, double feet)
{
	// 北緯51度を標準緯線とする正距円筒図法。地図の東、北、上をそれぞれX、Y、Zとする。
	// 座標はkmで揃え、気圧高度だけを4倍にして上昇・降下を見やすくする。
	constexpr double rad = std::numbers::pi / 180.;
	constexpr double km = 6371. * rad;
	return { (longitude - 10.) * km * std::cos(51. * rad), (latitude - 51.) * km, feet * .0003048 * 4. };
}

std::string Time(int minute)
{
	// EventFieldにも使うので日付内で一意の文字列にする。
	return std::format("{:02}:{:02}", minute / 60, minute % 60);
}

void Define(DTree& flights, DTree& timeline, DTree& clock, DTree& airports, DTree& border)
{
	using enum FieldType;
	// 航跡は便単位で選び、時刻ごとの機体とはflight_idで結合する。
	// 同じコールサインを使った折り返しや別の飛行を区別するため、便名はキーにしない。
	flights.AddLayer({ { "flight_id", I32 }, { "origin", Str }, { "destination", Str }, { "callsign", Str },
		{ "start_utc", Str }, { "end_utc", Str }, { "duration_min", F64 } });
	flights.AddLayer({ { "time_ms", I32 }, { "x", F64 }, { "y", F64 }, { "z", F64 },
		{ "end_x", F64 }, { "end_y", F64 }, { "end_z", F64 } });
	flights.VerifyStructure();
	timeline.AddLayer({ { "utc", Str }, { "minute", I32 } });
	timeline.AddLayer({ { "flight_id", I32 }, { "x", F64 }, { "y", F64 }, { "z", F64 },
		{ "dx", F64 }, { "dy", F64 }, { "dz", F64 } });
	timeline.VerifyStructure();

	// 該当する機体がなくても表示する時刻は残す。SceneのページをこのTreeと同期させる。
	clock.AddLayer({ { "utc", Str } });
	clock.AddLayer({ { "caption", Str }, { "x", F64 }, { "y", F64 } });
	clock.VerifyStructure();
	airports.AddLayer({ { "iata", Str }, { "x", F64 }, { "y", F64 } });
	airports.VerifyStructure();
	border.AddLayer({ { "x", F64 }, { "y", F64 }, { "end_x", F64 }, { "end_y", F64 } });
	border.VerifyStructure();
}

void AddFlight(DTree& flights, DTree& timeline, const Flight& flight)
{
	const auto& track = flight.track;
	if (track.size() < 2)
		throw std::runtime_error("Missing track for flight " + std::to_string(flight.id));
	const int start = track.front().time;
	const int end = track.back().time;
	flights.Push(flight.id, flight.origin, flight.destination, flight.callsign, Time(start / MillisecondsPerMinute),
		Time(end / MillisecondsPerMinute), double(end - start) / MillisecondsPerMinute);
	auto route = flights.Back();
	route.Reserve(track.size() - 1);
	for (size_t i = 1; i < track.size(); ++i)
	{
		const auto& a = track[i - 1];
		const auto& b = track[i];
		const auto& p = a.position;
		const auto& q = b.position;
		route.Push(a.time, p.x, p.y, p.z, q.x, q.y, q.z);

		// 区間の始点を含み終点を除く。観測時刻がちょうど正分でも同じ機体を二重に登録しない。
		// 矢印は表示中の線分上に置き、同じ線分の始点から終点へ向ける。
		const int first = (a.time + MillisecondsPerMinute - 1) / MillisecondsPerMinute;
		for (int minute = first; minute * MillisecondsPerMinute < b.time; ++minute)
		{
			const double t = double(minute * MillisecondsPerMinute - a.time) / (b.time - a.time);
			const int page = (minute + MinutesPerDay - FirstMinute) % MinutesPerDay;
			timeline[page].Push(flight.id, std::lerp(p.x, q.x, t), std::lerp(p.y, q.y, t), std::lerp(p.z, q.z, t),
				q.x - p.x, q.y - p.y, q.z - p.z);
		}
	}
}

void Read(Outputs& outputs, const std::filesystem::path& path)
{
	auto flights = outputs.Add("flights");
	auto timeline = outputs.Add("timeline");
	auto clock = outputs.Add("clock");
	auto airports = outputs.Add("airports");
	auto border = outputs.Add("border");
	Define(flights, timeline, clock, airports, border);
	if (path.empty())
		return;

	std::ifstream file(path);
	if (!file)
		throw std::runtime_error("Cannot open flight data");

	// 日中の便を最初に表示する。23:59の次は同じ観測日の00:00に戻る。
	const auto label = Position(55.6, 10.5, 0.);
	for (int page = 0; page < MinutesPerDay; ++page)
	{
		const int minute = (FirstMinute + page) % MinutesPerDay;
		const auto utc = Time(minute);
		timeline.Push(utc, minute);
		clock.Push(utc);
		clock.Back().Push(utc + " UTC", label.x, label.y);
	}

	std::set<int> ids;
	std::set<std::string> codes;
	Flight flight;
	std::string line;
	size_t number = 0;
	while (std::getline(file, line))
	{
		++number;
		flights.CheckCancelled();
		std::istringstream row(line);
		char kind;
		if (!(row >> kind) || kind == '#')
			continue;
		auto invalid = [&] { return std::runtime_error("Invalid flight data at line " + std::to_string(number)); };
		auto read_point = [&](bool altitude)
		{
			double latitude, longitude, feet = 0.;
			if (!(row >> latitude >> longitude) || std::abs(latitude) > 90. || std::abs(longitude) > 180.)
				throw invalid();
			if (altitude && !(row >> feet))
				throw invalid();
			return Position(latitude, longitude, feet);
		};

		// 空港と国境を先に読み、各F行の直後に続くP行だけをその便の観測点とする。
		if (kind == 'A')
		{
			std::string code;
			if (!(row >> code) || code.size() != 3 || !codes.insert(code).second)
				throw invalid();
			const auto p = read_point(false);
			airports.Push(code, p.x, p.y);
		}
		else if (kind == 'B')
		{
			const auto p = read_point(false);
			const auto q = read_point(false);
			border.Push(p.x, p.y, q.x, q.y);
		}
		else if (kind == 'F')
		{
			if (flight.id)
				AddFlight(flights, timeline, flight);
			flight.track.clear();
			if (!(row >> flight.id >> flight.origin >> flight.destination >> flight.callsign) ||
				flight.id <= 0 || !ids.insert(flight.id).second || !codes.contains(flight.origin) || !codes.contains(flight.destination))
				throw invalid();
		}
		else if (kind == 'P')
		{
			int time;
			if (!flight.id || !(row >> time) || time < 0 || time >= MinutesPerDay * MillisecondsPerMinute ||
				(!flight.track.empty() && time <= flight.track.back().time))
				throw invalid();
			flight.track.push_back({ time, read_point(true) });
		}
		else
			throw invalid();
		if (row >> std::ws && !row.eof())
			throw invalid();
	}
	if (!file.eof())
		throw std::runtime_error("Flight data read error");
	if (!flight.id || border.IsEmpty())
		throw std::runtime_error("Missing flights or border");
	AddFlight(flights, timeline, flight);
}
} // namespace

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Read_v1(const IVE_Host_v1* api, void* context,
	IVE_String_v1 input, char* error, uint32_t capacity)
{
	return RunMany(api, context, input, error, capacity, Read);
}

// ファイルを開く前にもWorkflow Editorから各出力の階層を参照できるようにする。
extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Describe_v1(const IVE_Host_v1* api, void* context,
	char* error, uint32_t capacity)
{
	return RunMany(api, context, {}, error, capacity, Read);
}
