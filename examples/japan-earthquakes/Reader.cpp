#include <Reader.h>
#include <cmath>
#include <fstream>
#include <numbers>
#include <sstream>

using namespace adapt::ive::plugin;
namespace
{
constexpr double EarthRadius = 6371.;

void DefineEvents(DTree& events)
{
	using enum FieldType;
	events.AddLayer({ { "utc", Str }, { "year", I32 }, { "latitude", F64 }, { "longitude", F64 },
		{ "depth_km", F64 }, { "magnitude", F64 }, { "mag_type", Str }, { "event_id", Str },
		{ "x", F64 }, { "y", F64 }, { "z", F64 } });
	events.VerifyStructure();
}

void DefineCoast(DTree& coast)
{
	using enum FieldType;
	// 海岸線はLineの1行に始点と終点を揃え、島ごとの区切りも残しておく。
	coast.AddLayer({ { "part", I32 }, { "x", F64 }, { "y", F64 }, { "z", F64 },
		{ "end_x", F64 }, { "end_y", F64 }, { "end_z", F64 } });
	coast.VerifyStructure();
}

struct Point
{
	double x, y, z;
};

Point Position(double latitude, double longitude, double depth_km)
{
	// 地球を半径6371 kmの球とみなし、北緯36度、東経138度の海面を原点とする。
	// 地心から見た位置を原点での東、北、鉛直上向きの各軸へ射影する。
	// 震源はその緯度・経度のまま地心に近づけるので、海岸線と同じ曲率で表示できる。
	constexpr double rad = std::numbers::pi / 180.;
	constexpr double base = 36. * rad;
	const double lat = latitude * rad;
	const double lon = (longitude - 138.) * rad;
	const double r = EarthRadius - depth_km;
	const double east = r * std::cos(lat) * std::sin(lon);
	const double forward = r * std::cos(lat) * std::cos(lon);
	const double polar = r * std::sin(lat);
	return { east, polar * std::cos(base) - forward * std::sin(base),
		polar * std::sin(base) + forward * std::cos(base) - EarthRadius };
}

void Read(DTree& tree, const std::filesystem::path& path)
{
	std::ifstream file(path);
	if (!file)
		throw std::runtime_error("Cannot open earthquake or coastline data");

	std::string line;
	size_t number = 0;
	char format = 0;
	int previous_part = 0;
	Point previous{};
	while (std::getline(file, line))
	{
		++number;
		tree.CheckCancelled();
		std::istringstream row(line);
		char kind;
		if (!(row >> kind) || kind == '#')
			continue;

		// 最初のデータ行でこのファイルの構造を決める。ファイル名を変更しても判別できる。
		// 二つのReaderが別々のTreeを返すので、入力の片方だけを差し替えて再利用できる。
		auto invalid = [&] { return std::runtime_error("Invalid earthquake or coastline data at line " + std::to_string(number)); };
		if (!format)
		{
			format = kind;
			if (format == 'Q')
				DefineEvents(tree);
			else if (format == 'C')
				DefineCoast(tree);
			else
				throw invalid();
		}
		if (kind != format)
			throw std::runtime_error("Use separate files for earthquakes and coastline at line " + std::to_string(number));

		double latitude, longitude;
		auto read_coordinates = [&]
		{
			if (!(row >> latitude >> longitude) || std::abs(latitude) > 90. || std::abs(longitude) > 180.)
				throw invalid();
		};
		if (kind == 'Q')
		{
			// UTCは元の精度で保持し、年単位の比較には整数の列を使う。
			std::string utc, mag_type, event_id;
			double depth_km, magnitude;
			if (!(row >> utc) || utc.size() < 5 || utc[4] != '-' || utc.find_first_not_of("0123456789") != 4)
				throw invalid();
			read_coordinates();
			if (!(row >> depth_km >> magnitude >> mag_type >> event_id) || depth_km >= EarthRadius)
				throw invalid();
			const auto p = Position(latitude, longitude, depth_km);
			tree.Push(utc, std::stoi(utc.substr(0, 4)), latitude, longitude, depth_km, magnitude,
				mag_type, event_id, p.x, p.y, p.z);
		}
		else
		{
			int part;
			if (!(row >> part) || part <= 0)
				throw invalid();
			read_coordinates();
			const auto p = Position(latitude, longitude, 0.);
			// 別の島や表示範囲で切れた折れ線との間には線分を作らない。
			if (previous_part == part)
				tree.Push(part, previous.x, previous.y, previous.z, p.x, p.y, p.z);
			previous = p;
			previous_part = part;
		}
		if (row >> std::ws && !row.eof())
			throw invalid();
	}
	if (!file.eof())
		throw std::runtime_error("Earthquake or coastline data read error");
	if (!format || tree.IsEmpty())
		throw std::runtime_error("No earthquakes or coastline segments in the input file");
}
} // namespace

// 入力によって列が変わるので、Schemaの取得にも実際のファイルを使う。
extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Read_v1(const IVE_Host_v1* api, void* context,
	IVE_String_v1 input, char* error, uint32_t capacity)
{
	return Run(api, context, input, error, capacity, Read);
}
