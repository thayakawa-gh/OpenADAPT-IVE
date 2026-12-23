#ifndef ADAPT_IVE_CALCULATIONAPI_H
#define ADAPT_IVE_CALCULATIONAPI_H

#include <QJsonObject>
#include <memory>
#include <vector>

namespace adapt::ive
{
struct DataSource;
std::vector<std::shared_ptr<const DataSource>> CalculationExtracts(const std::shared_ptr<const DataSource>& source);
// 選択や実データに依存しない構造だけを、ウィンドウのないプロセスでも検証する。
QJsonObject CheckCalculationRequest(const QJsonObject& request);
} // namespace adapt::ive
#endif
