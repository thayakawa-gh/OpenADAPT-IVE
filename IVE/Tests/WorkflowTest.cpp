#include <IVE/Tests/ReaderFixture.h>
#include <QStandardPaths>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Workflow.h>
#include <IVE/Core/FileReaders.h>
#include <IVE/Core/ExpressionCatalog.h>
#include <IVE/Core/Yaml.h>
#include <OpenADAPT/Parser.h>
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

using namespace adapt;
using namespace adapt::ive;

namespace
{
void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}
QJsonObject Change(QJsonObject doc, const QString& id, const std::function<void(QJsonObject&)>& change)
{
	auto nodes = doc["nodes"].toArray();
	for (qsizetype i = 0; i < nodes.size(); ++i)
	{
		auto node = nodes[i].toObject();
		if (node["id"] != id)
			continue;
		change(node);
		nodes[i] = node;
		doc["nodes"] = nodes;
		return doc;
	}
	throw std::runtime_error("Missing test node.");
}
void CheckRows(const WorkflowResult& result, std::vector<double> expected)
{
	Check(result.drawings.size() == 2 && result.drawings[0].scene == result.drawings[1].scene, "Scene wiring");
	const auto& tree = result.drawings.front().source->tree;
	auto x = tree.GetPlaceholder("x");
	auto event = tree.GetPlaceholder("event_id");
	Check(event.GetLayer() == 0 && x.GetLayer() == 1, "Extract hierarchy");
	size_t index = 0;
	try
	{
		for (const auto& row : tree.GetRange(1))
		{
			Check(index < expected.size() && row[x].f64() == expected[index], "Joined coordinate");
			Check(row[event].i64() == (index == 0 ? 101 : 103), "Event ID");
			++index;
		}
	}
	catch (const NoElements&)
	{
	}
	Check(index == expected.size(), "Selected hit count");
}

void CheckExpressionCatalog()
{
	// 一覧の式例を実際のパーサーで確認する。Joinは単独のTreeでは参照できない。
	DTree tree;
	tree.SetTopLayer({});
	tree.AddLayer({ { "group_id", FieldType::I32 } });
	tree.AddLayer({ { "value", FieldType::I32 } });
	tree.VerifyStructure();
	tree.Push(0);
	tree[0].Push(3);
	tree[0].Push(5);
	const auto catalog = ExpressionCatalog();
	for (const auto& category : catalog.keys())
	{
		if (category == "join")
			continue;
		const auto group = catalog.value(category).toObject();
		for (const auto& name : group.keys())
		{
			const auto example = group.value(name).toObject().value("example").toString();
			if (example.isEmpty())
				continue;
			const auto node = Parse(tree, example.toStdString());
			if (category == "layer")
				Check(node.GetLayer() == (name.startsWith("is") ? 1 : 0), "Aggregate and row predicate layers");
		}
	}
	// 同じ最大値でも、値を返す関数は親の層、行を選ぶ関数は元の層で評価する。
	Check(Parse(tree, "greatest_if(value, value > 0)")(tree, Bpos{ 0 }).i32() == 5 &&
			Parse(tree, "isgreatest_if(value, value > 0)")(tree, Bpos{ 0, 1 }).i08(),
		"Maximum value and row selection");
}

