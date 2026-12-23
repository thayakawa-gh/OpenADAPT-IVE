#include <QStandardPaths>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <Renderer/Actor/Volume.h>
#include <IVE/Workflow/Workflow.h>
#include <IVE/Core/Yaml.h>
#include <QFile>
#include <QFileInfo>
#include <QVTKInteractor.h>
#include <Renderer/Core/Renderer.h>
#include <QApplication>
#include <QSurfaceFormat>
#include <QVTKOpenGLNativeWidget.h>
#include <QTemporaryDir>
#include <QDir>
#include <QImage>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>
#include <vtkColorTransferFunction.h>
#include <vtkPiecewiseFunction.h>
#include <iostream>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif
using namespace adapt;
using namespace adapt::ive;
using namespace adapt::renderer;
void Check(bool ok, const char* message)
{
	if (!ok)
		throw std::runtime_error(message);
}
template <class F>
void Reject(F action, const char* message)
{
	bool rejected = false;
	try
	{
		action();
	}
	catch (const std::exception&)
	{
		rejected = true;
	}
	Check(rejected, message);
}
DTree Samples()
{
	DTree tree;
	tree.AddLayer({ { "x", FieldType::I32 }, { "y", FieldType::I32 }, { "z", FieldType::I32 }, { "value", FieldType::F64 } });
	tree.VerifyStructure();
	for (int z = 0; z < 3; ++z)
		for (int y = 0; y < 4; ++y)
			for (int x = 0; x < 6; ++x)
				tree.Push(x, y, z, 128. + z * 30 + y * 6 + x);
	return tree;
}
std::unique_ptr<VolumeActor> MakeVolume(const DTree& tree)
{
	auto actor = std::make_unique<VolumeActor>();
	auto [x, y, z, v] = tree.GetPlaceholders("x", "y", "z", "value");
	RegularGrid grid;
	grid.dimensions = { 6, 4, 3 };
	grid.spacing = { .25, .5, 2. };
	actor->SetData(tree, voxel_index(x, y, z), color(1., .5, .05), v / 255., grid);
	return actor;
}
void CoreTests()
{
	auto data = Samples();
	DTree sparse;
	sparse.AddLayer({ { "x", FieldType::F64 }, { "y", FieldType::F64 }, { "z", FieldType::F64 }, { "value", FieldType::F64 } });
	sparse.VerifyStructure();
	sparse.Push(1., 0., 1., 0.);
	sparse.Push(0., 1., 0., 100.);
	auto [x, y, z, value] = sparse.GetPlaceholders("x", "y", "z", "value");
	RegularGrid grid;
	grid.dimensions = { 2, 2, 2 };
	VolumeActor volume;
	volume.SetData(sparse.GetRange(0_layer), voxel_index(x, y, z), color(value / 200., .25, .75), value / 100., grid);
	auto raw = const_cast<vtkImageData*>(volume.GetImageData());
	auto mask = const_cast<vtkImageData*>(volume.GetValidityMask());
	Check(raw->GetScalarType() == VTK_UNSIGNED_CHAR && raw->GetNumberOfScalarComponents() == 4, "RGBA volume storage");
	Check(raw->GetScalarComponentAsDouble(0, 1, 0, 0) == 127. && raw->GetScalarComponentAsDouble(0, 1, 0, 1) == 63. &&
			raw->GetScalarComponentAsDouble(0, 1, 0, 2) == 191. && raw->GetScalarComponentAsDouble(0, 1, 0, 3) == 255.,
		"Independent RGB and alpha evaluation");
	Check(mask->GetScalarComponentAsDouble(1, 0, 1, 0) == 255. && mask->GetScalarComponentAsDouble(0, 0, 0, 0) == 0., "Missing samples distinct from transparent valid voxel");
	Check(raw->GetScalarComponentAsDouble(0, 0, 0, 3) == 0. && raw->GetScalarComponentAsDouble(1, 0, 1, 3) == 0., "Missing and zero-alpha samples are transparent");
	volume.SetOpacity(.6f);
	auto vtk_volume = vtkVolume::SafeDownCast(const_cast<vtkProp*>(volume.GetActor_const()));
	Check(!vtk_volume->GetProperty()->GetIndependentComponents(), "VTK interprets RGB and opacity as dependent components");
	Check(volume.GetImageData() == raw && std::abs(vtk_volume->GetProperty()->GetScalarOpacity()->GetValue(127.5) - .3) < 1e-7,
		"Global opacity multiplies per-voxel alpha without rebuilding data");
	VolumeActor converted;
	converted.SetData(sparse, voxel_index(x, y, z), color(1. / 3., 1., 1.), .5, grid, ColorMode::HSV);
	auto converted_image = const_cast<vtkImageData*>(converted.GetImageData());
	Check(converted_image->GetScalarComponentAsDouble(0, 1, 0, 0) == 0. && converted_image->GetScalarComponentAsDouble(0, 1, 0, 1) == 255. &&
			converted_image->GetScalarComponentAsDouble(0, 1, 0, 2) == 0. && converted_image->GetScalarComponentAsDouble(0, 1, 0, 3) == 127.,
		"HSV color and independent alpha");
	converted.SetData(sparse, voxel_index(x, y, z), color(.6279553606, .2576833077, .0812052366), 1., grid, ColorMode::OKLCH);
	converted_image = const_cast<vtkImageData*>(converted.GetImageData());
	Check(converted_image->GetScalarComponentAsDouble(0, 1, 0, 0) >= 254. && converted_image->GetScalarComponentAsDouble(0, 1, 0, 1) <= 1. &&
			converted_image->GetScalarComponentAsDouble(0, 1, 0, 2) <= 1.,
		"OKLCH red uses normalized hue");
	converted.SetData(sparse, voxel_index(x, y, z), color(2., -.5, .5), 2., grid);
	converted_image = const_cast<vtkImageData*>(converted.GetImageData());
	Check(converted_image->GetScalarComponentAsDouble(0, 1, 0, 0) == 255. && converted_image->GetScalarComponentAsDouble(0, 1, 0, 1) == 0. &&
			converted_image->GetScalarComponentAsDouble(0, 1, 0, 3) == 255.,
		"RGB and alpha clamp to display range");
	Reject([&]
		{
			converted.SetData(sparse, voxel_index(x, y, z), color(NAN, 0., 0.), 1., grid);
		},
		"Nonfinite color rejected");
	Reject([&]
		{
			converted.SetData(sparse, voxel_index(x, y, z), color(0., 0., 0.), NAN, grid);
		},
		"Nonfinite alpha rejected");
	sparse.Push(1., 0., 1., 42.);
	Reject([&]
		{
			volume.SetData(sparse, voxel_index(x, y, z), color(value / 200., .25, .75), value / 100., grid);
		},
		"Duplicate voxels rejected");
	Check(volume.GetImageData() == raw, "Failed SetData preserves previous volume");
	sparse.Pop();
	sparse.Push(.5, 0., 0., 42.);
	Reject([&]
		{
			volume.SetData(sparse, voxel_index(x, y, z), color(value / 200., .25, .75), value / 100., grid);
		},
		"Fractional indices rejected");
	sparse.Pop();
	sparse.Push(2., 0., 0., 42.);
	Reject([&]
		{
			volume.SetData(sparse, voxel_index(x, y, z), color(value / 200., .25, .75), value / 100., grid);
		},
		"Out-of-range indices rejected");
	sparse.Pop();
	Reject([&]
		{
			volume.SetData(sparse, voxel_index(x, y, z), color(value / 200., .25, .75), value / 100., grid, ColorMode::RGB, []
				{
					return true;
				});
		},
		"SetData cancellation");
	grid.spacing[0] = 0.;
	Reject([&]
		{
			volume.SetData(sparse, voxel_index(x, y, z), color(value / 200., .25, .75), value / 100., grid);
		},
		"Invalid spacing rejected");
	grid.spacing[0] = 1.;
	grid.max_voxels = 2;
	Reject([&]
		{
			volume.SetData(sparse, voxel_index(x, y, z), color(value / 200., .25, .75), value / 100., grid);
		},
		"Grid memory budget");
	{
		Renderer scene;
		auto owned = MakeVolume(data);
		auto tracked = owned.get();
		scene.AddActor(tracked);
		owned.release();
		scene.SetOpacityAll(.6f);
		Check(std::abs(tracked->GetOpacity() - .6f) < 1e-6, "Renderer opacity includes volume");
		scene.SetLightingAll(true);
		Check(tracked->GetLighting(), "Renderer lighting includes volume");
		scene.InvertLightingAll();
		Check(!tracked->GetLighting(), "Renderer invert lighting includes volume");
		scene.IncreaseOpacityAll(.8f);
		Check(tracked->GetOpacity() == 1.f, "Renderer opacity clamps volume");
		Check(scene.GetRange()[2].second == 4., "Volume participates in renderer bounds");
		scene.RemoveAllActors();
		Check(scene.GetActors().empty(), "Renderer removes owned volume");
	}
	std::cout << "Volume core tests passed\n";
}
int ColoredPixels(const QImage& image)
{
	int count = 0;
	for (int y = 0; y < image.height(); ++y)
		for (int x = 0; x < image.width(); ++x)
		{
			auto c = image.pixelColor(x, y);
			if (c.red() > 70 && c.red() > c.green() * 1.1 && c.green() > c.blue() * 1.2)
				++count;
		}
	return count;
}

