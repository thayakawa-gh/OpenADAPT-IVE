#include <IVE/Workflow/Editor/WorkflowParameters.h>
#include <IVE/Tests/ReaderFixture.h>
#include <QStandardPaths>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <IVE/Calculation/CalculationActionsEditor.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Tests/WorkflowFile.h>
#include <IVE/Widgets/ActorPropertyControls.h>
#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <QtNodes/internal/NodeGraphicsObject.hpp>
#include <QApplication>
#include <QComboBox>
#include <QListWidget>
#include <QCheckBox>
#include <QSpinBox>
#include <QStyleOptionSpinBox>
#include <QPlainTextEdit>
#include <QDialogButtonBox>
#include <QTabWidget>
#include <QGraphicsProxyWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QTest>
#include <QWheelEvent>
#include <QMenu>
#include <QMessageBox>
#include <QTimer>
#include <QContextMenuEvent>
#include <QWindow>
#include <QTemporaryDir>
#include <QTableWidget>
#include <QFile>
#include <QtNodes/internal/ConnectionGraphicsObject.hpp>
#include <iostream>

using namespace adapt::ive;
using namespace QtNodes;
namespace
{
void Check(bool ok, const char* message)
{
	if (!ok)
		throw std::runtime_error(message);
}
void CheckDefinitionEditor()
{
	ExpressionDefinitions definitions{
		{ "gain", ScalarValue(qint64(2)) },
		{ "offset", ExpressionFunction{ { "x" }, QString("${x} + ${gain}") } },
		{ "weights", ExpressionLookup{ { { 1., qint64(3) }, { 2., qint64(5) } }, qint64(0) } }
	};
	ExpressionDefinitionsEditor editor;
	editor.SetDefinitions(definitions);
	Check(editor.Definitions() == definitions, "Definition table preserves typed values, functions and lookup tables");
	auto table = editor.findChild<QTableWidget*>("definitionsTable");
	table->item(0, 2)->setText("7");
	Check(std::get<qint64>(std::get<ScalarValue>(editor.Definitions()["gain"])) == 7, "Integer definitions edit without JSON quoting");
	// 関数の引数と式を別々の入力欄で編集し、キャンセルは元の定義を保つ。
	for (bool accept : { false, true })
	{
		table->setCurrentCell(1, 2);
		QTimer::singleShot(0, &editor, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				dialog->findChild<QLineEdit*>("definitionExpression")->setText("${x} * ${gain}");
				dialog->findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
			});
		for (auto button : editor.findChildren<QPushButton*>())
			if (button->text() == "Edit function / table…")
				button->click();
		Check(ScalarText(std::get<ExpressionFunction>(editor.Definitions()["offset"]).expression) ==
				(accept ? "${x} * ${gain}" : "${x} + ${gain}"),
			"Function detail edit applies only on OK");
	}
	// 参照表の詳細表示を確定するだけでは、整数値・既定値の型を変更しない。
	table->setCurrentCell(2, 2);
	QTimer::singleShot(0, &editor, [&]
		{
			QApplication::activeModalWidget()->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
		});
	for (auto button : editor.findChildren<QPushButton*>())
		if (button->text() == "Edit function / table…")
			button->click();
	Check(editor.Definitions()["weights"] == definitions["weights"], "Lookup detail confirmation preserves numeric types");
	CalculationActionsEditor actions({}, []
		{
			return CalculationResult{};
		});
	bool color_order = false;
	// 追加をキャンセルした場合、未設定の操作をリストへ残さない。
	for (bool accept : { false, true })
	{
		QTimer::singleShot(0, &actions, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				const auto color = dialog->findChild<QComboBox*>("actionColorMode");
				const auto channels = dialog->findChild<QComboBox*>("actionColorChannels");
				color_order = color && channels &&
					dialog->findChild<QLineEdit*>("actionScale0")->mapTo(dialog, QPoint{}).y() < color->mapTo(dialog, QPoint{}).y() &&
					color->mapTo(dialog, QPoint{}).y() < channels->mapTo(dialog, QPoint{}).y() &&
					channels->mapTo(dialog, QPoint{}).y() < dialog->findChild<QLineEdit*>("actionColor0")->mapTo(dialog, QPoint{}).y();
				dialog->findChild<QLineEdit*>("actionAnchorName")->setText("Intersection");
				dialog->findChild<QComboBox*>("actionAnchorShape")->setCurrentIndex(2);
				dialog->findChild<QLineEdit*>("actionPosition0")->setText("${VAR1}");
				dialog->findChild<QLineEdit*>("actionPosition1")->setText("${VAR2}");
				dialog->findChild<QLineEdit*>("actionPosition2")->setText("${VAR3}");
				if (const auto path = qEnvironmentVariable("IVE_CALCULATION_SCREENSHOTS"); !path.isEmpty())
					dialog->grab().save(QDir(path).filePath("calculation-anchor.png"));
				dialog->findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
			});
		for (auto button : actions.findChildren<QPushButton*>())
			if (button->text() == "Add anchor…")
				button->click();
		Check(color_order, "Anchor color mode, channels and values must be adjacent after scale settings");
		Check(actions.Actions().size() == (accept ? 1 : 0), "Anchor action creation is transactional");
	}
	Check(actions.Actions().front().name == "Intersection" && actions.Actions().front().anchor.shape == Shape::Arrow &&
			actions.Actions().front().anchor.position[0] == "${VAR1}",
		"Anchor GUI preserves name, shape and result mapping");
	// 描画操作は実際のFilterパラメータを提示し、利用者が名前を書き直さず結果を割り当てられる。
	WorkflowDocument document;
	document.id = "target";
	document.name = "Target workflow";
	WorkflowNode filter;
	filter.id = "cut";
	filter.settings = FilterSettings{};
	filter.Get<FilterSettings>().parameters["limit"] = ScalarValue(qint64(0));
	WorkflowNode extract;
	extract.id = "extract";
	extract.settings = ExtractSettings{};
	extract.inputs = { filter.id };
	WorkflowNode drawing;
	drawing.id = "draw";
	drawing.settings = DrawSettings{};
	drawing.inputs = { extract.id };
	for (const auto& node : { filter, extract, drawing })
		document.nodes.insert(node.id, node);
	CalculationActionsEditor drawing_actions({ document }, []
		{
			return CalculationResult{};
		});
	bool bindings_visible = false;
	QTimer::singleShot(0, &drawing_actions, [&]
		{
			auto dialog = QApplication::activeModalWidget();
			auto bindings = dialog->findChild<QWidget*>("actionParameters")->findChild<QTableWidget*>("definitionsTable");
			bindings_visible = bindings->rowCount() == 1 && bindings->item(0, 0)->text() == "limit";
			if (bindings_visible)
			{
				static_cast<QComboBox*>(bindings->cellWidget(0, 1))->setCurrentIndex(0);
				bindings->item(0, 2)->setText("${VAR1}");
			}
			if (const auto path = qEnvironmentVariable("IVE_CALCULATION_SCREENSHOTS"); !path.isEmpty())
				dialog->grab().save(QDir(path).filePath("calculation-drawing.png"));
			dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
		});
	for (auto button : drawing_actions.findChildren<QPushButton*>())
		if (button->text() == "Add drawing…")
			button->click();
	Check(bindings_visible && drawing_actions.Actions().size() == 1 &&
			ScalarText(std::get<ScalarValue>(drawing_actions.Actions().front().parameters["limit"])) == "${VAR1}",
		"Drawing GUI finds upstream Filter and edits result bindings");
}
// 描画キャッシュを含め、編集後も外枠・入力欄・接続点が同じ座標系にあることを確認する。
void CheckPaintedNode(QGraphicsView* view, BasicGraphicsScene* scene, NodeId id)
{
	auto item = scene->nodeGraphicsObject(id);
	auto holder = scene->graphModel().nodeData<QWidget*>(id, NodeRole::Widget);
	auto proxy = holder->graphicsProxyWidget();
	auto size = scene->nodeGeometry().size(id);
	QRectF frame(QPointF{}, size);
	Check(frame.adjusted(-1, -1, 1, 1).contains(proxy->mapRectToParent(proxy->boundingRect())), "Node controls extend beyond the frame");
	for (auto side : { PortType::In, PortType::Out })
	{
		const auto count = scene->graphModel().nodeData<PortCount>(id, side == PortType::In ? NodeRole::InPortCount : NodeRole::OutPortCount);
		if (count)
			Check(proxy->pos().y() > scene->nodeGeometry().portPosition(id, side, count - 1).y() + QFontMetrics(QFont()).height() / 2.0, "Settings overlap the upper port area");
	}
	for (auto edge : scene->graphModel().allConnectionIds(id))
	{
		auto side = edge.outNodeId == id ? PortType::Out : PortType::In;
		auto slot = side == PortType::Out ? edge.outPortIndex : edge.inPortIndex;
		auto connection = scene->connectionGraphicsObject(edge);
		auto endpoint = connection->mapToScene(connection->endPoint(side));
		auto port = scene->nodeGeometry().portScenePosition(id, side, slot, item->sceneTransform());
		Check(QLineF(endpoint, port).length() < 1, "Connection no longer ends at the painted port");
	}
	auto pixmap = view->viewport()->grab();
	auto image = pixmap.toImage();
	auto pixel = [&](QPointF local)
	{
		auto point = view->mapFromScene(item->mapToScene(local));
		Check(view->viewport()->rect().contains(point), "Paint sample is outside the viewport");
		return image.pixelColor(qRound(point.x() * pixmap.devicePixelRatio()), qRound(point.y() * pixmap.devicePixelRatio()));
	};
	if (auto path = qEnvironmentVariable("IVE_WORKFLOW_PAINT_SNAPSHOT"); !path.isEmpty())
	{
		pixmap.save(path);
		view->window()->grab().save(path + ".window.png");
	}
	auto background = view->backgroundBrush().color();
	for (auto local : { QPointF(8, 8), QPointF(size.width() - 8, 8), QPointF(8, size.height() - 8), QPointF(size.width() - 8, size.height() - 8) })
		Check(pixel(local) != background, "Edited node frame was painted as empty canvas");
}
void ChoosePopupItem(const QString& label)
{
	QApplication::processEvents();
	auto popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
	Check(popup && popup->isVisible(), "One click did not open the node dropdown");
	for (auto action : popup->actions())
		if (action->text() == label)
		{
			QTest::mouseClick(popup->windowHandle(), Qt::LeftButton, {}, popup->actionGeometry(action).center());
			QApplication::processEvents();
			return;
		}
	throw std::runtime_error("Missing item in node dropdown");
}
void CheckNodeResizing()
{
	WorkflowEditor editor(nullptr, [](const WorkflowResult&) {});
	// 未選択状態を、既定構築したFilePathノードの出力として表示しない。
	const auto empty_schema = editor.findChild<QComboBox*>("SchemaPort");
	Check(empty_schema && empty_schema->count() == 0 && !empty_schema->isEnabled(), "Unselected workflow has no schema output");
	editor.show();
	Check(QTest::qWaitForWindowExposed(&editor), "Resize workflow window not exposed");
	auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
	auto scene = dynamic_cast<BasicGraphicsScene*>(view->scene());
	auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
	int column = 0;
	for (const auto& type : WorkflowTypes())
	{
		// ハンドルを他ノードに隠さず、利用者が空白へ並べた状態で操作する。
		const auto id = model.addNode(type);
		model.setNodeData(id, NodeRole::Position, QPointF(column++ * 700, 0));
	}
	QApplication::processEvents();

	auto holder = [&](const QString& key)
	{
		return model.nodeData(model.Id(key), NodeRole::Widget).value<QWidget*>();
	};
	auto document_node = [&](const QString& key)
	{
		for (const auto& value : EncodeWorkflow(editor.Document())["nodes"].toArray())
			if (value.toObject()["id"] == key)
				return value.toObject();
		throw std::runtime_error("Missing resized node");
	};
	// 初期表示だけで保存サイズを作らず、式のノードにだけ広い初期幅を割り当てる。
	for (const auto& type : WorkflowTypes())
	{
		Check(model.nodeFlags(model.Id(type)).testFlag(NodeFlag::Resizable), "Node has no resize handle");
		Check(!document_node(type).contains("controlSize"), "Automatic layout saved a user size");
	}
	for (const auto& type : { QString("Filter"), QString("Extract"), QString("Join"), QString("Draw") })
		Check(holder(type)->width() >= 420 && holder(type)->width() > holder("Reader")->width(), "Expression node has a narrow default width");
	model.addConnection({ model.Id("Filter"), 0, model.Id("Extract"), 0 });

	auto resize = [&](const QString& key, double zoom, QPoint delta)
	{
		editor.FocusNodes({ key });
		view->resetTransform();
		view->scale(zoom, zoom);
		auto id = model.Id(key);
		auto item = scene->nodeGraphicsObject(id);
		view->centerOn(item);
		QApplication::processEvents();
		const auto position = item->pos();
		const auto handle = scene->nodeGeometry().resizeHandleRect(id).center();
		const auto start = view->viewport()->mapTo(&editor, view->mapFromScene(item->mapToScene(handle)));
		const auto end = start + delta;
		Check(view->viewport()->rect().contains(view->viewport()->mapFrom(&editor, end)), "Resize gesture outside viewport");

		// 通常のハンドル操作を通し、ズーム中もノード移動と混同しないことを検証する。
		QTest::mousePress(editor.windowHandle(), Qt::LeftButton, {}, start);
		for (int step = 1; step <= 8; ++step)
			QTest::mouseMove(editor.windowHandle(), start + delta * step / 8);
		QTest::mouseRelease(editor.windowHandle(), Qt::LeftButton, {}, end);
		QApplication::processEvents();
		Check(item->pos() == position, "Resize moved the node");
		Check(document_node(key)["controlSize"].toArray() == QJsonArray{ holder(key)->width(), holder(key)->height() }, "Dragged size was not saved");
		view->centerOn(item);
		CheckPaintedNode(view, scene, id);
	};

	const auto initial = holder("Filter")->size();
	const auto input_width = holder("Filter")->findChild<QLineEdit*>("Filter/expression")->width();
	const auto schema_height = holder("Filter")->findChild<QPlainTextEdit*>("nodeSchema")->height();
	resize("Filter", .75, QPoint(90, 45));
	const auto enlarged = holder("Filter")->size();
	Check(enlarged.width() > initial.width() && enlarged.height() > initial.height(), "Resize did not enlarge both dimensions");
	Check(holder("Filter")->findChild<QLineEdit*>("Filter/expression")->width() > input_width, "Expression input did not grow");
	Check(holder("Filter")->findChild<QPlainTextEdit*>("nodeSchema")->height() > schema_height, "Schema did not grow vertically");
	resize("Filter", 1.25, QPoint(-70, -30));
	Check(holder("Filter")->width() < enlarged.width() && holder("Filter")->height() < enlarged.height(), "Resized node cannot shrink");
	const auto filter_size = holder("Filter")->size();
	model.RefreshForm("Filter");
	QApplication::processEvents();
	Check(holder("Filter")->size() == filter_size, "Refreshing controls lost the chosen size");

	// 列追加によるフォーム再生成と、ノード追加によるグラフ再構築の両方で幅を維持する。
	resize("Extract", .75, QPoint(75, 30));
	const auto extract_width = holder("Extract")->width();
	for (auto button : holder("Extract")->findChildren<QPushButton*>())
		if (button->text() == "Add column")
		{
			button->click();
			break;
		}
	QApplication::processEvents();
	Check(holder("Extract")->width() == extract_width, "Adding a column reset the node width");
	model.addNode("Scene");
	QApplication::processEvents();
	Check(holder("Filter")->size() == filter_size && holder("Extract")->width() == extract_width, "Rebuilding the graph lost node sizes");

	// 保存形式のキーと再読込を確認する。試験用文書は一時ディレクトリ内だけで扱う。
	QTemporaryDir directory;
	QFile file(directory.filePath("resized.yaml"));
	const auto yaml = WriteYaml(EncodeWorkflow(editor.Document()));
	Check(yaml.contains("ControlSize"), "Node size YAML key is not PascalCase");
	Check(ReadYaml(yaml) == EncodeWorkflow(editor.Document()), "Node size YAML round trip failed");
	Check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "Cannot write resize fixture");
	file.write(yaml);
	file.close();
	WorkflowEditor restored(nullptr, [](const WorkflowResult&) {});
	test::OpenWorkflowFile(restored, file.fileName());
	Check(EncodeWorkflow(restored.Document()) == EncodeWorkflow(editor.Document()), "Opening YAML lost node sizes");
	auto restored_view = restored.findChild<QGraphicsView*>("workflowCanvas");
	auto restored_scene = dynamic_cast<BasicGraphicsScene*>(restored_view->scene());
	auto& restored_model = static_cast<WorkflowGraphModel&>(restored_scene->graphModel());
	Check(restored_model.nodeData(restored_model.Id("Filter"), NodeRole::Widget).value<QWidget*>()->size() == filter_size,
		"Opening YAML did not restore the visible size");
}
void CheckEditorLifetime()
{
	WorkflowResult published;
	WorkflowEditor editor(nullptr, [&](const WorkflowResult& result)
		{
			published = result;
		});
	editor.show();
	auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
	auto scene = dynamic_cast<BasicGraphicsScene*>(view->scene());
	auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
	model.addNode("FilePath");
	QTemporaryDir dir;
	const auto path = dir.filePath("saved.yaml");
	const bool native_disabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	QTimer::singleShot(0, &editor, [&]
		{
			if (auto dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget()))
			{
				dialog->selectFile(path);
				QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
			}
		});
	for (auto button : editor.findChildren<QPushButton*>())
		if (button->text() == "Save YAML…")
		{
			button->click();
			break;
		}
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_disabled);
	Check(QFile::exists(path), "Save YAML did not write the document");
	// 警告の有無を監視する。保存直後は閉じられ、保存後の編集には再び警告が必要。
	int warnings = 0;
	QTimer dismiss;
	QObject::connect(&dismiss, &QTimer::timeout, &editor, [&]
		{
			if (auto dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
			{
				++warnings;
				if (auto cancel = dialog->button(QMessageBox::Cancel))
					cancel->click();
				else
					dialog->accept();
			}
		});
	dismiss.start(10);
	Check(editor.close() && warnings == 0 && editor.Document().nodes.isEmpty(), "Saved editor must close without a warning and discard its document");
	editor.show();
	test::OpenWorkflowFile(editor, path);
	model.addNode("FolderPath");
	Check(!editor.close() && warnings == 1 && editor.Document().nodes.size() == 2, "Changes after saving must require confirmation");
	// Escapeも閉じるボタンと同じ破棄確認を通し、キャンセルなら編集中の文書を保持する。
	editor.reject();
	Check(editor.isVisible() && warnings == 2, "Escape/reject must respect cancellation");
	model.deleteNode(model.Id("FolderPath"));
	Check(editor.close() && warnings == 2, "Restoring the saved document must clear the pending changes");
	// Run成功時は文書をEditorから破棄しても、公開した実行結果から再び開ける。
	editor.show();
	model.addNode("FilePath");
	// 未指定パスでの実行失敗では閉じず、引き続き編集できる。
	editor.findChild<QPushButton*>("workflowRun")->click();
	Check(editor.isVisible() && !editor.Document().nodes.isEmpty() && warnings == 3, "Failed Run must retain the draft");
	auto controls = model.nodeData(model.Id("FilePath"), NodeRole::Widget).value<QWidget*>();
	QTest::keyClicks(controls->findChild<QLineEdit*>("FilePath/path"), path);
	const auto executed = editor.Document();
	Check(executed.nodes["FilePath"].Get<FilePathSettings>().path == path, "Editing the reopened FilePath must update its document");
	editor.findChild<QPushButton*>("workflowRun")->click();
	Check(published.workflow && published.workflow->document == executed, "Run must retain the executed definition in its result");
	Check(!editor.isVisible() && editor.Document().nodes.isEmpty() && warnings == 3, "Successful Run must clear the editor without a discard warning");
}
void CheckJsonWorkflow()
{
	QTemporaryDir dir;
	QFile file(dir.filePath("points.json"));
	Check(file.open(QIODevice::WriteOnly), "Create JSON fixture");
	file.write(R"({"points":[{"x":1,"y":2,"z":3}]})");
	file.close();
	auto workflows = FileWorkflows();
	auto json = std::ranges::find(workflows, "json", &FileWorkflow::id);
	Check(json != workflows.end(), "Missing JSON workflow");
	WorkflowCache cache;
	auto opened = OpenFileWorkflow(nullptr, *json, file.fileName(), cache, true, false);
	Check(opened && opened->drawings.empty() && opened->sources.size() == 1, "Read-only workflow must not infer a drawing");
	auto separated = *json;
	separated.document = ReadWorkflow(WriteWorkflow(separated.document));
	opened = OpenFileWorkflow(nullptr, separated, file.fileName(), cache, true, false);
	Check(opened && opened->sources.size() == 1, "File workflow with an explicit FilePath must use the selected file");
	Check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "Replace JSON fixture");
	file.write(R"({"rows":[{"count":1}]})");
	file.close();
	opened = OpenFileWorkflow(nullptr, *json, file.fileName(), cache, true, false);
	Check(opened && opened->drawings.empty() && opened->sources.size() == 1, "JSON without coordinates should still open as a tree");
}
// GUIが提示する全形状の設定を、実際の描画経路でも受理して反映できることを確かめる。
void CheckActorProperties()
{
	auto source = DataSource::FromJson(R"({"rows":[{"x":0,"y":0},{"x":1,"y":0},{"x":0,"y":1}]})", "points");
	for (const auto shape : { Shape::Sphere, Shape::Cube, Shape::Arrow, Shape::Cylinder, Shape::Plane,
			 Shape::Line, Shape::Tube, Shape::Delaunay, Shape::Label })
	{
		RenderSpec spec;
		spec.shape = shape;
		spec.position = { "rows_x", "rows_y", "0" };
		spec.properties = ActorPropertyDefaults(shape);
		spec.properties["Pickable"] = false;
		spec.properties["Visibility"] = false;
		if (shape == Shape::Label)
			Check(spec.properties.contains("IteratorType") && spec.properties["ShadowOffset"].toArray().size() == 2, "Label property coverage");
		auto rendered = RenderPlan(source, spec).Build();
		Check(rendered.Actor() && !rendered.Actor()->IsPickable() && !rendered.Actor()->IsVisible(), "Actor properties did not reach Renderer");
	}
}
void EditSeriesNodes()
{
	QTemporaryDir dir;
	QFile file(dir.filePath("event.series"));
	Check(file.open(QIODevice::WriteOnly), "Create series fixture");
	file.write("10 20 30\n");
	file.close();
	auto source = DataSource::Load(file.fileName(), {}, "IVESeries");
	WorkflowEditor editor(nullptr, [](const WorkflowResult&) {});
	auto workflows = FileWorkflows();
	auto paged = std::ranges::find(workflows, "series", &FileWorkflow::id);
	Check(paged != workflows.end(), "Missing paged series workflow");
	WorkflowCache cache;
	const auto paged_result = OpenFileWorkflow(nullptr, *paged, file.fileName(), cache, true, false);
	Check(paged_result && editor.SetDocument(paged_result->workflow->document, paged->base, false, paged->name), "Open paged file workflow");
	editor.show();
	Check(QTest::qWaitForWindowExposed(&editor), "Workflow not exposed after normal file open");
	auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
	auto scene = dynamic_cast<BasicGraphicsScene*>(view->scene());
	auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
	editor.FocusNodes({ "Reader" });
	QApplication::processEvents();
	CheckPaintedNode(view, scene, model.Id("Reader"));
	auto holder = model.nodeData(model.Id("Reader"), NodeRole::Widget).value<QWidget*>();
	auto library = holder->findChild<QComboBox*>();
	const auto reader_id = paged->document.nodes["Reader"].Get<ReaderSettings>().library;
	Check(library && library->currentData().toString() == reader_id && library->currentText().contains("IVESeries") && library->findData("series-all") < 0,
		"Reader card must preserve the library selection and omit drawing presets");
	auto library_point = holder->graphicsProxyWidget()->mapToScene(library->mapTo(holder, library->rect().center()));
	QTest::mouseClick(editor.windowHandle(), Qt::LeftButton, {}, view->viewport()->mapTo(&editor, view->mapFromScene(library_point)));
	QApplication::processEvents();
	auto popup = QApplication::activePopupWidget();
	Check(popup && !popup->frameGeometry().contains(editor.mapToGlobal(QPoint(5, 5))), "No Reader menu to dismiss");
	QTest::mouseClick(editor.windowHandle(), Qt::LeftButton, {}, QPoint(5, 5));
	QApplication::processEvents();
	Check(!QApplication::activePopupWidget() && library->currentData().toString() == reader_id, "Outside click did not dismiss the menu");
	QTest::mouseClick(editor.windowHandle(), Qt::LeftButton, {}, view->viewport()->mapTo(&editor, view->mapFromScene(library_point)));
	ChoosePopupItem(library->currentText());
	editor.FocusNodes({ "Filter" });
	auto filter = model.Id("Filter");
	auto click = [&](QWidget* control)
	{
		auto form = model.nodeData(filter, NodeRole::Widget).value<QWidget*>();
		auto pos = form->graphicsProxyWidget()->mapToScene(control->mapTo(form, control->rect().center()));
		QTest::mouseClick(editor.windowHandle(), Qt::LeftButton, {}, view->viewport()->mapTo(&editor, view->mapFromScene(pos)));
	};
	auto field = [&]()
	{
		return model.nodeData(filter, NodeRole::Widget).value<QWidget*>();
	};
	for (const auto& choice : { QString("By series"), QString("All rows") })
	{
		auto presets = field()->findChild<QListWidget*>("Filter/preset");
		Check(presets, "Expected series filter preset list");
		const auto items = presets->findItems(choice, Qt::MatchExactly);
		Check(!items.isEmpty(), "Expected series filter preset");
		const auto pos = field()->graphicsProxyWidget()->mapToScene(
			presets->viewport()->mapTo(field(), presets->visualItemRect(items.first()).center()));
		QTest::mouseClick(editor.windowHandle(), Qt::LeftButton, {}, view->viewport()->mapTo(&editor, view->mapFromScene(pos)));
		QApplication::processEvents();
		Check(editor.Document().nodes["Filter"].Get<FilterSettings>().preset == choice, "Failed to switch series preset");
		CheckPaintedNode(view, scene, filter);
	}
	click(field()->findChild<QLineEdit*>("Filter/expression"));
	QTest::keyClick(editor.windowHandle(), Qt::Key_A, Qt::ControlModifier);
	QTest::keyClick(editor.windowHandle(), Qt::Key_1);
	QApplication::processEvents();
	CheckPaintedNode(view, scene, filter);
	editor.FocusNodes({ "Draw" });
	auto draw = model.nodeData(model.Id("Draw"), NodeRole::Widget).value<QWidget*>();
	auto spin = draw->findChild<QSpinBox*>();
	Check(spin, "Missing draw layer");
	QStyleOptionSpinBox option;
	option.initFrom(spin);
	option.frame = spin->hasFrame();
	option.buttonSymbols = spin->buttonSymbols();
	auto up = spin->style()->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxUp, spin).center();
	for (double zoom : { 1., .78, 1.35 })
	{
		view->resetTransform();
		view->scale(zoom, zoom);
		view->centerOn(scene->nodeGraphicsObject(model.Id("Draw")));
		auto point = draw->graphicsProxyWidget()->mapToScene(spin->mapTo(draw, up));
		auto before = spin->value();
		QTest::mouseClick(editor.windowHandle(), Qt::LeftButton, {}, view->viewport()->mapTo(&editor, view->mapFromScene(point)));
		Check(spin->value() == before + 1, "One mouse click did not increment the draw layer");
	}
	spin->setValue(2);
	Check(draw->findChild<QLineEdit*>("Draw/color/0") && draw->findChild<QLineEdit*>("Draw/end/2"), "Missing inline tube appearance");
	QTest::qWait(300);
	Check(draw->findChild<QPlainTextEdit*>("nodeSchema")->toPlainText().contains("series_id"), "Draw input schema is missing");
	editor.FocusNodes({ "Draw" });
	auto schema_detail = editor.findChild<QPlainTextEdit*>("SchemaDetail");
	auto port = editor.findChild<QComboBox*>("SchemaPort");
	Check(port && port->currentText().contains("Tree") && schema_detail && schema_detail->toPlainText().contains("series_id"), "Missing Draw input in schema inspector");
	auto shape = draw->findChild<QComboBox*>();
	auto center = draw->graphicsProxyWidget()->mapToScene(shape->mapTo(draw, shape->rect().center()));
	QTest::mouseClick(editor.windowHandle(), Qt::LeftButton, {}, view->viewport()->mapTo(&editor, view->mapFromScene(center)));
	ChoosePopupItem("Arrow");
	auto direction = draw->findChild<QLineEdit*>("Draw/direction/1");
	Check(direction && draw->findChild<QLineEdit*>("Draw/position/2"), "Missing inline arrow orientation or position");
	auto detail = draw->findChildren<QPushButton*>();
	auto button = std::ranges::find_if(detail, [](auto item)
		{
			return item->text() == "Drawing settings…";
		});
	Check(button != detail.end(), "No drawing settings button on the card");
	editor.FocusNodes({ "Draw" });
	bool opened = false;
	QTimer::singleShot(0, &editor, [&]
		{
			auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			if (!dialog)
				return;
			auto tabs = dialog->findChild<QTabWidget*>();
			auto radius = dialog->findChild<QDoubleSpinBox*>("Draw/TipRadius");
			auto opacity = dialog->findChild<QDoubleSpinBox*>("Draw/Opacity");
			opened = tabs && radius && opacity && !dialog->findChild<QLineEdit*>("filterExpression");
			for (int i = 0; tabs && i < tabs->count(); ++i)
				opened = opened && tabs->tabText(i) != "Condition";
			if (opened)
			{
				radius->setValue(0.25);
				opacity->setValue(0.5);
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			}
			else
				dialog->reject();
		});
	center = draw->graphicsProxyWidget()->mapToScene((*button)->mapTo(draw, (*button)->rect().center()));
	QTest::mouseClick(editor.windowHandle(), Qt::LeftButton, {}, view->viewport()->mapTo(&editor, view->mapFromScene(center)));
	Check(opened, "Drawing settings are missing Actor controls or include filter controls");
	for (auto value : EncodeWorkflow(editor.Document())["nodes"].toArray())
		if (value.toObject()["id"] == "Draw")
		{
			auto properties = value.toObject()["settings"].toObject()["properties"].toObject();
			Check(properties["TipRadius"] == .25 && properties["Opacity"] == .5, "Drawing settings were not committed");
		}
}
void CheckFilterSettings()
{
	WorkflowEditor editor(nullptr, [](const WorkflowResult&) {});
	editor.show();
	test::OpenWorkflowFile(editor, QString(IVE_SOURCE_DIR) + "/IVE/Tests/Data/workflow/example.yaml");
	const auto original = editor.Document();
	for (bool accept : { false, true })
	{
		bool opened = false;
		QTimer::singleShot(0, &editor, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (!dialog)
					return;
				auto presets = dialog->findChild<QListWidget*>("workflowFilterPresets");
				auto name = dialog->findChild<QLineEdit*>("workflowFilterPresetName");
				auto definitions = static_cast<ExpressionDefinitionsEditor*>(dialog->findChild<QWidget*>("filterDefinitions"));
				opened = presets && name && definitions && presets->count() == 2;
				if (opened)
				{
					presets->setCurrentRow(1);
					opened = name->text() == "High charge" &&
						std::get<ScalarValue>(definitions->Definitions()["threshold"]) == ScalarValue(qint64(10));
					const auto review = qEnvironmentVariable("IVE_UI_REVIEW_DIRECTORY");
					if (!review.isEmpty())
						dialog->grab().save(QDir(review).filePath("filter-settings.png"));
				}
				dialog->findChild<QDialogButtonBox*>()->button(accept && opened ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
			});
		auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
		auto scene = static_cast<BasicGraphicsScene*>(view->scene());
		auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
		auto holder = model.nodeData(model.Id("charge_cut"), NodeRole::Widget).value<QWidget*>();
		for (auto button : holder->findChildren<QPushButton*>())
			if (button->text() == "Filter settings…")
			{
				button->click();
				break;
			}
		Check(opened, "Filter settings must select named conditions from a visible list");
		if (!accept)
			Check(editor.Document() == original, "Cancel must preserve the complete Filter settings");
	}
	Check(editor.Document().nodes["charge_cut"].Get<FilterSettings>().preset == "High charge",
		"Accept must retain the selected Filter preset");
}