void CheckLayerExpressions()
{
	// 手引きの例。各組の測定値に、判定前後の二つの整数コードを4桁ずつ格納する。
	// kind=0だけを判定・表示し、別種の測定値だけが不一致の組は選ばない。
	DTree tree;
	tree.SetTopLayer({});
	tree.AddLayer({ { "group_id", FieldType::I32 } });
	tree.AddLayer({ { "kind", FieldType::I32 }, { "code", FieldType::I32 } });
	tree.VerifyStructure();
	for (int i = 0; i < 4; ++i)
		tree.Push(i);
	tree[0].Push(0, 70003);
	tree[0].Push(0, 70007);
	tree[0].Push(1, 30007);
	tree[1].Push(0, 30004);
	tree[1].Push(1, 70003);
	tree[2].Push(0, 7);
	tree[2].Push(0, 30007);

	// いずれか片方だけが7であることと、単に二つのコードが異なることは区別する。
	const std::string mismatch = "(code / 10000 == 7) != (code % 10000 == 7)";
	const auto condition = "(kind == 0) && (" + mismatch + ")";
	const auto parent = "exist(" + condition + ")";
	Check(Parse(tree, "code / 10000").GetType() == FieldType::I32 && Parse(tree, condition).GetLayer() == 1,
		"Integer division and comparison keep the measurement layer");
	Check(Parse(tree, parent).GetLayer() == 0 && Parse(tree, "count_if(" + parent + ")").GetLayer() == -1,
		"Exist selects groups and nested count_if counts groups");
	Check(Parse(tree, "count_if(" + parent + ") == 2")(tree).i08() &&
			Parse(tree, "count_if(exist((kind == 0) && (code / 10000 != code % 10000))) == 3")(tree).i08(),
		"A group is counted once even if multiple measurements match");
	Check(Parse(tree, "sum(count_if(" + condition + ")) == 3")(tree).i08(),
		"Summing per-group counts includes every matching measurement");
	Check(Parse(tree, "mean_if(code, kind == 0)").GetLayer() == 0 &&
			Parse(tree, "code / 10000.0").GetType() == FieldType::F64,
		"Aggregate and floating point division in the expression guide");

	// Filterは同じ入力上で評価される。親の選出に使う条件と、選出後に残す子の条件を分ける。
	using Node = eval::RttiFuncNode<DTree>;
	const std::vector<std::tuple<std::string, Node>> columns{
		{ "group_id", Parse(tree, "group_id") }, { "code", Parse(tree, "code") }
	};
	auto selected = tree | Filter(Parse(tree, "(kind == 0) && " + parent) != 0) | Extract(columns);
	Check(selected.GetSize() == 2 && selected.GetSize(1) == 4 && selected[0][1]["code"].i32() == 70007 &&
			selected[1]["group_id"].i32() == 2,
		"Parent selection preserves nonmatching siblings within the requested subset");
}

