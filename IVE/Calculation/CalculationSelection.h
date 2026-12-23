#ifndef ADAPT_IVE_CORE_CALCULATIONSELECTION_H
#define ADAPT_IVE_CORE_CALCULATIONSELECTION_H

#include <QJsonObject>
#include <QString>
#include <optional>
#include <vector>

namespace adapt::ive
{
// Objectの種類は描画元で区別し、ファイルパス・実行番号・条件値には依存させない。
struct CalculationObjectType
{
	QString workflow, drawing;
	bool anchor = false;
	bool operator==(const CalculationObjectType&) const = default;
};
struct CalculationSelectionRule
{
	std::vector<CalculationObjectType> objects;
	int anchors = 0;
	bool any_order = false, repeated_type = false;
};

QJsonObject EncodeCalculationSelection(const CalculationSelectionRule& rule);
CalculationSelectionRule DecodeCalculationSelection(const QJsonObject& value);
// 戻り値はプリセットの入力順に並べた選択index。同種Object・Anchor内ではクリック順を保持する。
std::optional<std::vector<size_t>> MatchCalculationSelection(const CalculationSelectionRule& rule,
	const std::vector<CalculationObjectType>& selected);
} // namespace adapt::ive
#endif
