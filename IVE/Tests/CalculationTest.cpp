#include <QStandardPaths>
#include <IVE/Calculation/Calculation.h>
#include <IVE/Calculation/CalculationSelection.h>
#include <QCoreApplication>
#include <iostream>

using namespace adapt;
using namespace adapt::ive;

namespace
{
void Check(bool value, const char* message)
{
	if (!value)
		throw InvalidArg(message);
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
	throw InvalidArg("Expected the unsupported calculation to be rejected.");
}

std::shared_ptr<DataSource> Tree(const char* parent, const char* child, double base)
{
	auto source = std::make_shared<DataSource>();
	source->name = parent;
	source->tree.SetTopLayer({ { "metadata", FieldType::F64 } });
	source->tree.AddLayer({ { parent, FieldType::F64 } });
	source->tree.AddLayer({ { child, FieldType::F64 } });
	source->tree.VerifyStructure();
	source->tree.GetTopElement()["metadata"].f64() = base;
	source->tree.Push(base);
	source->tree[0].Push(1.);
	source->tree[0].Push(3.);
	source->tree.Push(base + 10.);
	source->tree[1].Push(5.);
	source->tree[1].Push(9.);
	source->SetNativeSchema();
	return source;
}
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		// 型の照合とrankへの並べ替えを分けず、実行時にも同じ規則を使う。
		const CalculationObjectType type_a{ "workflow_a", "draw" }, type_b{ "workflow_b", "draw" }, anchor_type{ {}, {}, true };
		CalculationSelectionRule rule{ { type_a, type_b } };
		Check(MatchCalculationSelection(rule, { type_a, type_b }) == std::vector<size_t>{ 0, 1 }, "Ordered types match");
		Check(!MatchCalculationSelection(rule, { type_b, type_a }), "Ordered types reject reversed selection");
		rule.any_order = true;
		Check(MatchCalculationSelection(rule, { type_b, type_a }) == std::vector<size_t>{ 1, 0 }, "AnyOrder restores recipe order");
		Check(!MatchCalculationSelection(rule, { type_a, type_a }) && !MatchCalculationSelection(rule, { type_a }), "Workflow identity and count both matter");
		Check(!MatchCalculationSelection(rule, { type_a, { "workflow_b", "other_draw" } }), "Draw identity matters");
		rule.objects = { type_a, type_b, type_a };
		rule.anchors = 2;
		Check(MatchCalculationSelection(rule, { anchor_type, type_b, type_a, anchor_type, type_a }) == std::vector<size_t>{ 2, 1, 4, 0, 3 },
			"Repeated types and anchors retain their own selection order");
		Check(!MatchCalculationSelection(rule, { type_a, type_b, type_a, anchor_type }), "Anchor count must match");
		const auto encoded = EncodeCalculationSelection(rule);
		Check(EncodeCalculationSelection(DecodeCalculationSelection(encoded)) == encoded, "Selection conditions round trip");
		rule = { { type_a }, 0, false, true };
		Check(MatchCalculationSelection(rule, { type_a, type_a, type_a }) == std::vector<size_t>{ 0, 1, 2 }, "Repeated type permits variable data counts");
		Check(!MatchCalculationSelection(rule, { type_a, type_b }) && !MatchCalculationSelection(rule, {}), "Repeated type rejects other types and empty selections");
		rule.anchors = 1;
		Check(MatchCalculationSelection(rule, { type_a, anchor_type, type_a }) == std::vector<size_t>{ 0, 2, 1 }, "Variable data counts retain the configured common anchors");
		Check(!MatchCalculationSelection({}, { type_a }), "Unbound presets are manual only");
		Rejects([&] { DecodeCalculationSelection(EncodeCalculationSelection({ { type_a, type_b }, 0, false, true })); });

		auto a = Tree("x", "value", 10.), b = Tree("y", "reading", 100.), c = Tree("z", "signal", 1000.);
		CalculationObject first{ { { a, Bpos{ 1 } } }, {}, {} };
		CalculationObject second{ { { b, Bpos{ 0 } } }, {}, {} };
		CalculationObject third{ { { c, Bpos{ 1 } } }, {}, {} };
		CalculationSettings settings;
		CalculationTextFormat text_format;
		settings.mode = CalculationMode::Combined;
		settings.expressions = { "r0:x+r1:y", "mean(r0:value)", "mean(r1:reading)", "r0:metadata+r1:metadata" };
		text_format.format = "{:.0f}|{:.0f}|{:.0f}|{:.0f}";
		Check(FormatCalculationResult(CalculateObjects({ first, second }, settings), text_format) == "120|7|2|110",
			"Unrelated inputs keep selected parents, descendants and top metadata in CrossJoin");
		settings.expressions = { "r0:value.at(1) + r1:reading.at(0)" };
		text_format.format = "{:.0f}";
		Check(FormatCalculationResult(CalculateObjects({ first, second }, settings), text_format) == "10", "Indexed child access uses each input's selected parent");
		settings.expressions = { "r0:x+r1:y+r2:z" };
		Check(FormatCalculationResult(CalculateObjects({ first, second, third }, settings), text_format) == "1130", "Combined mode evaluates the complete selection once, not pair combinations");