void CheckDynamicExtract()
{
	const int previous_threads = GetNumOfThreads(), previous_granularity = GetGranularity();
	struct Restore
	{
		int threads, granularity;
		~Restore()
		{
			SetNumOfThreads(threads);
			SetGranularity(granularity);
		}
	} restore{ previous_threads, previous_granularity };
	DTree tree;
	tree.SetTopLayer({ { "title", FieldType::Str } });
	tree.AddLayer({ { "id", FieldType::I32 } });
	tree.AddLayer({ { "value", FieldType::I32 } });
	tree.VerifyStructure();
	tree.GetTopElement()["title"].str() = "sample";
	for (int i = 0; i < 12; ++i)
	{
		tree.Push(i);
		for (int j = 0; j < 8; ++j)
			tree[i].Push(i * 10 + j);
	}
	using Node = eval::RttiFuncNode<DTree>;
	const std::vector<std::tuple<std::string, Node>> columns{
		{ "label", Parse(tree, "title") }, { "row", Parse(tree, "id") }, { "twice", Parse(tree, "value * 2") }
	};
	for (int threads : { 1, 4 })
	{
		SetNumOfThreads(threads);
		SetGranularity(1);
		auto result = tree | Filter(Parse(tree, "value % 2 == 0")) | Extract(columns);
		Check(result.GetSize() == 12 && result.GetSize(1) == 48, "Vector Extract preserves hierarchy and filtered counts");
		Check(result.GetTopElement()["label"].str() == "sample", "Vector Extract retains top fields");
		for (int i = 0; i < 12; ++i)
		{
			Check(result[i]["row"].i32() == i, "Parallel Extract preserves row order");
			for (int j = 0; j < 4; ++j)
				Check(result[i][j]["twice"].i32() == (i * 10 + j * 2) * 2, "Vector Extract evaluates expressions");
		}
		auto empty = tree | Filter(Parse(tree, "value < 0")) | Extract(columns);
		Check(empty.GetSize() == 0 && empty.GetTopElement()["label"].str() == "sample", "Empty filtered Extract preserves top fields");
		auto variadic = tree | Extract(Parse(tree, "value + 1").named("next"));
		Check(variadic[2][3]["next"].i32() == 24, "Existing variadic Extract remains supported");
		const std::vector<Node> unnamed{ Parse(tree, "value + 1") };
		auto anonymous = tree | Extract(unnamed);
		Check(anonymous[2][3]["fld0"].i32() == 24, "Unnamed vector Extract uses fld names");
		const std::vector<std::tuple<std::string, Node>> extra{ { "next", Parse(tree, "value + 1") } };
		auto all = tree | Extract(opts::all_fields, extra);
		Check(all[2][3]["value"].i32() == 23 && all[2][3]["next"].i32() == 24, "Vector Extract supports all_fields");
		auto all_unnamed = tree | Extract(opts::all_fields, unnamed);
		Check(all_unnamed[2][3]["fld0"].i32() == 24, "Unnamed vector supports all_fields");
		bool failed = false;
		const std::vector<Node> no_columns;
		try
		{
			auto unused = tree | Extract(no_columns);
		}
		catch (const InvalidLayer&)
		{
			failed = true;
		}
		Check(failed, "Empty column list is rejected");
		// ワーカースレッド内の評価失敗が、呼出元で捕捉できることを確認する。
		auto throwing = UserFunc([](int32_t value) -> int32_t
			{
				if (value == 23)
					throw std::runtime_error("extract worker failure");
				return value;
			});
		const std::vector<Node> bad{ eval::ConvertToRttiFuncNode(throwing(tree.GetPlaceholder("value").as<FieldType::I32>())) };
		failed = false;
		try
		{
			auto unused = tree | Extract(bad);
		}
		catch (const std::runtime_error&)
		{
			failed = true;
		}
		Check(failed, "Extract propagates worker evaluation errors");
	}
	SetGranularity(17);
	test::ReaderFixture fixture;
	QJsonObject failing{ { "version", 1 }, { "nodes", QJsonArray{ fixture.Node("reader", R"({"rows":[{"text":"a"},{"text":"b"}]})"), QJsonObject{ { "id", "extract" }, { "type", "Extract" }, { "inputs", QJsonArray{ "reader" } }, { "settings", QJsonObject{ { "granularity", 1 }, { "columns", QJsonArray{ QJsonObject{ { "name", "bad" }, { "expression", "substr(rows_text, 999 + 0, 1 + 0)" } } } } } } } } } };
	AnalyzeWorkflow(fixture.Document(failing), QDir{}, "extract");
	bool failed = false;
	try
	{
		ExecuteWorkflow(fixture.Document(failing), QDir{}, "extract");
	}
	catch (const adapt::Exception&)
	{
		failed = true;
	}
	Check(failed && GetGranularity() == 17, "Worker evaluation failure restores the original granularity");
}

