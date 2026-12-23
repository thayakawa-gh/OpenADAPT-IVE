#ifndef ADAPT_IVE_WORKFLOW_WORKFLOWDISPLAY_H
#define ADAPT_IVE_WORKFLOW_WORKFLOWDISPLAY_H

#include <IVE/Workflow/Workflow.h>
#include <functional>

namespace adapt::ive
{
struct WorkflowDisplayDrawing
{
	WorkflowDrawing draw;
	std::unique_ptr<RenderPlan> plan;
	RenderResult rendered;
	QStringList event_keys;
	size_t page = 0;
};
struct WorkflowDisplay
{
	WorkflowResult result;
	std::vector<WorkflowDisplayDrawing> drawings;
	PlotResults plots;
};

// データ処理結果から描画を構築する。Widgetや画面の登録状態には依存しない。
WorkflowDisplay PrepareWorkflowDisplay(const WorkflowResult& result, const QMap<QString, QString>& previous_keys = {},
	const std::function<void(const RenderPlan&, size_t)>& before_build = {});
} // namespace adapt::ive
#endif
