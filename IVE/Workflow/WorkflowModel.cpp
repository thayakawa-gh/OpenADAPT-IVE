#include <IVE/Workflow/WorkflowModel.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <QJsonArray>

namespace adapt::ive
{
QString WorkflowNode::Type() const
{
	return std::visit([](const auto& value) -> QString
		{
			using T = std::decay_t<decltype(value)>;
			if constexpr (std::is_same_v<T, FilePathSettings>)
				return "FilePath";
			else if constexpr (std::is_same_v<T, FolderPathSettings>)
				return "FolderPath";
			else if constexpr (std::is_same_v<T, StringFormatSettings>)
				return "StringFormat";
			else if constexpr (std::is_same_v<T, ReaderSettings>)
				return "Reader";
			else if constexpr (std::is_same_v<T, JoinSettings>)
				return "Join";
			else if constexpr (std::is_same_v<T, FilterSettings>)
				return "Filter";
			else if constexpr (std::is_same_v<T, ExtractSettings>)
				return "Extract";
			else if constexpr (std::is_same_v<T, DrawSettings>)
				return "Draw";
			else if constexpr (std::is_same_v<T, PlotSettings>)
				return "Plot";
			else if constexpr (std::is_same_v<T, CanvasSettings>)
				return "Canvas";
			else if constexpr (std::is_same_v<T, SceneSettings>)
				return "Scene";
			else
			{
				static_assert(std::is_same_v<T, SaveSettings>);
				return "Save";
			}
		},
		settings);
}
WorkflowSettings WorkflowDefaults(const QString& type)
{
	if (type == "FilePath")
		return FilePathSettings{};
	if (type == "FolderPath")
		return FolderPathSettings{};
	if (type == "StringFormat")
		return StringFormatSettings{};
	if (type == "Reader")
		return ReaderSettings{};
	if (type == "Join")
		return JoinSettings{};
	if (type == "Filter")
		return FilterSettings{};
	if (type == "Extract")
		return ExtractSettings{};
	if (type == "Draw")
	{
		DrawSettings drawing;
		drawing.mapping.position[0] = "x";
		return drawing;
	}
	if (type == "Plot")
		return PlotSettings{};
	if (type == "Canvas")
		return CanvasSettings{};
	if (type == "Scene")
		return SceneSettings{};
	if (type == "Save")
		return SaveSettings{};
	throw InvalidArg("Unknown workflow node type: " + type.toStdString());
}
QString* WorkflowPath(WorkflowSettings& settings)
{
	return std::visit([](auto& value) -> QString*
		{
			using T = std::decay_t<decltype(value)>;
			if constexpr (std::is_same_v<T, FilePathSettings> || std::is_same_v<T, FolderPathSettings> || std::is_same_v<T, SaveSettings>)
				return &value.path;
			else
				return nullptr;
		},
		settings);
}
RenderSpec ResolveDrawing(const DrawSettings& settings, const SettingValues& values, bool display)
{
	RenderSpec spec;
	static_cast<RenderMapping&>(spec) = settings.mapping;
	if (spec.shape < Shape::Sphere || spec.shape > Shape::Volume || spec.cylinder_axis < 0 || spec.cylinder_axis > 2 ||
		int(spec.color_mode) < 0 || int(spec.color_mode) > 2 || int(spec.rotation_mode) < 0 || int(spec.rotation_mode) > 3)
		throw InvalidArg("Invalid shape, axis, color mode or rotation mode.");
	auto resolve = [&](const SettingNumber& number, double fallback)
	{
		if (const auto direct = std::get_if<double>(&number))
			return *direct;
		const auto& name = std::get<SettingReference>(number).name;
		if (display)
			return fallback;
		const auto it = values.constFind(name);
		if (it == values.cend() || !it.value())
			throw InvalidArg("Unknown setting value reference: " + name.toStdString());
		const auto& value = *it.value();
		if (const auto integer = std::get_if<qint64>(&value))
			return double(*integer);
		if (const auto real = std::get_if<double>(&value))
			return *real;
		throw InvalidArg("Setting value must be numeric: " + name.toStdString());
	};
	for (int i = 0; i < 3; ++i)
	{
		spec.volume_dimensions[i] = resolve(settings.volume_dimensions[i], 2);
		spec.volume_spacing[i] = resolve(settings.volume_spacing[i], 1);
		spec.volume_origin[i] = resolve(settings.volume_origin[i], 0);
	}
	// Actorの既存プロパティAPIに渡す時だけ、型付きの値をQtの形式へ変換する。
	spec.properties = {};
	for (auto it = settings.properties.begin(); it != settings.properties.end(); ++it)
		spec.properties[it.key()] = std::visit([&](const auto& property) -> QJsonValue
			{
				using T = std::decay_t<decltype(property)>;
				if constexpr (std::is_same_v<T, bool>)
					return property;
				else if constexpr (std::is_same_v<T, SettingNumber>)
					return resolve(property, 0);
				else
				{
					QJsonArray array;
					for (const auto& number : property)
						array.append(resolve(number, 0));
					return array;
				}
			},
			it.value());
	return spec;
}
DrawSettings DrawingSettings(const RenderSpec& spec)
{
	DrawSettings settings;
	settings.mapping = spec;
	settings.properties = DecodeDrawingProperties(spec.properties);
	for (int i = 0; i < 3; ++i)
	{
		settings.volume_dimensions[i] = spec.volume_dimensions[i];
		settings.volume_spacing[i] = spec.volume_spacing[i];
		settings.volume_origin[i] = spec.volume_origin[i];
	}
	return settings;
}
// 名前が同じ出力の接続は順序変更後も維持し、消えた出力だけを切断する。
void SetReaderOutputs(WorkflowDocument& document, const QString& id, const QStringList& outputs)
{
	const auto previous = document.nodes[id].Get<ReaderSettings>().outputs;
	for (auto& node : document.nodes)
	{
		QStringList inputs;
		QList<int> ports;
		for (qsizetype index = 0; index < node.inputs.size(); ++index)
		{
			auto port = index < node.input_ports.size() ? node.input_ports[index] : 0;
			if (node.inputs[index] == id)
			{
				port = outputs.indexOf(previous.value(port));
				if (port < 0)
					continue;
			}
			inputs.append(node.inputs[index]);
			ports.append(port);
		}
		node.inputs = inputs;
		node.input_ports = ports;
		for (auto& calculation : node.value_calculations)
		{
			if (calculation.source == id && calculation.output.isEmpty())
			{
				calculation.output = previous.value(0);
				if (calculation.output.isEmpty() && !outputs.contains(QString{}))
					calculation.source.clear();
			}
		}
	}
	document.nodes[id].Get<ReaderSettings>().outputs = outputs;
}
} // namespace adapt::ive
