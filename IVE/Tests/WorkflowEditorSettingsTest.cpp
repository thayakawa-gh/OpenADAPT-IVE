#include <IVE/Tests/ReaderFixture.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGraphicsView>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTest>
#include <QTimer>
#include <iostream>

using namespace adapt::ive;
namespace
{
void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}
void Click(QWidget& widget, const QString& text)
{
	for (auto button : widget.findChildren<QPushButton*>())
		if (button->text() == text)
		{
			button->click();
			return;
		}
	throw std::runtime_error("Missing button: " + text.toStdString());
}
void Edit(WorkflowEditor& editor, const QString& id, const std::function<void(QWidget&)>& change, bool accept = true)
{
	// 通常の詳細設定を開き、OKとCancelでの文書への反映を確認する。
	std::exception_ptr error;
	QTimer::singleShot(0, &editor, [&]
		{
			auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			try
			{
				Check(dialog != nullptr, "Settings dialog is missing");
				change(*dialog);
				dialog->findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
			}
			catch (...)
			{
				error = std::current_exception();
				if (dialog)
					dialog->reject();
			}
		});
	auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
	auto scene = static_cast<QtNodes::BasicGraphicsScene*>(view->scene());
	auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
	auto controls = model.nodeData(model.Id(id), QtNodes::NodeRole::Widget).value<QWidget*>();
	auto button = controls->findChild<QPushButton*>(id + "/settings");
	Check(button != nullptr, "Settings button is missing");
	button->click();
	QApplication::processEvents();
	if (error)
		std::rethrow_exception(error);
}
} // namespace

