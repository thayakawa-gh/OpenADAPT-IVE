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
struct Point
{
	double x, y, z;
};

struct Track
{
	int index = 0, charge = 0;
	std::string species;
	double energy = 0., px = 0., py = 0., pz = 0., pt = 0., eta = 0., phi = 0.;
	std::vector<Point> points;
};

void Define(DTree& leptons, DTree& tracks, DTree& towers, DTree& guide)
{
	using enum FieldType;
	// 候補の四元運動量は1層に一度だけ持たせる。2層の線分数に関係なく、sumで事象ごとに集計できる。
	leptons.AddLayer({ { "run", I32 }, { "event", I32 }, { "lumi", I32 }, { "reference_mass", F64 } });
	leptons.AddLayer({ { "number", I32 }, { "species", Str }, { "charge", I32 }, { "energy", F64 },
		{ "px", F64 }, { "py", F64 }, { "pz", F64 }, { "pt", F64 }, { "eta", F64 }, { "phi", F64 },
		{ "caption", Str }, { "label_x", F64 }, { "label_y", F64 }, { "label_z", F64 } });
	tracks.AddLayer({ { "run", I32 }, { "event", I32 } });
	tracks.AddLayer({ { "track", I32 }, { "charge", I32 }, { "pt", F64 }, { "eta", F64 }, { "phi", F64 } });
	for (auto tree : { &leptons, &tracks })
	{
		tree->AddLayer({ { "segment", I32 }, { "x", F64 }, { "y", F64 }, { "z", F64 },
			{ "end_x", F64 }, { "end_y", F64 }, { "end_z", F64 } });
		tree->VerifyStructure();
	}

	// カロリメータの各タワーは飛跡と独立。対応は事象番号だけで取り、粒子への帰属は仮定しない。
	towers.AddLayer({ { "run", I32 }, { "event", I32 } });
	towers.AddLayer({ { "et", F64 }, { "eta", F64 }, { "phi", F64 }, { "em", F64 }, { "had", F64 },
		{ "x", F64 }, { "y", F64 }, { "z", F64 }, { "ux", F64 }, { "uy", F64 }, { "uz", F64 } });
	towers.VerifyStructure();
	guide.AddLayer({ { "x", F64 }, { "y", F64 }, { "z", F64 }, { "end_x", F64 }, { "end_y", F64 }, { "end_z", F64 } });
	guide.VerifyStructure();
}

void AddGuide(DTree& guide)
{
	// 収録されたトラッカーのヒット範囲を示す目安。検出器の詳細形状や測定点ではない。
	// ビーム軸をZとし、実座標のまま回転して奥行きを確認できるようにする。単位はm。
	constexpr double radius = 1.10, half_length = 2.72;
	constexpr int divisions = 144;
	for (int i = 0; i < divisions; ++i)
	{
		const double a = 2. * std::numbers::pi * i / divisions;
		const double b = 2. * std::numbers::pi * (i + 1) / divisions;
		const double x = radius * std::cos(a), y = radius * std::sin(a);
		for (double z : { -half_length, 0., half_length })
			guide.Push(x, y, z, radius * std::cos(b), radius * std::sin(b), z);
		if (i % 12 == 0)
			guide.Push(x, y, -half_length, x, y, half_length);
	}
}

void AddTrack(DTree& tree, const Track& track)
{
	if (track.points.size() < 2)
		throw std::runtime_error("A track needs at least two points");
	auto event = tree.Back();
	if (track.species.empty())
		event.Push(track.index, track.charge, track.pt, track.eta, track.phi);
	else
	{
		// ラベルの数値は横運動量。飛跡の末端から少し外に置き、符号は電荷に合わせる。
		const auto& p = track.points.back();
		const auto caption = std::format("{}{}  {:.1f}", track.species, track.charge > 0 ? "+" : "-", track.pt);
		event.Push(track.index, track.species, track.charge, track.energy, track.px, track.py, track.pz,
			track.pt, track.eta, track.phi, caption, 1.12 * p.x, 1.12 * p.y, p.z);
	}
	auto segments = event.Back();
	segments.Reserve(track.points.size() - 1);
	for (size_t i = 1; i < track.points.size(); ++i)
	{
		// 収録順で隣接する2点を結ぶ。別の飛跡の始点や仮定した原点には接続しない。
		const auto& p = track.points[i - 1];
		const auto& q = track.points[i];
		segments.Push(int(i - 1), p.x, p.y, p.z, q.x, q.y, q.z);
	}
}

