#include <IVE/Calculation/CalculationPreset.h>
#include <IVE/Core/ResourcePaths.h>
#include <IVE/Core/Yaml.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSaveFile>
#include <QSettings>
#include <QRegularExpression>

namespace adapt::ive
{
QJsonArray EncodeCalculationActions(const std::vector<CalculationAction>& actions)
{
	QJsonArray values;
	for (const auto& action : actions)
		values.append(QJsonObject{ { "kind", action.kind == CalculationAction::Kind::Text ? "text" : action.kind == CalculationAction::Kind::Anchor ? "anchor" : "drawing" },
			{ "eachResult", action.each_result }, { "name", action.name }, { "workflow", action.workflow },
			{ "drawing", action.drawing }, { "filter", action.filter }, { "preset", action.preset },
			{ "anchor", SpecToJson(action.anchor) }, { "parameters", EncodeDefinitions(action.parameters) },
			{ "format", action.text.format }, { "delimiter", action.text.delimiter }, { "valueSeparator", action.text.value_separator },
			{ "prefix", action.text.prefix }, { "suffix", action.text.suffix },
			{ "console", action.to_console }, { "clipboard", action.to_clipboard }, { "stdout", action.to_stdout } });
	return values;
}

std::vector<CalculationAction> DecodeCalculationActions(const QJsonArray& values)
{
	std::vector<CalculationAction> actions;
	for (const auto& value : values)
	{
		const auto object = value.toObject();
		CalculationAction action;
		const auto kind = object["kind"].toString();
		if (kind != "anchor" && kind != "drawing" && kind != "text")
			throw InvalidArg("Unknown calculation action.");
		// 引用された "false" などを既定値のtrueに読み替えると、意図せずクリップボードを上書きする。
		// ファイル経由でも直接渡したYAMLでも、指定を省略したときだけ既定値を使う。
		for (const auto key : { "console", "clipboard", "stdout", "eachResult" })
			if (object.contains(key) && !object.value(key).isBool())
				throw InvalidArg(std::string("Use true or false without quotes for calculation action: ") + key);
		action.kind = kind == "text" ? CalculationAction::Kind::Text : kind == "anchor" ? CalculationAction::Kind::Anchor : CalculationAction::Kind::Drawing;
		action.each_result = object["eachResult"].toBool(true);
		action.name = object["name"].toString();
		action.workflow = object["workflow"].toString();
		action.drawing = object["drawing"].toString();
		action.filter = object["filter"].toString();
		action.preset = object["preset"].toString();
		// GUIの保存形式には他のactionにもAnchorが含まれる。文字列出力だけの定義では省略できる。
		if (action.kind == CalculationAction::Kind::Anchor || object.contains("anchor"))
			action.anchor = SpecFromJson(object["anchor"].toObject());
		action.parameters = DecodeDefinitions(object["parameters"].toObject());
		action.text.format = object["format"].toString();
		action.text.delimiter = object["delimiter"].toString("\n");
		action.text.value_separator = object["valueSeparator"].toString("\t");
		action.text.prefix = object["prefix"].toString();
		action.text.suffix = object["suffix"].toString();
		action.to_console = object["console"].toBool(true);
		action.to_clipboard = object["clipboard"].toBool(true);
		action.to_stdout = object["stdout"].toBool();
		actions.push_back(std::move(action));
	}
	return actions;
}

QJsonObject EncodeCalculationPreset(const CalculationPreset& preset)
{
	return { { "version", 1 }, { "id", preset.id }, { "name", preset.name },
		{ "expressions", QJsonArray::fromStringList(preset.settings.expressions) }, { "mode", int(preset.settings.mode) },
		{ "definitions", EncodeDefinitions(preset.settings.definitions) }, { "selection", EncodeCalculationSelection(preset.selection) },
		{ "actions", EncodeCalculationActions(preset.actions) } };
}
CalculationPreset DecodeCalculationPreset(const QJsonObject& value)
{
	CalculationPreset preset;
	if (value["version"].toInt(1) != 1)
		throw InvalidArg("Unsupported calculation preset version.");
	preset.id = value["id"].toString().trimmed();
	preset.name = value["name"].toString().trimmed();
	const int mode = value["mode"].toInt(-1);
	if (preset.name.isEmpty() || mode < 0 || mode > 2)
		throw InvalidArg("Calculation presets require a name and a valid mode.");
	preset.settings.mode = CalculationMode(mode);
	if (value["expressions"].isArray())
		for (const auto& expression : value["expressions"].toArray())
		{
			if (!expression.isString() || expression.toString().trimmed().isEmpty())
				throw InvalidArg("Calculation expressions must be nonempty strings.");
			preset.settings.expressions.append(expression.toString());
		}
	else if (value["expression"].isString())
		preset.settings.expressions = value["expression"].toString().split('\n');
	if (preset.settings.expressions.isEmpty() || preset.settings.expressions.contains(QString()))
		throw InvalidArg("Add at least one calculation expression.");
	preset.settings.definitions = DecodeDefinitions(value["definitions"].toObject());
	preset.selection = DecodeCalculationSelection(value["selection"].toObject());
	preset.actions = DecodeCalculationActions(value["actions"].toArray());
	if (value.contains("format") || !value.contains("actions"))
	{
		// 旧保存形式の暗黙の文字列出力は、移行時に通常のactionへ変換する。
		CalculationAction text;
		text.kind = CalculationAction::Kind::Text;
		text.name = "Text output";
		text.text = { value["format"].toString(), value["delimiter"].toString("\n"),
			value["valueSeparator"].toString("\t"), value["prefix"].toString(), value["suffix"].toString() };
		text.to_stdout = value["stdout"].toBool();
		preset.actions.insert(preset.actions.begin(), std::move(text));
	}
	return preset;
}

QString UserCalculationPath(const QString& id, const QString& name)
{
	// 名前で内容を識別でき、同名や使用不可文字の置換でも衝突しない保存名にする。
	// 読込時の識別はYAML内のIDを使うため、利用者がファイル名を変更してもよい。
	static const QRegularExpression valid("^[A-Za-z0-9][A-Za-z0-9_.-]*$");
	if (!valid.match(id).hasMatch())
		throw InvalidArg("Calculation ID must use letters, digits, dots, underscores or hyphens.");
	static const QRegularExpression forbidden(R"([<>:"/\\|?*\x00-\x1f])");
	auto filename = name.trimmed().left(64).replace(forbidden, "_");
	if (!filename.isEmpty() && filename.at(filename.size() - 1).isHighSurrogate())
		filename.chop(1);
	if (filename.isEmpty())
		filename = "Calculation";
	return QDir(UserResourceDirectory(ResourceKind::Calculation)).filePath(filename + " (" + id + ").yaml");
}

