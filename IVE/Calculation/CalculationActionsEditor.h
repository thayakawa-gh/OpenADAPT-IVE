#ifndef ADAPT_IVE_CALCULATIONACTIONSEDITOR_H
#define ADAPT_IVE_CALCULATIONACTIONSEDITOR_H

#include <IVE/Workflow/Workflow.h>
#include <IVE/Calculation/CalculationPreset.h>
#include <functional>
#include <QWidget>
class QTableWidget;

namespace adapt::ive
{
QString CalculationWorkflowKey(const WorkflowDocument& document);

// 文字列出力もアンカー／描画と同じ操作列として保存・実行する。
class CalculationActionsEditor : public QWidget
{
public:
	CalculationActionsEditor(const std::vector<WorkflowDocument>& workflows, std::function<CalculationResult()> calculate, QWidget* parent = nullptr);
	const std::vector<CalculationAction>& Actions() const { return m_actions; }
	void SetActions(std::vector<CalculationAction> actions);

private:
	void Refresh();
	bool Edit(int row);
	std::vector<WorkflowDocument> m_workflows;
	std::vector<CalculationAction> m_actions;
	QTableWidget* m_table;
	std::function<CalculationResult()> m_calculate;
};
} // namespace adapt::ive
#endif