void CheckExtractSettings()
{
	WorkflowEditor editor(nullptr, [](const WorkflowResult&) {});
	editor.show();
	test::OpenWorkflowFile(editor, QString(IVE_SOURCE_DIR) + "/IVE/Tests/Data/workflow/example.yaml");
	const auto original = EncodeWorkflow(editor.Document());
	for (bool accept : { false, true })
	{
		bool opened = false;
		QTimer::singleShot(0, &editor, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (!dialog)
					return;
				auto definitions = static_cast<ExpressionDefinitionsEditor*>(dialog->findChild<QWidget*>("extractDefinitions"));
				auto columns = dialog->findChild<QTableWidget*>("extractColumns");
				opened = definitions && columns && columns->rowCount() == 3;
				if (opened)
				{
					definitions->SetDefinitions({ { "gain", ScalarValue(qint64(2)) } });
					columns->item(2, 1)->setText("r0:points_charge * ${gain}");
					dialog->grab().save(QCoreApplication::applicationDirPath() + "/extract-settings.png");
				}
				dialog->findChild<QDialogButtonBox*>()->button(accept && opened ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
			});
		auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
		auto scene = dynamic_cast<BasicGraphicsScene*>(view->scene());
		auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
		auto holder = model.nodeData(model.Id("corrected_hits"), NodeRole::Widget).value<QWidget*>();
		for (auto button : holder->findChildren<QPushButton*>())
			if (button->text() == "Extract settings…")
			{
				button->click();
				break;
			}
		Check(opened, "Extract detailed settings must expose columns and expression definitions");
		if (!accept)
			Check(EncodeWorkflow(editor.Document()) == original, "Cancel must preserve Extract definitions and columns");
	}
	const auto base = QDir(QString(IVE_SOURCE_DIR) + "/IVE/Tests/Data/workflow");
	auto before = ExecuteWorkflow(DecodeWorkflow(original), base, "corrected_hits").sources["corrected_hits"];
	auto after = ExecuteWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), base, "corrected_hits").sources["corrected_hits"];
	const auto old_charge = before->tree[0][0][before->tree.GetPlaceholder("charge")];
	const auto new_charge = after->tree[0][0][after->tree.GetPlaceholder("charge")];
	Check(new_charge.i64() == old_charge.i64() * 2, "Extract GUI definitions affect native extraction");
	Check(ReadYaml(WriteYaml(EncodeWorkflow(editor.Document()))) == EncodeWorkflow(editor.Document()), "Extract GUI definitions round trip");
}
void Interact()
{
	WorkflowEditor editor(nullptr, [](const WorkflowResult&) {});
	editor.show();
	Check(QTest::qWaitForWindowExposed(&editor), "Workflow window not exposed");
	auto window = editor.windowHandle();
	auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
	auto scene = dynamic_cast<BasicGraphicsScene*>(view->scene());
	auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
	auto screen_point = [&](QPointF scene_pos)
	{
		return view->viewport()->mapTo(&editor, view->mapFromScene(scene_pos));
	};
	auto fit = [&]
	{
		view->fitInView(scene->itemsBoundingRect().adjusted(-130, -100, 130, 100), Qt::KeepAspectRatio);
		QApplication::processEvents();
	};
	auto doc_node = [&](const QString& name)
	{
		for (const auto& n : EncodeWorkflow(editor.Document())["nodes"].toArray())
			if (n.toObject()["id"] == name)
				return n.toObject();
		throw std::runtime_error("Workflow node missing.");
	};
	auto drag = [&](QPoint start, QPoint end, Qt::MouseButton button = Qt::LeftButton)
	{
		Check(view->viewport()->rect().contains(view->viewport()->mapFrom(&editor, start)) &&
				view->viewport()->rect().contains(view->viewport()->mapFrom(&editor, end)),
			"Test gesture outside viewport");
		QTest::mouseMove(window, start);
		QTest::mousePress(window, button, {}, start);
		for (int step = 1; step <= 8; ++step)
			QTest::mouseMove(window, start + (end - start) * step / 8);
		QTest::mouseRelease(window, button, {}, end);
		QApplication::processEvents();
	};
	auto port = [&](QString key, PortType side, PortIndex slot)
	{
		auto id = model.Id(key);
		auto item = scene->nodeGraphicsObject(id);
		return screen_point(scene->nodeGeometry().portScenePosition(id, side, slot, item->sceneTransform()));
	};
	test::OpenWorkflowFile(editor, QString(IVE_SOURCE_DIR) + "/IVE/Tests/Data/workflow/example.yaml");
	fit();
	auto schema = [&](const QString& key)
	{
		auto holder = model.nodeData(model.Id(key), NodeRole::Widget).value<QWidget*>();
		return holder->findChild<QPlainTextEdit*>("nodeSchema")->toPlainText();
	};
	QTest::qWait(350);
	Check(schema("charge_cut").contains("Output · Range") && schema("geometry_join").contains("r2:"), "Missing range or joined schema");
	Check(schema("event_display").contains("draw_hits (Actor)") && schema("draw_hits").contains("Output · Actor"), "Missing actor port schema");
	auto extract = model.nodeData(model.Id("corrected_hits"), NodeRole::Widget).value<QWidget*>();
	auto granularity = extract->findChild<QSpinBox*>("corrected_hits/granularity");
	Check(granularity && granularity->value() == 0, "Extract has an inherited granularity control");
	granularity->setValue(1);
	QTest::qWait(350);
	Check(schema("corrected_hits").contains("charge"), "Granularity preserves Extract schema");
	auto columns = extract->findChildren<QLineEdit*>();
	auto column = std::ranges::find_if(columns, [](auto edit)
		{
			return edit->placeholderText() == "Column" && edit->text() == "charge";
		});
	Check(column != columns.end(), "Missing Extract column editor");
	QTest::keyClick(*column, Qt::Key_A, Qt::ControlModifier);
	QTest::keyClicks(*column, "pulse_height");
	QTest::qWait(350);
	Check(schema("corrected_hits").contains("pulse_height") && schema("save_hits").contains("pulse_height") &&
			!schema("charge_cut").contains("pulse_height"),
		"Changed field did not propagate from Extract to its consumer");
	editor.FocusNodes({ "corrected_hits" });
	auto ports = editor.findChild<QComboBox*>("SchemaPort");
	auto detail = editor.findChild<QPlainTextEdit*>("SchemaDetail");
	Check(ports->count() == 2 && detail->toPlainText().contains("pulse_height"), "Extract output missing in inspector");
	ports->setCurrentIndex(ports->findData("charge_cut"));
	Check(detail->toPlainText().contains("r0:points_charge") && !detail->toPlainText().contains("pulse_height"), "Inspector did not switch to Extract input");
	fit();
	auto source = model.Id("hits");
	auto card = scene->nodeGraphicsObject(source);
	Check(card != nullptr, "Example not opened by click");
	auto caption = screen_point(card->mapToScene(QPointF(model.nodeData(source, NodeRole::Size).toSize().width() / 2, 12)));
	auto pos = card->pos();
	drag(caption, caption + QPoint(16, 19));
	Check(QLineF(pos, card->pos()).length() > 10 && doc_node("hits")["position"].toArray()[0].toDouble() == card->x(), "Dragging a header did not move its saved position");
	drag(port("hits", PortType::Out, 0), port("save_hits", PortType::In, 0));
	Check(doc_node("save_hits")["inputs"].toArray() == QJsonArray{ "hits" }, "Drop on occupied input did not replace the wire");
	auto blank = screen_point(scene->itemsBoundingRect().bottomRight() + QPointF(45, 30));
	drag(port("save_hits", PortType::In, 0), blank);
	Check(doc_node("save_hits")["inputs"].toArray().isEmpty(), "Dragging a connected input to empty space did not detach it");
	drag(port("save_hits", PortType::In, 0), port("corrected_hits", PortType::Out, 0));
	Check(doc_node("save_hits")["inputs"].toArray() == QJsonArray{ "corrected_hits" }, "Reverse drag failed");
	drag(port("raw_hits", PortType::Out, 0), port("save_hits", PortType::In, 0));
	Check(doc_node("save_hits")["inputs"].toArray() == QJsonArray{ "corrected_hits" }, "Incompatible drag replaced a valid wire");
	auto join = doc_node("geometry_join");
	auto rank = port("geometry_join", PortType::In, 1);
	QTest::mouseMove(window, rank);
	QTest::mousePress(window, Qt::LeftButton, {}, rank);
	QTest::mouseMove(window, rank + QPoint(20, 12));
	QTest::mouseMove(window, rank);
	QTest::mouseRelease(window, Qt::LeftButton, {}, rank);
	QApplication::processEvents();
	Check(doc_node("geometry_join") == join, "Dropping a Join input back on its rank changed another input or rule");
	auto center = view->mapToScene(view->viewport()->rect().center());
	drag(blank, blank - QPoint(30, 12), Qt::MiddleButton);
	Check(QLineF(center, view->mapToScene(view->viewport()->rect().center())).length() > 10, "Middle drag did not pan");
	auto zoom = view->transform().m11();
	// 中央がSchema本文に重なると正しくスクロールされるため、ズームは空白上で試す。
	QPoint wheel_point(-1, -1);
	for (int y = 20; y < view->viewport()->height() && wheel_point.x() < 0; y += 20)
		for (int x = 20; x < view->viewport()->width(); x += 20)
			if (!view->itemAt(QPoint(x, y)))
			{
				wheel_point = QPoint(x, y);
				break;
			}
	Check(wheel_point.x() >= 0, "No canvas background for wheel test");
	// ネイティブウィンドウのイベント配送に依存せず、キャンバスの通常ハンドラを検証する。
	QWheelEvent wheel(wheel_point, view->viewport()->mapToGlobal(wheel_point), {}, QPoint(0, 120),
		Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
	QApplication::sendEvent(view->viewport(), &wheel);
	QApplication::processEvents();
	Check(view->transform().m11() > zoom, "Wheel did not zoom the workflow");
	editor.FocusNodes({ "charge_cut" });
	auto holder = model.nodeData(model.Id("charge_cut"), NodeRole::Widget).value<QWidget*>();
	auto proxy = holder->graphicsProxyWidget();
	auto point = [&](QWidget* control)
	{
		return screen_point(proxy->mapToScene(control->mapTo(holder, control->rect().center())));
	};
	auto cut = holder->findChild<QLineEdit*>("charge_cut/parameter/threshold");
	Check(cut, "Missing threshold field");
	scene->clearSelection();
	QTest::mouseClick(window, Qt::LeftButton, {}, point(cut));
	Check(scene->nodeGraphicsObject(model.Id("charge_cut"))->isSelected(), "Clicking a field selected the wrong node");
	QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
	QTest::keyClick(window, Qt::Key_9);
	auto threshold = [&]
	{
		// 実数は型付きで保存されるため、編集結果は保存形式ではなく型付きの文書で確認する。
		return ScalarText(std::get<ScalarValue>(editor.Document().nodes["charge_cut"].Get<FilterSettings>().parameters["threshold"]));
	};
	Check(threshold() == "9", "Clicking a node field did not deliver keyboard input");
	CheckPaintedNode(view, scene, model.Id("charge_cut"));
	auto presets = holder->findChild<QListWidget*>("charge_cut/preset");
	Check(presets, "Missing visible condition preset list");
	const auto high = presets->findItems("High charge", Qt::MatchExactly).first();
	const auto preset_point = presets->viewport()->mapTo(holder, presets->visualItemRect(high).center());
	QTest::mouseClick(window, Qt::LeftButton, {}, screen_point(proxy->mapToScene(preset_point)));
	QApplication::processEvents();
	Check(threshold() == "10", "Node preset list did not change the parameters");
	CheckPaintedNode(view, scene, model.Id("charge_cut"));
	fit();
	auto location = view->mapFromScene(scene->itemsBoundingRect().topLeft() - QPointF(30, 30));
	Check(!view->itemAt(location), "Expected blank canvas for node creation");
	QTimer::singleShot(0, &editor, []
		{
			if (auto menu = qobject_cast<QMenu*>(QApplication::activePopupWidget()))
			{
				for (auto action : menu->actions())
					if (action->text() == "Save")
					{
						QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(action).center());
						return;
					}
				menu->close();
			}
		});
	QContextMenuEvent context(QContextMenuEvent::Mouse, location, view->viewport()->mapToGlobal(location));
	QApplication::sendEvent(view->viewport(), &context);
	Check(model.Id("Save") != InvalidNodeId, "Canvas menu did not add the chosen node");
	auto item = scene->nodeGraphicsObject(model.Id("Save"));
	auto header = screen_point(item->mapToScene(QPointF(90, 10)));
	QTest::mouseClick(window, Qt::LeftButton, {}, header);
	QTest::keyClick(window, Qt::Key_Delete);
	Check(model.Id("Save") == InvalidNodeId, "Delete did not remove the clicked node");
}

