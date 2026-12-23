#ifndef ADAPT_IVE_CORE_DATAINSPECTION_H
#define ADAPT_IVE_CORE_DATAINSPECTION_H

#include <IVE/Core/DataSource.h>
#include <QJsonArray>

namespace adapt::ive
{
// Reader検査と画面上のデータ参照で、層・型・行位置と数値の表現を統一する。
QJsonObject ReadDataRow(const DataSource& source, const std::vector<BindexType>& path, const QStringList& fields = {});
QJsonArray DataLayers(const DataSource& source, bool counts, bool samples);
} // namespace adapt::ive
#endif
