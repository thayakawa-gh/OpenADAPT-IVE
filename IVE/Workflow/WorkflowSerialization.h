#ifndef ADAPT_IVE_WORKFLOW_WORKFLOWSERIALIZATION_H
#define ADAPT_IVE_WORKFLOW_WORKFLOWSERIALIZATION_H

#include <IVE/Workflow/WorkflowModel.h>
#include <IVE/Core/Yaml.h>

namespace adapt::ive
{
// ファイルのキー、旧形式の移行、型の検査をこの境界に集約する。
WorkflowDocument DecodeWorkflow(const QJsonObject& object);
QJsonObject EncodeWorkflow(const WorkflowDocument& document);
WorkflowDocument ReadWorkflow(const QByteArray& bytes);
QByteArray WriteWorkflow(const WorkflowDocument& document);
WorkflowSettings DecodeWorkflowSettings(const QString& type, const QJsonObject& object);
QJsonObject EncodeWorkflowSettings(const WorkflowSettings& settings);
DrawingProperties DecodeDrawingProperties(const QJsonObject& object);
QJsonObject EncodeDrawingProperties(const DrawingProperties& properties);
QList<FilterPreset> DecodeFilterPresets(const QJsonArray& presets);
// 旧Reader.Pathを独立したFilePathへ移す処理も、読込境界の一部とする。
QJsonObject SeparateWorkflowPaths(QJsonObject document);
} // namespace adapt::ive
#endif
