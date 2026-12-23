#include <IVE/Tests/ReaderFixture.h>
#include <QStandardPaths>
#include <IVE/Workflow/Workflow.h>
#include <IVE/Core/Extraction.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/WorkflowDisplay.h>
#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <iostream>

using namespace adapt;
using namespace adapt::ive;

namespace
{
void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}
template <class Action>
void Rejects(Action action)
{
	try
	{
		action();
	}
	catch (const adapt::Exception&)
	{
		return;
	}
	throw std::runtime_error("Malformed workflow was accepted.");
}
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		// 試験用の文書を全て往復し、未編集の設定や参照・GUI状態も保持する。
		{
			const auto folder = QString(IVE_SOURCE_DIR "/IVE/Tests/Data");
			QDirIterator files(folder, { "*.yaml", "*.yml" }, QDir::Files, QDirIterator::Subdirectories);
			Check(files.hasNext(), "Missing workflow fixtures");
			while (files.hasNext())
			{
				QFile file(files.next());
				Check(file.open(QIODevice::ReadOnly), "Open workflow fixture");
				const auto object = ReadYaml(file.readAll());
				if (!object.contains("nodes"))
					continue;
				const auto document = DecodeWorkflow(object);
				Check(ReadWorkflow(WriteWorkflow(document)) == document, "Typed workflow round trip");
				// 試験用の文書も補完を受けず、そのまま実行可能な接続を持つ必要がある。
				ValidateWorkflow(document, true);
			}
		}
		WorkflowDocument document;
		WorkflowNode reader;
		reader.id = "source";
		test::ReaderFixture fixture;
		fixture.Set(document, reader.id, R"({"rows":[{"x":1,"y":2},{"x":4,"y":3}]})");
		reader = document.nodes[reader.id];
		WorkflowNode extract;
		extract.id = "extract";
		extract.inputs = { reader.id };
		extract.input_ports = { 0 };
		ExtractSettings projection;
		projection.columns = { { "x", "rows_x * ${gain}" } };
		projection.variables["gain"] = ScalarValue(qint64(2));
		extract.settings = projection;
		extract.edit_on_rerun = true;
		extract.control_size = QSize(420, 380);
		document.nodes[extract.id] = extract;
		const auto restored = ReadWorkflow(WriteWorkflow(document));
		Check(restored == document, "Typed construction preserves exposure and editor state");
		Check(WorkflowInputNodes(document) == QSet<QString>{ "source", "source path" }, "Downstream Extract remains editable");
		auto dependent = document;
		WorkflowNode path;
		path.id = "path";
		path.settings = FilePathSettings{};
		dependent.nodes[path.id] = path;
		WorkflowNode format;
		format.id = "format";
		format.settings = StringFormatSettings{};
		format.inputs = { "path" };
		dependent.nodes[format.id] = format;
		WorkflowNode consumer;
		consumer.id = "consumer";
		consumer.settings = ReaderSettings{};
		consumer.inputs = { "format" };
		dependent.nodes[consumer.id] = consumer;
		Check(WorkflowInputNodes(dependent) == QSet<QString>{ "source", "source path", "path", "format", "consumer" },
			"Reader ancestors include indirect string inputs");
		const auto result = ExecuteWorkflow(restored, QDir{}, "extract");
		Check(result.sources["extract"]->tree.GetSize(0_layer) == 2, "Typed graph executes after round trip");
		Check(FieldText(result.sources["extract"]->tree, Bpos{ 1 }, 0, 0) == "8", "Typed expression definitions reach Extract");

		// 別のTreeの-1層を参照する。ローカル定義に同じ名前を登録せず、式と数値欄から直接使う。
		{
			auto graph = document;
			fixture.Set(graph, "metadata", R"({"limit":2,"scale":2.5,"rows":[{"x":5}]})");
			auto add = [&](const QString& id, const QString& input, WorkflowSettings settings) -> WorkflowNode&
			{
				auto& node = graph.nodes[id];
				node.id = id;
				node.inputs = input.isEmpty() ? QStringList{} : QStringList{ input };
				node.input_ports.fill(0, node.inputs.size());
				node.settings = settings;
				node.reference_inputs = { "metadata" };
				node.value_calculations = { { "cut", "metadata", "limit" }, { "factor", "metadata", "scale" } };
				return node;
			};
			add("filter", "source", FilterSettings{ "rows_x > ${cut}" });
			auto corrected = projection;
			corrected.variables["offset"] = ScalarValue(QString("${factor} * ${gain}"));
			corrected.columns = { { "x", "rows_x + ${offset}" } };
			add("extract", "filter", corrected);
			PlotSettings points;
			points.x = "x";
			points.y = "x * ${factor}";
			points.variable_color = "x - ${cut}";
			points.color_range = std::pair{ 0., 0. };
			points.references = { { "pointSize", "factor" }, { "lineWidth", "cut" }, { "colorRange/1", "factor" } };
			add("points", "extract", points);
			PlotSettings histogram;
			histogram.style = "Histogram";
			histogram.x = "x";
			histogram.bin_range = std::pair{ 0., 12. };
			histogram.references = { { "binCount", "cut" }, { "binMin", "factor" } };
			add("histogram", "extract", histogram);
			auto drawing = std::get<DrawSettings>(WorkflowDefaults("Draw"));
			drawing.mapping.position[0] = "x * ${factor}";
			add("draw", "extract", drawing);
			auto strings = StringFormatSettings{};
			strings.outputs = { { "path", "{cut:03}-{event}" } };
			add("format", {}, strings);
			const auto copy = ReadWorkflow(WriteWorkflow(graph));
			Check(copy == graph, "Reference formulas and Plot ValueRef round trip");
			const auto analysis = AnalyzeWorkflow(copy, {}, "points");
			Check(!analysis.setting_values["points"]["factor"], "Preview checks expressions without publishing a value");
			Check(!AnalyzeWorkflow(copy, {}, "format").strings.contains("format"), "Preview does not invent a filename");
			const auto run = ExecuteWorkflow(copy, {});
			Check(run.strings["format"] == QStringList{ "002-1" }, "StringFormat accepts integer references");
			Check(run.drawings.front().spec.variables.contains("factor"), "Draw expressions receive reference values");
			const auto series = ExecuteWorkflow(copy, {}, "points").plots.front().series.front();
			Check(series->x == std::vector<double>{ 9. } && series->y == std::vector<double>{ 22.5 } && series->colors == std::vector<double>{ 7. },
				"Filter, Extract and Plot expand references in their own expressions");
			Check(series->settings.point_size == 2.5 && series->settings.line_width == 2. && series->settings.color_range == std::pair{ 0., 2.5 },
				"Plot resolves numeric references before rendering");
			const auto hist = ExecuteWorkflow(copy, {}, "histogram").plots.front().series.front();
			Check(hist->settings.bin_count == 2 && hist->bin_min == 2.5 && hist->bin_max == 12., "Histogram references");
			Check(run.origins["points"].contains("metadata") && run.workflow->document == graph, "Preserve reference sources and unevaluated document");
			const auto rerun = ExecuteWorkflow(copy, {}, "points", nullptr, {}, &run.inputs);
			Check(rerun.plots.front().series.front()->y == series->y, "Rerun uses retained reference inputs");

			// 別のReaderから得た番号で入力名を確定する。条件再実行時はファイル名を決める枝も固定する。
			const QFileInfo file(graph.nodes["source path"].Get<FilePathSettings>().path);
			fixture.Set(graph, "metadata", QString(R"({"number":%1,"rows":[{"x":1}]})").arg(file.baseName()));
			graph.nodes["format"].value_calculations = { { "index", "metadata", "number" } };
			graph.nodes["format"].Get<StringFormatSettings>().outputs = { { "path", file.absolutePath() + "/{index}.json" } };
			graph.nodes["source"].inputs = { "format" };
			Check(WorkflowInputNodes(graph).contains("metadata path"), "Dynamic reader input includes its reference dependencies");
			const auto loaded = ExecuteWorkflow(graph, {}, "source");
			Check(loaded.strings["format"].first() == file.absoluteFilePath() && loaded.sources["source"]->tree.GetSize(0_layer) == 2,
				"Reader loads the actual formatted path");
			graph = copy;

			// 参照値の確認は通常入力の未完成な式に依存しない。
			graph.nodes["filter"].Get<FilterSettings>().expression = "missing_field";
			Check(std::get<double>(*EvaluateReferences(graph, {}, "extract")["factor"]) == 2.5, "Evaluate references independently");
			graph = copy;
			graph.nodes["filter"].Get<FilterSettings>().parameters["cut"] = ScalarValue(qint64(3));
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			graph = copy;
			graph.nodes["histogram"].Get<PlotSettings>().references["binCount"] = "factor";
			Rejects([&]
				{
					ExecuteWorkflow(graph, {}, "histogram");
				});
			graph = copy;
			graph.nodes["format"].reference_inputs = { "source" };
			graph.nodes["source"].inputs = { "format" };
			Rejects([&]
				{
					ValidateWorkflow(graph, false);
				});
			WorkflowNode join;
			join.settings = JoinSettings{};
			Check(!WorkflowHasReferenceInput(join), "Join structure is independent of reference values");
		}

		// 文字列に含まれる空白や引用符を数値表で失わない。数値ラベルでも整数は丸めない。
		{
			WorkflowDocument graph;
			fixture.Set(graph, "names", R"({"rows":[{"name":"A \"quoted\" name","id":9007199254740993,"x":1,"y":3}]})");
			WorkflowNode node;
			node.id = "annotation";
			node.inputs = { "names" };
			node.input_ports = { 0 };
			node.settings = PlotSettings{};
			graph.nodes[node.id] = node;
			auto& settings = graph.nodes[node.id].Get<PlotSettings>();
			settings.x = "rows_x";
			settings.y = "rows_y";
			settings.style = "Labels";
			settings.label = "rows_name";
			settings.label_position = "Left";
			settings.label_offset_x = -.5;
			settings.label_rotate = 35.;
			settings.variable_color = "rows_x";
			Check(ReadWorkflow(WriteWorkflow(graph)) == graph, "Label YAML round trip");
			const auto names = ExecuteWorkflow(graph, {}).plots.front().series.front();
			const PlotTable table(*names);
			Check(table.Columns() == QStringList{ "x", "y", "label", "color", "bpos" } &&
					table.Row(0)[2].toString() == "A \"quoted\" name",
				"Preserve the original label text");
			settings.label = "rows_id";
			Check(ExecuteWorkflow(graph, {}).plots.front().series.front()->labels[0] == "9007199254740993", "Preserve integer labels");

			settings.style = "Vectors";
			settings.delta_x = "rows_x - rows_y";
			settings.delta_y = "rows_y";
			settings.arrow_head = "Heads";
			settings.arrow_fill = "Empty";
			Check(ReadWorkflow(WriteWorkflow(graph)) == graph, "Vector YAML round trip");
			const auto arrows = ExecuteWorkflow(graph, {}).plots.front().series.front();
			Check(arrows->delta_x[0] == -2. && arrows->delta_y[0] == 3. && arrows->colors[0] == 1., "Signed vector components");
			settings.delta_x.clear();
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			settings.style = "FilledCurves";
			settings.variable_color.clear();
			settings.y_below = "rows_x - 1";
			settings.fill_opacity = .25;
			Check(ReadWorkflow(WriteWorkflow(graph)) == graph, "Filled curve YAML round trip");
			Check(ExecuteWorkflow(graph, {}).plots.front().series.front()->y_below[0] == 0., "Second boundary expression");
			settings.fill_opacity = 1.1;
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
		}

		// DrawなしでもPlotを終端にできる。座標は同じ走査で取り出し、実体化前の入力位置へ戻せる。
		{
			auto graph = document;
			WorkflowNode points;
			points.id = "scatter";
			points.inputs = { extract.id };
			points.input_ports = { 0 };
			PlotSettings plot;
			plot.x = "x";
			plot.y = "x * ${slope}";
			plot.variables["slope"] = ScalarValue(qint64(3));
			plot.title = "Test plot";
			plot.y_label = "Y";
			points.settings = plot;
			graph.nodes[points.id] = points;
			const auto copy = ReadWorkflow(WriteWorkflow(graph));
			Check(copy == graph, "Plot YAML round trip");
			Check(!AnalyzeWorkflow(copy, QDir{}, points.id).preview.isEmpty(), "Plot schema preview");
			const auto plotted = ExecuteWorkflow(copy, QDir{});
			Check(plotted.plots.size() == 1 && plotted.drawings.empty() && !plotted.inputs.empty(), "Standalone plot");
			const auto& series = *plotted.plots.front().series.front();
			Check(series.x == std::vector<double>{ 2., 8. } && series.y == std::vector<double>{ 6., 24. } &&
					series.positions == std::vector<Bpos>{ Bpos{ 0 }, Bpos{ 1 } } &&
					series.source->OriginalRows(series.positions[1]).front().position == Bpos{ 1 },
				"Coordinates retain Extract positions");
			// 入力Treeの異なる系列を同じ座標系に重ね、一方は別のCanvasでも使う。
			auto overlay = graph;
			auto raw = points;
			raw.id = "raw";
			raw.inputs = { reader.id };
			raw.Get<PlotSettings>().x = "rows_x";
			raw.Get<PlotSettings>().y = "rows_y";
			overlay.nodes[raw.id] = raw;
			WorkflowNode canvas;
			canvas.id = "combined";
			canvas.inputs = { points.id, raw.id };
			canvas.input_ports = { 0, 0 };
			CanvasSettings axes;
			axes.x_range = std::pair{ 1., 10. };
			axes.x_log = true;
			axes.grid = false;
			axes.legend = "OutsideRight";
			canvas.settings = axes;
			overlay.nodes[canvas.id] = canvas;
			canvas.id = "detail";
			canvas.inputs = { raw.id };
			canvas.input_ports = { 0 };
			overlay.nodes[canvas.id] = canvas;
			Check(ReadWorkflow(WriteWorkflow(overlay)) == overlay, "Canvas YAML round trip");
			const auto figures = ExecuteWorkflow(overlay, {}).plots;
			Check(figures.size() == 2 && figures[0].node == "combined" && figures[0].series.size() == 2 &&
					figures[0].series[0]->node == points.id && figures[0].series[1] == figures[1].series.front() &&
					figures[0].series[0]->source != figures[0].series[1]->source,
				"Canvas retains input order and shares the same series across figures");
			auto invalid = overlay;
			invalid.nodes["combined"].Get<CanvasSettings>().x_range = std::pair{ 0., 10. };
			Rejects([&]
				{
					ValidateWorkflow(invalid, true);
				});
			invalid = overlay;
			invalid.nodes["combined"].inputs[0] = raw.id;
			Rejects([&]
				{
					ValidateWorkflow(invalid, true);
				});

			auto& edit = graph.nodes[points.id].Get<PlotSettings>();
			// 色の負値と変数を含むサイズ式も、入力位置と対応したまま描画に渡す。
			edit.variable_color = "x - 5";
			edit.variable_size = "x / 2 * ${slope}";
			edit.palette = "BlueWhiteRed";
			edit.color_range = std::pair{ -3., 3. };
			edit.color_box = false;
			edit.color_label = "Difference";
			Check(ReadWorkflow(WriteWorkflow(graph)) == graph, "Plot color scale and point size round trip");
			const auto mapped = ExecuteWorkflow(graph, {}).plots.front().series.front();
			Check(mapped->colors == std::vector<double>{ -3., 3. } && mapped->sizes == std::vector<double>{ 3., 12. } &&
					mapped->positions == series.positions,
				"Plot colors and sizes follow their coordinates");
			edit.variable_size = "x - 5";
			Rejects([&]
				{
					ExecuteWorkflow(graph, {});
				});
			edit.x_error = "1";
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			edit.x_error.clear();
			edit.variable_size.clear();
			edit.color_range = std::pair{ 1., 1. };
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			edit.color_range.reset();
			edit.palette = "Unknown";
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			edit.palette = "Default";
			edit.style = "Histogram";
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			edit = plot;

			// 誤差は座標と同じ式・変数の規則で評価し、誤差幅が負なら描画前に拒否する。
			edit.x_error = "x / 2";
			edit.y_error = "${slope}";
			edit.point_type = 5;
			edit.point_size = 1.25;
			edit.line_width = 2.5;
			edit.color = "#0066cc";
			Check(ReadWorkflow(WriteWorkflow(graph)) == graph, "Plot appearance and error expressions round trip");
			const auto bars = ExecuteWorkflow(graph, {}).plots.front().series.front();
			Check(bars->x_error == std::vector<double>{ 1., 4. } && bars->y_error == std::vector<double>{ 3., 3. } &&
					bars->positions == series.positions,
				"Plot errors follow their coordinates");
			edit.y_error = "-1";
			Rejects([&]
				{
					ExecuteWorkflow(graph, {});
				});
			edit.style = "Steps";
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});

			// ヒストグラムはYのないTreeから作成できる。範囲を絞っても採用行の元位置は変わらない。
			edit = PlotSettings{};
			edit.style = "Histogram";
			edit.bin_count = 4;
			edit.bin_error = "Poisson68";
			edit.bin_range = std::pair{ 8., 10. };
			Check(ReadWorkflow(WriteWorkflow(graph)) == graph, "Histogram settings round trip");
			const auto hist = ExecuteWorkflow(graph, {}).plots.front().series.front();
			Check(hist->x == std::vector<double>{ 8. } && hist->y.empty() && hist->positions == std::vector<Bpos>{ Bpos{ 1 } },
				"Histogram includes its lower bound and keeps row positions");
			edit.bin_range = std::pair{ 2., 8. };
			Check(ExecuteWorkflow(graph, {}).plots.front().series.front()->x == std::vector<double>{ 2. }, "Histogram excludes the upper bound");
			edit.bin_range.reset();
			const auto automatic = ExecuteWorkflow(graph, {}).plots.front().series.front();
			Check(automatic->bin_min <= 2. && automatic->bin_max > 8., "Automatic bins include both extrema");
			edit.x = "x - x";
			const auto constant = ExecuteWorkflow(graph, {}).plots.front().series.front();
			Check(constant->bin_min < 0. && constant->bin_max > 0., "Constant data has a positive bin width");
			edit.bin_count = 0;
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			// Yの上端にある点はXの自動範囲にも含めない。空ビンも一つの行として返す。
			edit = PlotSettings{};
			edit.style = "Histogram2D";
			edit.y = "x / 2";
			edit.bin_count = 2;
			edit.y_bin_count = 3;
			edit.y_bin_range = std::pair{ 1., 4. };
			Check(ReadWorkflow(WriteWorkflow(graph)) == graph, "Histogram2D YAML round trip");
			const auto density = ExecuteWorkflow(graph, {}).plots.front().series.front();
			Check(density->positions == std::vector<Bpos>{ Bpos{ 0 } } && density->bin_max < 8., "Both histogram axes use accepted rows");
			const PlotTable bins(*density);
			Check(bins.RowCount() == 6 && bins.Row(1).back().toLongLong() == 1 && bins.Row(2).back().toLongLong() == 0 &&
					bins.Row(5)[3].toDouble() == 4.,
				"Two-dimensional bins advance along X first");
			edit.y_bin_count = 1;
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			edit.y_bin_count = 1000000;
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			edit = PlotSettings{};
			edit.style = "Heatmap";
			edit.y = "x / 2";
			edit.z = "x * x";
			Check(ReadWorkflow(WriteWorkflow(graph)) == graph, "Heatmap expression round trip");
			const auto map = ExecuteWorkflow(graph, {}).plots.front().series.front();
			Check(map->z == std::vector<double>{ 4., 64. } && PlotTable(*map).Row(1).back().toList().first().toInt() == 1,
				"Heatmap keeps values and positions in the original order");
			edit.z.clear();
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			edit = PlotSettings{};
			edit.color = "red'";
			Rejects([&]
				{
					ValidateWorkflow(graph, true);
				});
			edit = PlotSettings{};
			edit.style = "unknown";
			Rejects([&] { ValidateWorkflow(graph, true); });
			edit.style = "Lines";
			edit.layer = 1;
			Rejects([&] { ExecuteWorkflow(graph, QDir{}); });
			edit.layer = 0;
			edit.x = "missing_field";
			Rejects([&] { ExecuteWorkflow(graph, QDir{}); });
		}

		// 確認結果は空の出力Schemaであり、実行結果とは別の型・入口で取得する。
		const auto analysis = AnalyzeWorkflow(document, QDir{}, "extract");
		Check(analysis.sources["extract"]->tree.GetSize() == 0 && !analysis.preview.isEmpty(), "Analyze does not execute Extract rows");
		WorkflowNode filter;
		filter.id = "filter";
		filter.inputs = { "source" };
		filter.input_ports = { 0 };
		filter.settings = FilterSettings{ "rows_x > 1" };
		document.nodes[filter.id] = filter;
		document.nodes["extract"].inputs = { filter.id };
		WorkflowCache cache;
		const auto filtered = ExecuteWorkflow(document, QDir{}, "extract", &cache).sources["extract"];
		const auto originals = filtered->OriginalRows(Bpos{ 0 });
		Check(originals.size() == 1 && originals[0].position == Bpos{ 1 } &&
			FieldText(originals[0].source->tree, originals[0].position, 0, 0) == "4",
			"Extracted row zero maps to the original filtered row one");
		RenderSpec search_spec;
		search_spec.position[0] = "x";
		RenderPlan search(filtered, search_spec);
		Check(search.FindRows(*originals[0].source, "rows_y == 3", {}) == std::vector<Bpos>{ Bpos{ 0 } } &&
			search.FindRows(*originals[0].source, "rows_x == 1", {}).empty(),
			"Search uses original fields but returns only corresponding drawn rows");
		Check(search.FindRows(*originals[0].source, "rows_y == 3", {}, FindMode::Next) == std::vector<Bpos>{ Bpos{ 0 } } &&
				search.FindRows(*originals[0].source, "rows_y == 3", {}, FindMode::Next, Bpos{ 0 }).empty() &&
				search.FindRows(*originals[0].source, "rows_y == 3", { PositionText(Bpos{ 0 }) }).empty(),
			"Original-input search respects next position and excluded drawing rows");
		// 逆方向でも元の入力の行番号ではなく、抽出後の描画位置から再開する。
		Check(search.FindRows(*originals[0].source, "rows_y == 3", {}, FindMode::Previous) == std::vector<Bpos>{ Bpos{ 0 } } &&
				search.FindRows(*originals[0].source, "rows_y == 3", {}, FindMode::Previous, Bpos{ 0 }).empty(),
			"Previous search traces the original input and stops at the first drawn row");
		Check(!filtered->ToJson().contains("__ive_origin_") &&
			DataSource::FromJson(filtered->ToJson(), "restored")->tree.GetPlaceholdersIn(0).size() == 1,
			"Position metadata does not leak into saved data");
		WorkflowNode copy;
		copy.id = "copy";
		copy.inputs = { "extract" };
		copy.input_ports = { 0 };
		ExtractSettings keep;
		keep.columns.clear();
		keep.all_fields = true;
		copy.settings = keep;
		document.nodes[copy.id] = copy;
		const auto twice_source = ExecuteWorkflow(document, QDir{}, "copy", &cache).sources["copy"];
		const auto twice = twice_source->OriginalRows(Bpos{ 0 });
		Check(twice.size() == 1 && twice[0].source == originals[0].source && twice[0].position == originals[0].position,
			"Multiple Extract nodes retain the original input identity and row");
		Check(RenderPlan(twice_source, search_spec).FindRows(*originals[0].source, "rows_y == 3", {}) == std::vector<Bpos>{ Bpos{ 0 } },
			"Borrowed positions preserve search through multiple Extracts");
		Check(twice_source->PositionsIn(*twice_source->input_sources.front(), Bpos{ 0 }) == std::vector<Bpos>{ Bpos{ 0 } },
			"Intermediate Extract positions remain available");
		Check(ReadWorkflow(WriteWorkflow(document)) == document, "AllFields survives YAML round trip");
		// 全列保持は選択時だけ行い、無効なら元入力の未指定列を複製しない。
		auto fields_document = document;
		fields_document.nodes["copy"].inputs = { "source" };
		auto& fields = fields_document.nodes["copy"].Get<ExtractSettings>();
		fields.columns = { { "scaled", "rows_x * 2" } };
		fields.all_fields = false;
		const auto selected_fields = ExecuteWorkflow(fields_document, QDir{}, "copy").sources["copy"];
		Check(selected_fields->schema.GetLayerSpec(0).fields.size() == 1, "Extract defaults to explicit columns only");
		fields.all_fields = true;
		const auto all_fields = ExecuteWorkflow(fields_document, QDir{}, "copy").sources["copy"];
		Check(all_fields->schema.GetLayerSpec(0).fields.size() == 3, "AllFields adds input fields only when enabled");
		WorkflowNode draw;
		draw.id = "draw";
		draw.inputs = { "filter" };
		draw.input_ports = { 0 };
		draw.settings = DrawSettings{};
		document.nodes[draw.id] = draw;
		Rejects([&] { ValidateWorkflow(document, true); });
		const auto unchanged = DecodeWorkflow(EncodeWorkflow(document));
		Check(unchanged == document, "Reading a workflow never inserts Extract or rewires Draw");
		Rejects([&] { ExecuteWorkflow(unchanged, QDir{}, "draw"); });
		document.nodes["draw"].Get<DrawSettings>().mapping.position[0] = "pos(0)";
		WorkflowNode materialized;
		materialized.id = "drawing_values";
		materialized.inputs = { "filter" };
		materialized.input_ports = { 0 };
		materialized.settings = ExtractSettings{ { { "position", "pos(0)" } } };
		document.nodes["draw"].Get<DrawSettings>().mapping.position[0] = "position";
		document.nodes[materialized.id] = materialized;
		document.nodes["draw"].inputs = { materialized.id };
		const auto positions = ExecuteWorkflow(DecodeWorkflow(EncodeWorkflow(document)), QDir{}, "draw", &cache);
		const auto& positioned = positions.drawings.front();
		Check(positioned.source->tree.GetBranch(0)[positioned.source->tree.GetPlaceholder(positioned.spec.position[0])].i64() == 1,
			"Explicit drawing Extract evaluates original positions before rows are renumbered");
		document.nodes["draw"].inputs = { "copy" };
		document.nodes["draw"].settings = WorkflowDefaults("Draw");
		const auto executed = ExecuteWorkflow(document, QDir{}, "draw", &cache);
		auto display = PrepareWorkflowDisplay(executed);
		Check(display.drawings.size() == 1 && display.drawings.front().rendered.Actor() &&
			display.drawings.front().rendered.positions == std::vector<Bpos>{ Bpos{ 0 } },
			"Display preparation constructs actors without a MainWindow");

		// Join後は各rankの実位置を記録し、表示上の結合位置を各入力へ流用しない。
		QFile joined_file(QString(IVE_SOURCE_DIR) + "/IVE/Tests/Data/workflow/example.yaml");
		Check(joined_file.open(QIODevice::ReadOnly), "Open Joined provenance fixture");
		const auto joined = ExecuteWorkflow(ReadWorkflow(joined_file.readAll()), QFileInfo(joined_file).absoluteDir(), "corrected_hits");
		const auto joined_rows = joined.sources["corrected_hits"]->OriginalRows(Bpos{ 1, 0 });
		Check(joined_rows.size() == 3 && joined_rows[0].position == Bpos{ 2, 0 }, "Joined Extract retains the original event and hit position");
		Check(joined_rows[1].position == Bpos{ 0 } && joined_rows[2].position == Bpos{ 0 },
			"Joined positions refer to each input rank rather than the visible output position");
		const auto& joined_source = *joined.sources["corrected_hits"];
		const auto export_inputs = ExtractionInputs(joined_source);
		Check(export_inputs.size() == 3, "Export offers each original Join rank");
		for (size_t rank = 0; rank < export_inputs.size(); ++rank)
			Check(ExtractionRows(joined_source, export_inputs[rank], { Bpos{ 1, 0 } }) ==
				std::vector<Bpos>{ joined_rows[rank].position }, "Export resolves only the selected Join rank");

		// 同じTreeを二回使う自己Joinと、その後の多段Extractを模擬する。
		// ポインタ一致で辿るとrank 0/1が混ざるため、入力経路を独立に選べることを確認する。
		auto self_join = std::make_shared<DataSource>();
		self_join->tree.SetTopLayer({});
		self_join->tree.AddLayer({ { "origin", FieldType::Jbp } });
		self_join->tree.VerifyStructure();
		self_join->tree.Push(JBpos(Bpos{ 1 }, Bpos{ 0 }));
		self_join->input_sources = { joined_rows[0].source, joined_rows[0].source };
		self_join->input_positions = { "origin" };
		self_join->joined_input = true;
		DataSource after_join;
		after_join.tree.SetTopLayer({});
		after_join.tree.AddLayer({ { "origin", FieldType::Bps } });
		after_join.tree.VerifyStructure();
		after_join.tree.Push(Bpos{ 0 });
		after_join.input_sources = { self_join };
		after_join.input_positions = { "origin" };
		const auto self_inputs = ExtractionInputs(after_join);
		Check(self_inputs.size() == 2 && self_inputs[0].source == self_inputs[1].source &&
			self_inputs[0].label != self_inputs[1].label, "Self-Join ranks remain distinguishable in the save dialog");
		Check(ExtractionRows(after_join, self_inputs[0], { Bpos{ 0 } }) == std::vector<Bpos>{ Bpos{ 1 } } &&
			ExtractionRows(after_join, self_inputs[1], { Bpos{ 0 } }) == std::vector<Bpos>{ Bpos{ 0 } },
			"Multi-stage extraction retains distinct self-Join row mappings for export");
		Check(ExtractionRows(after_join, self_inputs[1], { Bpos{} }) == std::vector<Bpos>{ Bpos{} } &&
			ExtractionRows(after_join, self_inputs[0], {}).empty(), "Export preserves top-level and empty selections");

		// 子の選択で親・子の両方が詰め直されても、親枝と子行を区別して遡る。
		WorkflowDocument nested;
		fixture.Set(nested, reader.id, R"({"rows":[{"id":0,"hits":[{"x":1}]},{"id":1,"hits":[{"x":1},{"x":4}]},{"id":2,"hits":[{"x":5}]}]})");
		filter.Get<FilterSettings>().expression = "hits_x > 1";
		nested.nodes[filter.id] = filter;
		extract.inputs = { filter.id };
		extract.Get<ExtractSettings>().columns = { { "id", "rows_id" }, { "x", "hits_x" } };
		extract.Get<ExtractSettings>().granularity = 1;
		nested.nodes[extract.id] = extract;
		const auto previous_threads = GetNumOfThreads();
		SetNumOfThreads(2);
		const auto children = ExecuteWorkflow(nested, QDir{}, "extract").sources["extract"];
		SetNumOfThreads(previous_threads);
		Check(children->OriginalRows(Bpos{ 0 })[0].position == Bpos{ 1 } &&
			children->OriginalRows(Bpos{ 0, 0 })[0].position == Bpos{ 1, 1 }, "Parent provenance does not include a descendant position");
		copy.Get<ExtractSettings>().all_fields = false;
		copy.Get<ExtractSettings>().columns = { { "id", "id" }, { "total", "sum(x)" } };
		nested.nodes[copy.id] = copy;
		const auto grouped = ExecuteWorkflow(nested, QDir{}, "copy").sources["copy"];
		Check(grouped->OriginalRows(Bpos{ 0 })[0].position == Bpos{ 1 }, "Aggregation refers to the original parent branch");
		RenderSpec grouped_spec;
		grouped_spec.position[0] = "id";
		const auto nested_original = grouped->OriginalRows(Bpos{ 0 })[0].source;
		// 集計値の点は親の行に対応する。子を直接描く場合のみ親のX座標を子ごとに繰り返す。
		PlotSettings totals;
		totals.x = "rows_id";
		totals.y = "sum(hits_x)";
		const auto parents = BuildPlotSeries("Totals", nested_original, totals, false);
		Check(parents->y == std::vector<double>{ 1, 5, 5 } && parents->positions[1] == Bpos{ 1 }, "Aggregate Plot keeps the parent");
		totals.y = "hits_x";
		Rejects([&] { BuildPlotSeries("Hits", nested_original, totals, false); });
		totals.layer = 1;
		const auto hits = BuildPlotSeries("Hits", nested_original, totals, false);
		Check(hits->x == std::vector<double>{ 0, 1, 1, 2 } && hits->positions[2] == Bpos{ 1, 1 }, "Plot repeats parent values at child layer");
		Check(RenderPlan(grouped, grouped_spec).FindRows(*nested_original, "sum(hits_x) > 4", {}) ==
			std::vector<Bpos>{ Bpos{ 0 }, Bpos{ 1 } }, "Original aggregate search handles multiple parent branches");

		DrawSettings drawing;
		drawing.volume_dimensions[0] = SettingReference{ "width" };
		drawing.properties["Opacity"] = SettingNumber(SettingReference{ "opacity" });
		Check(ResolveDrawing(drawing).volume_dimensions[0] == 2, "Preview uses an explicit display default");
		const auto resolved = ResolveDrawing(drawing, { { "width", ScalarValue(qint64(8)) }, { "opacity", ScalarValue(.5) } }, false);
		Check(resolved.volume_dimensions[0] == 8 && resolved.properties["Opacity"].toDouble() == .5, "Typed references resolve at the renderer boundary");
		Rejects([&] { ResolveDrawing(drawing, {}, false); });
		Check(std::get<DrawSettings>(DecodeWorkflowSettings("Draw", EncodeWorkflowSettings(drawing))) == drawing,
			"Drawing references survive serialization without becoming constants");

		// 省略時の既定値と型の誤りを区別する。toString/toIntによる黙った補正を防ぐ。
		Rejects([] { DecodeWorkflowSettings("FilePath", { { "path", 42 } }); });
		Rejects([] { DecodeWorkflowSettings("Extract", { { "granularity", 1.5 } }); });
		Rejects([] { DecodeWorkflowSettings("Filter", { { "expresion", "1" } }); });
		Rejects([] { DecodeDefinitions({ { "lookup", QJsonObject{ { "keys", QJsonArray{ 1 } }, { "values", QJsonArray{} }, { "default", 0 } } } }); });
		auto invalid = EncodeWorkflow(document);
		auto nodes = invalid["nodes"].toArray();
		auto node = nodes[0].toObject();
		node["editOnOpen"] = "true";
		nodes[0] = node;
		invalid["nodes"] = nodes;
		Rejects([&] { DecodeWorkflow(invalid); });
		const auto large = qint64(9007199254740993LL);
		Check(std::get<qint64>(DecodeScalar(EncodeScalar(ScalarValue(large)))) == large, "Scalar parameters preserve 64-bit integers");
		Check(std::get<qint64>(ParseScalarText(QString::number(large), ScalarValue(qint64(1)))) == large, "Editing does not round large integer parameters");
		Check(std::get<QString>(ParseScalarText("0007", ScalarValue(QString("0012")))) == "0007", "Numeric strings remain strings");
		std::cout << "Workflow model tests passed\n";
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
