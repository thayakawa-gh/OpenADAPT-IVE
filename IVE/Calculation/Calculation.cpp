#include <IVE/Calculation/Calculation.h>
#include <OpenADAPT/Parser.h>
#include <vtk_fmt.h>
// clang-format off
#include VTK_FMT(fmt/args.h)
// clang-format on
#include <limits>
#include <span>

namespace adapt::ive
{
namespace
{
// 選択枝の階層で次のTreeを繋ぐ。子孫を値へ置き換えず、階層関数が元Treeを走査できるようにする。
template <class Visit, size_t... Indices>
void VisitJoined(const std::vector<SourcePosition>& inputs, Visit& visit, std::index_sequence<Indices...>)
{
	int depth = -1;
	for (const auto& input : inputs)
		depth += input.position.GetLayer() + 1;
	const auto maximum = depth - inputs.back().position.GetLayer() + inputs.back().source->tree.GetMaxLayer();
	if (maximum > std::numeric_limits<LayerType>::max())
		throw InvalidArg("The combined calculation hierarchy is too deep.");
	auto link = [&](size_t rank)
	{
		return std::tuple<LayerType, LayerType, const DTree&>{ inputs[rank].position.GetLayer(), -1, inputs[rank + 1].source->tree };
	};
	auto arguments = std::tuple_cat(std::tie(inputs.front().source->tree), link(Indices)...);
	auto joined = std::apply([](const auto&... values)
		{
			return Join(values...);
		},
		arguments);
	(joined.template SetCrossJoint<RankType(Indices + 1)>(), ...);
	Bpos position;
	// 各コンテナの選択枝を順に繋ぐ。選択していない子の位置を補わない。
	position.Init(LayerType(depth));
	int layer = 0;
	for (const auto& input : inputs)
		for (int local = 0; local <= input.position.GetLayer(); ++local)
			position[layer++] = input.position[local];
	visit(std::as_const(joined), position);
}

template <size_t Count = 2, class Visit>
void VisitInputs(const std::vector<SourcePosition>& inputs, Visit&& visit)
{
	if (inputs.size() == 1)
		visit(inputs.front().source->tree, inputs.front().position);
	else if (inputs.size() == Count)
		VisitJoined(inputs, visit, std::make_index_sequence<Count - 1>{});
	else if constexpr (Count < IVE_JOIN_INPUTS)
		VisitInputs<Count + 1>(inputs, visit);
	else
		throw InvalidArg("This build supports at most " + std::to_string(IVE_JOIN_INPUTS) + " calculation input ranks.");
}

template <class Value>
ScalarValue ResultValue(const Value& value)
{
	auto convert = [&]<FieldType Type>() -> ScalarValue
	{
		using T = DFieldInfo::TagTypeToValueType<Type>;
		if constexpr (std::is_integral_v<T>)
			return qint64(value.template as<Type>());
		else if constexpr (std::is_floating_point_v<T>)
			return double(value.template as<Type>());
		else if constexpr (std::same_as<T, std::string>)
			return QString::fromStdString(value.template as<Type>());
		else
			return QString::fromStdString(std::format("{}", value));
	};
#define CODE(TYPE) return convert.template operator()<TYPE>();
	ADAPT_SWITCH_FIELD_TYPE(value.GetType(), CODE, throw MismatchType("Unsupported calculation result.");)
#undef CODE
}

// 書式処理は評価環境に依存させない。計算値を保持したまま、最後に表示文字列を作る。
QString FormatRow(const std::vector<ScalarValue>& values, const CalculationTextFormat& settings)
{
	QStringList text;
	fmt::dynamic_format_arg_store<fmt::format_context> arguments;
	for (const auto& value : values)
	{
		text.append(ScalarText(value));
		std::visit([&](const auto& item)
			{
				if constexpr (std::same_as<std::decay_t<decltype(item)>, QString>)
					arguments.push_back(item.toStdString());
				else
					arguments.push_back(item);
			},
			value);
	}
	try
	{
		return settings.format.isEmpty() ? text.join(settings.value_separator)
												 : QString::fromStdString(fmt::vformat(settings.format.toStdString(), arguments));
	}
	catch (const fmt::format_error& error)
	{
		throw InvalidArg(std::string("Row format: ") + error.what());
	}
}
} // namespace

QString FormatCalculationResult(const CalculationResult& result, const CalculationTextFormat& settings, bool each_result)
{
	QString text = settings.prefix;
	const auto count = each_result ? result.typed_values.size() : std::min(size_t(1), result.typed_values.size());
	for (size_t row = 0; row < count; ++row)
	{
		if (row != 0)
			text += settings.delimiter;
		text += FormatRow(result.typed_values[row], settings);
	}
	return text + settings.suffix;
}

int CalculationInputLimit()
{
	return IVE_JOIN_INPUTS;
}

std::vector<SourcePosition> CalculationInputs(std::shared_ptr<const DataSource> source, const Bpos& position)
{
	if (source->input_sources.empty())
		return { { std::move(source), position } };
	std::vector<SourcePosition> result;
	// 各段で結果配列を作らず、一つの出力へ直接追記する。
	// 自己Joinの同一Tree・同一位置も別rankであるため、重複は除去しない。
	auto trace = [&](auto&& self, const auto& input, const Bpos& row) -> bool
	{
		if (input->input_sources.empty())
			result.push_back({ input, row });
		else
			input->VisitInputRows(row, [&](const auto& parent, const Bpos& original)
				{
					return self(self, parent, original);
				});
		return true;
	};
	trace(trace, source, position);
	return result;
}

CalculationResult CalculateObjects(const std::vector<CalculationObject>& objects, const CalculationSettings& settings)
{
	if (settings.expressions.isEmpty())
		throw InvalidArg("Add at least one calculation expression.");
	for (qsizetype i = 0; i < settings.expressions.size(); ++i)
		if (settings.expressions[i].trimmed().isEmpty())
			throw InvalidArg("Expression " + std::to_string(i) + " is empty.");
	CalculationResult result;
	auto evaluate = [&](std::span<const CalculationObject* const> selected)
	{
		std::vector<SourcePosition> inputs;
		ExpressionDefinitions definitions;
		int anchor_index = 0;
		for (const auto* selected_object : selected)
		{
			const auto& object = *selected_object;
			inputs.insert(inputs.end(), object.inputs.begin(), object.inputs.end());
			for (auto it = object.variables.begin(); it != object.variables.end(); ++it)
			{
				if (settings.definitions.contains(it.key()))
					continue;
				if (definitions.contains(it.key()) && definitions[it.key()] != it.value())
					throw InvalidArg("Conflicting object definition: " + it.key().toStdString() + ". Define it explicitly in Calculate.");
				definitions[it.key()] = it.value();
			}
			if (object.anchor)
			{
				// Anchorはrankを消費しない。既存の式定義の参照表でプロパティを公開する。
				auto add = [&](const char* name, const auto& values)
				{
					ExpressionLookup lookup;
					for (size_t i = 0; i < values.size(); ++i)
						lookup.entries.emplace_back(double(i), values[i]);
					lookup.fallback = 0.;
					const auto key = QString::fromLatin1(name) + QString::number(anchor_index);
					if (definitions.contains(key) || settings.definitions.contains(key))
						throw InvalidArg("Reserved anchor definition: " + key.toStdString());
					definitions.insert(key, std::move(lookup));
				};
				add("Position", object.anchor->position);
				add("Orientation", object.anchor->orientation);
				add("Scale", object.anchor->scale);
				add("Color", object.anchor->color);
				++anchor_index;
			}
		}
		if (inputs.empty())
			throw InvalidArg("Anchor-only calculations are not supported. Select a data object as well.");
		definitions.insert(settings.definitions);
		for (const auto& input : inputs)
		{
			if (!input.source || input.position.GetLayer() > input.source->tree.GetMaxLayer())
				throw InvalidArg("Invalid calculation input position.");
			// GetBranchで実際に存在する枝であることも確認し、架空の子位置を補完しない。
			input.source->tree.GetBranch(input.position);
		}
		if (inputs.size() > 1 && inputs.front().position.GetLayer() < 0)
			throw InvalidArg("The first CrossJoin input must select a branch at layer 0 or deeper.");
		VisitInputs(inputs, [&](const auto& container, const Bpos& position)
			{
				std::vector<ScalarValue> values;
				for (const auto& expression : settings.expressions)
				{
					// rNや階層関数を文字列置換せず、連結コンテナのParserへそのまま渡す。
					auto node = Parse(container, ExpandVariables(expression.toStdString(), definitions));
					if (node.GetLayer() > position.GetLayer())
						throw InvalidArg("The expression requires a deeper branch than the selected objects. Use a layer function or select a deeper object.");
					node.Init(container, position);
					values.push_back(ResultValue(node.Evaluate(container, position)));
				}
				result.typed_values.push_back(std::move(values));
			});
	};
	std::vector<const CalculationObject*> data, anchors;
	for (const auto& object : objects)
		(object.anchor ? anchors : data).push_back(&object);
	if (data.empty() && !anchors.empty())
		throw InvalidArg("Anchor-only calculations are not supported. Select a data object as well.");
	// Anchorは各計算に共通の補助情報であり、連続するデータObjectの対に混ぜない。
	std::vector<const CalculationObject*> selected;
	auto evaluate_data = [&](size_t first, size_t count)
	{
		selected.assign(data.begin() + first, data.begin() + first + count);
		selected.insert(selected.end(), anchors.begin(), anchors.end());
		evaluate(selected);
	};
	if (settings.mode == CalculationMode::Combined)
	{
		if (!data.empty())
			evaluate_data(0, data.size());
	}
	else if (settings.mode == CalculationMode::ConsecutivePairs)
		for (size_t i = 1; i < data.size(); ++i)
			evaluate_data(i - 1, 2);
	else
		for (size_t i = 0; i < data.size(); ++i)
			evaluate_data(i, 1);
	return result;
}

CalculationResult CalculateRows(const std::vector<CalculationRow>& rows, const CalculationSettings& settings)
{
	std::vector<CalculationObject> objects;
	for (const auto& row : rows)
		objects.push_back({ { row.input }, row.variables, {} });
	return CalculateObjects(objects, settings);
}
} // namespace adapt::ive
