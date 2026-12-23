#include <IVE/Commands/CalculationApi.h>
#include <IVE/Application/MainWindow.h>
#include <IVE/Calculation/CalculationPreset.h>
#include <IVE/Core/Yaml.h>
#include <QJsonArray>
#include <QTreeWidget>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace adapt::ive
{
namespace
{
CalculationPreset RequestCalculation(const QJsonObject& request)
{
	const auto text = request.value("calculation_yaml").toString();
	if (text.trimmed().isEmpty())
		throw InvalidArg("Provide a complete calculation in calculation_yaml.");
	auto value = ReadYaml(text.toUtf8());
	// 旧プリセットの暗黙の文字列出力でクリップボードを変更しない。新規の定義は出力なしを既定とする。
	if (!value.contains("actions") && !value.contains("format"))
		value["actions"] = QJsonArray{};
	if ((value.contains("actions") && !value.value("actions").isArray()) ||
		(value.contains("selection") && !value.value("selection").isObject()) ||
		(value.contains("definitions") && !value.value("definitions").isObject()))
		throw InvalidArg("Actions must be an array. Selection and Definitions must be mappings.");
	const auto preset = DecodeCalculationPreset(value);
	// 不正な条件表を「条件なし」として実行してしまわないよう、選択順の決定前に検出する。
	const auto selection = value.value("selection").toObject();
	if ((selection.contains("objects") && !selection.value("objects").isArray()) ||
		(selection.contains("anchors") && selection.value("anchors").toInt(-1) < 0) ||
		(selection.contains("anyOrder") && !selection.value("anyOrder").isBool()) ||
		(selection.contains("repeatType") && !selection.value("repeatType").isBool()))
		throw InvalidArg("Expected an Objects list, a nonnegative Anchors count and boolean AnyOrder and RepeatType.");
	if (preset.selection.repeated_type && preset.settings.mode == CalculationMode::Combined)
		throw InvalidArg("RepeatType cannot be used in Combined mode.");
	return preset;
}

QJsonObject Summary(const CalculationPreset& preset)
{
	// 旧形式のFormatや出力先の省略も解決した後で、実行時の上書きの有無を伝える。
	const bool clipboard = std::ranges::any_of(preset.actions, [](const CalculationAction& action)
		{
			return action.kind == CalculationAction::Kind::Text && action.to_clipboard;
		});
	return { { "name", preset.name }, { "mode", int(preset.settings.mode) },
		{ "expressions", QJsonArray::fromStringList(preset.settings.expressions) },
		{ "action_count", qint64(preset.actions.size()) }, { "writes_clipboard_on_run", clipboard } };
}
} // namespace

QJsonObject CheckCalculationRequest(const QJsonObject& request)
{
	const auto preset = RequestCalculation(request);
	auto reply = Summary(preset);
	reply["valid"] = true;
	reply["scope"] = "structure";
	reply["input_limit"] = CalculationInputLimit();
	return reply;
}

QJsonObject MainWindow::EvaluateCalculation(const QJsonObject& request, CalculationEditorState& state, CalculationResult& result) const
{
	state.preset = RequestCalculation(request);
	const auto& preset = state.preset;
	if (m_selected.empty())
		throw InvalidArg("Select one or more rows before calculating.");
	const auto offset = request.contains("offset") ? request.value("offset").toInteger(-1) : 0;
	const auto limit = request.contains("limit") ? request.value("limit").toInteger(-1) : 20;
	if (limit < 1 || limit > 100 || offset < 0)
		throw InvalidArg("Use a nonnegative offset and a limit between 1 and 100.");
	const auto contexts = request.value("extract_ids").toArray();
	if (request.contains("extract_ids") && (!request.value("extract_ids").isArray() || size_t(contexts.size()) != m_selected.size()))
		throw InvalidArg("Provide one Extract data_id or null for each selected object, in selection order.");

	// GUIのSelection conditionsと同じ規則で入力順を決定する。条件未登録なら手動実行と同じ選択順。
	std::vector<size_t> order(m_selected.size());
	std::iota(order.begin(), order.end(), size_t(0));
	if (!preset.selection.objects.empty())
	{
		const auto matched = CalculationPresetOrder(preset);
		if (!matched)
			throw InvalidArg("The selection does not match the calculation's Selection conditions.");
		order = *matched;
	}
	const auto types = SelectedCalculationTypes();
	std::vector<CalculationObject> objects;
	objects.reserve(order.size());
	for (const auto index : order)
	{
		const auto& selection = m_selected[index];
		const auto& plan = *selection.actor_state->plan;
		CalculationInputChoice choice;
		choice.type = types[index];
		for (const auto& [item, actor_state] : m_actor_states)
			if (actor_state.get() == selection.actor_state)
			{
				choice.object = SourceItem(item)->text(0) + " / " + item->text(0) + " — " + PositionText(selection.position);
				break;
			}
		// Extractは現在の描画から辿れるものだけを許可する。既定の元入力はJoinのrank順を維持する。
		std::shared_ptr<const DataSource> extract;
		const auto context = contexts.isEmpty() ? QJsonValue(QJsonValue::Null) : contexts.at(qsizetype(index));
		for (const auto& source : CalculationExtracts(plan.SharedSource()))
		{
			choice.extracts.append(source->name);
			if (!choice.type.anchor && context.toString() == source->data_id)
			{
				extract = source;
				choice.context = int(choice.extracts.size());
			}
		}
		if (!context.isNull() && !extract)
			throw InvalidArg("Unknown Extract data_id for this selected object.");
		objects.push_back(CalculationInput(selection, choice.type.anchor, extract));
		state.inputs.push_back(std::move(choice));
	}
	result = CalculateObjects(objects, preset.settings);
	const auto total = qint64(result.typed_values.size());
	if (!total)
		throw InvalidArg("No results. Consecutive pairs require at least two data objects.");
	if (offset > total)
		throw InvalidArg("Calculation result offset out of range.");

	// 出力actionには全行を渡す。MCPへの応答のみを制限し、プレビューで続きの行を取得できるようにする。
	auto reply = Summary(preset);
	QJsonArray rows;
	const auto end = offset + std::min(limit, total - offset);
	for (auto row = offset; row < end; ++row)
	{
		QJsonArray values;
		for (const auto& value : result.typed_values[size_t(row)])
		{
			if (const auto real = std::get_if<double>(&value); real && !std::isfinite(*real))
				values.append(std::isnan(*real) ? "NaN" : *real < 0 ? "-Infinity"
																	: "Infinity");
			else
				values.append(EncodeScalar(value));
		}
		rows.append(values);
	}
	reply["rows"] = rows;
	reply["total"] = total;
	reply["offset"] = offset;
	if (end < total)
		reply["next_offset"] = end;
	return reply;
}
} // namespace adapt::ive
