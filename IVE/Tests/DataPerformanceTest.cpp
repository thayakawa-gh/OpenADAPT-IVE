#include <IVE/Core/RenderPipeline.h>
#include <QCoreApplication>
#include <QStandardPaths>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>

using namespace adapt;
using namespace adapt::ive;

namespace
{
// この実行ファイルと静的リンクしたIVECoreの通常のnewを数える。
// Qt/VTK DLL内部の確保やaligned newは含めず、変更前後で同じ範囲を比較する。
std::atomic<size_t> allocations{ 0 };

template <class F>
void Measure(const char* name, F&& function)
{
	const auto before = allocations.load();
	const auto start = std::chrono::steady_clock::now();
	const auto rows = function();
	const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	const auto count = allocations.load() - before;
	std::cout << name << " rows=" << rows << " ms=" << elapsed << " cpp_allocations=" << count << std::endl;
}
}

void* operator new(std::size_t size)
{
	if (auto memory = std::malloc(size ? size : 1))
	{
		++allocations;
		return memory;
	}
	throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		// 入力の実体だけで既定約1GB。準備の確保は測定から外し、全行を扱う経路を測る。
		const auto requested = argc > 1 ? std::stoull(argv[1]) : 1000000;
		if (!requested || requested > uint64_t(std::numeric_limits<BindexType>::max()))
			throw std::invalid_argument("Row count is outside the supported range");
		const auto count = BindexType(requested);
		auto source = std::make_shared<DataSource>();
		std::vector<std::pair<std::string, FieldType>> fields{ { "x", FieldType::I64 } };
		for (int i = 1; i < 128; ++i)
			fields.emplace_back("value" + std::to_string(i), FieldType::I64);
		source->tree.SetTopLayer({});
		source->tree.AddLayer(fields);
		source->tree.VerifyStructure();
		source->tree.Resize(BindexType(count));
		const auto x = source->tree.GetPlaceholder("x");
		for (BindexType i = 0; i < count; ++i)
			source->tree.GetBranch(i)[x].i64() = int64_t(count - i);

		// 多段Extractが実際に保持するのと同じ、直前のTreeへの対応を3段作る。
		std::shared_ptr<const DataSource> extracted = source;
		for (int stage = 0; stage < 3; ++stage)
		{
			auto next = std::make_shared<DataSource>();
			next->tree.SetTopLayer({});
			next->tree.AddLayer({ { "x", FieldType::I64 }, { "origin", FieldType::Bps } });
			next->tree.VerifyStructure();
			next->tree.Reserve(BindexType(count));
			next->input_sources = { extracted };
			next->input_positions = { "origin" };
			for (BindexType i = 0; i < count; ++i)
				next->tree.Push(int64_t(count - i), Bpos{ i });
			extracted = std::move(next);
		}
		RenderSpec spec;
		spec.shape = Shape::Line;
		spec.position[0] = "x";
		// 全線分を原点へ集中させず、同じ長さの線分で描画へのデータ転送を測る。
		spec.end[0] = "x";
		RenderPlan plan(extracted, spec);
		QSet<QString> excluded;
		for (BindexType i = 0; i < count; i += 1000)
			excluded.insert(PositionText(Bpos{ i }));
		Measure("rows_excluded", [&] { return plan.Rows({}, excluded).size(); });
		Measure("find_original", [&] { return plan.FindRows(*source, "x > 0", excluded).size(); });
		spec.sort = { "x", "x % 7" };
		RenderPlan sorted(extracted, spec);
		Measure("rows_sorted", [&] { return sorted.Rows({}, excluded).size(); });
		Measure("build_sorted", [&] { return sorted.Build(0, excluded).positions.size(); });
		return 0;
	}
	catch (const adapt::Exception& error)
	{
		std::cerr << error.what() << std::endl;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << std::endl;
	}
	return 1;
}
