#include <QStandardPaths>
#include <IVE/Core/RenderPipeline.h>
#include <Renderer/Core/Renderer.h>
#include <Renderer/Interactor/Silhouette.h>
#include <Renderer/Actor/Glyph3D.h>
#include <vtkIdList.h>
#include <vtkCellArray.h>
#include <QCoreApplication>
#include <chrono>
#include <iostream>
#include <numeric>
#include <set>

using namespace adapt;
using namespace adapt::ive;

namespace
{
class Outline : public renderer::Silhouette
{
public:
	using renderer::Silhouette::SetCamera;
};

void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}

std::shared_ptr<DataSource> MakeSource(int count, bool touching = false)
{
	auto source = std::make_shared<DataSource>();
	source->tree.SetTopLayer({});
	source->tree.AddLayer({ { "x", FieldType::F64 }, { "y", FieldType::F64 },
		{ "z", FieldType::F64 }, { "radius", FieldType::F64 } });
	source->tree.VerifyStructure();
	for (int i = 0; i < count; ++i)
		source->tree.Push(touching ? double(i == 1) : double(i % 20) * 3.,
			touching ? 0. : double(i / 20) * 3., 0., touching ? .5 : .3 + double(i % 3) * .1);
	return source;
}

std::unique_ptr<renderer::Polygon> MakeActor(const std::shared_ptr<DataSource>& source,
	Shape shape, bool gpu = false, bool rotated = false)
{
	RenderSpec spec;
	spec.layer = 0;
	spec.shape = shape;
	spec.gpu = gpu;
	spec.position = { "x", "y", "z" };
	spec.end = { "x", "y", "z+1" };
	spec.radius = "radius";
	if (rotated)
	{
		spec.scale = { "1+x/10", "2", ".7" };
		spec.rotation_mode = renderer::RotationMode::RODRIGUES;
		spec.direction = { ".2", ".4+x/10", ".7" };
	}
	auto result = RenderPlan(source, spec).Build();
	return std::unique_ptr<renderer::Polygon>(dynamic_cast<renderer::Polygon*>(result.actor.release()));
}

using Segment = std::array<long long, 6>;
std::multiset<Segment> Segments(renderer::Silhouette& outline)
{
	auto actor = vtkActor::SafeDownCast(const_cast<vtkProp*>(outline.GetActor_const()));
	auto mapper = vtkPolyDataMapper::SafeDownCast(actor->GetMapper());
	mapper->Update();
	auto data = mapper->GetInput();
	std::multiset<Segment> result;
	vtkNew<vtkIdList> cell;
	data->GetLines()->InitTraversal();
	while (data->GetLines()->GetNextCell(cell))
		for (vtkIdType i = 1; i < cell->GetNumberOfIds(); ++i)
		{
			std::array<long long, 3> a, b;
			for (int axis = 0; axis < 3; ++axis)
			{
				a[axis] = std::llround(data->GetPoint(cell->GetId(i - 1))[axis] * 1000);
				b[axis] = std::llround(data->GetPoint(cell->GetId(i))[axis] * 1000);
			}
			if (b < a)
				std::swap(a, b);
			result.insert({ a[0], a[1], a[2], b[0], b[1], b[2] });
		}
	return result;
}

