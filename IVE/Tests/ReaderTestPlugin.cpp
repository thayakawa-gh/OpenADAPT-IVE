#include <Reader.h>
#include <fstream>

using namespace adapt::ive::plugin;
namespace
{
void Read(DTree& tree, const std::filesystem::path& path)
{
	std::ifstream file(path);
	std::string mode;
	file >> mode;
	using enum FieldType;
	if (mode == "before_verify")
	{
		tree.Push(1);
		return;
	}
	if (mode == "duplicate")
	{
		tree.AddLayer({ { "x", I64 }, { "x", F64 } });
		return;
	}
	tree.SetTopLayer({ { "title", Str } });
	tree.AddLayer({ { "i8", I08 }, { "i16", I16 }, { "i32", I32 }, { "i64", I64 }, { "f32", F32 }, { "f64", F64 }, { "text", Str } });
	tree.AddLayer({ { "child", I32 } });
	tree.VerifyStructure();
	tree.SetTopFields("DLL owns its CRT");
	if (mode == "post_verify")
	{
		tree.AddLayer({ { "oops", I32 } });
		return;
	}
	if (mode == "overflow")
	{
		tree.Push(128, 0, 0, 0, 0., 0., "bad");
		return;
	}
	if (mode == "count")
	{
		tree.Push(1);
		return;
	}
	std::string value("owned\0by\0host", 13);
	tree.Reserve(2);
	tree.Push(7, -1234, 123456, INT64_C(9007199254740993), 1.25f, -2.5, value);
	value.assign(10000, 'x'); // Prove the host copied rather than retaining DLL memory.
	tree.Push(1, 2, 3, 4, 5.f, 6., "second");
	if (mode == "index")
	{
		tree[uint64_t(100)]["i8"] = 1;
		return;
	}
	if (mode == "layer")
	{
		tree[uint64_t(0)]["child"] = 1;
		return;
	}
	tree[uint64_t(0)].Resize(2);
	tree[uint64_t(0)][uint64_t(0)].SetFields(41);
	tree.GetBranch({ 0, 1 })["child"] = 42;
	tree[uint64_t(1)]["i8"] = tree[uint64_t(0)]["i8"];
	if (tree[uint64_t(1)]["i8"].i64() != 7 || tree.GetBranch({ 0, 1 })["child"].i32() != 42 ||
		tree[uint64_t(0)]["text"].str().size() != 13)
		throw std::runtime_error("SDK storage round trip failed");
	std::vector<std::array<Value, 1>> batch(16385);
	for (size_t i = 0; i < batch.size(); ++i)
		batch[i] = { MakeValue(i) };
	tree[uint64_t(1)].PushRows<1>(batch);
	if (mode == "throw")
		throw std::runtime_error("Error raised inside the DLL");
}
} // namespace
extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Read_v1(const IVE_Host_v1* api, void* ctx, IVE_String_v1 input,
	char* error, uint32_t capacity)
{
	return Run(api, ctx, input, error, capacity, Read);
}