// 任意の保存済みWorkflowを本体と同じ実行・描画経路で検証する。製品UIは追加しない。
void RenderWorkflowFile(const QString& path, const QString& output)
{
	QFile file(path);
	Check(file.open(QIODevice::ReadOnly), "Open workflow YAML");
	const auto document = ReadYaml(file.readAll());
	Check(ReadYaml(WriteYaml(document)) == document, "Workflow YAML round trip");
	auto result = ExecuteWorkflow(DecodeWorkflow(document), QFileInfo(path).absoluteDir());
	Check(!result.drawings.empty(), "Workflow publishes drawings");
	Renderer renderer;
	QVTKOpenGLNativeWidget view;
	view.resize(1000, 800);
	auto window = vtkGenericOpenGLRenderWindow::New();
	window->SetMultiSamples(0);
	renderer.SetBackground(0, 0, 0);
	auto interactor = QVTKInteractor::New();
	renderer.SetRenderWindowInteractor(interactor);
	renderer.SetRenderWindow(window);
	interactor->Initialize();
	view.setRenderWindow(window);
	VolumeActor* volume = nullptr;
	for (const auto& drawing : result.drawings)
	{
		auto rendered = RenderPlan(drawing.source, drawing.spec).Build();
		Check(rendered.actor != nullptr, "Unpaged drawing in workflow verification");
		std::cout << drawing.node.toStdString() << ": shape=" << int(drawing.spec.shape) << " rows=" << rendered.positions.size();
		if (auto actor = dynamic_cast<VolumeActor*>(rendered.actor.get()))
		{
			volume = actor;
			auto image = const_cast<vtkImageData*>(actor->GetImageData());
			auto dimensions = image->GetDimensions();
			std::cout << " voxels=" << actor->GetSampleCount() << " dimensions=" << dimensions[0] << ',' << dimensions[1] << ',' << dimensions[2];
			std::cout << " bounds=";
			for (int i = 0; i < 6; ++i)
				std::cout << image->GetBounds()[i] << ' ';
		}
		std::cout << std::endl;
		renderer.AddActor(rendered.actor.get());
		rendered.actor.release();
	}
	renderer.ResetCameraView();
	renderer.GetCamera()->Azimuth(25.);
	renderer.GetCamera()->Elevation(20.);
	view.show();
	QApplication::processEvents();
	renderer.GetRenderWindow()->Render();
	const auto frame = view.grabFramebuffer();
	Check(frame.save(output), "Save workflow rendering");
	if (volume)
	{
		volume->SetOpacity(0.);
		renderer.GetRenderWindow()->Render();
		const auto without_volume = view.grabFramebuffer();
		int differences = 0;
		for (int y = 0; y < frame.height(); ++y)
			for (int x = 0; x < frame.width(); ++x)
				if (frame.pixel(x, y) != without_volume.pixel(x, y))
					++differences;
		Check(differences > 100, "Workflow volume contributes visible pixels");
		std::cout << "Volume-visible pixels=" << differences << std::endl;
	}
	view.setRenderWindow(static_cast<vtkGenericOpenGLRenderWindow*>(nullptr));
}
int main(int argc, char** argv)
{
#ifdef _MSC_VER
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
	QCoreApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
	QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
	QApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		if (app.arguments().size() == 4 && app.arguments()[1] == "--workflow")
		{
			RenderWorkflowFile(app.arguments()[2], app.arguments()[3]);
			return 0;
		}
		QTemporaryDir temp;
		Check(temp.isValid(), "Temporary fixture directory");
		CoreTests();
		if (app.arguments().contains("--render"))
		{
			// 任意のDTreeを通常のRendererへ追加してGPU経路を検証する。
			Renderer renderer;
			QVTKOpenGLNativeWidget view;
			view.resize(640, 480);
			auto window = vtkGenericOpenGLRenderWindow::New();
			window->SetMultiSamples(0);
			renderer.SetBackground(0, 0, 0);
			auto interactor = QVTKInteractor::New();
			renderer.SetRenderWindowInteractor(interactor);
			renderer.SetRenderWindow(window);
			interactor->Initialize();
			view.setRenderWindow(window);
			auto data = Samples();
			auto actor = MakeVolume(data);
			auto tracked = actor.get();
			renderer.AddActor(tracked);
			actor.release();
			renderer.ResetCameraView();
			view.show();
			QApplication::processEvents();
			renderer.GetRenderWindow()->Render();
			Check(ColoredPixels(view.grabFramebuffer()) > 100, "GPU volume produces visible signal");
			const auto position = app.arguments().indexOf("--render");
			if (position + 1 < app.arguments().size())
				Check(view.grabFramebuffer().save(app.arguments()[position + 1]), "Save volume test screenshot");
			auto [vx, vy, vz] = data.GetPlaceholders("x", "y", "z");
			RegularGrid colored_grid;
			colored_grid.dimensions = { 6, 4, 3 };
			colored_grid.spacing = { .25, .5, 2. };
			tracked->SetData(data, voxel_index(vx, vy, vz), color(0., 0., 1.), 1., colored_grid);
			renderer.GetRenderWindow()->Render();
			const auto blue_frame = view.grabFramebuffer();
			int blue_pixels = 0;
			for (int y = 0; y < blue_frame.height(); ++y)
				for (int x = 0; x < blue_frame.width(); ++x)
				{
					const auto pixel = blue_frame.pixelColor(x, y);
					if (pixel.blue() > 70 && pixel.red() < 5 && pixel.green() < 5) ++blue_pixels;
				}
			Check(blue_pixels > 100 && ColoredPixels(blue_frame) == 0, "GPU uses direct RGB including constant components");
			tracked->SetData(data, voxel_index(vx, vy, vz), color(1., .5, .05), 0., colored_grid);
			renderer.GetRenderWindow()->Render();
			Check(ColoredPixels(view.grabFramebuffer()) == 0, "Per-voxel alpha can hide nonzero RGB");
			tracked->SetData(data, voxel_index(vx, vy, vz), color(1., .5, .05), 1., colored_grid);
			tracked->SetOpacity(0.);
			renderer.GetRenderWindow()->Render();
			Check(ColoredPixels(view.grabFramebuffer()) == 0, "Zero opacity removes the volume");
			view.setRenderWindow(static_cast<vtkGenericOpenGLRenderWindow*>(nullptr));
			std::cout << "Volume GPU renderer tests passed\n";
		}
		return 0;
	}
	catch (const adapt::Exception& e)
	{
		std::cerr << e.what() << '\n';
		return 1;
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << '\n';
		return 1;
	}
}
