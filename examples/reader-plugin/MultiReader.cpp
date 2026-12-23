#include <Reader.h>
#include <fstream>
#include <sstream>

using namespace adapt::ive::plugin;
namespace
{
void Define(DTree& metadata, DTree& points)
{
	using enum FieldType;
	metadata.SetTopLayer({ { "source", Str } });
	metadata.AddLayer({ { "point_count", I64 } });
	metadata.VerifyStructure();
	points.AddLayer({ { "x", F64 }, { "y", F64 }, { "z", F64 } });
	points.VerifyStructure();
}

void Read(Outputs& outputs, const std::filesystem::path& path)
{
	// 出力ごとにTreeを作る以外は単一出力と同じ操作。ファイルは一度だけ走査する。
	auto metadata = outputs.Add("metadata");
	auto points = outputs.Add("points");
	Define(metadata, points);
	const auto name = path.filename().u8string();
	metadata.SetTopFields(std::string_view(reinterpret_cast<const char*>(name.data()), name.size()));
	std::ifstream file(path);
	if (!file)
		throw std::runtime_error("Cannot open XYZ file");
	std::string line;
	size_t number = 0;
	while (std::getline(file, line))
	{
		++number;
		points.CheckCancelled();
		if (line.find_first_not_of(" \t\r") == line.npos)
			continue;
		std::istringstream row(line);
		double x, y, z;
		if (!(row >> x >> y >> z) || (row >> std::ws && !row.eof()))
			throw std::runtime_error("Invalid XYZ row " + std::to_string(number));
		points.Push(x, y, z);
	}
	if (!file.eof())
		throw std::runtime_error("XYZ read error");
	metadata.Push(points.GetSize());
}
} // namespace

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Read_v1(const IVE_Host_v1* api, void* context,
	IVE_String_v1 input, char* error, uint32_t capacity)
{
	return RunMany(api, context, input, error, capacity, Read);
}

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Describe_v1(const IVE_Host_v1* api, void* context,
	char* error, uint32_t capacity)
{
	// ファイルなしでも同じ名前・Schemaを返せるので、Workflowの接続前にポートを取得できる。
	return RunMany(api, context, {}, error, capacity, [](Outputs& outputs, const auto&)
		{
			auto metadata = outputs.Add("metadata");
			auto points = outputs.Add("points");
			Define(metadata, points);
		});
}
