#ifndef ADAPT_IVE_WORKFLOW_WORKFLOWAPI_H
#define ADAPT_IVE_WORKFLOW_WORKFLOWAPI_H

#include <QJsonObject>

namespace adapt::ive
{
class MainWindow;

// 仕様と構造検証は画面の起動前にも使える。実行だけを指定されたウィンドウへ転送する。
QJsonObject WorkflowSpecification();
QJsonObject CheckWorkflowRequest(const QJsonObject& request);
QJsonObject RunWorkflowRequest(MainWindow& window, const QJsonObject& request);
} // namespace adapt::ive
#endif