void Read(Outputs& outputs, const std::filesystem::path& path)
{
	auto leptons = outputs.Add("leptons");
	auto tracks = outputs.Add("tracks");
	auto towers = outputs.Add("towers");
	auto guide = outputs.Add("guide");
	Define(leptons, tracks, towers, guide);
	if (path.empty())
		return;
	std::ifstream file(path);
	if (!file)
		throw std::runtime_error("Cannot open CMS event data");
	AddGuide(guide);

	std::set<int> events;
	std::string line;
	size_t number = 0;
	Track track;
	DTree* current = nullptr;
	auto finish_track = [&]
	{
		if (current)
		{
			AddTrack(*current, track);
			track.points.clear();
			current = nullptr;
		}
	};
	auto check_event = [&]
	{
		if (!events.empty() && leptons.Back().GetSize() != 4)
			throw std::runtime_error("Expected four leptons per event at line " + std::to_string(number));
	};

	while (std::getline(file, line))
	{
		++number;
		leptons.CheckCancelled();
		std::istringstream row(line);
		char kind;
		if (!(row >> kind) || kind == '#')
			continue;
		auto invalid = [&] { return std::runtime_error("Invalid CMS event data at line " + std::to_string(number)); };

		// LとTの直後に続くPだけが同じ粒子の座標。事象の境界でも最後の飛跡を確定する。
		if (kind != 'P')
			finish_track();
		if (kind == 'E')
		{
			check_event();
			int run, event, lumi;
			double mass;
			if (!(row >> run >> event >> lumi >> mass) || mass <= 0. || !events.insert(event).second)
				throw invalid();
			leptons.Push(run, event, lumi, mass);
			tracks.Push(run, event);
			towers.Push(run, event);
		}
		else if (events.empty())
			throw invalid();
		else if (kind == 'L' || kind == 'T')
		{
			if (kind == 'L')
			{
				if (!(row >> track.species >> track.charge >> track.energy >> track.px >> track.py >> track.pz) ||
					(track.species != "mu" && track.species != "e") || track.energy <= 0.)
					throw invalid();
				track.index = int(leptons.Back().GetSize()) + 1;
				track.pt = std::hypot(track.px, track.py);
				current = &leptons;
			}
			else
			{
				track.species.clear();
				if (!(row >> track.index >> track.charge >> track.pt) || track.pt < 0.)
					throw invalid();
				current = &tracks;
			}
			if (!(row >> track.eta >> track.phi) || (track.charge != 1 && track.charge != -1))
				throw invalid();
		}
		else if (kind == 'P')
		{
			Point p;
			if (!current || !(row >> p.x >> p.y >> p.z))
				throw invalid();
			track.points.push_back(p);
		}
		else if (kind == 'C')
		{
			// タワー前面の中心から外向きに伸ばすための単位ベクトル。棒の長さはWorkflowでETから決める。
			double et, eta, phi, em, had;
			Point p;
			if (!(row >> et >> eta >> phi >> em >> had >> p.x >> p.y >> p.z) || et <= 0.)
				throw invalid();
			const double r = std::hypot(p.x, p.y, p.z);
			if (r == 0.)
				throw invalid();
			towers.Back().Push(et, eta, phi, em, had, p.x, p.y, p.z, p.x / r, p.y / r, p.z / r);
		}
		else
			throw invalid();
		if (row >> std::ws && !row.eof())
			throw invalid();
	}
	if (!file.eof() || events.empty())
		throw std::runtime_error("Missing or unreadable CMS events");
	finish_track();
	check_event();
}
} // namespace

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Read_v1(const IVE_Host_v1* api, void* context,
	IVE_String_v1 input, char* error, uint32_t capacity)
{
	return RunMany(api, context, input, error, capacity, Read);
}

// Editorでファイルを開く前にも、4つの出力とそれぞれの階層を提示する。
extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Describe_v1(const IVE_Host_v1* api, void* context,
	char* error, uint32_t capacity)
{
	return RunMany(api, context, {}, error, capacity, Read);
}