int main(int argc, char** argv)
{
	QApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		test::ReaderFixture fixture;
		WorkflowDocument document;
		fixture.Set(document, "reader", R"({"mode":1,"rows":[{"x":1},{"x":4}]})");
		WorkflowNode cut, extract, draw, scene;
		cut.id = "cut";
		cut.inputs = { "reader" };
		cut.settings = FilterSettings{ "rows_x > 1", {}, { { "First", "rows_x > 1", {} }, { "Second", "1", {} } }, "First" };
		extract.id = "extract";
		extract.inputs = { "cut" };
		extract.settings = ExtractSettings{ { { "x", "rows_x" } } };
		draw.id = "draw";
		draw.inputs = { "extract" };
		draw.reference_inputs = { "reader" };
		draw.value_calculations = { { "mode", "reader", "mode" } };
		draw.settings = DrawSettings{};
		draw.Get<DrawSettings>().properties["Representation"] = SettingNumber(SettingReference{ "mode" });
		scene.id = "scene";
		scene.inputs = { "draw" };
		scene.settings = SceneSettings{};
		for (const auto& node : { cut, extract, draw, scene })
			document.nodes[node.id] = node;
		WorkflowCache cache;
		const auto original = ExecuteWorkflow(document, {}, {}, &cache);
		WorkflowEditor editor(nullptr, [](const WorkflowResult&) {}, &cache);
		editor.SetDocument(document, {}, false);
		editor.show();
		Check(QTest::qWaitForWindowExposed(&editor), "Editor is not exposed");
		QString warning;
		QTimer dismiss;
		QObject::connect(&dismiss, &QTimer::timeout, &editor, [&]
			{
				if (auto box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
				{
					warning = box->text();
					box->reject();
				}
			});
		dismiss.start(10);
		auto rename = [&](const QString& id, const QString& name)
		{
			editor.FocusNodes({ id });
			QTimer::singleShot(0, &editor, [&]
				{
					auto input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
					input->setTextValue(name);
					input->accept();
				});
			editor.findChild<QPushButton*>("renameWorkflowNode")->click();
		};
		rename("reader", "Input data");
		const auto renamed = editor.Document();
		Check(!renamed.nodes.contains("reader") && renamed.nodes["cut"].inputs == QStringList{ "Input data" } &&
				renamed.nodes["draw"].reference_inputs == QStringList{ "Input data" } &&
				renamed.nodes["draw"].value_calculations.front().source == "Input data",
			"Rename must update data and setting references together");
		const auto executed = ExecuteWorkflow(renamed, {}, {}, &cache);
		Check(executed.inputs["Input data"] == original.inputs["reader"], "Renaming a node must reuse the loaded Reader data");
		rename("Input data", "cut");
		Check(!warning.isEmpty() && editor.Document() == renamed, "Duplicate rename must leave the graph intact");
		warning.clear();
		rename("scene", "Overview");
		Check(editor.Document().nodes["Overview"].inputs == QStringList{ "draw" }, "Scene nodes can also be renamed");
		QTest::keyClicks(editor.findChild<QLineEdit*>("workflowName"), "Comparison");
		Check(ReadWorkflow(WriteWorkflow(editor.Document())).name == "Comparison", "Workflow name survives saving");

		const auto before_presets = editor.Document();
		auto change_presets = [&](QWidget& dialog)
		{
			auto list = dialog.findChild<QListWidget*>("workflowFilterPresets");
			list->setCurrentRow(0);
			dialog.findChild<QLineEdit*>("workflowFilterPresetName")->setText("Renamed");
			Click(dialog, "Rename preset");
			list->setCurrentRow(1);
			Click(dialog, "Delete preset");
			list->setCurrentRow(0);
		};
		Edit(editor, "cut", change_presets, false);
		Check(editor.Document() == before_presets, "Cancelling preset edits must retain every preset");
		Edit(editor, "cut", change_presets);
		const auto filter = editor.Document().nodes["cut"].Get<FilterSettings>();
		Check(filter.presets.size() == 1 && filter.presets.front().name == "Renamed" && filter.preset == "Renamed", "Presets can be renamed and deleted without duplication");

		bool reference_visible = false;
		Edit(editor, "draw", [&](QWidget& dialog)
			{
				auto mode = dialog.findChild<QComboBox*>("Draw/Representation/source");
				reference_visible = mode && mode->currentData().toString() == "mode";
				mode->setCurrentIndex(0);
				dialog.findChild<QComboBox*>("Draw/Representation")->setCurrentIndex(2);
			},
			false);
		Check(reference_visible && std::holds_alternative<SettingReference>(std::get<SettingNumber>(editor.Document().nodes["draw"].Get<DrawSettings>().properties["Representation"])),
			"Enum references must be visible and cancellation must retain them");
		Edit(editor, "draw", [&](QWidget& dialog)
			{
				dialog.findChild<QComboBox*>("Draw/Representation/source")->setCurrentIndex(0);
				dialog.findChild<QComboBox*>("Draw/Representation")->setCurrentIndex(2);
			});
		Check(std::get<double>(std::get<SettingNumber>(editor.Document().nodes["draw"].Get<DrawSettings>().properties["Representation"])) == 2., "Enum direct values can replace references explicitly");

		// 通常の設定画面からヒストグラムに変更し、Cancel時には元の座標設定を残す。
		WorkflowNode plot;
		plot.id = "plot";
		plot.inputs = { "extract" };
		plot.settings = PlotSettings{};
		document.nodes[plot.id] = plot;
		editor.SetDocument(document, {}, false);
		auto histogram = [&](QWidget& dialog)
		{
			auto style = dialog.findChild<QComboBox*>("plotStyle");
			auto bins = dialog.findChild<QSpinBox*>("plotBinCount");
			Check(style && bins && bins->isHidden(), "Scatter hides histogram settings");
			style->setCurrentText("Histogram");
			Check(!bins->isHidden(), "Histogram exposes bin count");
			bins->setValue(12);
		};
		Edit(editor, "plot", histogram, false);
		Check(editor.Document().nodes["plot"].Get<PlotSettings>() == PlotSettings{}, "Cancel Plot editing");
		// 点と線を両方使う形式で、上下ボタンの一回分が設定値に反映されることを確認する。
		Edit(editor, "plot", [&](QWidget& dialog)
			{
				dialog.findChild<QComboBox*>("plotStyle")->setCurrentText("LinesPoints");
				auto point = dialog.findChild<QSpinBox*>("plotPointType");
				auto size = dialog.findChild<QDoubleSpinBox*>("plotPointSize");
				auto width = dialog.findChild<QDoubleSpinBox*>("plotLineWidth");
				Check(point && point->toolTip().contains("Circle") && point->toolTip().contains("Pentagon"), "Plot marker shape guide");
				Check(size && width && size->isEnabled() && width->isEnabled(), "Plot size controls");
				size->stepUp();
				width->stepDown();
			});
		const auto appearance = editor.Document().nodes["plot"].Get<PlotSettings>();
		Check(appearance.point_size == 1.1 && appearance.line_width == .9, "Plot size and width step by tenths");
		// 可変サイズを空欄に戻したときも、先ほど設定した固定サイズを失わない。
		Edit(editor, "plot", [&](QWidget& dialog)
			{
				auto color = dialog.findChild<QLineEdit*>("plotVariableColor");
				auto size = dialog.findChild<QLineEdit*>("plotVariableSize");
				auto fixed = dialog.findChild<QDoubleSpinBox*>("plotPointSize");
				auto palette = dialog.findChild<QComboBox*>("plotPalette");
				Check(color && size && palette && !palette->isEnabled(), "Fixed color does not use a palette");
				color->setText("x - y");
				Check(palette->isEnabled(), "Variable color enables the palette");
				palette->setCurrentText("Heat");
				dialog.findChild<QLineEdit*>("plotColorMin")->setText("-5");
				dialog.findChild<QLineEdit*>("plotColorMax")->setText("5");
				auto label = dialog.findChild<QLineEdit*>("plotColorLabel");
				label->setText("Difference");
				dialog.findChild<QCheckBox*>("plotColorBox")->setChecked(false);
				Check(!label->isEnabled(), "Hidden color box disables its label");
				size->setText("x");
				Check(!fixed->isEnabled(), "Variable size takes precedence");
				size->clear();
				Check(fixed->isEnabled() && fixed->value() == 1.1, "Restore fixed size");
				size->setText("y");
			});
		const auto mapped = editor.Document().nodes["plot"].Get<PlotSettings>();
		Check(mapped.variable_color == "x - y" && mapped.variable_size == "y" && mapped.palette == "Heat" &&
				mapped.color_range == std::pair{ -5., 5. } && !mapped.color_box && mapped.color_label == "Difference",
			"Accept variable color and size");
		Edit(editor, "plot", histogram);
		const auto edited_plot = editor.Document().nodes["plot"].Get<PlotSettings>();
		Check(edited_plot.IsHistogram() && edited_plot.bin_count == 12, "Accept histogram settings");
		Check(edited_plot.variable_color.isEmpty() && edited_plot.variable_size.isEmpty(), "Histogram drops per-row color and size");

		// 上段で作った参照を下段へ再登録せず、式や直接値の選択肢から使える。
		auto reference = [&](QWidget& dialog)
		{
			auto table = dialog.findChild<QTableWidget*>("settingCalculations");
			Check(table && dialog.findChild<QTableWidget*>("definitionsTable"), "Separate reference and local definition tables");
			Click(dialog, "Add reference");
			table->item(0, 0)->setText("level");
			auto source = qobject_cast<QComboBox*>(table->cellWidget(0, 1));
			source->setCurrentIndex(source->findData("reader"));
			table->item(0, 2)->setText("mode + 2");
			Click(dialog, "Evaluate references");
			Check(table->item(0, 3)->text().toDouble() == 3., "Evaluate layer -1 without executing the edited node");
		};
		Edit(editor, "plot", [&](QWidget& dialog)
			{
				reference(dialog);
				auto mode = dialog.findChild<QComboBox*>("plotBinCount/source");
				Check(mode && mode->findData("level") >= 0, "Plot offers reference names");
				mode->setCurrentIndex(mode->findData("level"));
			});
		const auto histogram_node = editor.Document().nodes["plot"];
		Check(histogram_node.reference_inputs == QStringList{ "reader" } && histogram_node.Get<PlotSettings>().references["binCount"] == "level",
			"Plot saves the wire and number reference");
		Edit(editor, "cut", [&](QWidget& dialog)
			{
				reference(dialog);
				dialog.findChild<QLineEdit*>("workflowFilterExpression")->setText("rows_x > ${level}");
			});
		Edit(editor, "extract", [&](QWidget& dialog)
			{
				reference(dialog);
				dialog.findChild<QTableWidget*>("extractColumns")->item(0, 1)->setText("rows_x + ${level}");
			});
		const auto plotted = ExecuteWorkflow(editor.Document(), {}, "plot", &cache).plots.front().series.front();
		Check(plotted->settings.bin_count == 3 && plotted->x == std::vector<double>{ 7. }, "GUI reference formulas reach the histogram");

		// Canvasの範囲には自身の式を持たず、参照元の-1層だけで決まる値を使える。
		auto combined = editor.Document();
		WorkflowNode canvas;
		canvas.id = "canvas";
		canvas.inputs = { "plot" };
		canvas.settings = CanvasSettings{};
		canvas.reference_inputs = { "reader" };
		canvas.value_calculations = histogram_node.value_calculations;
		combined.nodes[canvas.id] = canvas;
		editor.SetDocument(combined, {}, false);
		Edit(editor, "canvas", [&](QWidget& dialog)
			{
				Check(!dialog.findChild<QTableWidget*>("definitionsTable"), "Canvas has no local input fields");
				auto mode = dialog.findChild<QComboBox*>("canvasXMin/source");
				Check(mode && mode->findData("level") >= 0, "Canvas offers reference names");
				mode->setCurrentIndex(mode->findData("level"));
				dialog.findChild<QLineEdit*>("canvasXMax")->setText("10");
				dialog.findChild<QSpinBox*>("canvasWidth")->setValue(800);
			});
		const auto figure = ExecuteWorkflow(editor.Document(), {}, "canvas", &cache).plots.front();
		Check(figure.canvas && figure.canvas->width == 800 && figure.canvas->x_range == std::pair{ 3., 10. },
			"Canvas combines direct and referenced axis limits");

		// Xのビン参照を保ったままYも同じ参照へ切り替え、色軸を設定できる。
		Edit(editor, "plot", [&](QWidget& dialog)
			{
				auto style = dialog.findChild<QComboBox*>("plotStyle");
				auto mode = dialog.findChild<QComboBox*>("plotYBinCount/source");
				auto z = dialog.findChild<QLineEdit*>("plotZ");
				style->setCurrentText("Histogram2D");
				Check(mode && !mode->isHidden() && z && z->isHidden(), "Only Histogram2D needs Y bins");
				mode->setCurrentIndex(mode->findData("level"));
				dialog.findChild<QLineEdit*>("plotYBinMin")->setText("-2");
				dialog.findChild<QLineEdit*>("plotYBinMax")->setText("2");
				dialog.findChild<QComboBox*>("plotPalette")->setCurrentText("Gray");
			});
		const auto density = editor.Document().nodes["plot"].Get<PlotSettings>();
		Check(density.references["yBinCount"] == "level" && density.y_bin_range == std::pair{ -2., 2. } && density.palette == "Gray",
			"Histogram2D accepts Y settings and palette");
		Edit(editor, "plot", [&](QWidget& dialog)
			{
				dialog.findChild<QComboBox*>("plotStyle")->setCurrentText("Heatmap");
				auto z = dialog.findChild<QLineEdit*>("plotZ");
				Check(!z->isHidden() && dialog.findChild<QComboBox*>("plotYBinCount/source")->isHidden(), "Heatmap asks for cell values");
				z->setText("x * 2");
			});
		Check(editor.Document().nodes["plot"].Get<PlotSettings>().z == "x * 2", "Accept heatmap Z expression");

		// 形式を切り替えると必要な式と外観だけを編集できる。ラベルの大きさにも参照値を使う。
		Edit(editor, "plot", [&](QWidget& dialog)
			{
				auto style = dialog.findChild<QComboBox*>("plotStyle");
				style->setCurrentText("Vectors");
				auto dx = dialog.findChild<QLineEdit*>("plotDeltaX");
				Check(dx && !dx->isHidden(), "Vectors exposes displacement expressions");
				dx->setText("-x");
				dialog.findChild<QComboBox*>("plotArrowHead")->setCurrentText("NoHead");
				Check(!dialog.findChild<QComboBox*>("plotArrowFill")->isEnabled(), "No fill without an arrow head");
				style->setCurrentText("FilledCurves");
				dialog.findChild<QCheckBox*>("plotClosed")->setChecked(true);
				Check(dx->isHidden() && dialog.findChild<QLineEdit*>("plotYBelow")->isHidden(), "Closed polygons have no second boundary");
				dialog.findChild<QDoubleSpinBox*>("plot/fillOpacity")->setValue(.7);
				style->setCurrentText("Labels");
				auto mode = dialog.findChild<QComboBox*>("plot/labelSize/source");
				mode->setCurrentIndex(mode->findData("level"));
				dialog.findChild<QLineEdit*>("plotLabel")->setText("x");
				dialog.findChild<QDoubleSpinBox*>("plot/labelRotate")->setValue(45.);
			});
		const auto labels = editor.Document().nodes["plot"].Get<PlotSettings>();
		Check(labels.label == "x" && labels.label_rotate == 45. && labels.references["labelSize"] == "level" &&
				labels.delta_x == "-x" && labels.closed && labels.fill_opacity == .7,
			"Restore edited style settings");

		// 出力削除時も、後続Readerは元と同じテンプレート出力につながる。
		WorkflowDocument strings;
		WorkflowNode format, reader;
		format.id = "format";
		format.settings = StringFormatSettings{ { { "index", qint64(3) } }, { { "unused", "unused" }, { "path", "{index:06}.json" } } };
		reader.id = "reader";
		reader.settings = ReaderSettings{ "IVEFixture" };
		reader.inputs = { "format" };
		reader.input_ports = { 1 };
		strings.nodes[format.id] = format;
		strings.nodes[reader.id] = reader;
		editor.SetDocument(strings, {}, false);
		Edit(editor, "format", [&](QWidget& dialog)
			{
				auto table = dialog.findChild<QTableWidget*>("definitionsTable");
				Check(qobject_cast<QComboBox*>(table->cellWidget(0, 1))->count() == 4, "String parameters expose only scalar types");
				table->item(0, 2)->setText("42");
				auto outputs = dialog.findChild<QTableWidget*>("stringOutputs");
				outputs->setCurrentCell(0, 0);
				Click(dialog, "Remove output");
				outputs->item(0, 0)->setText("input file");
			});
		const auto string_settings = editor.Document().nodes["format"].Get<StringFormatSettings>();
		Check(std::get<qint64>(string_settings.parameters["index"]) == 42 &&
				FormatWorkflowString(string_settings.outputs.front().format, string_settings.parameters) == "000042.json" &&
				editor.Document().nodes["reader"].input_ports == QList<int>{ 0 },
			"Typed string parameters and output connections survive editing");
		Check(!WorkflowHasReferenceInput(reader), "Readers must not expose unused reference inputs");
		Check(warning.isEmpty(), "Unexpected settings validation warning");
		std::cout << "Workflow editor settings passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
