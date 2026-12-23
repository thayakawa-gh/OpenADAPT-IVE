#include <Writer.h>
#include <fstream>
#include <sstream>

using namespace adapt::ive::plugin;

namespace
{
// 入力が未指定でもプレビューで同じ列を選べるよう、実読込とSchemaの宣言を共用する。
void Define(DTree& tree)
{
	using enum FieldType;
	tree.AddLayer({ { "page_id", I32 } });
	tree.AddLayer({ { "series_id", I32 } });
	tree.AddLayer({ { "x", F64 }, { "y", F64 }, { "z", F64 } });
	tree.VerifyStructure();
}
} // namespace

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Describe_v1(const IVE_Host_v1* api, void* context,
	char* error, uint32_t capacity)
{
	return Run(api, context, { "", 0 }, error, capacity, [](DTree& tree, const std::filesystem::path&)
		{
			Define(tree);
		});
}

// 一つのページに一つの系列を置く。子の座標を選択したとき、二段の親へ戻れることをGUIで調べる。
extern "C" IVE_READER_EXPORT int32_t IVE_CALL
IVE_Read_v1(const IVE_Host_v1* api, void* context, IVE_String_v1 input, char* error, uint32_t capacity)
{
	return Run(api, context, input, error, capacity, [](DTree& tree, const std::filesystem::path& path)
		{
			Define(tree);
			std::ifstream file(path);
			if (!file)
				throw std::runtime_error("Cannot open test series");
			tree.Push(0);
			tree[0].Push(1);
			std::string line;
			while (std::getline(file, line))
			{
				std::istringstream row(line);
				double x, y, z;
				if (!(row >> x >> y >> z))
					throw std::runtime_error("Invalid point");
				tree[0][0].Push(x, y, z);
			}
		});
}

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_DescribeWriter_v1(IVE_String_v1 output, IVE_WriterInfo_v1* info)
{
	if (output.size || !info || info->version != 1 || info->size < sizeof(*info))
		return 1;
	*info = { 1, sizeof(*info), Bytes("series (*.series)"), Bytes("series") };
	return 0;
}

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Write_v1(const IVE_WriterHost_v1* api, void* context,
	IVE_String_v1, char* error, uint32_t capacity)
{
	// 選択された枝だけを元の行番号で訪ねる。出力ファイルの管理は本体に任せる。
	return RunWriter(api, context, error, capacity, [](const Writer& writer)
		{
			const auto x = writer.Field("x"), y = writer.Field("y"), z = writer.Field("z");
			std::vector<uint64_t> indices;
			std::array<uint64_t, 3> path{};
			writer.Children(std::span(path).first(2), indices);
			for (auto index : indices)
			{
				path[2] = index;
				std::ostringstream row;
				row << writer.Get(path, x).real << ' ' << writer.Get(path, y).real << ' ' << writer.Get(path, z).real << '\n';
				writer.Write(row.str());
			}
		});
}
