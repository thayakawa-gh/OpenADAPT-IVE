#ifndef ADAPT_IVE_CORE_EXPRESSIONCATALOG_H
#define ADAPT_IVE_CORE_EXPRESSIONCATALOG_H

#include <QJsonObject>

namespace adapt::ive
{
// Treeや起動中の画面に依存しない、この版の文字列式で使える組込み関数を返す。
QJsonObject ExpressionCatalog();
} // namespace adapt::ive
#endif
