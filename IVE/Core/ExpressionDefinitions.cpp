#include <IVE/Core/ExpressionDefinitions.h>
#include <OpenADAPT/Utility/Exception.h>
#include <QJsonArray>
#include <cmath>
#include <charconv>
#include <limits>

namespace adapt::ive
{
QString ScalarText(const ScalarValue& value)
{
	return std::visit([](const auto& item) -> QString
		{
			using T = std::decay_t<decltype(item)>;
			if constexpr (std::is_same_v<T, QString>)
				return item;
			else if constexpr (std::is_same_v<T, bool>)
				return item ? "true" : "false";
			else if constexpr (std::is_same_v<T, double>)
				return QString::number(item, 'g', 17);
			else
				return QString::number(item);
		}, value);
}
QString ScalarExpression(const ScalarValue& value)
{
	if (const auto boolean = std::get_if<bool>(&value))
		return *boolean ? "1" : "0";
	if (const auto integer = std::get_if<qint64>(&value))
	{
		// 負号は単項演算子なので、最小値だけは正の範囲外リテラルを生成しない。
		if (*integer == std::numeric_limits<qint64>::min())
			return "(-9223372036854775807i64 - 1i64)";
		return QString::number(*integer) + (*integer < INT32_MIN || *integer > INT32_MAX ? "i64" : "");
	}
	if (const auto real = std::get_if<double>(&value))
	{
		if (!std::isfinite(*real))
			throw InvalidArg("Expression constants must be finite.");
		// Parserの数値文法は指数表記を持たない。標準のto_charsで最短の固定小数表現にする。
		// doubleの最大整数部309桁と最小値の小数部324桁を含む表現に十分な容量を確保する。
		char buffer[768];
		const auto converted = std::to_chars(std::begin(buffer), std::end(buffer), *real, std::chars_format::fixed);
		if (converted.ec != std::errc{})
			throw InvalidArg("Cannot represent the numeric expression constant.");
		return QString::fromLatin1(buffer, converted.ptr - buffer) + "f64";
	}
	return std::get<QString>(value);
}

ScalarValue ParseScalarText(const QString& text, const ScalarValue& previous)
{
	if (std::holds_alternative<QString>(previous))
		return text;
	if (std::holds_alternative<bool>(previous))
	{
		if (text == "true" || text == "false")
			return text == "true";
		throw InvalidArg("Enter true or false.");
	}
	bool valid = false;
	// 整数を浮動小数点経由にしない。大きなイベント番号も桁落ちさせず保持する。
	const auto integer = text.toLongLong(&valid);
	if (valid && std::holds_alternative<qint64>(previous))
		return integer;
	const auto number = text.toDouble(&valid);
	if (!valid || !std::isfinite(number))
		throw InvalidArg("Enter a finite numeric parameter value.");
	return number;
}
ScalarValue DecodeScalar(const QJsonValue& value)
{
	if (value.isString())
		return value.toString();
	if (value.isBool())
		return value.toBool();
	if (value.isDouble() && std::isfinite(value.toDouble()))
	{
		const auto integer = value.toInteger();
		if (QJsonValue(integer) == value)
			return integer;
		return value.toDouble();
	}
	throw InvalidArg("Expected a string, boolean or finite number.");
}
QJsonValue EncodeScalar(const ScalarValue& value)
{
	return std::visit([](const auto& item) { return QJsonValue(item); }, value);
}

namespace
{
// JSON/YAMLの数値だけでは2.0と2の区別が失われる。式定義では実数の型を明示する。
// Readerへ渡す一般の値の形式は変えず、この保存境界でだけ型情報を扱う。
QJsonValue EncodeDefinitionScalar(const ScalarValue& value)
{
	if (const auto real = std::get_if<double>(&value))
		return QJsonObject{ { "type", "Real" }, { "value", *real } };
	return EncodeScalar(value);
}

ScalarValue DecodeDefinitionScalar(const QJsonValue& value)
{
	if (!value.isObject())
		return DecodeScalar(value);
	const auto object = value.toObject();
	if (object.size() != 2 || object["type"].toString() != "Real" ||
		!object["value"].isDouble() || !std::isfinite(object["value"].toDouble()))
		throw InvalidArg("Expected a finite Real expression definition.");
	return object["value"].toDouble();
}
} // namespace

ExpressionDefinitions DecodeDefinitions(const QJsonObject& object)
{
	ExpressionDefinitions definitions;
	for (auto it = object.begin(); it != object.end(); ++it)
	{
		if (!it.value().isObject() || it.value().toObject().contains("type"))
		{
			definitions[it.key()] = DecodeDefinitionScalar(it.value());
			continue;
		}
		const auto value = it.value().toObject();
		const QStringList allowed_keys = value.contains("keys") ? QStringList{ "keys", "values", "default" }
			: QStringList{ "parameters", "expression" };
		for (auto member = value.begin(); member != value.end(); ++member)
			if (!allowed_keys.contains(member.key()))
				throw InvalidArg("Unknown expression definition setting: " + member.key().toStdString());
		if (value.contains("keys"))
		{
			if (!value["keys"].isArray() || !value["values"].isArray() || value["keys"].toArray().size() != value["values"].toArray().size())
				throw InvalidArg("Lookup keys and values must be lists of equal length.");
			ExpressionLookup lookup;
			const auto keys = value["keys"].toArray(), values = value["values"].toArray();
			for (qsizetype i = 0; i < keys.size(); ++i)
			{
				if (!keys[i].isDouble() || !std::isfinite(keys[i].toDouble()))
					throw InvalidArg("Lookup keys must be finite numbers.");
				lookup.entries.emplace_back(keys[i].toDouble(), DecodeDefinitionScalar(values[i]));
			}
			lookup.fallback = DecodeDefinitionScalar(value["default"]);
			definitions[it.key()] = std::move(lookup);
		}
		else
		{
			ExpressionFunction function;
			if (value.contains("parameters") && !value["parameters"].isArray())
				throw InvalidArg("Function parameters must be a list of names.");
			for (const auto& parameter : value["parameters"].toArray())
			{
				if (!parameter.isString() || parameter.toString().isEmpty() || function.parameters.contains(parameter.toString()))
					throw InvalidArg("Function parameters require unique, nonempty names.");
				function.parameters.append(parameter.toString());
			}
			function.expression = DecodeDefinitionScalar(value["expression"]);
			definitions[it.key()] = std::move(function);
		}
	}
	return definitions;
}
QJsonObject EncodeDefinitions(const ExpressionDefinitions& definitions)
{
	QJsonObject object;
	for (auto it = definitions.begin(); it != definitions.end(); ++it)
		object[it.key()] = std::visit([](const auto& value) -> QJsonValue
			{
				using T = std::decay_t<decltype(value)>;
				if constexpr (std::is_same_v<T, ScalarValue>)
					return EncodeDefinitionScalar(value);
				else if constexpr (std::is_same_v<T, ExpressionFunction>)
					return QJsonObject{ { "parameters", QJsonArray::fromStringList(value.parameters) }, { "expression", EncodeDefinitionScalar(value.expression) } };
				else
				{
					QJsonArray keys, values;
					for (const auto& [key, expression] : value.entries)
					{
						keys.append(key);
						values.append(EncodeDefinitionScalar(expression));
					}
					return QJsonObject{ { "keys", keys }, { "values", values }, { "default", EncodeDefinitionScalar(value.fallback) } };
				}
			}, it.value());
	return object;
}
} // namespace adapt::ive