void CompareOutlines(renderer::Polygon& source, bool borders, const std::vector<vtkIdType>& ids = { 0, 1, 2 })
{
	vtkNew<vtkCamera> camera;
	Outline combined;
	combined.SetSelection(source, ids);
	combined.SetCamera(camera);
	combined.SetEnableFeatureAngle(false);
	combined.SetBorderEdges(borders);
	for (const auto& position : { std::array<double, 3>{ 10, 8, 15 }, { -9, 5, 8 }, { 0, 0, 10 } })
	{
		camera->SetPosition(position.data());
		std::multiset<Segment> expected;
		for (auto id : ids)
		{
			std::unique_ptr<renderer::AbstractActor> body(source.GetSingleObject(id));
			Outline single;
			single.SetPolygon(dynamic_cast<renderer::Polygon*>(body.get()));
			single.SetCamera(camera);
			single.SetEnableFeatureAngle(false);
			single.SetBorderEdges(borders);
			auto segments = Segments(single);
			expected.insert(segments.begin(), segments.end());
		}
		Check(!expected.empty(), "Individual outlines must contain edges");
		auto actual = Segments(combined);
		if (actual != expected)
		{
			std::cerr << "edges expected=" << expected.size() << " actual=" << actual.size() << '\n';
			throw std::runtime_error("Shared outline must preserve each object's edges");
		}
	}
	auto prop = combined.GetActor_const();
	combined.SetSelection(source, { 1 });
	Check(combined.GetActor_const() == prop, "Selection changes reuse the same vtkActor");
	combined.SetSelection(source, {});
	Check(Segments(combined).empty(), "Empty selection clears all geometry");
}

template <class F>
double Measure(F&& function, int repeats = 1)
{
	const auto start = std::chrono::steady_clock::now();
	for (int i = 0; i < repeats; ++i)
		function();
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / repeats;
}