void CheckSettingValues()
{
	test::ReaderFixture fixture;
	auto calculate = [](const QString& source, const QString& expression)
	{
		return QJsonArray{ QJsonObject{ { "name", "step" }, { "source", source }, { "expression", expression } } };
	};
	auto settings = SpecToJson(RenderSpec{});
	settings["shape"] = int(Shape::Volume);
	settings["position"] = QJsonArray{ "rows_x", "rows_y", "rows_z" };
	settings["VolumeSpacing"] = QJsonArray{ QJsonObject{ { "ValueRef", "step" } }, 1, 1 };
	settings["properties"] = QJsonObject{ { "Opacity", QJsonObject{ { "ValueRef", "step" } } } };
	QJsonObject document{ { "version", 1 }, { "nodes", QJsonArray{ fixture.Node("metadata", R"({"spacing":0.28,"rows":[{"unused":1}]})"), fixture.Node("pixels", R"({"rows":[{"x":0,"y":0,"z":0}]})"), QJsonObject{ { "id", "draw" }, { "type", "Draw" }, { "inputs", QJsonArray{ "pixels" } }, { "valueCalculations", calculate("metadata", "spacing * 2") }, { "settings", settings } } } } };
	Check(ReadYaml(WriteYaml(document)) == document, "Setting references survive YAML round trip");
	auto result = ExecuteWorkflow(fixture.Document(document), QDir{});
	Check(result.origins["draw"].keys() == QStringList{ "metadata", "pixels" }, "Setting references contribute upstream inputs");
	Check(!result.sources.contains("metadata"), "Referenced metadata is not published as an unrelated Source");
	Check(result.drawings.size() == 1 && std::abs(result.drawings[0].spec.volume_spacing[0] - .56) < 1e-10,
		"Grid value is read from a separate metadata container");
	Check(result.drawings[0].source->tree.GetPlaceholdersIn(-1).empty(), "Metadata is not merged into the drawing container");
	Check(std::abs(result.drawings[0].spec.properties["Opacity"].toDouble() - .56) < 1e-10,
		"Ordinary actor parameters use the same typed value references");
	Check(result.setting_values["draw"]["step"].has_value() && std::holds_alternative<double>(*result.setting_values["draw"]["step"]), "Evaluated value remains numeric");
	auto preview = AnalyzeWorkflow(fixture.Document(document), QDir{}, "draw");
	Check(!preview.setting_values["draw"]["step"].has_value(), "Schema preview does not invent evaluated values");
	auto changed = fixture.Document(document);
	fixture.Set(changed, "metadata", R"({"spacing":0.5,"rows":[{"unused":1}]})");
	Check(ExecuteWorkflow(changed, QDir{}).drawings[0].spec.volume_spacing[0] == 1., "Setting values are recomputed on rerun");
	auto reject = [](auto action, const char* message)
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
		Check(rejected, message);
	};
	for (const auto& expression : { QString("rows_unused"), QString("\"text\""), QString("1.0 / 0.0") })
	{
		auto invalid = Change(document, "draw", [&](auto& node)
			{
				node["valueCalculations"] = calculate("metadata", expression);
			});
		reject([&]
			{
				ExecuteWorkflow(fixture.Document(invalid), QDir{});
			},
			"Row-dependent, nonnumeric and nonfinite setting expressions are rejected");
	}
	auto cycle = Change(document, "metadata", [&](auto& node)
		{
			node["valueCalculations"] = calculate("pixels", "1");
		});
	cycle = Change(cycle, "pixels", [&](auto& node)
		{
			node["valueCalculations"] = calculate("metadata", "1");
		});
	reject([&]
		{
			ValidateWorkflow(DecodeWorkflow(cycle), false);
		},
		"Cycles made solely from setting connections are rejected");
	auto mixed = document;
	auto nodes = mixed["nodes"].toArray();
	nodes.append(QJsonObject{ { "id", "extract" }, { "type", "Extract" }, { "inputs", QJsonArray{ "metadata" } },
		{ "settings", EncodeWorkflowSettings(WorkflowDefaults("Extract")) } });
	mixed["nodes"] = nodes;
	mixed = Change(mixed, "metadata", [&](auto& node)
		{
			node["valueCalculations"] = calculate("extract", "1");
		});
	reject([&]
		{
			ValidateWorkflow(DecodeWorkflow(mixed), false);
		},
		"Mixed data and setting cycles are rejected");
	for (const auto& source : { QString("missing"), QString("draw") })
	{
		auto invalid = Change(document, "draw", [&](auto& node)
			{
				node["valueCalculations"] = calculate(source, "1");
			});
		reject([&]
			{
				ValidateWorkflow(fixture.Document(invalid), false);
			},
			"Missing or incompatible setting sources are rejected");
	}
	auto missing = Change(document, "draw", [](auto& node)
		{
			node["valueCalculations"] = QJsonArray{};
		});
	reject([&]
		{
			ValidateWorkflow(DecodeWorkflow(missing), false);
		},
		"Undefined value references are rejected");
	auto legacy = settings;
	legacy["VolumeSpacing"] = QJsonArray{ "spacing", 1, 1 };
	reject([&]
		{
			SpecFromJson(legacy);
		},
		"Grid constant fields do not implicitly parse expressions");
}

