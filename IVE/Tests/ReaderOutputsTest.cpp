#include <QStandardPaths>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Core/Yaml.h>
#include <PluginSDK/Reader.h>
#include <QApplication>
#include <QDialogButtonBox>
#include <QFile>
#include <QLibrary>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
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
void Reject(Action action)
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
	Check(rejected, "Expected rejection");
}

void Write(const QString& path, const QByteArray& bytes)
{
	QFile file(path);
	Check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "Write test input");
}

WorkflowDocument Document(const FileReader& reader, const QString& path)
{
	WorkflowDocument doc;
	auto add = [&](const QString& id, WorkflowSettings settings, QStringList inputs = {}, QList<int> ports = {})
	{
		WorkflowNode node;
		node.id = id;
		node.position = QPointF(doc.nodes.size() * 500, 0);
		node.settings = std::move(settings);
		node.inputs = inputs;
		node.input_ports = ports.isEmpty() ? QList<int>(inputs.size(), 0) : ports;
		doc.nodes[id] = node;
	};
	add("input", FilePathSettings{ path });
	ReaderSettings settings{ reader.library };
	settings.outputs = { "metadata", "points" };
	add("reader", settings, { "input" });
	FilterSettings filter;
	filter.expression = "id == 7";
	add("filter", filter, { "reader" }, { 1 });
	ExtractSettings extract;
	extract.columns = { { "x", "x * 3" }, { "y", "y" }, { "z", "z" } };
	add("extract", extract, { "filter" });
	DrawSettings draw;
	draw.mapping.position = { "x", "y", "z" };
	add("draw", draw, { "extract" });
	doc.nodes["draw"].reference_inputs = { "reader" };
	doc.nodes["draw"].value_calculations = { { "scale", "reader", "scale", "metadata" } };
	return doc;
}

void CheckGui(WorkflowDocument document)
{
	WorkflowEditor editor(nullptr, [](const WorkflowResult&) {});
	Check(editor.SetDocument(document, {}, false), "Set multi-output workflow");
	editor.show();
	Check(QTest::qWaitForWindowExposed(&editor), "Reader editor exposed");
	auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
	auto scene = dynamic_cast<QtNodes::BasicGraphicsScene*>(view->scene());
	auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
	const auto id = model.Id("reader");
	Check(model.nodeData(id, QtNodes::NodeRole::OutPortCount).toUInt() == 3, "Two data outputs and one reference output");
	Check(model.portData(id, QtNodes::PortType::Out, 1, QtNodes::PortRole::Caption).toString().contains("points"), "Named output port label");

	// 通常のReader設定ダイアログで検出し、順序を入れ替えてもpointsの接続を維持する。
	bool detected = false;
	QTimer::singleShot(0, &editor, [&]
		{
			auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			Check(dialog, "Reader settings opened");
			auto names = dialog->findChild<QPlainTextEdit*>("readerOutputs");
			dialog->findChild<QPushButton*>("detectReaderOutputs")->click();
			detected = names && names->toPlainText() == "metadata\npoints";
			names->setPlainText("points\nmetadata");
			dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
		});
	auto holder = model.nodeData(id, QtNodes::NodeRole::Widget).value<QWidget*>();
	for (auto button : holder->findChildren<QPushButton*>())
		if (button->text() == "Reader settings…")
		{
			button->click();
			break;
		}
	Check(detected, "DLL output names detected through GUI");
	Check(editor.Document().nodes["filter"].input_ports == QList<int>{ 0 }, "Reordering outputs preserves named connections");
	editor.FocusNodes({ "reader" });
	QTest::qWait(300);
	Check(editor.findChild<QPlainTextEdit*>("SchemaDetail")->toPlainText().contains("x"), "Inspector shows the selected output schema");
	editor.grab().save(QCoreApplication::applicationDirPath() + "/reader-outputs.png");
}
} // namespace