void CheckDisconnectedReader()
{
	test::ReaderFixture fixture;
	QTemporaryDir dir;
	QFile data(dir.filePath("points.json"));
	Check(data.open(QIODevice::WriteOnly), "Create path disconnection data");
	data.write(R"({"points":[{"x":1,"y":2}]})");
	data.close();
	QJsonObject doc{ { "version", 1 }, { "nodes", QJsonArray{ QJsonObject{ { "id", "file" }, { "type", "FilePath" }, { "inputs", QJsonArray{} }, { "position", QJsonArray{ 0, 0 } }, { "settings", QJsonObject{ { "path", data.fileName() } } } }, QJsonObject{ { "id", "reader" }, { "type", "Reader" }, { "inputs", QJsonArray{ "file" } }, { "position", QJsonArray{ 550, 0 } }, { "settings", QJsonObject{ { "reader", "IVEFixture" } } } }, fixture.Node("metadata", R"({"spacing":0.5,"rows":[{"id":1}]})") } } };
	QFile file(dir.filePath("workflow.yaml"));
	Check(file.open(QIODevice::WriteOnly), "Write disconnection workflow");
	file.write(WriteWorkflow(fixture.Document(doc)));
	file.close();
	WorkflowEditor editor(nullptr, [](const WorkflowResult&) {});
	editor.show();
	Check(QTest::qWaitForWindowExposed(&editor), "Disconnection editor exposed");
	test::OpenWorkflowFile(editor, file.fileName());
	auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
	auto scene = dynamic_cast<BasicGraphicsScene*>(view->scene());
	auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
	auto schema = [&](const QString& id)
	{
		return model.nodeData(model.Id(id), NodeRole::Widget).value<QWidget*>()->findChild<QPlainTextEdit*>("nodeSchema")->toPlainText();
	};
	for (int repeat = 0; repeat < 2; ++repeat)
	{
		const auto added = model.addNode("StringFormat");
		QTest::qWait(350);
		Check(schema("reader").contains("points_x"), "Adding an unfinished StringFormat leaves other schemas valid");
		model.deleteNode(added);
		QTest::qWait(350);
		ValidateWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), false);
		Check(schema("reader").contains("points_x"), "Deleting StringFormat leaves the Reader schema valid");
	}
	view->fitInView(scene->itemsBoundingRect().adjusted(-100, -100, 100, 100), Qt::KeepAspectRatio);
	const auto reader = model.Id("reader");
	const auto point = scene->nodeGeometry().portScenePosition(reader, PortType::In, 0, scene->nodeGraphicsObject(reader)->sceneTransform());
	const auto start = view->viewport()->mapTo(&editor, view->mapFromScene(point));
	const auto end = start + QPoint(-40, -85);
	QTest::mousePress(editor.windowHandle(), Qt::LeftButton, {}, start);
	for (int i = 1; i <= 8; ++i)
		QTest::mouseMove(editor.windowHandle(), start + (end - start) * i / 8);
	QTest::mouseRelease(editor.windowHandle(), Qt::LeftButton, {}, end);
	QTest::qWait(350);
	Check(!model.connectionExists({ model.Id("file"), 0, reader, 0 }), "Dragging File to Reader connection away disconnects it");
	ValidateWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), false);
	Check(schema("metadata").contains("spacing") && schema("file").contains("points.json"),
		"A disconnected Reader does not invalidate independent schemas");
	model.addConnection({ model.Id("file"), 0, reader, 0 });
	QTest::qWait(350);
	Check(schema("reader").contains("points_x"), "Reconnecting File to Reader restores the schema");
}
void CheckStringNodes()
{
	WorkflowEditor editor(nullptr, [](const WorkflowResult&) {});
	editor.show();
	Check(QTest::qWaitForWindowExposed(&editor), "String workflow editor not exposed");
	auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
	auto scene = dynamic_cast<BasicGraphicsScene*>(view->scene());
	auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
	for (const auto& type : { QString("FolderPath"), QString("StringFormat"), QString("Reader") })
		model.addNode(type);
	auto holder = [&](const QString& id)
	{
		return model.nodeData(model.Id(id), NodeRole::Widget).value<QWidget*>();
	};
	auto text = [&](const QString& id, const QString& name, const QString& value)
	{
		auto edit = holder(id)->findChild<QLineEdit*>(id + "/" + name);
		Check(edit != nullptr, "Missing string node field");
		edit->setFocus();
		QTest::keyClick(edit, Qt::Key_A, Qt::ControlModifier);
		QTest::keyClicks(edit, value);
		// 型付きパラメータは編集中の値を解釈しない。埋め込み部品のTab移動は環境により異なるので、Enterで確定する。
		QTest::keyClick(edit, Qt::Key_Return);
	};
	// ドライブ表記のない環境でも、空白を含む絶対パスを入力する。
	const auto folder = QDir::root().filePath("test data");
	text("FolderPath", "path", folder);
	text("StringFormat", "parameter/event", "42");
	holder("StringFormat")->findChild<QPushButton*>("StringFormat/addOutput")->click();
	QApplication::processEvents();
	Check(model.nodeData(model.Id("StringFormat"), NodeRole::OutPortCount).toUInt() == 2, "Add output did not create a port");
	text("StringFormat", "output/1/format", "{input0}/sample_{event:06}.json");
	model.addConnection({ model.Id("FolderPath"), 0, model.Id("StringFormat"), 0 });
	model.setNodeData(model.Id("FolderPath"), NodeRole::Position, QPointF(0, 0));
	model.setNodeData(model.Id("StringFormat"), NodeRole::Position, QPointF(570, 0));
	model.setNodeData(model.Id("Reader"), NodeRole::Position, QPointF(1350, 0));
	QApplication::processEvents();
	view->fitInView(scene->itemsBoundingRect().adjusted(-25, -25, 25, 25), Qt::KeepAspectRatio);
	auto port = [&](const QString& key, PortType side, PortIndex slot)
	{
		auto id = model.Id(key);
		const auto point = scene->nodeGeometry().portScenePosition(id, side, slot, scene->nodeGraphicsObject(id)->sceneTransform());
		return view->viewport()->mapTo(&editor, view->mapFromScene(point));
	};
	const auto start = port("StringFormat", PortType::Out, 1), end = port("Reader", PortType::In, 0);
	QTest::mousePress(editor.windowHandle(), Qt::LeftButton, {}, start);
	for (int i = 1; i <= 8; ++i)
		QTest::mouseMove(editor.windowHandle(), start + (end - start) * i / 8);
	QTest::mouseRelease(editor.windowHandle(), Qt::LeftButton, {}, end);
	QApplication::processEvents();
	Check(model.connectionExists({ model.Id("StringFormat"), 1, model.Id("Reader"), 0 }), "Dragging the second output failed");
	const auto output_path = AnalyzeWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), QDir{}, "StringFormat").strings["StringFormat"][1];
	Check(output_path == folder + "/sample_000042.json",
		"Node parameter and template edits did not update output");
	holder("StringFormat")->findChild<QPushButton*>("StringFormat/removeOutput/0")->click();
	QApplication::processEvents();
	Check(model.nodeData(model.Id("StringFormat"), NodeRole::OutPortCount).toUInt() == 1 &&
			model.connectionExists({ model.Id("StringFormat"), 0, model.Id("Reader"), 0 }),
		"Removing another output lost or retargeted a wire");
	Check(AnalyzeWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), QDir{}, "StringFormat").strings["StringFormat"][0].contains("sample_000042"), "Output deletion changed surviving template");
	Check(!model.connectionPossible({ model.Id("Reader"), 0, model.Id("StringFormat"), 1 }), "Tree connected to String input");
	editor.FocusNodes({ "StringFormat" });
	QTest::qWait(350);
	Check(holder("StringFormat")->findChild<QPlainTextEdit*>("nodeSchema")->toPlainText().contains("sample_000042.json"),
		"Generated path did not appear in the node preview");
	CheckPaintedNode(view, scene, model.Id("StringFormat"));
	// 未接続ノードの追加・削除で、他の枝の文書とSchemaを壊さない。
	const auto unused = model.addNode("StringFormat");
	QTest::qWait(350);
	ValidateWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), false);
	model.deleteNode(unused);
	QTest::qWait(350);
	ValidateWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), false);
	Check(holder("FolderPath")->findChild<QPlainTextEdit*>("nodeSchema")->toPlainText().contains(folder),
		"Deleting an unfinished StringFormat must not invalidate other schemas");
	Check(model.deleteConnection({ model.Id("StringFormat"), 0, model.Id("Reader"), 0 }),
		"Path to Reader can be disconnected after deleting a node");
	QTest::qWait(350);
	ValidateWorkflow(DecodeWorkflow(EncodeWorkflow(editor.Document())), false);

	if (const auto path = qEnvironmentVariable("IVE_WORKFLOW_PAINT_SNAPSHOT"); !path.isEmpty())
		view->viewport()->grab().save(path + ".strings.png");
}
} // namespace
int main(int argc, char** argv)
{
	QApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		if (app.arguments().contains("--edit-series"))
			EditSeriesNodes();
		else
		{
			CheckDefinitionEditor();
			CheckNodeResizing();
			CheckEditorLifetime();
			CheckFilterSettings();
			CheckExtractSettings();
			CheckActorProperties();
			CheckJsonWorkflow();
			CheckStringNodes();
			CheckDisconnectedReader();
			Interact();
		}
		return 0;
	}
	catch (const adapt::Exception& e)
	{
		std::cerr << e.what() << std::endl;
		return 1;
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << '\n';
		return 1;
	}
}