void CheckStringPaths()
{
	QTemporaryDir folder;
	Check(folder.isValid(), "Path workflow directory");
	for (int event = 1; event <= 2; ++event)
		for (const auto& detector : { QString("red"), QString("green") })
		{
			QFile file(folder.filePath(QString("%1_%2.json").arg(detector).arg(event, 6, 10, QChar('0'))));
			Check(file.open(QIODevice::WriteOnly), "Create event input");
			file.write(QString("{\"rows\":[{\"event\":%1,\"detector\":\"%2\"}]}").arg(event).arg(detector).toUtf8());
		}
	QJsonArray nodes{
		QJsonObject{ { "id", "folder" }, { "type", "FolderPath" }, { "inputs", QJsonArray{} }, { "settings", QJsonObject{ { "path", "." } } } },
		QJsonObject{ { "id", "paths" }, { "type", "StringFormat" }, { "inputs", QJsonArray{ "folder" } },
			{ "settings", QJsonObject{ { "parameters", QJsonObject{ { "event", qint64(1) } } }, { "outputs", QJsonArray{ QJsonObject{ { "name", "RED" }, { "format", "{input0}/red_{event:06}.json" } }, QJsonObject{ { "name", "GREEN" }, { "format", "{input0}/green_{event:06}.json" } } } } } } },
		QJsonObject{ { "id", "red" }, { "type", "Reader" }, { "inputs", QJsonArray{ "paths" } }, { "settings", QJsonObject{ { "reader", "IVEFixture" } } } },
		QJsonObject{ { "id", "green" }, { "type", "Reader" }, { "inputs", QJsonArray{ "paths" } }, { "inputPorts", QJsonArray{ 1 } }, { "settings", QJsonObject{ { "reader", "IVEFixture" } } } }
	};
	QJsonObject document{ { "version", 1 }, { "nodes", nodes } };
	WorkflowCache cache;
	const auto first = ExecuteWorkflow(DecodeWorkflow(document), QDir(folder.path()), {}, &cache);
	Check(first.sources.size() == 2 && first.sources["red"]->path.endsWith("red_000001.json") &&
			first.sources["green"]->path.endsWith("green_000001.json"),
		"Independent output ports must load different files");
	const auto repeated = ExecuteWorkflow(DecodeWorkflow(document), QDir(folder.path()), {}, &cache);
	Check(first.sources == repeated.sources, "Unchanged generated paths must reuse Reader cache");
	document = Change(document, "paths", [](auto& node)
		{
			auto settings = node["settings"].toObject();
			settings["parameters"] = QJsonObject{ { "event", "2" } };
			node["settings"] = settings;
		});
	const auto second = ExecuteWorkflow(DecodeWorkflow(document), QDir(folder.path()), {}, &cache);
	Check(second.sources["red"] != first.sources["red"] && second.sources["green"] != first.sources["green"] &&
			second.sources["red"]->path.endsWith("red_000002.json") && second.sources["green"]->path.endsWith("green_000002.json"),
		"One event parameter must update all input files without reusing stale data");
	const auto yaml = WriteYaml(document);
	Check(yaml.contains("InputPorts") && yaml.contains("Outputs") && yaml.contains("Format") && ReadYaml(yaml) == document,
		"Multiple string outputs survive YAML round trip");
	Check(AnalyzeWorkflow(DecodeWorkflow(document), QDir(folder.path()), "paths").preview.contains("green_000002.json"), "Generated path preview");
	Check(FormatWorkflowString("{{{event:04}}}/{name}", { { "event", qint64(-3) }, { "name", QString("a b/測定") } }) == "{-003}/a b/測定", "Padding, literal braces and Unicode");
	for (const auto& format : { QString("{unknown}"), QString("{event:bad}"), QString("{event"), QString("}") })
	{
		bool rejected = false;
		try
		{
			FormatWorkflowString(format, { { "event", 1 } });
		}
		catch (const adapt::Exception&)
		{
			rejected = true;
		}
		Check(rejected, "Invalid template must report an error");
	}
	auto invalid = Change(document, "green", [](auto& node)
		{
			node["inputPorts"] = QJsonArray{ 2 };
		});
	bool rejected = false;
	try
	{
		ValidateWorkflow(DecodeWorkflow(invalid), true);
	}
	catch (const adapt::Exception&)
	{
		rejected = true;
	}
	Check(rejected, "Reject nonexistent output port");
	QJsonObject legacy{ { "version", 1 }, { "nodes", QJsonArray{ QJsonObject{ { "id", "old" }, { "type", "Reader" }, { "inputs", QJsonArray{} }, { "settings", QJsonObject{ { "reader", "IVEFixture" }, { "path", "red_000001.json" } } } } } } };
	const auto migrated = SeparateWorkflowPaths(legacy);
	Check(migrated["nodes"].toArray().size() == 2 && SeparateWorkflowPaths(migrated) == migrated,
		"Reader migration must add one FilePath and be idempotent");
	Check(ExecuteWorkflow(DecodeWorkflow(migrated), QDir(folder.path())).sources["old"]->path.endsWith("red_000001.json"), "Migrated Reader loads original file");
	const auto disconnected = Change(legacy, "old", [](auto& node)
		{
			node["settings"] = EncodeWorkflowSettings(WorkflowDefaults("Reader"));
		});
	Check(SeparateWorkflowPaths(disconnected) == disconnected, "Saving an unfinished new Reader must not create extra path nodes");
}
} // namespace
int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
#ifdef _MSC_VER
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
	_CrtSetReportHook([](int, char* message, int*) -> int
		{
			std::cerr << message;
			std::_Exit(2);
		});
