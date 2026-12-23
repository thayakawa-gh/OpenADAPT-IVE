#include <IVE/Core/Yaml.h>
#include <QJsonArray>
#include <QRegularExpression>
#include <QVariant>
#include <ryml.hpp>
#include <ryml_std.hpp>
#include <cmath>
#include <stdexcept>
#include <string>

namespace adapt::ive
{
namespace
{
[[noreturn]] void YamlError(const char* message, size_t length, ryml::Location location, void*)
{
	throw std::runtime_error("YAML at line " + std::to_string(location.line + 1) +
		", column " + std::to_string(location.col + 1) + ": " + std::string(message, length));
}

ryml::Callbacks Callbacks()
{
	// グローバルコールバックを書き換えず、解析失敗をGUIで捕捉可能な例外にする。
	auto callbacks = ryml::get_callbacks();
	callbacks.m_error = YamlError;
	return callbacks;
}

QString Text(ryml::csubstr value)
{
	return QString::fromUtf8(value.str, qsizetype(value.len));
}

QJsonValue ReadNode(ryml::ConstNodeRef node, int depth)
{
	if (depth > 64)
		throw std::runtime_error("YAML configuration nesting exceeds 64 levels.");
	if (node.has_key_tag() || node.has_val_tag() || node.has_anchor() || node.is_key_ref() || node.is_val_ref())
		throw std::runtime_error("YAML tags, anchors and aliases are not supported in settings.");
	if (node.is_map())
	{
		QJsonObject object;
		for (auto child : node.children())
		{
			const auto key = Text(child.key());
			if (object.contains(key) || key == "<<")
				throw std::runtime_error("Duplicate or merge YAML key: " + key.toStdString());
			object.insert(key, ReadNode(child, depth + 1));
		}
		return object;
	}
	if (node.is_seq())
	{
		QJsonArray array;
		for (auto child : node.children())
			array.append(ReadNode(child, depth + 1));
		return array;
	}
	if (!node.has_val())
		return QJsonValue();
	const auto value = Text(node.val());
	if (node.is_val_quoted())
		return value;
	// YAML 1.2のスカラーを扱う。引用された式や数値文字列の型は維持する。
	if (value.isEmpty() || value == "~" || value == "null" || value == "Null" || value == "NULL")
		return QJsonValue();
	if (value == "true" || value == "True" || value == "TRUE")
		return true;
	if (value == "false" || value == "False" || value == "FALSE")
		return false;
	static const QRegularExpression number(R"(^[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?$)");
	if (number.match(value).hasMatch())
	{
		bool valid = false;
		const auto integer = value.toLongLong(&valid);
		if (valid)
			return QJsonValue(integer);
		const auto real = value.toDouble(&valid);
		if (!valid || !std::isfinite(real))
			throw std::runtime_error("YAML number is outside the supported range.");
		return real;
	}
	if (value.startsWith("0x") || value.startsWith("0o"))
	{
		bool valid = false;
		const auto integer = value.mid(2).toLongLong(&valid, value[1] == 'x' ? 16 : 8);
		if (!valid)
			throw std::runtime_error("Invalid YAML integer.");
		return QJsonValue(integer);
	}
	if (value.compare(".nan", Qt::CaseInsensitive) == 0 ||
		value.contains(QRegularExpression(R"(^[+-]?\.(?:inf|Inf|INF)$)")))
		throw std::runtime_error("Non-finite YAML numbers are not supported in settings.");
	return value;
}

QJsonValue MapKeys(const QJsonValue& value, YamlKeys mode, bool writing, bool section = false)
{
	if (mode == YamlKeys::Literal)
		return value;
	if (value.isArray())
	{
		auto list = value.toArray();
		for (qsizetype i = 0; i < list.size(); ++i)
			list[i] = MapKeys(list.at(i), YamlKeys::Document, writing);
		return list;
	}
	if (!value.isObject())
		return value;
	static const QStringList fields = QStringLiteral(
		"output version nodes id name input type inputs inputPorts outputs position controlSize settings reader path valueCalculations referenceInputs source "
		"useSourceCondition inferCoordinates columns allFields granularity rules leftLayer leftKey rightLayer rightKey expression "
		"presets preset parameters shape layer pageLayer filter end colorMode color radius properties variables "
		"style title xLabel yLabel gnuplot xError yError binCount binMin binMax yBinCount yBinMin yBinMax binError lineWidth pointSize pointType "
		"deltaX deltaY arrowHead arrowFill yBelow closed fillOpacity labelPosition labelSize labelRotate labelOffsetX labelOffsetY "
		"variableColor variableSize palette colorRange colorBox colorLabel xRange yRange xLog yLog legend width height "
		"eventField gpu scale direction label labelFormat priority alpha rotationMode description sort "
		"descending information informationFormat abi library extensions drawing drawings keys values default "
		"calculations mode delimiter valueSeparator prefix suffix format stdout arguments definitions actions kind eachResult workflow anchor value "
		"selection objects anchors anyOrder repeatType draw expressions console clipboard "
		"settingsVersion base64 background gradient depthPeeling maxPeels occlusionRatio parallelProjection "
		"scaleFactor flyMode gridLineLocation grid innerGrid lineColor textColor listLimit highlightLimit "
		"highlightWidth currentColor currentWidth allColor allWidth ffmpeg encoder fps crf historyLimit colorStep lineWidthStep pointSizeStep "
		"opacityStep ambientStep diffuseStep specularStep specularPowerStep geometry layoutV2 "
		"plotFloatingWidth plotFloatingHeight plotKeepFloating "
		"selectedRowsWithProperties legacyCameraOutput bindings readers recent lastDirectory focus condition "
		"operator program wiki issues editOnOpen editOnRerun fileFilter").split(' ');
	auto input = value.toObject();
	QJsonObject output;
	for (auto it = input.begin(); it != input.end(); ++it)
	{
		auto key = it.key();
		auto child_mode = YamlKeys::Document;
		bool group = mode == YamlKeys::ApplicationSettings && !section;
		// 設定セクション・変数名・DLLのプロパティ名は独立した名前空間を持つ。
		if (!key.isEmpty() && mode != YamlKeys::VariableNames &&
			(!group || key.compare("SettingsVersion", Qt::CaseInsensitive) == 0 || key.compare("Values", Qt::CaseInsensitive) == 0))
		{
			auto legacy = key;
			legacy[0] = legacy[0].toLower();
			// Plotの座標式とアプリ設定のAxes/X、Axes/Y、Axes/Zは別の名前空間。軸のグループ名は大文字のまま維持する。
			if (fields.contains(legacy) || (mode == YamlKeys::Document && (legacy == "x" || legacy == "y" || legacy == "z")))
			{
				key = legacy;
				if (writing)
					key[0] = key[0].toUpper();
			}
		}
		auto field = key.toLower();
		if (mode != YamlKeys::VariableNames)
		{
			if (group && field != "values")
				child_mode = field == "shortcuts" ? YamlKeys::Literal : YamlKeys::ApplicationSettings;
			else if (field == "variables" || field == "parameters" || field == "definitions")
				child_mode = YamlKeys::VariableNames;
			else if (field == "properties" || (mode == YamlKeys::ApplicationSettings &&
				(field == "readers" || field == "extensions" || field == "bindings" || field == "values")))
				child_mode = YamlKeys::Literal;
			else if (mode == YamlKeys::ApplicationSettings)
				child_mode = YamlKeys::ApplicationSettings;
		}
		if (output.contains(key))
			throw std::runtime_error(("Duplicate YAML key: " + key).toStdString());
		output[key] = MapKeys(it.value(), child_mode, writing, true);
	}
	return output;
}
void WriteNode(ryml::NodeRef node, const QJsonValue& value)
{
	if (value.isObject())
	{
		node |= ryml::MAP;
		const auto object = value.toObject();
		for (auto it = object.begin(); it != object.end(); ++it)
		{
			auto child = node.append_child();
			const auto key = it.key().toStdString();
			child << ryml::key(key);
			child.set_key_style(ryml::KEY_DQUO);
			WriteNode(child, it.value());
		}
	}
	else if (value.isArray())
	{
		node |= ryml::SEQ;
		for (const auto& element : value.toArray())
			WriteNode(node.append_child(), element);
	}
	else if (value.isString())
	{
		node << value.toString().toStdString();
		node.set_val_style(ryml::VAL_DQUO);
	}
	else if (value.isBool())
		node << (value.toBool() ? "true" : "false");
	else if (value.isDouble())
	{
		// Qtが保持する64bit整数をdoubleへの変換で丸めない。
		const auto variant = value.toVariant();
		node << (variant.metaType().id() == QMetaType::LongLong
			? QString::number(variant.toLongLong()).toStdString()
			: QString::number(value.toDouble(), 'g', 17).toStdString());
	}
	else
		node << "null";
}
}

QJsonObject ReadYaml(const QByteArray& bytes, YamlKeys keys)
{
	ryml::Tree tree(Callbacks());
	ryml::parse_in_arena(ryml::csubstr(bytes.constData(), size_t(bytes.size())), &tree);
	auto root = tree.crootref();
	if (root.is_stream())
	{
		if (root.num_children() != 1)
			throw std::runtime_error("Expected one YAML settings document.");
		root = root.child(0);
	}
	if (!root.is_map())
		throw std::runtime_error("YAML settings must be a mapping.");
	return MapKeys(ReadNode(root, 0), keys, false).toObject();
}

QByteArray WriteYaml(const QJsonObject& object, YamlKeys keys)
{
	ryml::Tree tree(Callbacks());
	WriteNode(tree.rootref(), MapKeys(object, keys, true));
	const auto text = ryml::emitrs_yaml<std::string>(tree);
	return QByteArray(text.data(), qsizetype(text.size()));
}
}
