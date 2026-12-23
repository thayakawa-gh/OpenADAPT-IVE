#include <QStandardPaths>
#include <IVE/Core/RenderPipeline.h>
#include <Renderer/Core/Renderer.h>
#include <Renderer/Actor/Polygon.h>
#include <QCoreApplication>
#include <vtkCamera.h>
#include <vtkPointData.h>
#include <chrono>
#include <iostream>

using namespace adapt;
using namespace adapt::ive;

class BenchmarkStyle : public renderer::InteractorStyle
{
public:
	static BenchmarkStyle* New()
	{
		auto style = new BenchmarkStyle;
		style->InitializeObjectBase();
		return style;
	}
	using renderer::InteractorStyle::PickObject;
};

template <class F>
double Measure(F&& function, int repetitions = 1)
{
	const auto start = std::chrono::steady_clock::now();
	for (int i = 0; i < repetitions; ++i)
		function();
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / repetitions;
}

int main(int argc, char** argv)
{
	// Debug版でも同条件で比較できる手動計測。件数を引数で指定し、フレームとpickは5回平均を出す。
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		const int count = argc > 1 ? std::stoi(argv[1]) : 10000;
		if (count < 1)
			throw std::invalid_argument("Object count must be positive");
		auto source = std::make_shared<DataSource>();
		source->tree.SetTopLayer({});
		source->tree.AddLayer({ { "event", FieldType::I32 } });
		source->tree.AddLayer({ { "x", FieldType::F64 }, { "y", FieldType::F64 }, { "z", FieldType::F64 } });
		source->tree.VerifyStructure();
		for (int page = 0; page < 3; ++page)
		{
			source->tree.Push(page);
			for (int i = 0; i < count; ++i)
				source->tree.GetBranch(page).Push(double(i % 100) * 3., double(i / 100) * 3., double(page) * 3.);
		}
		for (const auto name : { "cube", "tube", "tube_paged", "cube_alpha_one" })
		{
			RenderSpec spec;
			spec.layer = 1;
			spec.page_layer = 0;
			spec.shape = std::string_view(name).starts_with("tube") ? Shape::Tube : Shape::Cube;
			spec.position = { "x", "y", "z" };
			spec.end = { "x", "y", "z+1" };
			spec.radius = ".5";
			// 同じ件数で、通常TubeとPagedActorの構築経路を比較する。
			if (std::string_view(name) == "tube")
				spec.filter = "x>=0";
			if (std::string_view(name) == "cube_alpha_one")
				spec.alpha = "1.0";
			RenderPlan plan(source, spec);
			RenderResult result;
			const auto build_ms = Measure([&]
				{
					result = plan.Build(0);
				});
			auto actor = result.Actor();
			renderer::Renderer renderer;
			auto style = BenchmarkStyle::New();
			renderer.SetInteractorStyle(style);
			auto window = vtkRenderWindow::New();
			window->SetOffScreenRendering(1);
			window->SetSize(800, 600);
			window->SetMultiSamples(0);
			renderer.SetRenderWindow(window);
			renderer.SetAxesVisibility(false);
			renderer.SetLegendScaleVisibility(false);
			renderer.GetRenderer()->UseFXAAOn();
			renderer.EnableDepthPeeling(true);
			if (result.paged_actor)
				renderer.AddPagedActor(result.paged_actor.release());
			else
				renderer.AddActor(result.actor.release());
			renderer.SetParallelProjection(true);
			renderer.GetRenderer()->ResetCamera();
			const auto first_frame_ms = Measure([&]
				{
					renderer.Render(false);
				});
			const auto frame_ms = Measure([&]
				{
					renderer.Refresh();
				},
				5);
			auto vtk_renderer = renderer.GetRenderer();
			const auto center = actor->GetCenter(size_t(count / 2));
			vtk_renderer->SetWorldPoint(center[0], center[1], center[2], 1);
			vtk_renderer->WorldToDisplay();
			const auto point = vtk_renderer->GetDisplayPoint();
			window->GetInteractor()->SetEventPosition(int(point[0]), int(point[1]));
			std::pair<const renderer::AbstractActor*, vtkIdType> picked;
			const auto pick_ms = Measure([&]
				{
					picked = style->PickObject();
				},
				5);
			if (picked.first != actor || picked.second < 0)
				throw std::runtime_error("Benchmark pick missed geometry");
			std::cout << name << " count=" << count << " build_ms=" << build_ms
					  << " first_frame_ms=" << first_frame_ms << " frame_ms=" << frame_ms
					  << " pick_ms=" << pick_ms << std::endl;
		}
		return 0;
	}
	catch (const adapt::Exception& e)
	{
		std::cerr << e.what() << std::endl;
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << std::endl;
	}
	return 1;
}
