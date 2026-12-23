#include <Reader.h>
#include <fstream>
#include <iterator>

using namespace adapt::ive::plugin;

// テストが用意した小さなTreeをホストに渡す。型付きの保存結果もこの経路で再読込する。
extern "C" IVE_READER_EXPORT int32_t IVE_CALL
IVE_Read_v1(const IVE_Host_v1* api, void* context, IVE_String_v1 input, char* error, uint32_t capacity)
{
	return Run(api, context, input, error, capacity, [](DTree& tree, const std::filesystem::path& path)
		{
			std::ifstream file(path, std::ios::binary);
			if (!file)
				throw std::runtime_error("Cannot open test input");
			const std::string bytes(std::istreambuf_iterator<char>{ file }, {});
			if (file.bad())
				throw std::runtime_error("Cannot read test input");
			tree.ImportJson(bytes);
		});
}