void Benchmark(renderer::Polygon& source, const char* name, int count, bool shared)
{
	renderer::Renderer renderer;
	auto window = vtkRenderWindow::New();
	window->SetOffScreenRendering(1);
	window->SetSize(800, 600);
	window->SetMultiSamples(0);
	renderer.SetRenderWindow(window);
	renderer.SetAxesVisibility(false);
	renderer.SetLegendScaleVisibility(false);
	renderer.GetRenderer()->UseFXAAOn();
	std::vector<vtkIdType> ids(size_t(count), 0);
	std::iota(ids.begin(), ids.end(), vtkIdType(0));
	std::vector<std::unique_ptr<renderer::AbstractActor>> bodies;
	const auto build_ms = Measure([&]
		{
			if (shared)
			{
				auto outline = std::make_unique<Outline>();
				outline->SetSelection(source, ids);
				outline->SetEnableFeatureAngle(false);
				outline->SetBorderEdges(false);
				outline->SetLineWidth(3);
				renderer.AddActor(outline.release());
			}
			else
			{
				for (auto id : ids)
				{
					bodies.emplace_back(source.GetSingleObject(id));
					auto outline = std::make_unique<Outline>();
					outline->SetPolygon(dynamic_cast<renderer::Polygon*>(bodies.back().get()));
					outline->SetEnableFeatureAngle(false);
					outline->SetBorderEdges(false);
					outline->SetLineWidth(3);
					renderer.AddActor(outline.release());
				}
			}
		});
	renderer.GetRenderer()->ResetCamera();
	renderer.Render(false);
	renderer.Refresh();
	const auto frame_ms = Measure([&]
		{
			renderer.GetCamera()->Azimuth(3);
			renderer.Refresh();
		},
		5);
	std::cout << name << " selected=" << count << " mode=" << (shared ? "shared" : "individual")
			  << " actors=" << renderer.GetAllActors().size() << " build_ms=" << build_ms
			  << " rotating_frame_ms=" << frame_ms << std::endl;
	renderer.RemoveAllActors();
}
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		if (app.arguments().contains("--benchmark"))
		{
			auto source = MakeSource(500);
			for (auto shape : { Shape::Cube, Shape::Tube })
			{
				auto actor = MakeActor(source, shape, shape == Shape::Cube);
				for (int count : { 1, 100, 500 })
					for (bool shared : { false, true })
						Benchmark(*actor, shape == Shape::Cube ? "gpu_cube" : "tube", count, shared);
			}
			return 0;
		}
		auto source = MakeSource(3, true);
		for (auto shape : { Shape::Sphere, Shape::Cube, Shape::Arrow, Shape::Cylinder, Shape::Plane, Shape::Tube })
			for (bool gpu : { false, true })
				for (bool rotated : { false, true })
				{
					std::cout << "shape=" << int(shape) << " gpu=" << gpu << " rotated=" << rotated << '\n';
					auto actor = MakeActor(source, shape, gpu, rotated);
					if (!gpu || shape == Shape::Tube)
					{
						// 通常描画のセルとPickの対応を、輪郭の作成前後で比較する。
						auto producer = actor->GetOutputPort()->GetProducer();
						producer->Update();
						auto geometry = vtkPolyData::SafeDownCast(producer->GetOutputDataObject(0));
						const auto cells = geometry->GetNumberOfCells();
						if (shape == Shape::Cube)
							Check(cells == 18, "CPU cubes preserve six quad faces per instance");
						if (shape == Shape::Tube)
							Check(geometry->GetNumberOfStrips() == cells && !actor->CellLocatorIsEnabled(),
								"Tubes retain strips and skip the locator by default");
						for (vtkIdType cell = 0; cell < cells; ++cell)
							Check(actor->PickObjectId(cell, nullptr) == cell / (cells / 3),
								"Cell picking retains the original instance identity");
						CompareOutlines(*actor, shape == Shape::Plane);
						Check(geometry->GetNumberOfCells() == cells,
							"Outlines must not replace the source topology");
					}
					else
						CompareOutlines(*actor, shape == Shape::Plane);
					if (gpu && shape <= Shape::Plane)
					{
						auto cpu_geometry = vtkPolyData::SafeDownCast(
							actor->GetOutputPort()->GetProducer()->GetOutputDataObject(0));
						Check(!cpu_geometry || cpu_geometry->GetNumberOfCells() == 0,
							"GPU selection does not expand the whole actor on CPU");
					}
					if (shape == Shape::Cube && !rotated)
						Check(actor->GetSelectionGeometry({ 0, 1, 2 })->GetNumberOfPoints() == 24,
							"Touching and coincident cubes retain distinct vertex identities");
				}
		auto line = MakeActor(source, Shape::Line);
		auto varied_source = MakeSource(3);
		auto varied_tube = MakeActor(varied_source, Shape::Tube);
		CompareOutlines(*varied_tube, false, { 2, 0 });
		auto rotated_cube = MakeActor(varied_source, Shape::Cube, true, true);
		CompareOutlines(*rotated_cube, false, { 2, 0 });
		Outline lines;
		lines.SetSelection(*line, { 0, 2 });
		Check(Segments(lines).size() == 2, "Coincident line selections are retained");
		auto mesh_source = MakeSource(0);
		mesh_source->tree.Push(0., 0., 0., .5);
		mesh_source->tree.Push(3., 0., 0., .5);
		mesh_source->tree.Push(0., 3., 0., .5);
		auto mesh = MakeActor(mesh_source, Shape::Delaunay);
		CompareOutlines(*mesh, false);
		// Actor自身の変換も、カメラへ渡す前に選択形状へ適用する。
		auto cube = MakeActor(source, Shape::Cube, true);
		auto prop = vtkActor::SafeDownCast(const_cast<vtkProp*>(cube->GetActor_const()));
		prop->SetPosition(10, 20, 30);
		prop->SetScale(2, 3, 4);
		Outline transformed;
		transformed.SetSelection(*cube, { 0 });
		auto outline_prop = vtkActor::SafeDownCast(const_cast<vtkProp*>(transformed.GetActor_const()));
		auto filter = vtkPolyDataSilhouette::SafeDownCast(outline_prop->GetMapper()->GetInputAlgorithm());
		auto bounds = vtkPolyData::SafeDownCast(filter->GetInput())->GetBounds();
		Check(std::abs(bounds[0] - 9) < 1e-5 && std::abs(bounds[3] - 21.5) < 1e-5 &&
				std::abs(bounds[5] - 32) < 1e-5,
			"Selection geometry respects the actor transform");
		std::cout << "Shared outline tests passed\n";
		return 0;
	}
	catch (const adapt::Exception& e)
	{
		std::cerr << e.what() << '\n';
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << '\n';
	}
	return 1;
}
