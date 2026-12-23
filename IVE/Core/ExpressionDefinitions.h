#ifndef ADAPT_IVE_CORE_EXPRESSIONDEFINITIONS_H
#define ADAPT_IVE_CORE_EXPRESSIONDEFINITIONS_H

#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <variant>
#include <vector>

namespace adapt::ive
{
// 名前は利用者が定義するが、値の種類と関数・表の構造はコード上で固定する。
using ScalarValue = std::variant<QString, qint64, double, bool>;
struct ExpressionFunction
{
	QStringList parameters;
	ScalarValue expression = QString{};
	bool operator==(const ExpressionFunction&) const = default;
};
struct ExpressionLookup
{
	std::vector<std::pair<double, ScalarValue>> entries;
	ScalarValue fallback = QString{};
	bool operator==(const ExpressionLookup&) const = default;
};
using ExpressionDefinition = std::variant<ScalarValue, ExpressionFunction, ExpressionLookup>;
using ExpressionDefinitions = QMap<QString, ExpressionDefinition>;
using ScalarParameters = QMap<QString, ScalarValue>;

QString ScalarText(const ScalarValue& value);
// 表示文字列とは分け、Parserが解釈する数値型を保った式を作る。QStringは式として渡す。
QString ScalarExpression(const ScalarValue& value);
ScalarValue ParseScalarText(const QString& text, const ScalarValue& previous);
// 保存形式との境界だけで使う変換。評価処理にはJSONを渡さない。
ScalarValue DecodeScalar(const QJsonValue& value);
QJsonValue EncodeScalar(const ScalarValue& value);
ExpressionDefinitions DecodeDefinitions(const QJsonObject& object);
QJsonObject EncodeDefinitions(const ExpressionDefinitions& definitions);
std::string ExpandVariables(const std::string& expression, const ExpressionDefinitions& variables);
} // namespace adapt::ive
#endif
