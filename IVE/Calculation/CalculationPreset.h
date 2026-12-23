#ifndef ADAPT_IVE_CORE_CALCULATIONPRESET_H
#define ADAPT_IVE_CORE_CALCULATIONPRESET_H

#include <IVE/Calculation/Calculation.h>
#include <IVE/Calculation/CalculationSelection.h>

namespace adapt::ive
{
struct CalculationAction
{
	enum class Kind
	{
		Anchor,
		Drawing,
		Text
	};
	Kind kind = Kind::Anchor;
	bool each_result = true;
	QString name = "Calculated anchor", workflow, drawing, filter, preset;
	RenderSpec anchor;
	ExpressionDefinitions parameters;
	CalculationTextFormat text;
	bool to_console = true, to_clipboard = true, to_stdout = false;
};
struct CalculationPreset
{
	QString id, name;
	CalculationSettings settings;
	CalculationSelectionRule selection;
	std::vector<CalculationAction> actions;
};
struct FileCalculation
{
	CalculationPreset preset;
	QString path;
	bool bundled = false;
};
// 前回実行のUI状態。描画やTreeを所有せず、現在の入力と照合できる情報だけを保持する。
struct CalculationInputChoice
{
	CalculationObjectType type;
	QStringList extracts;
	int context = 0;
	QString object;
};
struct CalculationEditorState
{
	CalculationPreset preset;
	std::vector<CalculationInputChoice> inputs;
};
std::optional<std::vector<size_t>> MatchCalculationPreset(const CalculationPreset& preset, const std::vector<CalculationObjectType>& types);
std::optional<CalculationEditorState> LastCalculation();
void SaveLastCalculation(const CalculationEditorState& state);
QJsonArray EncodeCalculationActions(const std::vector<CalculationAction>& actions);
std::vector<CalculationAction> DecodeCalculationActions(const QJsonArray& values);
QJsonObject EncodeCalculationPreset(const CalculationPreset& preset);
CalculationPreset DecodeCalculationPreset(const QJsonObject& value);
std::vector<FileCalculation> FileCalculations(QStringList directories = {});
void WriteCalculationPreset(const CalculationPreset& preset, const QString& path);
QString UserCalculationPath(const QString& id, const QString& name);
void MigrateCalculationPresets();
} // namespace adapt::ive
#endif
