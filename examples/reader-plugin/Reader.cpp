#include <Reader.h>
#include <fstream>
#include <sstream>

using namespace adapt::ive::plugin;
namespace
{
void Read(DTree& tree, const std::filesystem::path& path)
{
	using enum FieldType;
	tree.SetTopLayer({ { "source", Str } });
	tree.AddLayer({ { "x", F64 }, { "y", F64 }, { "z", F64 } });
	tree.VerifyStructure();
	const auto name = path.filename().u8string();
	tree.SetTopFields(std::string_view(reinterpret_cast<const char*>(name.data()), name.size()));
	std::ifstream file(path);
	if (!file)
		throw std::runtime_error("Cannot open XYZ file");
	std::string line;
	size_t number = 0;
	while (std::getline(file, line))
	{
		++number;
		tree.CheckCancelled();
		if (line.find_first_not_of(" \t\r") == line.npos)
			continue;
		std::istringstream row(line);
		double x, y, z;
		if (!(row >> x >> y >> z) || (row >> std::ws && !row.eof()))
			throw std::runtime_error("Invalid XYZ row " + std::to_string(number));
		tree.Push(x, y, z);
	}
	if (!file.eof())
		throw std::runtime_error("XYZ read error");
}
} // namespace

// 説明の取得ではファイルを開かない。座標単位は元ファイルの仕様にないので指定しない。
extern "C" IVE_READER_EXPORT IVE_String_v1 IVE_CALL IVE_GetReaderInfo_v1() noexcept
{
	return ReaderInfo(R"({
		"Name": "XYZ points",
		"Version": "1.0",
		"Description": "Three whitespace-separated coordinates per line.",
		"Extensions": [".xyz"],
		"Input": {"Description": "Path to an XYZ text file."},
		"Fields": [
			{"Layer": 0, "Name": "x", "Description": "X coordinate"},
			{"Layer": 0, "Name": "y", "Description": "Y coordinate"},
			{"Layer": 0, "Name": "z", "Description": "Z coordinate"}
		]
	})");
}

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Read_v1(const IVE_Host_v1* api, void* context, IVE_String_v1 input,
	char* error, uint32_t capacity)
{
	return Run(api, context, input, error, capacity, Read);
}
