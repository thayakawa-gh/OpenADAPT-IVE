#include <IVE/Tests/ReaderFixture.h>
#include <QStandardPaths>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QComboBox>
#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <IVE/Tests/GridFixture.h>
#include <IVE/Tests/WorkflowFile.h>
#include <IVE/Core/Yaml.h>
#include <OpenADAPT/Parser.h>
#include <Renderer/Actor/Volume.h>
#include <QApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <QTimer>
#include <QTableWidget>
#include <QTabWidget>
#include <QHelpEvent>
#include <QToolTip>
#include <QtNodes/internal/NodeGraphicsObject.hpp>
#include <iostream>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif
using namespace adapt;
using namespace adapt::ive;
using namespace adapt::renderer;
namespace
{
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
	catch (const adapt::Exception&)
	{
		rejected = true;
	}
	catch (const std::exception&)
	{
		rejected = true;
	}
	Check(rejected, message);
}
QJsonObject Change(QJsonObject doc, const QString& id, const QJsonObject& settings)
{
	auto nodes = doc["nodes"].toArray();
	for (qsizetype i = 0; i < nodes.size(); ++i)
	{
		auto node = nodes[i].toObject();
		if (node["id"] != id)
			continue;
		auto values = node["settings"].toObject();
		for (auto it = settings.begin(); it != settings.end(); ++it)
			values[it.key()] = it.value();
		node["settings"] = values;
		nodes[i] = node;
	}
	doc["nodes"] = nodes;
	return doc;
}