int main(int argc, char** argv)
{
	QApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		// 関数表の末尾拡張より前のホストでも、既存のJSON操作はサイズ検査を通る。
		IVE_Host_v1 legacy{};
		legacy.version = 1;
		legacy.size = offsetof(IVE_Host_v1, create_output);
		legacy.import_json = [](void* context, IVE_String_v1) -> int32_t
		{
			*static_cast<bool*>(context) = true;
			return 0;
		};
		bool imported = false;
		plugin::DTree old_host_tree(&legacy, &imported);
		old_host_tree.ImportJson("{}");
		Check(imported, "ImportJson remains available on the pre-multiple-output host ABI");
		Reject([&]
			{
				plugin::Outputs unsupported(&legacy, nullptr);
			});

		Check(argc == 2, "Reader DLL argument");
		const FileReader reader{ "multi", "Multiple trees", QString::fromLocal8Bit(argv[1]) };
		QLibrary library(reader.library);
		Check(library.load(), "Load read counter");
		auto count = reinterpret_cast<uint64_t(IVE_CALL*)()>(library.resolve("IVE_TestReadCount_v1"));
		Check(count, "Read counter export");
		QTemporaryDir directory;
		const auto path = directory.filePath("input.txt");
		Write(path, "ok");

		const auto schema = DescribeReaderOutputs(reader);
		Check(schema.size() == 2 && schema[0].name == "metadata" && schema[1].name == "points" && count() == 0,
			"Description supplies names without reading data");
		FileReaderCache cache;
		const auto outputs = cache.ReadAll(reader, path);
		Check(outputs.size() == 2 && count() == 1 && outputs[1].source->tree.GetSize() == 2, "One read supplies both trees");
		Check(cache.ReadAll(reader, path)[0].source == outputs[0].source && count() == 1, "The whole result is cached together");
		Reject([&]
			{
				cache.Read(reader, path);
			});
		Check(count() == 1, "Single-tree callers reject multiple outputs without rereading");

		// 失敗・キャンセルは出力集合全体を破棄する。次の正常読込で復帰できる。
		FileReaderCache failed_reads;
		for (const auto& mode : { "none", "empty_name", "duplicate", "incomplete", "throw" })
		{
			Write(path, mode);
			Reject([&]
				{
					failed_reads.ReadAll(reader, path);
				});
		}
		Write(path, "ok");
		int checks = 0;
		Reject([&]
			{
				ReadAllWithPlugin(reader, path, [&]
					{
						return ++checks > 8;
					});
			});
		Check(failed_reads.ReadAll(reader, path).size() == 2, "Recover after partial failure");

		auto doc = Document(reader, path);
		WorkflowCache workflow_cache;
		const auto before = count();
		const auto analysis = AnalyzeWorkflow(doc, {}, {}, &workflow_cache);
		Check(analysis.sources["reader"]->tree.GetSize() == 0 && analysis.sources["reader · points"]->tree.GetSize() == 0 && count() == before,
			"Both output schemas are available without a data read");
		auto result = ExecuteWorkflow(doc, {}, {}, &workflow_cache);
		Check(count() == before + 1 && result.drawings.size() == 1, "Data and reference branches share one read");
		Check(result.origins["draw"].size() == 2 && result.origins["draw"].contains("reader · points"), "Origins retain both Reader outputs");
		Check(result.inputs == result.origins["draw"], "Data and setting references both contribute Source inputs");
		const auto& points = result.drawings.front().source->tree;
		Check(points.GetSize() == 1 && points[0][points.GetPlaceholder("x")].f64() == 3., "Filter and Extract use the selected output");
		Check(RenderPlan(result.drawings.front().source, result.drawings.front().spec).Build().positions.size() == 1, "Selected Tree renders normally");
		Check(std::get<double>(*result.setting_values["draw"]["scale"]) == 2.5, "Reference selects the other Tree");
		Check(ReadWorkflow(WriteWorkflow(doc)) == doc, "Named outputs and references survive YAML round trip");

		// Workflowを再実行しても、一回で得た全出力をそのまま共有する。
		const auto fresh_count = count();
		result = ExecuteWorkflow(doc, {}, {}, &workflow_cache);
		Check(count() == fresh_count, "Workflow reruns share all Reader outputs");
		const auto retained = result.origins["draw"];
		ExecuteWorkflow(doc, {}, {}, &workflow_cache, {}, &retained);
		Check(count() == fresh_count, "Condition reruns reuse all retained outputs");
		// 一つのTreeだけが残っていても、別出力のために同じDLLを再実行しない。
		const auto lifetime_path = directory.filePath("lifetime.txt");
		Write(lifetime_path, "ok");
		std::weak_ptr<DataSource> released_output;
		{
			auto batch = cache.ReadAll(reader, lifetime_path);
			auto retained_output = batch[1].source;
			released_output = batch[0].source;
			batch.clear();
			const auto reads = count();
			Check(cache.ReadAll(reader, lifetime_path)[1].source == retained_output && count() == reads,
				"One surviving output retains the complete read batch");
		}
		Check(released_output.expired(), "All trees are released when the final output reference disappears");

		// Joinも同じReaderの異なる出力を別ランクとして接続できる。
		WorkflowNode join;
		join.id = "join";
		join.settings = JoinSettings{};
		join.inputs = { "reader", "reader" };
		join.input_ports = { 0, 1 };
		doc.nodes[join.id] = join;
		WorkflowNode joined;
		joined.id = "joined";
		ExtractSettings fields;
		fields.columns = { { "total", "r0:value + r1:x" } };
		joined.settings = fields;
		joined.inputs = { "join" };
		joined.input_ports = { 0 };
		doc.nodes[joined.id] = joined;
		const auto extracted = ExecuteWorkflow(doc, {}, "joined", &workflow_cache).sources["joined"];
		Check(extracted->tree.GetSize() == 1 && extracted->tree[0][extracted->tree.GetPlaceholder("total")].f64() == 11.,
			"Join resolves separate output ports of one Reader");

		SetReaderOutputs(doc, "reader", { "points", "metadata" });
		Check(doc.nodes["filter"].input_ports == QList<int>{ 0 } && doc.nodes["join"].input_ports == QList<int>({ 1, 0 }), "Port reorder preserves all data wires");
		const auto reordered = ExecuteWorkflow(doc, {}, "draw", &workflow_cache);
		Check(std::get<double>(*reordered.setting_values["draw"]["scale"]) == 2.5, "Named reference survives reorder");
		SetReaderOutputs(doc, "reader", { "metadata" });
		Check(doc.nodes["filter"].inputs.isEmpty(), "Removing an output disconnects its consumers");
		Reject([&]
			{
				ExecuteWorkflow(doc, {}, "reader");
			});

		CheckGui(Document(reader, path));
		library.unload();
		Check(outputs[1].source->tree[0][outputs[1].source->tree.GetPlaceholder("x")].f64() == 1., "Trees remain valid after DLL unload");
		std::cout << "Multiple Reader output tests passed\n";
		return 0;
	}
	catch (const adapt::Exception& error)
	{
		std::cerr << error.what() << '\n';
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
	}
	return 1;
}