std::optional<std::vector<size_t>> MatchCalculationPreset(const CalculationPreset& preset, const std::vector<CalculationObjectType>& types)
{
	const auto& rule = preset.selection;
	const auto mode = preset.settings.mode;
	if (mode < CalculationMode::Rows || mode > CalculationMode::Combined ||
		(rule.repeated_type && mode == CalculationMode::Combined))
		return std::nullopt;
	auto order = MatchCalculationSelection(rule, types);
	if (order && mode == CalculationMode::ConsecutivePairs && order->size() - size_t(rule.anchors) < 2)
		return std::nullopt;
	return order;
}

std::optional<CalculationEditorState> LastCalculation()
{
	const auto stored = QJsonArray::fromVariantList(QSettings().value("Calculate/lastRun").toList());
	if (stored.isEmpty())
		return std::nullopt;
	const auto value = stored.first().toObject();
	CalculationEditorState state;
	state.preset = DecodeCalculationPreset(value["preset"].toObject());
	for (const auto& entry : value["inputs"].toArray())
	{
		const auto input = entry.toObject();
		CalculationInputChoice choice;
		choice.type = { input["workflow"].toString(), input["draw"].toString(), input["anchor"].toBool() };
		for (const auto& name : input["extracts"].toArray())
			choice.extracts.append(name.toString());
		choice.context = input["context"].toInt();
		choice.object = input["object"].toString();
		if (choice.context < 0 || choice.context > choice.extracts.size())
			throw InvalidArg("Invalid input choice in the last calculation.");
		state.inputs.push_back(std::move(choice));
	}
	return state;
}
void SaveLastCalculation(const CalculationEditorState& state)
{
	QJsonArray inputs;
	for (const auto& input : state.inputs)
		inputs.append(QJsonObject{ { "workflow", input.type.workflow }, { "draw", input.type.drawing }, { "anchor", input.type.anchor },
			{ "extracts", QJsonArray::fromStringList(input.extracts) }, { "context", input.context }, { "object", input.object } });
	// QSettingsの階層キー展開を避け、一件の実行状態を一つの値として保存する。
	// 別ファイルのスナップショットではなく、ダイアログの復元に使う通常のアプリ設定。
	QSettings settings;
	settings.setValue("Calculate/lastRun", QJsonArray{ QJsonObject{
		{ "preset", EncodeCalculationPreset(state.preset) }, { "inputs", inputs } } }.toVariantList());
	settings.remove("Calculate/expression");
}