VolumeActor& Volume(RenderResult& result)
{
	auto actor = dynamic_cast<VolumeActor*>(result.Actor());
	Check(actor != nullptr, "RenderPlan must create a VolumeActor");
	return *actor;
}
double Pixel(const vtkImageData* image, int x, int y, int z)
{
	return const_cast<vtkImageData*>(image)->GetScalarComponentAsDouble(x, y, z, 0);
}
} // namespace
int main(int argc, char** argv)
{
#ifdef _MSC_VER
	_set_error_mode(_OUT_TO_STDERR);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
	QApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		QTemporaryDir folder;
		const auto input_path = test::MakeGridFixture(folder.path());
		Check(!WorkflowTypes().contains("PngStack"), "No format-specific workflow node");
		QFile example(QString(IVE_SOURCE_DIR) + "/IVE/Tests/Data/volume.yaml");
		Check(example.open(QIODevice::ReadOnly), "Bundled volume workflow");
		auto document = Change(ReadYaml(example.readAll()), "input", { { "path", input_path } });
		ValidateWorkflow(DecodeWorkflow(document), true);
		Check(ReadYaml(WriteYaml(document)) == document, "Volume YAML round trip");
		WorkflowCache cache;
		auto result = ExecuteWorkflow(DecodeWorkflow(document), QDir(folder.path()), {}, &cache);
		Check(result.drawings.size() == 1 && result.drawings[0].scene == "scene", "Volume Scene wiring");
		auto& draw = result.drawings[0];
		auto rendered = RenderPlan(draw.source, draw.spec).Build();
		auto& actor = Volume(rendered);
		Check(actor.GetSampleCount() == 144 && rendered.positions.empty(), "Volume avoids per-pixel picking");
		Check(Pixel(actor.GetImageData(), 5, 0, 0) == int((1. - 40005. / 65535.) * 255.), "Parser maps source intensity to RGB");
		Check(const_cast<vtkImageData*>(actor.GetImageData())->GetScalarComponentAsDouble(5, 0, 0, 3) == int((1. - 40005. / 65535.) * 255.), "Parser evaluates alpha per voxel");
		auto grid = const_cast<vtkImageData*>(actor.GetImageData());
		Check(grid->GetOrigin()[0] == 1. && grid->GetOrigin()[1] == 2. && grid->GetOrigin()[2] == 3. && grid->GetBounds()[5] == 13.,
			"VTK uses absolute grid coordinates");
		auto old_image = actor.GetImageData();
		ApplyProperties(actor, { { "Opacity", .1 } });
		Check(actor.GetImageData() == old_image && std::abs(actor.GetOpacity() - .1f) < 1e-6, "Appearance does not reload the DLL");
		auto filtered_spec = draw.spec;
		filtered_spec.filter = "pos(2) > 0";
		filtered_spec.color = { "intensity * 2 / 65535", "0", "1" };
		filtered_spec.alpha = "0.5";
		auto filtered = RenderPlan(draw.source, filtered_spec).Build();
		Check(Volume(filtered).GetSampleCount() == 120 && Pixel(Volume(filtered).GetValidityMask(), 0, 1, 1) == 0. &&
				Pixel(Volume(filtered).GetImageData(), 5, 3, 3) == 255.,
			"Filtering preserves holes and evaluates scalar expressions");
		Check(const_cast<vtkImageData*>(Volume(filtered).GetImageData())->GetScalarComponentAsDouble(5, 3, 3, 3) == 127., "Alpha expression is independent of color");
		auto hsv_spec = draw.spec;
		hsv_spec.color_mode = ColorMode::HSV;
		hsv_spec.color = { "1. / 3", "1", "1" };
		hsv_spec.alpha = "0.5";
		auto hsv = RenderPlan(draw.source, hsv_spec).Build();
		auto hsv_image = const_cast<vtkImageData*>(Volume(hsv).GetImageData());
		Check(hsv_image->GetScalarComponentAsDouble(0, 0, 0, 0) == 0. && hsv_image->GetScalarComponentAsDouble(0, 0, 0, 1) == 255. &&
				hsv_image->GetScalarComponentAsDouble(0, 0, 0, 3) == 127.,
			"Parser color space reaches VolumeActor");
		auto bytes = draw.source->ToJson();
		auto restored = DataSource::FromJson(bytes, "restored");
		auto restored_actor = RenderPlan(restored, draw.spec).Build();
		Check(Pixel(Volume(restored_actor).GetImageData(), 5, 3, 3) == int((1. - 43035. / 65535.) * 255.), "Grid native DTree save/reload");
		Reject([&]
			{
				auto invalid = draw.spec;
				invalid.volume_dimensions[0] = 1;
				RenderPlan(draw.source, invalid).Build();
			},
			"Invalid dimensions");
		Reject([&]
			{
				auto invalid = draw.spec;
				invalid.volume_spacing[0] = 0;
				RenderPlan(draw.source, invalid);
			},
			"Grid spacing must be positive");
		// ページ内の独立した格子を構築できる。
		auto points = std::make_shared<DataSource>();
		points->tree.AddLayer({ { "size", FieldType::I32 } });
		points->tree.AddLayer({ { "x", FieldType::I32 }, { "y", FieldType::I32 }, { "z", FieldType::I32 }, { "value", FieldType::F64 } });
		points->tree.VerifyStructure();
		points->tree.Push(2);
		points->tree.Push(3);
		points->tree[0].Push(1, 0, 0, 10.);
		points->tree[1].Push(2, 1, 1, 20.);
		auto paged_spec = draw.spec;
		paged_spec.layer = 1;
		paged_spec.page_layer = 0;
		paged_spec.position = { "x", "y", "z" };
		paged_spec.color = { "value / 20", "0", "1" };
		paged_spec.alpha = "value / 20";
		paged_spec.volume_dimensions = { 3, 2, 2 };
		paged_spec.volume_spacing = { 1, 1, 1 };
		paged_spec.volume_origin = { 0, 0, 0 };
		RenderPlan paged(points, paged_spec);
		auto page = paged.Build(1);
		Check(paged.PageCount() == 2 && Pixel(Volume(page).GetImageData(), 2, 1, 1) == 255., "Pages share a constant grid");

		// 描画入力とは独立したコンテナを、GUIの設定用ポートへ接続する。
		auto nodes = document["nodes"].toArray();
		test::ReaderFixture fixture;
		nodes.append(fixture.Node("metadata", R"({"sx":0.75,"rows":[{"unused":1}]})"));
		for (qsizetype i = 0; i < nodes.size(); ++i)
		{
			auto node = nodes[i].toObject();
			if (node["id"] != "volume")
				continue;
			auto calculations = node["valueCalculations"].toArray();
			calculations[3] = QJsonObject{ { "name", "spacing_x" }, { "source", "metadata" }, { "expression", "sx" } };
			node["valueCalculations"] = calculations;
			node["referenceInputs"] = QJsonArray{ "reader", "metadata" };
			nodes[i] = node;
		}
		document["nodes"] = nodes;
		WorkflowResult published;
		WorkflowEditor editor(nullptr, [&](const WorkflowResult& value)
			{
				published = value;
			});
		editor.show();
		const auto workflow_path = folder.filePath("volume.yaml");
		QFile workflow_file(workflow_path);
		Check(workflow_file.open(QIODevice::WriteOnly), "Open grid workflow");
		const auto workflow_bytes = WriteWorkflow(fixture.Document(document));
		Check(workflow_file.write(workflow_bytes) == workflow_bytes.size(), "Write grid workflow");
		workflow_file.close();
		test::OpenWorkflowFile(editor, workflow_path);
		auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
		auto canvas = dynamic_cast<QtNodes::BasicGraphicsScene*>(view->scene());
		auto& model = static_cast<WorkflowGraphModel&>(canvas->graphModel());
		auto card = [&](const QString& id)
		{
			return model.nodeData(model.Id(id), QtNodes::NodeRole::Widget).value<QWidget*>();
		};
		const QtNodes::ConnectionId reference{ model.Id("metadata"), 1, model.Id("volume"), 1 };
		Check(model.connectionExists(reference), "Setting source is a real GUI connection");
		Check(model.nodeData(model.Id("volume"), QtNodes::NodeRole::InPortCount).toUInt() == 2,
			"One data input and one shared reference input");
		Check(model.portData(model.Id("volume"), QtNodes::PortType::In, 1, QtNodes::PortRole::Caption).toString() == "Reference",
			"Reference port is distinct from the data input");
		Check(model.connections(model.Id("volume"), QtNodes::PortType::In, 1).size() == 2,
			"Nine values use just two container reference connections");
		Check(!model.connectionPossible({ model.Id("metadata"), 0, model.Id("volume"), 1 }) &&
				!model.connectionPossible({ model.Id("metadata"), 1, model.Id("volume"), 0 }),
			"Data outputs and reference outputs cannot be interchanged");
		const auto volume_id = model.Id("volume");
		view->fitInView(canvas->itemsBoundingRect(), Qt::KeepAspectRatio);
		const auto port_point = view->mapFromScene(canvas->nodeGeometry().portScenePosition(volume_id, QtNodes::PortType::In, 1,
			canvas->nodeGraphicsObject(volume_id)->sceneTransform()));
		QHelpEvent hover(QEvent::ToolTip, port_point, view->viewport()->mapToGlobal(port_point));
		QApplication::sendEvent(view->viewport(), &hover);
		Check(QToolTip::text().contains("spacing_x = metadata: sx") && QToolTip::text().contains("width = reader: width"),
			"Hovering the reference input lists all expressions with their source containers");
		QToolTip::hideText();
		const QtNodes::ConnectionId grid_reference{ model.Id("reader"), 1, volume_id, 1 };
		Check(model.deleteConnection(grid_reference), "Disconnect all grid references from one container at once");
		Check(model.connectionExists({ model.Id("reader"), 0, volume_id, 0 }) && model.connectionExists(reference),
			"Disconnecting a reference preserves the ordinary data input and other references");
		Reject([&]
			{
				ExecuteWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), QDir(folder.path()));
			},
			"Disconnected references fail explicitly at execution");
		model.addConnection(grid_reference);
		Check(model.deleteConnection(reference), "Setting connection can be disconnected");
		Check(!model.connectionExists(reference) && model.connectionPossible(reference), "Disconnected setting can be rewired");
		model.addConnection(reference);
		Check(model.connectionExists(reference), "Setting connection can be restored");
		Check(card("volume")->findChild<QLineEdit*>("volume/color/0") != nullptr, "Volume exposes RGB expressions on the normal Draw node");
		editor.findChild<QPushButton*>("workflowRun")->click();
		Check(published.drawings.size() == 1 && published.drawings[0].spec.volume_spacing[0] == .75, "GUI Run resolves the separately connected metadata");
		// Runで閉じた文書は破棄されるため、実行結果の定義を明示的に開き直す。
		editor.SetDocument(published.workflow->document, published.workflow->base);
		editor.show();
		bool edited = false;
		QTimer::singleShot(0, &editor, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (!dialog)
					return;
				auto red = dialog->findChild<QLineEdit*>("Draw/color0");
				auto alpha = dialog->findChild<QLineEdit*>("Draw/alpha");
				auto mode = dialog->findChild<QComboBox*>("Draw/colorMode");
				auto values = dialog->findChild<QTableWidget*>("settingCalculations");
				edited = red && alpha && mode && values && values->rowCount() == 9 && dialog->findChild<QDoubleSpinBox*>("Draw/VolumeDimensions0");
				if (edited)
				{
					for (auto button : dialog->findChildren<QPushButton*>())
						if (button->text() == "Add reference")
							button->click();
					if (values->rowCount() != 10)
					{
						edited = false;
						dialog->reject();
						return;
					}
					values->item(9, 0)->setText("display_opacity");
					auto source_choice = qobject_cast<QComboBox*>(values->cellWidget(9, 1));
					source_choice->setCurrentIndex(source_choice->findData("metadata"));
					values->item(9, 2)->setText("sx / 2");
					auto opacity_source = dialog->findChild<QComboBox*>("Draw/Opacity/source");
					opacity_source->setCurrentIndex(opacity_source->findData("display_opacity"));
					for (auto button : dialog->findChildren<QPushButton*>())
						if (button->text() == "Evaluate references")
							button->click();
					edited = values->item(9, 3)->text().toDouble() == .375;
					dialog->findChild<QTabWidget*>()->setCurrentIndex(0);
					dialog->grab().save(QCoreApplication::applicationDirPath() + "/setting-values-dialog.png");
					dialog->findChild<QTabWidget*>()->setCurrentIndex(2);
					dialog->grab().save(QCoreApplication::applicationDirPath() + "/grid-settings-dialog.png");
					red->setText("intensity / intensity_max");
					alpha->setText("0.3");
					mode->setCurrentIndex(2);
				}
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		for (auto button : card("volume")->findChildren<QPushButton*>())
			if (button->text() == "Drawing settings…")
			{
				button->click();
				break;
			}
		Check(edited && ResolveDrawing(editor.Document().nodes["volume"].Get<DrawSettings>()).color[0] == "intensity / intensity_max" &&
				ResolveDrawing(editor.Document().nodes["volume"].Get<DrawSettings>()).alpha == "0.3" &&
				ResolveDrawing(editor.Document().nodes["volume"].Get<DrawSettings>()).color_mode == ColorMode::OKLCH,
			"Volume mapping and appearance dialog");
		auto after_edit = ExecuteWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), QDir(folder.path()));
		Check(after_edit.drawings[0].spec.volume_spacing[0] == .75 &&
				after_edit.drawings[0].spec.properties["Opacity"].toDouble() == .375,
			"GUI calculation creation, selection and editing preserve numeric references");
		Check(model.connectionExists({ model.Id("metadata"), 1, model.Id("volume"), 1 }), "Rebuilding the edited node preserves setting connections");
		Check(model.connections(model.Id("volume"), QtNodes::PortType::In, 1).size() == 2,
			"Adding values does not add reference wires");
		Check(ReadYaml(WriteYaml(EncodeWorkflow(editor.Document()))) == EncodeWorkflow(editor.Document()), "Edited volume workflow round trip");
		view->fitInView(canvas->itemsBoundingRect(), Qt::KeepAspectRatio);
		editor.grab().save(QCoreApplication::applicationDirPath() + "/volume-workflow.png");
		std::cout << "Volume workflow tests passed\n";
		return 0;
	}
	catch (const adapt::Exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
