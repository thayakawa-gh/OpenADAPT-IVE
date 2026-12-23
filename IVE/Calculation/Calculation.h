#ifndef ADAPT_IVE_CORE_CALCULATION_H
#define ADAPT_IVE_CORE_CALCULATION_H

#include <IVE/Core/RenderPipeline.h>

namespace adapt::ive
{
enum class CalculationMode
{
	Rows,
	ConsecutivePairs,
	Combined
};
struct CalculationRow
{
	SourcePosition input;
	ExpressionDefinitions variables;
};
struct CalculationAnchor
{
	std::array<double, 3> position, orientation, scale;
	std::array<double, 4> color;
};
// Objectの境界と、その背後の全rankを保持する。同じTreeの別選択を統合しない。
struct CalculationObject
{
	std::vector<SourcePosition> inputs;
	ExpressionDefinitions variables;
	std::optional<CalculationAnchor> anchor;
};
struct CalculationSettings
{
	QStringList expressions;
	CalculationMode mode = CalculationMode::Rows;
	ExpressionDefinitions definitions;
};
// 書式は計算条件から分離する。同じ型付き結果を複数の出力actionで使える。
struct CalculationTextFormat
{
	// delimiterは整形済みの結果行同士を区切る。値同士の区切りは書式省略時だけ使う。
	QString format, delimiter = "\n", value_separator = "\t", prefix, suffix;
};
struct CalculationResult
{
	std::vector<std::vector<ScalarValue>> typed_values;
};

// 行位置の来歴解決は呼出側で行う。ここでは指定されたTreeと行だけを評価する。
CalculationResult CalculateRows(const std::vector<CalculationRow>& rows, const CalculationSettings& settings);
CalculationResult CalculateObjects(const std::vector<CalculationObject>& objects, const CalculationSettings& settings);
QString FormatCalculationResult(const CalculationResult& result, const CalculationTextFormat& settings, bool each_result = true);
std::vector<SourcePosition> CalculationInputs(std::shared_ptr<const DataSource> source, const Bpos& position);
int CalculationInputLimit();
} // namespace adapt::ive

#endif
