#include <QStandardPaths>
#include <IVE/Core/Yaml.h>
#include <IVE/Calculation/Calculation.h>
#include <IVE/Core/RenderPipeline.h>
#include <Renderer/Actor/Polygon.h>
#include <Renderer/Actor/Glyph3D.h>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <iostream>
#include <stdexcept>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

using namespace adapt;
using namespace adapt::ive;
void Check(bool condition, const char* message)
{
	if (!condition)
		throw std::runtime_error(message);
}
template <class F>
void Throws(F&& f)
{
	bool threw = false;
	try
	{
		f();
	}
	catch (const adapt::Exception&)
	{
		threw = true;
	}
	catch (const std::exception&)
	{
		threw = true;
	}
	Check(threw, "Expected an exception");
}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
#ifdef _MSC_VER
	_set_error_mode(_OUT_TO_STDERR);
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
	try
	{
		// 整形前に値を文字列化せず、小数・整数・文字列それぞれの書式を検証する。
		auto calculation_source = DataSource::FromJson(R"([{"x":1.25,"y":2.5,"id":9007199254740993,"name":"日本語"},{"x":4.5,"y":5.0,"id":16,"name":"next"}])", "calculation");
		std::vector<CalculationRow> calculation_rows{
			{ { calculation_source, Bpos{ 0 } }, {} }, { { calculation_source, Bpos{ 1 } }, {} }
		};
		CalculationSettings calculation;
		CalculationTextFormat text_format;
		text_format.suffix = "\n";
		calculation.expressions = { "rows_x", "rows_y" };
		text_format.format = "{:>7.4f} {:>7.4f}";
		Check(FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format) == " 1.2500  2.5000\n 4.5000  5.0000\n", "Floating point row format");
		text_format.format = "{{{1:.1f}}} {0:.2f}";
		Check(FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format).startsWith("{2.5} 1.25\n"), "Indexed arguments and escaped braces");
		calculation.expressions = { "rows_id", "rows_name" };
		text_format.format = "{0:d} {1}";
		Check(FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format).startsWith("9007199254740993 日本語\n"), "Integer precision and UTF-8 strings");
		text_format.format = "{0:x}";
		Check(FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format).endsWith("10\n"), "Integer base formatting");
		for (const auto& invalid : { "{", "{5}", "{1:.2f}", "{} {0}" })
		{
			text_format.format = invalid;
			Throws([&] { FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format); });
		}
		text_format.format.clear();
		text_format.value_separator = ",";
		text_format.prefix = "begin\n";
		text_format.suffix = "end";
		Check(FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format) == "begin\n9007199254740993,日本語\n16,nextend", "Unformatted values and surrounding text");
		text_format.prefix.clear();
		text_format.suffix.clear();
		calculation.expressions = { "r1:rows_x-r0:rows_x", "\"r1:rows_x\"" };
		calculation.mode = CalculationMode::ConsecutivePairs;
		text_format.format = "{0:.2f} {1}";
		Check(FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format) == "3.25 r1:rows_x", "Pair references use their own rows and preserve string literals");
		calculation.definitions["delta"] = ScalarValue(QString("r1:rows_x-r0:rows_x"));
		calculation.expressions = { "${delta}" };
		text_format.format = "{:.2f}";
		Check(FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format) == "3.25", "Definitions expand before pair references");
		calculation.mode = CalculationMode::Combined;
		Check(CalculateRows(calculation_rows, calculation).typed_values.size() == 1, "Combined selection evaluation");
		calculation.mode = CalculationMode::Rows;
		Throws([&] { FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format); });
		// 整形済み行にも任意の区切りを使う。JSON配列やYAMLの列を、末尾区切りなしで生成する。
		calculation.expressions = { "rows_x", "rows_y" };
		text_format.format = "{{\"x\":{0:.2f},\"y\":{1:.2f}}}";
		text_format.prefix = "[\n";
		text_format.delimiter = ",\n";
		text_format.suffix = "\n]";
		const auto json_output = FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format);
		Check(QJsonDocument::fromJson(json_output.toUtf8()).array().size() == 2 && !json_output.contains(",\n\n]"), "Custom separator joins formatted JSON rows");
		Check(FormatCalculationResult(CalculateRows({}, calculation), text_format) == "[\n\n]", "Empty output has no stray row separator");
		text_format.prefix = "rows:\n";
		text_format.format = "  - x: {0:.2f}\n    y: {1:.2f}";
		text_format.delimiter = "\n";
		text_format.suffix = "\n";
		Check(ReadYaml(FormatCalculationResult(CalculateRows(calculation_rows, calculation), text_format).toUtf8())["rows"].toArray().size() == 2, "Formatted YAML output");
		// 表の種類指定を表示だけでなく評価にも反映する。指数表記・64bit整数もParserの文法で渡す。
		calculation.definitions = { { "gain", ScalarValue(2.) }, { "enabled", ScalarValue(true) },
			{ "large", ScalarValue(qint64(9007199254740993LL)) }, { "small", ScalarValue(1e-30) },
			{ "minimum", ScalarValue(std::numeric_limits<qint64>::min()) } };
		calculation.expressions = { "${gain}/4", "${enabled}", "${large}", "${small}", "${minimum}" };
		text_format.format.clear();
		const auto defined = CalculateRows(calculation_rows, calculation).typed_values.front();
		Check(std::get<double>(defined[0]) == .5 && std::get<qint64>(defined[1]) == 1 &&
			std::get<qint64>(defined[2]) == qint64(9007199254740993LL) && std::get<double>(defined[3]) == 1e-30 &&
			std::get<qint64>(defined[4]) == std::numeric_limits<qint64>::min(), "Typed definitions preserve arithmetic and numeric limits");
		calculation.definitions["constant"] = ExpressionFunction{ {}, 2. };
		calculation.definitions["weights"] = ExpressionLookup{ { { 0., 4. } }, 1. };
		const auto saved_definitions = ReadYaml(WriteYaml(QJsonObject{ { "definitions", EncodeDefinitions(calculation.definitions) } }));
		Check(DecodeDefinitions(saved_definitions["definitions"].toObject()) == calculation.definitions,
			"Definition serialization preserves integral real constants in values, functions and lookup tables");

		// 型を推測するYAML境界で、描画式と設定値が変化しないことを検証する。
		const auto yaml = ReadYaml(R"(
# Comments and ordinary block/flow YAML are accepted.
version: 1
enabled: true
empty: null
quoted: "true"
expression: '1'
leadingZero: "001"
unicode: "日本語"
array: [1, -2.5, false, "null", {}, []]
block: |
  x + y
  z
nested:
  value: 2e-3
large: 9007199254740993
)");
		Check(yaml["enabled"].toBool() && yaml["empty"].isNull(), "YAML boolean and null types");
		Check(yaml["expression"].isString() && yaml["quoted"].toString() == "true", "YAML quoted strings");
		Check(yaml["nested"].toObject()["value"].toDouble() == .002, "YAML exponent");
		Check(ReadYaml(WriteYaml(yaml)) == yaml, "YAML settings round trip including Unicode and int64");
		Check(ReadYaml(QJsonDocument(yaml).toJson()) == yaml, "Legacy JSON configuration import");
		Check(ReadYaml("---\na: 1\n...\n")["a"].toInt() == 1, "YAML document markers");
		Check(ReadYaml(WriteYaml({})).isEmpty(), "Empty settings map");
		for (const auto* invalid : { "a: [", "a: 1\na: 2", "- a\n- b", "a: .inf", "a: 1e999",
				 "a: &ref 1\nb: *ref", "a: !!str 1", "---\na: 1\n---\nb: 2", "" })
			Throws([&]
				{
					ReadYaml(invalid);
				});
		const QByteArray json = R"({"run":7,"events":[
            {"id":10,"hits":[{"x":1,"y":2,"z":3},{"x":4,"y":5,"z":6}]},
            {"id":11,"hits":[]},
            {"id":12,"hits":[{"x":7,"y":8,"z":9}]}]})";
		auto source = DataSource::FromJson(json, "test");
		Check(source->tree.GetMaxLayer() == 1, "Hierarchy was lost");
		auto spec = RenderSpec{};
		Check(spec.layer == 0 && spec.position[0] == "0", "No field-name inference in drawing defaults");
		spec.layer = 1;
		spec.position = { "hits_x", "hits_y", "hits_z" };
		spec.filter = "hits_x >= 4";
		spec.shape = Shape::Line;
		RenderPlan plan(source, spec);
		Check(plan.FindNext("1", {}) == Bpos{ 0, 1 }, "Find next applies drawing filter");
		Check(plan.FindNext("1", {}, Bpos{ 0, 1 }) == Bpos{ 2, 0 }, "Find next resumes after previous branch and empty parents");
		Check(!plan.FindNext("1", {}, Bpos{ 2, 0 }), "Find next reports end without silently wrapping");
		Check(plan.FindNext("1", { PositionText(Bpos{ 0, 1 }) }) == Bpos{ 2, 0 }, "Find next respects removed rows");
		Check(!plan.FindNext("hits_x > 100", {}), "Find next no match");
		Check(plan.FindNext("hits_x < 7", {}) == Bpos{ 0, 1 }, "Find combines drawing and search conditions");
		Check(plan.FindNext("1", {}, Bpos{ 0, 1 }, 0) == Bpos{ 2, 0 }, "Find next advances at a parent layer past empty parents");
		auto unfiltered_spec = spec;
		unfiltered_spec.filter = "1";
		RenderPlan unfiltered_plan(source, unfiltered_spec);
		Check(unfiltered_plan.FindNext("1", {}, Bpos{ 0, 0 }, 0) == Bpos{ 2, 0 }, "Layer advance skips the remaining siblings");
		// 後退は履歴を前提とせず、空の親、非表示の行、同じ親の兄弟を移動条件に応じて読み飛ばす。
		Check(plan.FindRows(*source, "1", {}, FindMode::Previous) == std::vector<Bpos>{ Bpos{ 2, 0 } },
			"Previous starts at the last match");
		Check(plan.FindRows(*source, "1", { PositionText(Bpos{ 2, 0 }) }, FindMode::Previous) == std::vector<Bpos>{ Bpos{ 0, 1 } },
			"Previous skips exclusions and empty parents");
		Check(plan.FindRows(*source, "1", {}, FindMode::Previous, Bpos{ 0, 1 }).empty(), "Previous stops at the drawing filter");
		Check(unfiltered_plan.FindRows(*source, "1", {}, FindMode::Previous, Bpos{ 0, 1 }) == std::vector<Bpos>{ Bpos{ 0, 0 } } &&
				unfiltered_plan.FindRows(*source, "1", {}, FindMode::Previous, Bpos{ 0, 1 }, 0).empty(),
			"Previous distinguishes row and parent movement");
		Check(unfiltered_plan.FindRows(*source, "1", {}, FindMode::Previous, Bpos{ 2, 0 }, 0) == std::vector<Bpos>{ Bpos{ 0, 1 } },
			"Previous visits the last child of the preceding nonempty parent");
		auto result = plan.Build();
		Check(result.positions.size() == 2, "Filter count");
		Check(result.positions[0] == Bpos{ 0, 1 }, "First selected branch");
		Check(result.positions[1] == Bpos{ 2, 0 }, "Second selected branch");
		Check(result.Actor()->GetCenter(0)[0] == 2, "Expression coordinates");
		Check(FieldText(source->tree, result.positions[0], -1, 0) == "7", "Top field");
		Check(FieldText(source->tree, result.positions[0], 0, 0) == "10", "Parent field");
		spec.page_layer = 0;
		RenderPlan pages(source, spec);
		Check(pages.PageCount() == 2, "Empty pages are omitted");
		Check(pages.EntryCounts() == std::vector<size_t>{ 2, 2 }, "Counts cover filtered ancestors and all pages");
		Check(plan.PageRowCount(0) == 2 && pages.PageRowCount(0) == 1 && pages.PageRowCount(1) == 1,
			"Drawing confirmation uses indexed counts for whole data and compacted pages");
		Check(pages.Build(0).positions.size() == 1, "Page 0 filtering");
		Check(pages.Build(1).positions.at(0) == Bpos{ 2, 0 }, "Compacted page preserves source identity");
		Check(pages.PagePosition(1) == Bpos{ 2 } && pages.PageIndex(Bpos{ 2, 0 }) == 1,
			"Page lookup uses source positions");
		Check(plan.Rows() == result.positions, "Row enumeration matches rendering");
		Check(pages.Rows(1) == std::vector<Bpos>{ Bpos{ 2, 0 } }, "Search compacted page");
		Check(pages.Rows({}, {}, "1", Bpos{ 0 }) == std::vector<Bpos>{ Bpos{ 0, 1 } },
			"Related selection is limited to its ancestor branch");
		Check(pages.Rows({}, {}, "1", Bpos{ 1 }).empty(), "Related selection handles an empty branch");
		Check(pages.Rows({}, {}, "1", Bpos{ 2, 0 }) == std::vector<Bpos>{ Bpos{ 2, 0 } },
			"Related selection can target the drawing layer");
		Check(pages.Rows({}, {}, "events_id == 12") == std::vector<Bpos>{ Bpos{ 2, 0 } },
			"Search across pages and ancestors");
		QSet<QString> excluded{ PositionText(Bpos{ 0, 1 }) };
		pages.UpdateIndex(excluded);
		Check(pages.PageCount() == 1 && pages.Build(0, excluded).positions == std::vector<Bpos>{ Bpos{ 2, 0 } },
			"Deleting the last row removes its page");
		Check(pages.EntryCounts() == std::vector<size_t>{ 2, 1 }, "Removal retains extracted ancestors like legacy ExtractClct");
		Check(pages.PageRowCount(0) == 1, "Indexed page count follows exclusions");
		Check(pages.Rows({}, excluded) == std::vector<Bpos>{ Bpos{ 2, 0 } }, "Persistent exclusions in export/search");
		Check(pages.Rows({}, excluded, "1", Bpos{ 0 }).empty(), "Related selection respects exclusions");
		pages.UpdateIndex({ PositionText(Bpos{ 0, 1 }), PositionText(Bpos{ 2, 0 }) });
		Check(pages.PageCount() == 0 && pages.Build().positions.empty(), "Removing all pages yields an empty drawing");
		pages.UpdateIndex({});
		Check(pages.PageCount() == 2 && pages.EntryCounts() == std::vector<size_t>{ 2, 2 }, "Restore page index and counts");
		// 共通ページの並び替えと欠測でも、元Treeのページ番号と取り違えない。
		auto aligned_pages = pages;
		aligned_pages.SetEventPages({ Bpos{ 2 }, Bpos{}, Bpos{ 0 } });
		aligned_pages.UpdateIndex(excluded);
		Check(aligned_pages.PageRowCount(0) == 1 && aligned_pages.PageRowCount(1) == 0 &&
			aligned_pages.PageRowCount(2) == 0, "Common page counts handle missing and removed rows");
		for (const auto* filter : { "1", "events_id == 12", "hits_x > 5", "0" })
		{
			auto filtered_spec = spec;
			filtered_spec.filter = filter;
			RenderPlan filtered(source, filtered_spec);
			const size_t expected = std::string(filter) == "1" ? 2 : std::string(filter) == "0" ? 0 : 1;
			Check(filtered.PageCount() == expected, "Page index respects constant, parent and child conditions");
			if (expected == 1)
				Check(filtered.PagePosition(0) == Bpos{ 2 }, "Filtered-out parents are omitted from page numbering");
			if (expected == 0)
				Check(filtered.Build().positions.empty(), "A false filter builds an empty actor without a page");
		}
		auto extracted = DataSource::FromJson(source->ExtractJson({ Bpos{ 0, 1 }, Bpos{ 2, 0 } }), "extracted");
		// ページ層の上下にも空の枝がある3層データで、集計とページ番号を検証する。
		auto deep_source = DataSource::FromJson(R"({"groups":[
			{"id":0,"events":[{"tag":10,"hits":[]},{"tag":11,"hits":[{"x":1,"y":0,"z":0},{"x":9,"y":0,"z":0}]}]},
			{"id":1,"events":[]},{"id":2,"events":[{"tag":12,"hits":[{"x":8,"y":0,"z":0}]}]}]})", "deep");
		auto deep_spec = RenderSpec{};
		deep_spec.layer = 2;
		deep_spec.position = { "hits_x", "hits_y", "hits_z" };
		deep_spec.shape = Shape::Tube;
		deep_spec.page_layer = 1;
		RenderPlan deep(deep_source, deep_spec);
		Check(deep.EntryCounts() == std::vector<size_t>{ 2, 2, 3 } && deep.PageCount() == 2,
			"Bulk counts exclude ancestors without drawing elements at every layer");
		auto deep_page = deep.Build(1);
		Check(deep_page.paged_actor && deep_page.paged_actor->GetCurrentBpos() == Bpos{ 2, 0 } &&
			deep_page.positions == std::vector<Bpos>{ Bpos{ 2, 0, 0 } }, "Native PagedActor and application use the same compacted page");
		deep_spec.filter = "hits_x > 5";
		RenderPlan deep_filtered(deep_source, deep_spec);
		Check(deep_filtered.EntryCounts() == std::vector<size_t>{ 2, 2, 2 }, "Leaf filter counts distinct ancestors");
		QSet<QString> deep_excluded{ PositionText(Bpos{ 0, 1, 1 }), PositionText(Bpos{ 0, 1, 0 }) };
		deep_filtered.UpdateIndex(deep_excluded);
		Check(deep_filtered.EntryCounts() == std::vector<size_t>{ 2, 2, 1 } && deep_filtered.PageCount() == 1 &&
			deep_filtered.Build(0, deep_excluded).positions == std::vector<Bpos>{ Bpos{ 2, 0, 0 } },
			"Exclusions outside the filter do not reduce counts; deleted pages are skipped");
		deep_spec.filter = "events_tag == 12";
		deep_spec.page_layer = 0;
		RenderPlan deep_parent(deep_source, deep_spec);
		Check(deep_parent.EntryCounts() == std::vector<size_t>{ 1, 1, 1 } && deep_parent.PagePosition(0) == Bpos{ 2 },
			"Parent filter at a layer below the page compacts the page index");
		deep_spec.filter = "1";
		deep_spec.sort = { "hits_x" };
		deep_spec.descending = true;
		Check(RenderPlan(deep_source, deep_spec).Build(0).positions == std::vector<Bpos>{ Bpos{ 0, 1, 1 }, Bpos{ 0, 1, 0 } },
			"Sorting within compacted pages preserves source positions");
		Check(extracted->tree.GetSize(0_layer) == 2 && extracted->tree.GetSize(1_layer) == 2,
			"Extraction prunes unrelated ancestors");
		Check(FieldText(extracted->tree, Bpos{ 0, 0 }, 0, 0) == "10", "Extraction keeps ancestor values");
		Check(FieldText(extracted->tree, Bpos{ 0, 0 }, 1, 0) == "4", "Extraction keeps selected values");
		auto parent = DataSource::FromJson(source->ExtractJson({ Bpos{ 0 } }), "parent");
		Check(parent->tree.GetSize(1_layer) == 2, "Selecting a parent keeps descendants");
		auto empty = QJsonDocument::fromJson(source->ExtractJson({}));
		Check(empty.object()["events"].toArray().isEmpty(), "Empty extraction is valid JSON");
		Check(source->tree.GetSize(1_layer) == 3, "Extraction never mutates source");
		auto saved_spec = spec;
		saved_spec.variables = DecodeDefinitions({ { "cut", 4 }, { "nested", "${cut}+1" } });
		saved_spec.filter = "hits_x >= ${cut}";
		saved_spec.description = QString::fromUtf8("条件の再利用");
		saved_spec.properties = { { "Opacity", .4 }, { "Specular", .3 }, { "EdgeVisibility", true } };
		auto round_trip = SpecFromJson(ReadYaml(WriteYaml(SpecToJson(saved_spec))));
		Check(round_trip.variables == saved_spec.variables && round_trip.description == saved_spec.description,
			"Preset round trip");
		auto preset_result = RenderPlan(source, round_trip).Build();
		Check(preset_result.positions.size() == 1, "Preset parameters");
		Check(std::abs(dynamic_cast<renderer::Polygon*>(preset_result.Actor())->GetSpecular() - .3) < .001,
			"Detailed properties applied");
		Check(ExpandVariables("${nested}", saved_spec.variables) == "((4)+1)", "Nested temporary expressions");
		Check(ExpandVariables("\"@sq(2) ${cut}\"", saved_spec.variables) == "\"@sq(2) ${cut}\"",
			"Expression expansion preserves string literals");
		Throws(
			[&]
			{
				ExpandVariables("${a}", DecodeDefinitions({ { "a", "${b}" }, { "b", "${a}" } }));
			});
		auto functions =
			QJsonDocument::fromJson(
				R"({"sq":{"parameters":["a"],"expression":"${a}*${a}"},"lookup":{"keys":[7,1,4],"values":[70,10,40],"default":-1}})")
				.object();
		auto function_spec = spec;
		function_spec.variables = DecodeDefinitions(functions);
		function_spec.filter = "@sq(hits_x)>=16 && @lookup(hits_x)==40";
		Check(RenderPlan(source, function_spec).Rows() == std::vector<Bpos>{ Bpos{ 0, 1 } },
			"User functions and numeric lookup");
		function_spec.filter = "@sq(@sq(hits_x))>=256";
		Check(RenderPlan(source, function_spec).Rows().size() == 2, "Nested function arguments");
		auto sorted = spec;
		sorted.page_layer = -1;
		sorted.filter = "1";
		sorted.sort = { "hits_x" };
		sorted.descending = true;
		sorted.information = { "hits_x", "events_id" };
		sorted.information_format = "x={0}; event={1}";
		RenderPlan sorted_plan(source, sorted);
		auto sorted_rows = sorted_plan.Rows();
		Check(sorted_plan.FindNext("hits_x < 7", { PositionText(Bpos{ 2, 0 }) }, Bpos{ 2, 0 }) == Bpos{ 0, 1 },
			"Sorted search resumes even when the preceding row is excluded");
		Check(!sorted_plan.FindNext("1", {}, Bpos{ 0, 1 }, 0), "Sorted search skips matching siblings in the same parent");
		Check(sorted_plan.FindRows(*source, "1", {}, FindMode::Previous, Bpos{ 0, 0 }) == std::vector<Bpos>{ Bpos{ 0, 1 } } &&
				sorted_plan.FindRows(*source, "1", {}, FindMode::Previous, Bpos{ 0, 0 }, 0) == std::vector<Bpos>{ Bpos{ 2, 0 } },
			"Previous follows the reverse drawing order and skips the current sorted branch");
		auto sorted_actors = sorted_plan.Build();
		if (sorted_rows != sorted_actors.positions)
		{
			for (const auto& p : sorted_rows)
				std::cerr << "sorted row " << PositionText(p).toStdString() << '\n';
			for (const auto& p : sorted_actors.positions)
				std::cerr << "render row " << PositionText(p).toStdString() << '\n';
		}
		Check(sorted_rows == std::vector<Bpos>{ Bpos{ 2, 0 }, Bpos{ 0, 1 }, Bpos{ 0, 0 } } &&
				sorted_rows == sorted_actors.positions,
			"Sorted render identity");
		Check(sorted_plan.Information(Bpos{ 0, 1 }) == "x=4; event=10", "Computed selection information");
		auto sorted_export = DataSource::FromJson(source->ExtractJson(sorted_rows), "sorted");
		Check(FieldText(sorted_export->tree, Bpos{ 0, 0 }, 1, 0) == "7", "Sorted extraction preserves branch order");
		// 複数キーの同値順、任意の置換サイクル、祖先が切り替わる集約式を同時に確認する。
		auto sort_source = DataSource::FromJson(R"({"rows":[
			{"n":3,"s":"b","children":[{"v":7}]},{"n":1,"s":"c","children":[{"v":5}]},
			{"n":2,"s":"a","children":[{"v":1}]},{"n":1,"s":"c","children":[{"v":4}]},
			{"n":3,"s":"a","children":[{"v":8}]},{"n":0,"s":"z","children":[{"v":0}]},
			{"n":2,"s":"a","children":[{"v":3}]}]})", "sort");
		RenderSpec multi_sort;
		multi_sort.shape = Shape::Line;
		multi_sort.position[0] = "rows_n";
		multi_sort.sort = { "rows_n", "rows_s" };
		const std::vector<Bpos> ascending{ Bpos{ 5 }, Bpos{ 1 }, Bpos{ 3 }, Bpos{ 2 }, Bpos{ 6 }, Bpos{ 4 }, Bpos{ 0 } };
		auto mixed_result = RenderPlan(sort_source, multi_sort).Build();
		Check(mixed_result.positions == ascending, "Mixed sort keys keep equal rows stable");
		const auto sort_n = sort_source->tree.GetPlaceholder("rows_n");
		for (size_t i = 0; i < ascending.size(); ++i)
			Check(std::abs(mixed_result.Actor()->GetCenter(i)[0] -
				double(sort_source->tree.GetBranch(ascending[i])[sort_n].i64()) / 2.) < 1e-6,
				"Sorted rendering evaluates geometry at the recorded source row");
		multi_sort.descending = true;
		Check(RenderPlan(sort_source, multi_sort).Rows() == std::vector<Bpos>{ Bpos{ 0 }, Bpos{ 4 }, Bpos{ 2 }, Bpos{ 6 }, Bpos{ 1 }, Bpos{ 3 }, Bpos{ 5 } },
			"Descending mixed keys preserve stable ties");
		multi_sort.descending = false;
		multi_sort.sort = { "sum(children_v)" };
		multi_sort.alpha = "sum(children_v)/10";
		RenderPlan aggregate_sort(sort_source, multi_sort);
		Check(aggregate_sort.Build(0, { PositionText(Bpos{ 1 }) }).positions ==
			std::vector<Bpos>{ Bpos{ 5 }, Bpos{ 2 }, Bpos{ 6 }, Bpos{ 3 }, Bpos{ 0 }, Bpos{ 4 } },
			"Reused aggregate sort and opacity evaluators follow changing parents");
		Check(aggregate_sort.FindNext("sum(children_v) > 4", {}, Bpos{ 3 }) == Bpos{ 1 },
			"Sorted aggregate search reuses its evaluator across rows");
		multi_sort.sort = { "count_if(children_v > rows_n.outer(0))", "rows_n" };
		multi_sort.alpha = "1";
		Check(RenderPlan(sort_source, multi_sort).Rows() ==
			std::vector<Bpos>{ Bpos{ 5 }, Bpos{ 2 }, Bpos{ 1 }, Bpos{ 3 }, Bpos{ 6 }, Bpos{ 0 }, Bpos{ 4 } },
			"Reused sort expressions read outer values from the current row");
		auto precise = DataSource::FromJson(R"([{"n":9007199254740993},{"n":9007199254740992}])", "precise");
		multi_sort.sort = { "rows_n" };
		multi_sort.alpha = "1";
		Check(RenderPlan(precise, multi_sort).Rows() == std::vector<Bpos>{ Bpos{ 1 }, Bpos{ 0 } },
			"Integer sort keys retain precision beyond double's integer range");
		auto rotation = spec;
		rotation.shape = Shape::Cube;
		rotation.filter = "hits_x == 4";
		rotation.scale = { "2", "1", "1" };
		rotation.rotation_mode = renderer::RotationMode::RODRIGUES;
		rotation.direction = { "0", "0", "1.5707963267948966" };
		rotation.alpha = "hits_x/8.0";
		auto rotated = RenderPlan(source, rotation).Build();
		auto xr = rotated.Actor()->GetXrange(), yr = rotated.Actor()->GetYrange();
		Check(std::abs(xr.second - xr.first - 1) < .001 && std::abs(yr.second - yr.first - 2) < .001,
			"Rodrigues rotation geometry");
		std::unique_ptr<renderer::AbstractActor> rotated_pick(rotated.Actor()->GetSingleObject(0));
		auto picked_y = rotated_pick->GetYrange();
		Check(std::abs(picked_y.second - picked_y.first - 2) < .001, "Rodrigues selection clone");
		for (bool gpu : { false, true })
		{
			for (const auto& alpha : { "1", "1.0", "0.5", "hits_x/8.0" })
			{
				auto alpha_spec = rotation;
				alpha_spec.gpu = gpu;
				alpha_spec.alpha = alpha;
				auto alpha_result = RenderPlan(source, alpha_spec).Build();
				auto actor = vtkActor::SafeDownCast(const_cast<vtkProp*>(alpha_result.Actor()->GetActor_const()));
				auto data = vtkPolyData::SafeDownCast(actor->GetMapper()->GetInput());
				auto colors = gpu ? data->GetPointData()->GetArray("colors") : data->GetPointData()->GetScalars();
				const bool opaque = alpha_spec.alpha == "1" || alpha_spec.alpha == "1.0";
				Check(colors && colors->GetNumberOfComponents() == (opaque ? 3 : 4), "RGB/RGBA follows opacity");
				Check(bool(actor->HasTranslucentPolygonalGeometry()) == !opaque, "Opaque glyphs avoid the translucent pass");
				if (!opaque)
					Check(colors->GetComponent(0, 3) == 127, "Per-object alpha is preserved");
			}
		}
		for (auto shape : { Shape::Line, Shape::Tube })
		{
			auto alpha_spec = spec;
			alpha_spec.shape = shape;
			alpha_spec.alpha = "0.5";
			auto alpha_result = RenderPlan(source, alpha_spec).Build();
			std::unique_ptr<renderer::AbstractActor> selected(alpha_result.Actor()->GetSingleObject(0));
			Check(selected != nullptr, "RGBA line/tube selection");
			alpha_result.Actor()->RemoveObject(0);
		}
		auto mesh_source =
			DataSource::FromJson(R"([{"x":0,"y":0,"z":0},{"x":10,"y":0,"z":0},{"x":0,"y":10,"z":0}])", "mesh");
		auto mesh_spec = RenderSpec{};
		mesh_spec.position = { "rows_x", "rows_y", "rows_z" };
		mesh_spec.shape = Shape::Delaunay;
		auto mesh = RenderPlan(mesh_source, mesh_spec).Build();
		double hit[3]{ .2, .2, 0 };
		Check(dynamic_cast<renderer::Polygon*>(mesh.Actor())->PickObjectId(0, hit) == 0,
			"Delaunay picks nearest input vertex");
		std::unique_ptr<renderer::AbstractActor> marker(mesh.Actor()->GetSingleObject(0));
		Check(marker != nullptr, "Delaunay selection marker");
		auto label_spec = spec;
		label_spec.shape = Shape::Label;
		label_spec.label = "hits_x*1.0";
		label_spec.label_format = "x={:.2f}";
		Check(RenderPlan(source, label_spec).Build().positions.size() == 1, "Numeric label formatting");
		QByteArray large = "[";
		for (int i = 0; i < 20000; ++i)
		{
			if (i)
				large += ',';
			large += QString("{\"x\":%1,\"y\":0,\"z\":0}").arg(i).toUtf8();
		}
		large += ']';
		auto large_source = DataSource::FromJson(large, "GPU scale test");
		auto large_spec = RenderSpec{};
		large_spec.position = { "rows_x", "rows_y", "rows_z" };
		large_spec.gpu = true;
		auto large_render = RenderPlan(large_source, large_spec).Build();
		auto glyph = dynamic_cast<renderer::Glyph3D*>(large_render.Actor());
		Check(large_render.positions.size() == 20000 && glyph->GpuInstancingEnabled() && !glyph->CellLocatorIsEnabled(),
			"Large GPU collection avoids CPU cell locator");
		auto gpu_actor = vtkActor::SafeDownCast(const_cast<vtkProp*>(glyph->GetActor_const()));
		auto mapper = vtkGlyph3DMapper::SafeDownCast(gpu_actor->GetMapper());
		Check(mapper && mapper->GetInput()->GetNumberOfPoints() == 20000,
			"GPU input has one point per row, not expanded geometry");
		Throws(
			[&]
			{
				pages.Build(3);
			});
		for (auto shape : { Shape::Sphere, Shape::Cube, Shape::Arrow, Shape::Cylinder, Shape::Plane, Shape::Tube,
				 Shape::Delaunay, Shape::Label })
		{
			spec.shape = shape;
			spec.label = "hits_x";
			auto rendered = RenderPlan(source, spec).Build(0);
			Check(rendered.positions.size() == 1, "Shape branch mapping");
			if (shape != Shape::Delaunay)
				Check(rendered.Actor()->GetCenter(0)[0] == (shape == Shape::Tube ? 2 : 4), "Object focus position");
		}
		QTemporaryDir dir;
		// 多角形・Stripsを含む全セルを調べ、Pickが元の行へ戻ることを検証する。
		auto pick_source = DataSource::FromJson(R"([{"x":0,"y":0,"z":0},{"x":30,"y":0,"z":0},{"x":60,"y":0,"z":0}])",
			"Pick regression");
		for (auto shape : { Shape::Sphere, Shape::Cube, Shape::Arrow, Shape::Cylinder, Shape::Plane, Shape::Tube })
		{
			auto pick_spec = RenderSpec{};
			pick_spec.position = { "rows_x", "rows_y", "rows_z" };
			pick_spec.shape = shape;
			pick_spec.properties["CellLocator"] = true;
			pick_spec.sort = { "rows_x" };
			pick_spec.descending = true;
			pick_spec.end = { "rows_x", "8", "0" };
			if (shape == Shape::Tube)
				pick_spec.end[1] = "if_(rows_x==30,0.0+0.0,8.0+0.0)";
			auto result = RenderPlan(pick_source, pick_spec).Build();
			auto polygon = dynamic_cast<renderer::Polygon*>(result.Actor());
			auto actor = vtkActor::SafeDownCast(const_cast<vtkProp*>(polygon->GetActor_const()));
			auto data = vtkPolyDataMapper::SafeDownCast(actor->GetMapper())->GetInput();
			Check(data->GetNumberOfCells() > 0, "Pick regression geometry exists");
			Check(polygon->GetLocator()->GetDataSet() == data, "Locator uses the mapper's final geometry");
			for (vtkIdType cell = 0; cell < data->GetNumberOfCells(); ++cell)
			{
				double bounds[6];
				data->GetCellBounds(cell, bounds);
				double point[3] = { (bounds[0] + bounds[1]) / 2, (bounds[2] + bounds[3]) / 2,
					(bounds[4] + bounds[5]) / 2 };
				const auto row = polygon->PickObjectId(cell, point);
				Check(row >= 0 && size_t(row) < result.positions.size(), "Picked cell has a valid row");
				Check(result.positions[size_t(row)][0] == BindexType(std::llround(point[0] / 30)),
					"Cell maps to the correct sorted source row");
			}
		}
		Check(dir.isValid(), "Temporary directory");
		auto path = dir.filePath(QString::fromUtf8("階層データ.json"));
		source->Save(path);
		auto restored = DataSource::Load(path, {}, "IVEFixture");
		Check(restored->tree.GetSize(1_layer) == 3, "JSON round trip");
		Check(restored->tree.GetFieldInfosIn(1) == source->tree.GetFieldInfosIn(1),
			"JSON field names round trip");
		auto array = DataSource::FromJson(R"([{"x":1,"y":2,"z":3}])", "array");
		array->Save(path);
		Check(DataSource::Load(path, {}, "IVEFixture")->array_root, "Array root round trip");
		auto boolean = DataSource::FromJson(R"({"flag":true})", "bool");
		boolean->Save(path);
		QFile bool_file(path);
		Check(bool_file.open(QIODevice::ReadOnly), "Read bool export");
		Check(bool_file.readAll().contains("true"), "Boolean JSON round trip");
		bool_file.close();
		Throws(
			[&]
			{
				DataSource::FromJson(R"({"rows":[]})", "empty");
			});
		auto mixed = DataSource::FromJson(R"([{"x":1},{"x":1.5}])", "mixed");
		Check(mixed->tree.GetFieldInfosIn(0)[0].second == FieldType::F64, "Numeric type promotion scans all rows");
		auto reordered = DataSource::FromJson(R"({"events":[{"hits":[{"x":1}],"id":2}]})", "order");
		Check(FieldText(reordered->tree, Bpos{ 0 }, 0, 0) == "2", "Field after nested array");
		for (const auto& condition : { "0", "0.5", "256", "events_id == 12" })
		{
			auto numeric_spec = RenderSpec{};
			numeric_spec.layer = 1;
			numeric_spec.position = { "hits_x", "hits_y", "hits_z" };
			numeric_spec.page_layer = 0;
			numeric_spec.filter = condition;
			auto numeric_plan = RenderPlan(source, numeric_spec);
			const auto expected = std::string(condition) == "0" ? 0u : std::string(condition) == "events_id == 12" ? 1u : 2u;
			Check(numeric_plan.Build(0).positions.size() == expected, "Fixed-layer / numeric filter");
		}
		Throws(
			[&]
			{
				DataSource::FromJson(R"({"a":[{"x":1}],"b":[{"y":2}]})", "siblings");
			});
		Throws(
			[&]
			{
				DataSource::FromJson(R"([{"x":1},{"x":2,"later":3}])", "missing");
			});
		Throws(
			[&]
			{
				DataSource::FromJson(R"({"a":[1,2]})", "scalars");
			});
		Throws(
			[&]
			{
				DataSource::FromJson(R"({"x":null})", "null");
			});
		spec.filter = "no_such_field > 0";
		Throws(
			[&]
			{
				RenderPlan(source, spec);
			});
		Throws(
			[&]
			{
				DataSource::FromJson("{broken", "bad");
			});
		std::cout << "IVE core tests passed\n";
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