		// 1つのObjectが2入力を参照する場合も、Object番号でなく入力コンテナ順にrankを割り当てる。
		auto multiple = first;
		multiple.inputs.push_back(second.inputs.front());
		Check(FormatCalculationResult(CalculateObjects({ multiple, third }, settings), text_format) == "1130", "An object's complete input group participates in the calculation");
		settings.expressions = { "r1:x-r0:x" };
		auto same_tree = first;
		same_tree.inputs.front().position = Bpos{ 0 };
		Check(FormatCalculationResult(CalculateObjects({ same_tree, first }, settings), text_format) == "10", "Repeated Tree references retain independent positions");
		Check(FormatCalculationResult(CalculateObjects({ first, first }, settings), text_format) == "0", "Equal source and position are still distinct ranks");

		// 連結前のBposに含まれる階層だけを直列化する。下位行を0で推測してはならない。
		auto deep = first;
		deep.inputs.front().position = Bpos{ 1, 1 };
		settings.expressions = { "r0:value+r1:y" };
		Check(FormatCalculationResult(CalculateObjects({ deep, second }, settings), text_format) == "109", "Different selected depths concatenate without dropping a branch index");
		settings.expressions = { "r1:reading" };
		Rejects([&]
			{
				CalculateObjects({ first, second }, settings);
			});

		CalculationObject anchor;
		anchor.anchor = CalculationAnchor{ { 3., 4., 5. }, { 0., 1., 0. }, { 2., 3., 4. }, { .1, .2, .3, .4 } };
		settings.expressions = { "x-@Position0(0)+@Scale0(1)" };
		Check(FormatCalculationResult(CalculateObjects({ anchor, first }, settings), text_format) == "20", "Anchor properties accompany object inputs without taking a rank");
		settings.expressions = { "r1:y-r0:x+@Position0(2)" };
		Check(FormatCalculationResult(CalculateObjects({ first, anchor, second }, settings), text_format) == "85", "Anchor does not shift data rank numbering");
		settings.mode = CalculationMode::ConsecutivePairs;
		settings.expressions = { "r1:x-r0:x+@Position0(0)" };
		Check(FormatCalculationResult(CalculateObjects({ same_tree, anchor, first, same_tree }, settings), text_format) == "13\n-7",
			"Each consecutive data pair receives the shared anchor without treating it as a data object");
		settings.mode = CalculationMode::Rows;
		settings.expressions = { "x-@Position0(0)" };
		Check(FormatCalculationResult(CalculateObjects({ same_tree, anchor, first }, settings), text_format) == "7\n17",
			"Each data object receives the shared anchor");
		settings.mode = CalculationMode::Combined;
		Rejects([&]
			{
				CalculateObjects({ anchor }, settings);
			});

		// Extractの記録したJBposを辿る。自己Joinの同じ元位置をrankごとに残す。
		auto extracted = std::make_shared<DataSource>();
		extracted->tree.SetTopLayer({});
		extracted->tree.AddLayer({ { "origin", FieldType::Jbp } });
		extracted->tree.VerifyStructure();
		extracted->tree.Push(JBpos(Bpos{ 1 }, Bpos{ 1 }));
		extracted->input_sources = { a, a };
		extracted->input_positions = { "origin" };
		extracted->joined_input = true;
		const auto inputs = CalculationInputs(extracted, Bpos{ 0 });
		Check(inputs.size() == 2 && inputs[0].source == a && inputs[1].source == a && inputs[0].position == Bpos{ 1 } && inputs[1].position == Bpos{ 1 },
			"Extract provenance preserves repeated ranks rather than display-oriented deduplication");
		// 表示用の重複除去と、計算用のrank保持は、借用による走査でも区別する。
		Check(extracted->PositionsIn(*a, Bpos{ 0 }) == std::vector<Bpos>{ Bpos{ 1 } } &&
			extracted->OriginalRows(Bpos{ 0 }).size() == 1, "Display provenance deduplicates repeated ranks");
		size_t visited = 0;
		Check(!extracted->VisitPositionsIn(*a, Bpos{ 0 }, [&](const Bpos& row)
			{
				++visited;
				Check(row == Bpos{ 1 }, "Borrowed joined position is the original rank position");
				return false;
			}) && visited == 1, "Position search stops after the first matching rank");
		const auto top_inputs = CalculationInputs(extracted, Bpos{});
		Check(top_inputs.size() == 2 && top_inputs[0].position.GetLayer() == -1 && top_inputs[1].position.GetLayer() == -1,
			"Top-level provenance preserves both ranks without reading row fields");
		std::cout << "Calculation CrossJoin tests passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
