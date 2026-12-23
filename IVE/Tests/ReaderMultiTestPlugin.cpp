#include <Reader.h>
#include <fstream>

using namespace adapt::ive::plugin;
namespace
{
uint64_t read_count = 0;

void Define(DTree& metadata, DTree& points)
{
	using enum FieldType;
	metadata.SetTopLayer({ { "scale", F64 } });
	metadata.AddLayer({ { "id", I64 }, { "value", F64 } });
	metadata.VerifyStructure();
	points.AddLayer({ { "id", I64 }, { "x", F64 }, { "y", F64 }, { "z", F64 } });
	points.VerifyStructure();
}

void Read(Outputs& outputs, const std::filesystem::path& path)
{
	++read_count;
	std::ifstream file(path);
	std::string mode;
	file >> mode;
	if (mode == "none")
		return;
	if (mode == "empty_name")
	{
		outputs.Add("");
		return;
	}

	auto metadata = outputs.Add("metadata");
	auto points = outputs.Add(mode == "duplicate" ? "metadata" : "points");
	if (mode == "incomplete")
		return;
	Define(metadata, points);
	metadata.SetTopFields(2.5);
	metadata.Push(7, 10.);
	points.Push(7, 1., 2., 3.);
	points.Push(8, 4., 5., 6.);
	if (mode == "throw")
		throw std::runtime_error("Failure after writing both outputs");
	metadata.CheckCancelled();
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
	// 固定Schemaの取得ではファイルを開かず、実データの読込回数を増やさない。
	return RunMany(api, context, {}, error, capacity, [](Outputs& outputs, const auto&)
		{
			auto metadata = outputs.Add("metadata");
			auto points = outputs.Add("points");
			Define(metadata, points);
		});
}

extern "C" IVE_READER_EXPORT uint64_t IVE_CALL IVE_TestReadCount_v1()
{
	return read_count;
}