#endif
	try
	{
		CheckStringPaths();
		CheckExpressionCatalog();
		CheckLayerExpressions();
		CheckDynamicExtract();
		CheckSettingValues();
		QFile file(QString::fromLocal8Bit(argv[1]));
		Check(file.open(QIODevice::ReadOnly), "Open example workflow");
		auto doc = ReadYaml(file.readAll());
		auto legacy = ReadYaml("pageLayer: 1\nvariables:\n  id: 2\n  energyCut:\n    expression: '1'\n");
		auto saved = WriteYaml(legacy);
		Check(saved.contains("\"PageLayer\"") && saved.contains("\"Variables\"") && saved.contains("\"Expression\"") &&
				saved.contains("\"energyCut\"") && saved.contains("\"id\"") && ReadYaml(saved) == legacy,
			"PascalCase YAML or identifier preservation");
		Check(ReadYaml(WriteYaml(doc)) == doc, "Workflow YAML round trip");
		const auto base = QFileInfo(file).absoluteDir();
		QFile event_example(base.filePath("event_paths.yaml"));
		Check(event_example.open(QIODevice::ReadOnly), "Open event path example");
		auto events = ReadYaml(event_example.readAll());
		for (int event : { 101, 102 })
		{
			events = Change(events, "event_paths", [&](auto& node)
				{
					auto settings = node["settings"].toObject();
					settings["parameters"] = QJsonObject{ { "event", event } };
					node["settings"] = settings;
				});
			const auto displayed = ExecuteWorkflow(DecodeWorkflow(events), base);
			Check(displayed.drawings.size() == 3, "Event path example must create three drawings");
			for (const auto& draw : displayed.drawings)
				Check(RenderPlan(draw.source, draw.spec).Rows(0).size() == 2 && draw.source->path.contains(QString::number(event)),
					"Event sample must load and map the selected files");
		}
		QTemporaryDir plugins;
		auto library = ResolveFileReader(DiscoverFileReaders(), "IVEFixture").library;
		auto standalone = plugins.filePath(QFileInfo(library).fileName());
		Check(QFile::copy(library, standalone), "Copy standalone reader DLL without manifest");
		auto custom = Change(doc, "hits", [&](auto& node)
			{
				auto settings = node["settings"].toObject();
				settings["reader"] = QFileInfo(standalone).fileName();
				settings["path"] = base.absoluteFilePath(settings["path"].toString());
				node["settings"] = settings;
			});
		auto loaded = ExecuteWorkflow(DecodeWorkflow(custom), QDir(plugins.path()), "hits").sources.value("hits");
		Check(loaded && loaded->tree.GetSize() > 0, "Read from a workflow-relative DLL without a manifest");
		Check(ReadYaml(WriteYaml(doc)) == doc, "Workflow YAML round trip");
		auto preview = AnalyzeWorkflow(DecodeWorkflow(doc), base, "corrected_hits");
		Check(preview.preview.contains("event_id") && preview.preview.contains("charge"), "Extract schema");
		auto result = ExecuteWorkflow(DecodeWorkflow(doc), base);
		Check(result.origins["corrected_hits"].keys() == QStringList{ "alignment", "channels", "hits" }, "Extract preserves all upstream inputs across Join");
		Check(result.origins["event_display"].keys() == QStringList{ "alignment", "channels", "hits" }, "Scene combines input provenance");
		Check(result.routes["event_display"].contains("geometry_join") && result.routes["event_display"].contains("corrected_hits"), "Scene retains the processing route");
		auto two_ranks = Change(doc, "geometry_join", [](auto& node)
			{
				node["inputs"] = QJsonArray{ "hits", "channels" };
				auto settings = node["settings"].toObject();
				settings["rules"] = QJsonArray{ settings["rules"].toArray().first().toObject() };
				node["settings"] = settings;
			});
		two_ranks = Change(two_ranks, "corrected_hits", [](auto& node)
			{
				auto settings = node["settings"].toObject();
				auto columns = settings["columns"].toArray();
				columns[1] = QJsonObject{ { "name", "x" }, { "expression", "r0:points_x + r1:points_x" } };
				settings["columns"] = columns;
				node["settings"] = settings;
			});
		CheckRows(ExecuteWorkflow(DecodeWorkflow(two_ranks), base), { 11.5, 20.5 });
		CheckRows(result, { 14.5, 18.5 });
		auto definitions = Change(doc, "corrected_hits", [](auto& node)
			{
				auto settings = node["settings"].toObject();
				settings["variables"] = QJsonObject{ { "gain", 2 }, { "shift", QJsonObject{ { "parameters", QJsonArray{ "value" } }, { "expression", "${value} * ${gain} + 1" } } } };
				auto columns = settings["columns"].toArray();
				auto column = columns[1].toObject();
				column["expression"] = "@shift(" + column["expression"].toString() + ")";
				columns[1] = column;
				settings["columns"] = columns;
				node["settings"] = settings;
			});
		CheckRows(ExecuteWorkflow(DecodeWorkflow(definitions), base), { 30., 38. });
		Check(AnalyzeWorkflow(DecodeWorkflow(definitions), base, "corrected_hits").preview.contains("x"), "Extract definitions work in schema preview");
		Check(ReadYaml(WriteYaml(definitions)) == definitions, "Extract definitions survive YAML round trip");
		for (const auto& expression : { QString("${missing}"), QString("${gain}") })
		{
			auto invalid_definitions = Change(definitions, "corrected_hits", [&](auto& node)
				{
					auto settings = node["settings"].toObject();
					auto vars = settings["variables"].toObject();
					vars["gain"] = expression;
					settings["variables"] = vars;
					node["settings"] = settings;
				});
			bool rejected = false;
			try
			{
				AnalyzeWorkflow(DecodeWorkflow(invalid_definitions), base, "corrected_hits");
			}
			catch (const adapt::Exception&)
			{
				rejected = true;
			}
			Check(rejected, "Undefined or recursive Extract definitions must be rejected");
		}
		const int old_granularity = GetGranularity();
		SetGranularity(17);
		auto fine = Change(doc, "corrected_hits", [](auto& node)
			{
				auto settings = node["settings"].toObject();
				settings["granularity"] = 1;
				node["settings"] = settings;
			});
		Check(ReadYaml(WriteYaml(fine)) == fine && WriteYaml(fine).contains("Granularity"), "Granularity YAML round trip");
		CheckRows(ExecuteWorkflow(DecodeWorkflow(fine), base), { 14.5, 18.5 });
		Check(GetGranularity() == 17, "Extract restores inherited granularity");
		for (const QJsonValue invalid : { QJsonValue(0), QJsonValue(-1), QJsonValue(1.5), QJsonValue("1") })
		{
			auto bad = Change(fine, "corrected_hits", [&](auto& node)
				{
					auto settings = node["settings"].toObject();
					settings["granularity"] = invalid;
					node["settings"] = settings;
				});
			bool failed = false;
			try
			{
				ExecuteWorkflow(DecodeWorkflow(bad), base);
			}
			catch (const std::exception&)
			{
				failed = true;
			}
			catch (const adapt::Exception&)
			{
				failed = true;
			}
			Check(failed && GetGranularity() == 17, "Invalid granularity does not leak global changes");
		}
		SetGranularity(old_granularity);
		QTemporaryDir folder;
		Check(folder.isValid(), "Temporary directory");
		auto path = folder.filePath("selected.json");
		result.exports.first()->Save(path);
		Check(DataSource::Load(path, {}, "IVEFixture")->tree.GetSize(1) == 2, "Saved extract");
		auto preset = Change(doc, "charge_cut", [](auto& node)
			{
				auto settings = node["settings"].toObject();
				auto choice = settings["presets"].toArray().at(1).toObject();
				settings["expression"] = choice["expression"];
				settings["parameters"] = choice["parameters"];
				node["settings"] = settings;
			});
		CheckRows(ExecuteWorkflow(DecodeWorkflow(preset), base), { 14.5 });
		auto none = Change(doc, "charge_cut", [](auto& node)
			{
				auto settings = node["settings"].toObject();
				settings["expression"] = "r0:points_charge > 100";
				node["settings"] = settings;
			});
		CheckRows(ExecuteWorkflow(DecodeWorkflow(none), base), {});
		auto aggregate = Change(doc, "corrected_hits", [](auto& node)
			{
				node["inputs"] = QJsonArray{ "hits" };
				node["settings"] = QJsonObject{ { "columns", QJsonArray{ QJsonObject{ { "name", "event_id" }, { "expression", "events_event_id" } }, QJsonObject{ { "name", "total_charge" }, { "expression", "sum(points_charge)" } }, QJsonObject{ { "name", "x" }, { "expression", "points_x" } } } } };
			});
		auto grouped = ExecuteWorkflow(DecodeWorkflow(aggregate), base).drawings.front().source;
		auto total = grouped->tree.GetPlaceholder("total_charge");
		Check(total.GetLayer() == 0 && grouped->tree.GetBranch(Bpos{ 0 })[total].i64() == 16, "Aggregate at event layer");
		auto invalid = Change(doc, "geometry_join", [](auto& node)
			{
				node["inputs"] = QJsonArray{ "charge_cut", "channels" };
			});
		bool rejected = false;
		try
		{
			ValidateWorkflow(DecodeWorkflow(invalid), true);
		}
		catch (const adapt::Exception&)
		{
			rejected = true;
		}
		Check(rejected, "Reject range wired into Join");
		auto reader = Change(doc, "hits", [](auto& node)
			{
				node["settings"] = QJsonObject{ { "reader", "IVESeries" }, { "path", "does-not-exist.series" } };
			});
		Check(AnalyzeWorkflow(DecodeWorkflow(reader), base, "hits").preview.contains("series_id"), "Preview without file");
		RenderPlan plan(result.drawings[0].source, result.drawings[0].spec);
		plan.SetEventPages({ plan.PagePosition(1), Bpos(), plan.PagePosition(0) });
		Check(plan.Rows(1).empty() && plan.Build(1).positions.empty(), "Missing event is empty");
		Check(plan.PageIndex(Bpos{ 0, 0 }) == 2 && plan.Rows(0).front()[0] == 1, "Reordered events");
		std::cout << "Workflow checks passed\n";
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