void WriteCalculationPreset(const CalculationPreset& preset, const QString& path)
{
	if (preset.id.isEmpty())
		throw InvalidArg("Calculation presets require an ID.");
	const auto value = EncodeCalculationPreset(preset);
	DecodeCalculationPreset(value);
	if (IsBundledResource(path, ResourceKind::Calculation))
		throw InvalidArg("Bundled calculations are read-only. Save a new user preset instead.");
	if (!QDir().mkpath(QFileInfo(path).absolutePath()))
		throw InvalidArg(("Cannot create directory for " + path).toStdString());
	QSaveFile file(path);
	const auto bytes = WriteYaml(value);
	if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
		throw InvalidArg((path + ": " + file.errorString()).toStdString());
}
std::vector<FileCalculation> FileCalculations(QStringList directories)
{
	if (directories.isEmpty())
		directories = ResourceDirectories(ResourceKind::Calculation);
	std::vector<FileCalculation> result;
	QMap<QString, QString> ids;
	for (const auto& directory : directories)
		for (const auto& entry : QDir(directory).entryInfoList({ "*.yaml", "*.yml" }, QDir::Files, QDir::Name))
		{
			QFile file(entry.absoluteFilePath());
			if (!file.open(QIODevice::ReadOnly))
				throw InvalidArg((file.fileName() + ": " + file.errorString()).toStdString());
			CalculationPreset preset;
			try
			{
				preset = DecodeCalculationPreset(ReadYaml(file.readAll()));
				if (preset.id.isEmpty())
					throw InvalidArg("Calculation presets require an ID.");
			}
			catch (const adapt::Exception& error)
			{
				throw InvalidArg((file.fileName() + ": " + QString::fromUtf8(error.what())).toStdString());
			}
			catch (const std::exception& error)
			{
				throw InvalidArg((file.fileName() + ": " + QString::fromUtf8(error.what())).toStdString());
			}
			if (ids.contains(preset.id))
				throw InvalidArg(("Duplicate calculation ID " + preset.id + ":\n" + ids[preset.id] + "\n" + file.fileName()).toStdString());
			ids.insert(preset.id, file.fileName());
			result.push_back({ std::move(preset), file.fileName(), IsBundledResource(file.fileName(), ResourceKind::Calculation) });
		}
	return result;
}
void MigrateCalculationPresets()
{
	QSettings settings;
	if (!settings.contains("Calculate/presets"))
		return;
	const auto old = QJsonArray::fromVariantList(settings.value("Calculate/presets").toList());
	std::vector<CalculationPreset> presets;
	for (const auto& entry : old)
	{
		auto preset = DecodeCalculationPreset(entry.toObject());
		// 中断後の再起動でも同じ移行先を使い、重複ファイルを作らない。
		preset.id = "legacy-" + QString::fromLatin1(QCryptographicHash::hash(preset.name.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
		presets.push_back(std::move(preset));
	}
	for (const auto& preset : presets)
	{
		const auto path = UserCalculationPath(preset.id, preset.name);
		if (QFile::exists(path))
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly) || EncodeCalculationPreset(DecodeCalculationPreset(ReadYaml(file.readAll()))) != EncodeCalculationPreset(preset))
				throw InvalidArg(("Calculation migration conflicts with " + path).toStdString());
		}
		else
			WriteCalculationPreset(preset, path);
	}
	// 全件の書込成功後だけ旧保存値を除去する。バックアップや設定複製は残さない。
	settings.remove("Calculate/presets");
	settings.sync();
	if (settings.status() != QSettings::NoError)
		throw InvalidArg("Cannot finish calculation preset migration.");
}
} // namespace adapt::ive
