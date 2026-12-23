#ifndef ADAPT_IVE_WORKFLOW_WORKFLOWPARAMETERS_H
#define ADAPT_IVE_WORKFLOW_WORKFLOWPARAMETERS_H
#include <IVE/Workflow/Workflow.h>
#include <QSet>

class QWidget;
namespace adapt::ive
{
// ノードの公開指定に従って値だけを編集する。キャンセル時は文書を変更しない。
bool EditWorkflowParameters(QWidget* parent, WorkflowDocument& document, const QDir& base,
	WorkflowOperation operation, const QSet<QString>& scope = {});
WorkflowResult ExecuteWorkflowInteractive(QWidget* parent, const WorkflowDocument& document, const QDir& base,
	WorkflowCache& cache, const WorkflowSources* fixed_inputs = nullptr);
// OpenFileで指定したパスと公開設定を適用する。キャンセル時には結果を公開しない。
std::optional<WorkflowResult> OpenFileWorkflow(QWidget* parent, const FileWorkflow& workflow,
	const QString& path, WorkflowCache& cache, bool draw, bool prompt);
} // namespace adapt::ive
#endif
