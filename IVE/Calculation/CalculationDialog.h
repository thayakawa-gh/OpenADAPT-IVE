#ifndef ADAPT_IVE_CALCULATIONDIALOG_H
#define ADAPT_IVE_CALCULATIONDIALOG_H

#include <IVE/Calculation/CalculationPreset.h>
#include <IVE/Workflow/WorkflowModel.h>
#include <functional>

class QWidget;
namespace adapt::ive
{

struct CalculationChoice
{
	QString name;
	bool anchor = false;
	int context = 0;
	std::vector<std::shared_ptr<const DataSource>> extracts;
};

struct CalculationDialogInput
{
	std::vector<CalculationChoice> choices;
	std::vector<CalculationObjectType> types;
	ExpressionDefinitions variables;
	std::vector<WorkflowDocument> workflows;
	// 行の対応は選択時の順序で固定する。入力の並べ替えやExtractの切替時だけ実データを取り出す。
	std::function<CalculationObject(size_t, bool, const std::shared_ptr<const DataSource>&)> object;
};

struct CalculationDialogResult
{
	CalculationEditorState state;
	CalculationResult result;
};

// プリセットの直接実行でも同じ選択条件と式を検証する。キャンセル時には出力を反映しない。
std::optional<CalculationDialogResult> RunCalculationDialog(QWidget* parent, CalculationDialogInput input,
	const QString& preset_id, bool execute);

} // namespace adapt::ive
#endif
