#include <IVE/Calculation/CalculationSelection.h>
#include <OpenADAPT/Utility/Exception.h>
#include <QJsonArray>
#include <algorithm>

namespace adapt::ive
{
QJsonObject EncodeCalculationSelection(const CalculationSelectionRule& rule)
{
	QJsonArray objects;
	for (const auto& type : rule.objects)
		objects.append(QJsonObject{ { "workflow", type.workflow }, { "draw", type.drawing } });
	// 外部YAMLのPascalCaseへの変換は共通の直列化境界に任せる。
	return { { "objects", objects }, { "anchors", rule.anchors }, { "anyOrder", rule.any_order }, { "repeatType", rule.repeated_type } };
}

CalculationSelectionRule DecodeCalculationSelection(const QJsonObject& value)
{
	CalculationSelectionRule rule;
	rule.anchors = value["anchors"].toInt();
	rule.any_order = value["anyOrder"].toBool();
	rule.repeated_type = value["repeatType"].toBool();
	for (const auto& entry : value["objects"].toArray())
	{
		const auto object = entry.toObject();
		CalculationObjectType type{ object["workflow"].toString().trimmed(), object["draw"].toString().trimmed() };
		if (type.workflow.isEmpty() || type.drawing.isEmpty())
			throw InvalidArg("Selection conditions require a Workflow ID (or name) and a Draw node ID.");
		rule.objects.push_back(std::move(type));
	}
	if (rule.anchors < 0)
		throw InvalidArg("The number of anchors must not be negative.");
	if (rule.repeated_type && rule.objects.size() != 1)
		throw InvalidArg("Any number of one type requires exactly one data-object type.");
	return rule;
}

std::optional<std::vector<size_t>> MatchCalculationSelection(const CalculationSelectionRule& rule,
	const std::vector<CalculationObjectType>& selected)
{
	// 条件未登録の旧プリセットとAnchorだけの計算は、自動実行候補に含めない。
	if (rule.objects.empty())
		return std::nullopt;
	std::vector<size_t> data, anchors;
	for (size_t i = 0; i < selected.size(); ++i)
		(selected[i].anchor ? anchors : data).push_back(i);
	if (anchors.size() != size_t(rule.anchors) || data.empty())
		return std::nullopt;
	if (rule.repeated_type)
	{
		if (rule.objects.size() != 1 ||
			!std::ranges::all_of(data, [&](size_t i) { return selected[i] == rule.objects.front(); }))
			return std::nullopt;
		data.insert(data.end(), anchors.begin(), anchors.end());
		return data;
	}
	if (data.size() != rule.objects.size())
		return std::nullopt;
	std::vector<size_t> order;
	for (const auto& type : rule.objects)
	{
		// AnyOrderでも同種の最初の未使用Objectを使う。逆順クリックでrankの意味を変えない。
		auto found = rule.any_order ? std::ranges::find_if(data, [&](size_t i) { return selected[i] == type; }) : data.begin();
		if (found == data.end() || selected[*found] != type)
			return std::nullopt;
		order.push_back(*found);
		data.erase(found);
	}
	order.insert(order.end(), anchors.begin(), anchors.end());
	return order;
}
} // namespace adapt::ive
