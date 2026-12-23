#include <IVE/Workflow/WorkflowSerialization.h>
#include <QJsonArray>
#include <QSet>
#include <cmath>

namespace adapt::ive
{
namespace
{
// 型付きモデルに存在しない項目を、保存時に黙って捨てない。
void KnownKeys(const QJsonObject& object, const QStringList& keys)
{
	for (auto it = object.begin(); it != object.end(); ++it)
		if (!keys.contains(it.key()))
			throw InvalidArg("Unknown workflow setting: " + it.key().toStdString());
}
// 型の不一致を既定値に読み替えない。省略時の既定値とは明確に区別する。
QString String(const QJsonObject& object, const char* key, const QString& fallback = {})
{
	if (!object.contains(key))
		return fallback;
	if (!object[key].isString())
		throw InvalidArg(std::string(key) + " must be a string.");
	return object[key].toString();
}
bool Boolean(const QJsonObject& object, const char* key, bool fallback = false)
{
	if (!object.contains(key))
		return fallback;
	if (!object[key].isBool())
		throw InvalidArg(std::string(key) + " must be true or false.");
	return object[key].toBool();
}
int Integer(const QJsonValue& value)
{
	const double number = value.toDouble();
	if (!value.isDouble() || !std::isfinite(number) || std::floor(number) != number || number < INT_MIN || number > INT_MAX)
		throw InvalidArg("Expected an integer setting.");
	return int(number);
}
QJsonArray Array(const QJsonObject& object, const QString& key)
{
	if (object.contains(key) && !object[key].isArray())
		throw InvalidArg(key.toStdString() + " must be a list.");
	return object[key].toArray();
}
QJsonObject Object(const QJsonValue& value)
{
	if (!value.isObject())
		throw InvalidArg("Expected a settings object.");
	return value.toObject();
}
ExpressionDefinitions Definitions(const QJsonObject& object, const char* key)
{
	return object.contains(key) ? DecodeDefinitions(Object(object[key])) : ExpressionDefinitions{};
}
QStringList Strings(const QJsonArray& array)
{
	QStringList result;
	for (const auto& value : array)
	{
		if (!value.isString())
			throw InvalidArg("Expected a list of strings.");
		result.append(value.toString());
	}
	return result;
}
SettingNumber Number(const QJsonValue& value)
{
	if (value.isObject())
	{
		const auto object = value.toObject();
		const auto name = String(object, "ValueRef");
		if (object.size() != 1 || name.isEmpty())
			throw InvalidArg("Expected a nonempty ValueRef.");
		return SettingReference{ name };
	}
	if (!value.isDouble() || !std::isfinite(value.toDouble()))
		throw InvalidArg("Expected a finite number or ValueRef.");
	return value.toDouble();
}
QJsonValue EncodeNumber(const SettingNumber& value)
{
	if (const auto number = std::get_if<double>(&value))
		return *number;
	return QJsonObject{ { "ValueRef", std::get<SettingReference>(value).name } };
}
} // namespace

DrawingProperties DecodeDrawingProperties(const QJsonObject& object)
{
	DrawingProperties result;
	for (auto it = object.begin(); it != object.end(); ++it)
	{
		if (it.value().isBool())
			result[it.key()] = it.value().toBool();
		else if (it.value().isArray())
		{
			QList<SettingNumber> numbers;
			for (const auto& value : it.value().toArray())
				numbers.append(Number(value));
			result[it.key()] = numbers;
		}
		else
			result[it.key()] = Number(it.value());
	}
	return result;
}
QJsonObject EncodeDrawingProperties(const DrawingProperties& properties)
{
	QJsonObject result;
	for (auto it = properties.begin(); it != properties.end(); ++it)
		result[it.key()] = std::visit([](const auto& property) -> QJsonValue
			{
				using T = std::decay_t<decltype(property)>;
				if constexpr (std::is_same_v<T, bool>)
					return property;
				else if constexpr (std::is_same_v<T, SettingNumber>)
					return EncodeNumber(property);
				else
				{
					QJsonArray array;
					for (const auto& number : property)
						array.append(EncodeNumber(number));
					return array;
				}
			},
			it.value());
	return result;
}
QList<FilterPreset> DecodeFilterPresets(const QJsonArray& presets)
{
	QList<FilterPreset> result;
	for (const auto& value : presets)
	{
		const auto preset = Object(value);
		KnownKeys(preset, { "name", "expression", "parameters" });
		result.append({ String(preset, "name"), String(preset, "expression"), Definitions(preset, "parameters") });
	}
	return result;
}
WorkflowSettings DecodeWorkflowSettings(const QString& type, const QJsonObject& object)
{
	if (type == "FilePath")
	{
		KnownKeys(object, { "path", "fileFilter" });
		return FilePathSettings{ String(object, "path"), String(object, "fileFilter", "All files (*)") };
	}
	if (type == "FolderPath")
	{
		KnownKeys(object, { "path" });
		return FolderPathSettings{ String(object, "path") };
	}
	if (type == "Reader")
	{
		KnownKeys(object, { "reader", "outputs" });
		ReaderSettings settings{ String(object, "reader") };
		if (object.contains("outputs"))
			settings.outputs = Strings(Array(object, "outputs"));
		return settings;
	}
	if (type == "StringFormat")
	{
		KnownKeys(object, { "parameters", "outputs" });
		StringFormatSettings settings;
		settings.parameters.clear();
		settings.outputs.clear();
		if (object.contains("parameters"))
		{
			const auto parameters = Object(object["parameters"]);
			for (auto it = parameters.begin(); it != parameters.end(); ++it)
				settings.parameters[it.key()] = DecodeScalar(it.value());
		}
		for (const auto& value : Array(object, "outputs"))
		{
			const auto output = Object(value);
			KnownKeys(output, { "name", "format" });
			settings.outputs.append({ String(output, "name"), String(output, "format") });
		}
		return settings;
	}
	if (type == "Join")
	{
		KnownKeys(object, { "rules" });
		JoinSettings settings;
		settings.rules.clear();
		for (const auto& value : Array(object, "rules"))
		{
			const auto rule = Object(value);
			KnownKeys(rule, { "leftLayer", "leftKey", "rightLayer", "rightKey" });
			settings.rules.append({ Integer(rule.contains("leftLayer") ? rule["leftLayer"] : QJsonValue(0)), String(rule, "leftKey"),
				Integer(rule.contains("rightLayer") ? rule["rightLayer"] : QJsonValue(0)), String(rule, "rightKey") });
		}
		return settings;
	}
	if (type == "Filter")
	{
		KnownKeys(object, { "expression", "parameters", "presets", "preset" });
		return FilterSettings{ String(object, "expression", "1"), Definitions(object, "parameters"),
			DecodeFilterPresets(Array(object, "presets")), String(object, "preset") };
	}
	if (type == "Extract")
	{
		KnownKeys(object, { "columns", "variables", "granularity", "allFields" });
		ExtractSettings settings;
		settings.all_fields = Boolean(object, "allFields");
		settings.columns.clear();
		for (const auto& value : Array(object, "columns"))
		{
			const auto column = Object(value);
			KnownKeys(column, { "name", "expression" });
			settings.columns.append({ String(column, "name"), String(column, "expression") });
		}
		settings.variables = Definitions(object, "variables");
		if (object.contains("granularity"))
		{
			settings.granularity = Integer(object["granularity"]);
			if (*settings.granularity < 1)
				throw InvalidArg("Extract Granularity must be a positive integer, or omitted to inherit the current value.");
		}
		return settings;
	}
	if (type == "Canvas")
	{
		KnownKeys(object, { "title", "xLabel", "yLabel", "xRange", "yRange", "xLog", "yLog", "grid", "legend", "width", "height" });
		CanvasSettings settings;
		settings.title = String(object, "title");
		settings.x_label = String(object, "xLabel");
		settings.y_label = String(object, "yLabel");
		settings.x_log = Boolean(object, "xLog", false);
		settings.y_log = Boolean(object, "yLog", false);
		settings.grid = Boolean(object, "grid", true);
		settings.legend = String(object, "legend", settings.legend);
		if (object.contains("width"))
			settings.width = Integer(object["width"]);
		if (object.contains("height"))
			settings.height = Integer(object["height"]);
		auto range = [&](const QString& key) -> std::optional<std::pair<double, double>>
		{
			if (!object.contains(key))
				return std::nullopt;
			const auto bounds = Array(object, key);
			if (bounds.size() != 2)
				throw InvalidArg("Canvas ranges require [minimum, maximum].");
			auto limit = [&](int index)
			{
				const auto number = Number(bounds[index]);
				if (const auto ref = std::get_if<SettingReference>(&number))
				{
					settings.references[key + "/" + QString::number(index)] = ref->name;
					return 0.;
				}
				return std::get<double>(number);
			};
			return std::pair{ limit(0), limit(1) };
		};
		settings.x_range = range("xRange");
		settings.y_range = range("yRange");
		return settings;
	}
	if (type == "Plot")
	{
		KnownKeys(object, { "style", "layer", "x", "y", "z", "deltaX", "deltaY", "arrowHead", "arrowFill", "yBelow", "closed", "fillOpacity", "label", "labelPosition", "labelSize", "labelRotate", "labelOffsetX", "labelOffsetY", "xError", "yError", "yBinCount", "yBinMin", "yBinMax", "binCount", "binMin", "binMax", "binError", "color", "variableColor", "variableSize", "palette", "colorRange", "colorBox", "colorLabel", "pointType", "pointSize", "lineWidth", "title", "xLabel", "yLabel", "variables" });
		PlotSettings settings;
		settings.style = String(object, "style", settings.style);
		if (object.contains("layer"))
			settings.layer = Integer(object["layer"]);
		settings.x = String(object, "x", settings.x);
		settings.y = String(object, "y", settings.y);
		settings.z = String(object, "z", settings.z);
		settings.x_error = String(object, "xError");
		settings.y_error = String(object, "yError");
		settings.color = String(object, "color");
		settings.variable_color = String(object, "variableColor");
		settings.variable_size = String(object, "variableSize");
		settings.palette = String(object, "palette", settings.palette);
		settings.color_box = Boolean(object, "colorBox", settings.color_box);
		settings.color_label = String(object, "colorLabel");
		// 軸の上限・下限もそれぞれ独立に直接値と参照を選べる。
		auto number = [&](const QString& key, const QJsonValue& value, double fallback = 0.)
		{
			const auto item = Number(value);
			if (const auto direct = std::get_if<double>(&item))
				return *direct;
			settings.references[key] = std::get<SettingReference>(item).name;
			return fallback;
		};
		settings.delta_x = String(object, "deltaX", settings.delta_x);
		settings.delta_y = String(object, "deltaY", settings.delta_y);
		settings.arrow_head = String(object, "arrowHead", settings.arrow_head);
		settings.arrow_fill = String(object, "arrowFill", settings.arrow_fill);
		settings.y_below = String(object, "yBelow", settings.y_below);
		settings.closed = Boolean(object, "closed", settings.closed);
		settings.label = String(object, "label", settings.label);
		settings.label_position = String(object, "labelPosition", settings.label_position);
		auto optional_number = [&](const QString& key, double& field)
		{
			if (object.contains(key))
				field = number(key, object[key], field);
		};
		optional_number("fillOpacity", settings.fill_opacity);
		optional_number("labelSize", settings.label_size);
		optional_number("labelRotate", settings.label_rotate);
		optional_number("labelOffsetX", settings.label_offset_x);
		optional_number("labelOffsetY", settings.label_offset_y);
		if (object.contains("colorRange"))
		{
			const auto range = Array(object, "colorRange");
			if (range.size() != 2)
				throw InvalidArg("Plot ColorRange requires [minimum, maximum].");
			settings.color_range = std::pair{ number("colorRange/0", range[0]), number("colorRange/1", range[1]) };
		}
		settings.bin_error = String(object, "binError", settings.bin_error);
		if (object.contains("binCount"))
			settings.bin_count = Integer(number("binCount", object["binCount"], settings.bin_count));
		if (object.contains("yBinCount"))
			settings.y_bin_count = Integer(number("yBinCount", object["yBinCount"], settings.y_bin_count));
		if (object.contains("yBinMin") || object.contains("yBinMax"))
			settings.y_bin_range = std::pair{ number("yBinMin", object["yBinMin"]), number("yBinMax", object["yBinMax"]) };
		if (object.contains("pointType"))
			settings.point_type = Integer(object["pointType"]);
		if (object.contains("binMin") || object.contains("binMax"))
			settings.bin_range = std::pair{ number("binMin", object["binMin"]), number("binMax", object["binMax"]) };
		if (object.contains("lineWidth"))
			settings.line_width = number("lineWidth", object["lineWidth"], settings.line_width);
		if (object.contains("pointSize"))
			settings.point_size = number("pointSize", object["pointSize"], settings.point_size);
		settings.title = String(object, "title");
		settings.x_label = String(object, "xLabel");
		settings.y_label = String(object, "yLabel");
		settings.variables = Definitions(object, "variables");
		return settings;
	}
	if (type == "Draw")
	{
		KnownKeys(object, SpecToJson(RenderSpec{}).keys() + QStringList{ "eventField" });
		DrawSettings settings;
		auto drawing = object;
		// 既存の描画プリセット変換へ渡す前に、Workflowの固定項目の型を確認する。
		for (const auto key : { "version", "shape", "CylinderAxis", "layer", "pageLayer", "colorMode", "rotationMode" })
			if (object.contains(key))
			{
				const auto value = Integer(object[key]);
				if ((QString(key) == "layer" || QString(key) == "pageLayer") && (value < -1 || value > 126))
					throw InvalidArg("Drawing layers must be in the range -1 to 126.");
			}
		for (const auto key : { "gpu", "descending" })
			Boolean(object, key);
		if (object.contains("variables"))
			Object(object["variables"]);
		auto triple = [&](const char* key, auto& numbers, double fallback)
		{
			if (!object.contains(key))
				return;
			const auto array = Array(object, key);
			if (array.size() != 3)
				throw InvalidArg(std::string(key) + " requires three numeric settings.");
			QJsonArray display;
			for (int i = 0; i < 3; ++i)
			{
				numbers[i] = Number(array[i]);
				display.append(std::holds_alternative<double>(numbers[i]) ? std::get<double>(numbers[i]) : fallback);
			}
			drawing[key] = display;
		};
		triple("VolumeDimensions", settings.volume_dimensions, 2);
		triple("VolumeSpacing", settings.volume_spacing, 1);
		triple("VolumeOrigin", settings.volume_origin, 0);
		if (object.contains("properties"))
			settings.properties = DecodeDrawingProperties(Object(object["properties"]));
		drawing.remove("properties");
		settings.mapping = SpecFromJson(drawing);
		settings.event_field = String(object, "eventField");
		return settings;
	}
	if (type == "Save")
	{
		KnownKeys(object, { "path" });
		return SaveSettings{ String(object, "path") };
	}
	if (type == "Scene")
	{
		KnownKeys(object, {});
		return SceneSettings{};
	}
	throw InvalidArg("Unknown workflow node type: " + type.toStdString());
}
QJsonObject EncodeWorkflowSettings(const WorkflowSettings& settings)
{
	return std::visit([](const auto& value) -> QJsonObject
		{
			using T = std::decay_t<decltype(value)>;
			if constexpr (std::is_same_v<T, FilePathSettings>)
				return { { "path", value.path }, { "fileFilter", value.file_filter } };
			else if constexpr (std::is_same_v<T, FolderPathSettings> || std::is_same_v<T, SaveSettings>)
				return { { "path", value.path } };
			else if constexpr (std::is_same_v<T, ReaderSettings>)
			{
				QJsonObject object{ { "reader", value.library } };
				if (value.outputs != QStringList{ QString{} })
					object["outputs"] = QJsonArray::fromStringList(value.outputs);
				return object;
			}
			else if constexpr (std::is_same_v<T, StringFormatSettings>)
			{
				QJsonObject parameters;
				for (auto it = value.parameters.begin(); it != value.parameters.end(); ++it)
					parameters[it.key()] = EncodeScalar(it.value());
				QJsonArray outputs;
				for (const auto& output : value.outputs)
					outputs.append(QJsonObject{ { "name", output.name }, { "format", output.format } });
				return { { "parameters", parameters }, { "outputs", outputs } };
			}
			else if constexpr (std::is_same_v<T, JoinSettings>)
			{
				QJsonArray rules;
				for (const auto& rule : value.rules)
					rules.append(QJsonObject{ { "leftLayer", rule.left_layer }, { "leftKey", rule.left_key },
						{ "rightLayer", rule.right_layer }, { "rightKey", rule.right_key } });
				return { { "rules", rules } };
			}
			else if constexpr (std::is_same_v<T, FilterSettings>)
			{
				QJsonArray presets;
				for (const auto& preset : value.presets)
					presets.append(QJsonObject{ { "name", preset.name }, { "expression", preset.expression }, { "parameters", EncodeDefinitions(preset.parameters) } });
				QJsonObject object{ { "expression", value.expression }, { "parameters", EncodeDefinitions(value.parameters) }, { "presets", presets } };
				if (!value.preset.isEmpty())
					object["preset"] = value.preset;
				return object;
			}
			else if constexpr (std::is_same_v<T, ExtractSettings>)
			{
				QJsonArray columns;
				for (const auto& column : value.columns)
					columns.append(QJsonObject{ { "name", column.name }, { "expression", column.expression } });
				QJsonObject object{ { "columns", columns }, { "variables", EncodeDefinitions(value.variables) } };
				if (value.all_fields)
					object["allFields"] = true;
				if (value.granularity)
					object["granularity"] = *value.granularity;
				return object;
			}
			else if constexpr (std::is_same_v<T, CanvasSettings>)
			{
				QJsonObject object{ { "title", value.title }, { "xLabel", value.x_label }, { "yLabel", value.y_label },
					{ "xLog", value.x_log }, { "yLog", value.y_log }, { "grid", value.grid }, { "legend", value.legend },
					{ "width", value.width }, { "height", value.height } };
				auto limit = [&](const QString& key, double number)
				{
					return value.references.contains(key) ? EncodeNumber(SettingReference{ value.references.value(key) }) : QJsonValue(number);
				};
				if (value.x_range)
					object["xRange"] = QJsonArray{ limit("xRange/0", value.x_range->first), limit("xRange/1", value.x_range->second) };
				if (value.y_range)
					object["yRange"] = QJsonArray{ limit("yRange/0", value.y_range->first), limit("yRange/1", value.y_range->second) };
				return object;
			}
			else if constexpr (std::is_same_v<T, PlotSettings>)
			{
				auto number = [&](const QString& key, double direct)
				{
					return value.references.contains(key) ? EncodeNumber(SettingReference{ value.references.value(key) }) : QJsonValue(direct);
				};
				QJsonObject object{ { "style", value.style }, { "layer", value.layer }, { "x", value.x }, { "y", value.y },
					{ "xError", value.x_error }, { "yError", value.y_error }, { "binCount", number("binCount", value.bin_count) }, { "binError", value.bin_error },
					{ "pointType", value.point_type }, { "pointSize", number("pointSize", value.point_size) }, { "color", value.color }, { "lineWidth", number("lineWidth", value.line_width) },
					{ "variableColor", value.variable_color }, { "variableSize", value.variable_size }, { "palette", value.palette },
					{ "colorBox", value.color_box }, { "colorLabel", value.color_label },
					{ "title", value.title }, { "xLabel", value.x_label }, { "yLabel", value.y_label }, { "variables", EncodeDefinitions(value.variables) } };
				// 他の形式に切り替えて保存した場合も、編集済みの式や参照名は残す。
				const PlotSettings defaults;
				if (value.IsVectors() || value.delta_x != defaults.delta_x || value.delta_y != defaults.delta_y ||
					value.arrow_head != defaults.arrow_head || value.arrow_fill != defaults.arrow_fill)
				{
					object["deltaX"] = value.delta_x;
					object["deltaY"] = value.delta_y;
					object["arrowHead"] = value.arrow_head;
					object["arrowFill"] = value.arrow_fill;
				}
				if (value.IsFilledCurves() || value.y_below != defaults.y_below || value.closed)
				{
					object["yBelow"] = value.y_below;
					object["closed"] = value.closed;
				}
				if (value.IsLabels() || value.label != defaults.label || value.label_position != defaults.label_position)
				{
					object["label"] = value.label;
					object["labelPosition"] = value.label_position;
				}
				auto optional_number = [&](const QString& key, bool active, double PlotSettings::* field)
				{
					if (active || value.*field != defaults.*field || value.references.contains(key))
						object[key] = number(key, value.*field);
				};
				optional_number("fillOpacity", value.IsFilledCurves(), &PlotSettings::fill_opacity);
				optional_number("labelSize", value.IsLabels(), &PlotSettings::label_size);
				optional_number("labelRotate", value.IsLabels(), &PlotSettings::label_rotate);
				optional_number("labelOffsetX", value.IsLabels(), &PlotSettings::label_offset_x);
				optional_number("labelOffsetY", value.IsLabels(), &PlotSettings::label_offset_y);
				if (value.IsHeatmap() || value.z != "z")
					object["z"] = value.z;
				if (value.IsHistogram2D() || value.y_bin_count != PlotSettings{}.y_bin_count || value.references.contains("yBinCount"))
					object["yBinCount"] = number("yBinCount", value.y_bin_count);
				if (value.y_bin_range)
				{
					object["yBinMin"] = number("yBinMin", value.y_bin_range->first);
					object["yBinMax"] = number("yBinMax", value.y_bin_range->second);
				}
				if (value.color_range)
					object["colorRange"] = QJsonArray{ number("colorRange/0", value.color_range->first), number("colorRange/1", value.color_range->second) };
				if (value.bin_range)
				{
					object["binMin"] = number("binMin", value.bin_range->first);
					object["binMax"] = number("binMax", value.bin_range->second);
				}
				return object;
			}
			else if constexpr (std::is_same_v<T, DrawSettings>)
			{
				auto object = SpecToJson(ResolveDrawing(value));
				auto triple = [](const auto& values)
				{
					QJsonArray array;
					for (const auto& number : values)
						array.append(EncodeNumber(number));
					return array;
				};
				object["VolumeDimensions"] = triple(value.volume_dimensions);
				object["VolumeSpacing"] = triple(value.volume_spacing);
				object["VolumeOrigin"] = triple(value.volume_origin);
				object["properties"] = EncodeDrawingProperties(value.properties);
				if (!value.event_field.isEmpty())
					object["eventField"] = value.event_field;
				return object;
			}
			else
			{
				static_assert(std::is_same_v<T, SceneSettings>);
				return {};
			}
		},
		settings);
}

QJsonObject SeparateWorkflowPaths(QJsonObject document)
{
	// 旧形式を開く場合もReaderのIDを維持し、描画やキャッシュとの対応を壊さない。
	auto nodes = document["nodes"].toArray();
	QSet<QString> names;
	for (const auto& value : nodes)
		names.insert(value.toObject()["id"].toString());
	const auto count = nodes.size();
	for (qsizetype i = 0; i < count; ++i)
	{
		auto node = nodes[i].toObject();
		auto settings = node["settings"].toObject();
		if (node["type"] != "Reader" || !settings.contains("path") || !node["inputs"].toArray().isEmpty())
			continue;
		auto stem = node["id"].toString() + " path", id = stem;
		for (int suffix = 2; names.contains(id); ++suffix)
			id = stem + " " + QString::number(suffix);
		names.insert(id);
		auto pos = node.value("position").toArray();
		nodes.append(QJsonObject{ { "id", id }, { "type", "FilePath" }, { "inputs", QJsonArray{} },
			{ "settings", QJsonObject{ { "path", settings["path"].toString() } } },
			{ "position", QJsonArray{ (pos.size() == 2 ? pos[0].toDouble() : 0) - 530, pos.size() == 2 ? pos[1].toDouble() : 0 } } });
		settings.remove("path");
		node["settings"] = settings;
		node["inputs"] = QJsonArray{ id };
		node.remove("inputPorts");
		nodes[i] = node;
	}
	document["nodes"] = nodes;
	return document;
}

WorkflowDocument DecodeWorkflow(const QJsonObject& object)
{
	KnownKeys(object, { "version", "id", "name", "nodes" });
	if (Integer(object["version"]) != 1 || !object["nodes"].isArray())
		throw InvalidArg("Expected a version 1 workflow with a nodes list.");
	const auto migrated = SeparateWorkflowPaths(object);
	WorkflowDocument document{ String(object, "id"), String(object, "name") };
	for (const auto& value : Array(migrated, "nodes"))
	{
		const auto item = Object(value);
		KnownKeys(item, { "id", "type", "settings", "inputs", "inputPorts", "referenceInputs", "valueCalculations", "editOnOpen", "editOnRerun", "position", "controlSize" });
		WorkflowNode node;
		node.id = String(item, "id");
		if (node.id.isEmpty() || document.nodes.contains(node.id))
			throw InvalidArg("Workflow nodes require unique, nonempty IDs.");
		node.settings = DecodeWorkflowSettings(String(item, "type"), Object(item["settings"]));
		if (!item["inputs"].isArray())
			throw InvalidArg("Inputs must be a list.");
		node.inputs = Strings(Array(item, "inputs"));
		if (item.contains("inputPorts"))
		{
			for (const auto& port : Array(item, "inputPorts"))
				node.input_ports.append(Integer(port));
			if (node.input_ports.size() != node.inputs.size())
				throw InvalidArg("InputPorts must match Inputs.");
		}
		else
			node.input_ports.fill(0, node.inputs.size());
		for (const auto& calculation_value : Array(item, "valueCalculations"))
		{
			const auto calculation = Object(calculation_value);
			KnownKeys(calculation, { "name", "source", "expression", "output" });
			node.value_calculations.append({ String(calculation, "name"), String(calculation, "source"), String(calculation, "expression"), String(calculation, "output") });
		}
		if (item.contains("referenceInputs"))
			node.reference_inputs = Strings(Array(item, "referenceInputs"));
		else
			for (const auto& calculation : node.value_calculations)
				if (!calculation.source.isEmpty() && !node.reference_inputs.contains(calculation.source))
					node.reference_inputs.append(calculation.source);
		node.edit_on_open = Boolean(item, "editOnOpen");
		node.edit_on_rerun = Boolean(item, "editOnRerun");
		const auto position = Array(item, "position");
		if (position.isEmpty())
		{
			const auto index = document.nodes.size();
			node.position = QPointF(30 + (index % 4) * 530, 25 + (index / 4) * 380);
		}
		else
		{
			if (position.size() != 2 || !position[0].isDouble() || !position[1].isDouble())
				throw InvalidArg("Position requires two numbers.");
			node.position = QPointF(position[0].toDouble(), position[1].toDouble());
		}
		if (item.contains("controlSize"))
		{
			const auto size = Array(item, "controlSize");
			if (size.size() != 2)
				throw InvalidArg("ControlSize requires width and height.");
			node.control_size = QSize(Integer(size[0]), Integer(size[1]));
		}
		document.nodes.insert(node.id, std::move(node));
	}
	return document;
}
QJsonObject EncodeWorkflow(const WorkflowDocument& document)
{
	QJsonArray nodes;
	for (const auto& node : document.nodes)
	{
		QJsonObject item{ { "id", node.id }, { "type", node.Type() }, { "settings", EncodeWorkflowSettings(node.settings) },
			{ "inputs", QJsonArray::fromStringList(node.inputs) }, { "position", QJsonArray{ node.position.x(), node.position.y() } } };
		if (std::ranges::any_of(node.input_ports, [](int port)
				{
					return port != 0;
				}))
		{
			QJsonArray ports;
			for (int port : node.input_ports)
				ports.append(port);
			item["inputPorts"] = ports;
		}
		if (!node.reference_inputs.isEmpty() || !node.value_calculations.isEmpty())
			item["referenceInputs"] = QJsonArray::fromStringList(node.reference_inputs);
		if (!node.value_calculations.isEmpty())
		{
			QJsonArray calculations;
			for (const auto& value : node.value_calculations)
			{
				QJsonObject calculation{ { "name", value.name }, { "source", value.source }, { "expression", value.expression } };
				if (!value.output.isEmpty())
					calculation["output"] = value.output;
				calculations.append(calculation);
			}
			item["valueCalculations"] = calculations;
		}
		if (node.control_size)
			item["controlSize"] = QJsonArray{ node.control_size->width(), node.control_size->height() };
		if (node.edit_on_open)
			item["editOnOpen"] = true;
		if (node.edit_on_rerun)
			item["editOnRerun"] = true;
		nodes.append(item);
	}
	QJsonObject object{ { "version", 1 }, { "nodes", nodes } };
	if (!document.id.isEmpty())
		object["id"] = document.id;
	if (!document.name.isEmpty())
		object["name"] = document.name;
	return object;
}
WorkflowDocument ReadWorkflow(const QByteArray& bytes)
{
	return DecodeWorkflow(ReadYaml(bytes));
}
QByteArray WriteWorkflow(const WorkflowDocument& document)
{
	return WriteYaml(EncodeWorkflow(document));
}
} // namespace adapt::ive
