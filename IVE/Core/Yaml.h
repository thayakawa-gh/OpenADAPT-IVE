#ifndef ADAPT_IVE_CORE_YAML_H
#define ADAPT_IVE_CORE_YAML_H

#include <QByteArray>
#include <QJsonObject>

namespace adapt::ive
{
// Qt側の設定モデルとYAMLの境界。データ本体のJSON入出力とは独立させる。
enum class YamlKeys
{
	Document,
	VariableNames,
	ApplicationSettings,
	Literal
};
QJsonObject ReadYaml(const QByteArray& bytes, YamlKeys keys = YamlKeys::Document);
QByteArray WriteYaml(const QJsonObject& object, YamlKeys keys = YamlKeys::Document);
} // namespace adapt::ive

#endif
