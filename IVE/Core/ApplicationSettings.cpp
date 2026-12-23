#include <IVE/Core/ApplicationSettings.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Core/ResourcePaths.h>
#include <QCoreApplication>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QIODevice>
#include <QColor>
#include <stdexcept>
#include <cmath>

namespace adapt::ive
{
QSettings::SettingsMap DefaultSettings()
{
	QSettings::SettingsMap values{
		{ "View/background", QStringList{ "#000000", "#000000" } },
		{ "View/gradient", false }, { "View/depthPeeling", true },
		{ "View/maxPeels", 100 }, { "View/occlusionRatio", .1 },
		{ "View/parallelProjection", true }, { "View/scaleFactor", 0. },
		{ "Axes/flyMode", 3 }, { "Axes/gridLineLocation", 2 },
		{ "Selection/listLimit", 1000 }, { "Selection/highlightLimit", 500 },
		{ "Plot/gnuplot", "" },
		{ "Recording/ffmpeg", "ffmpeg" }, { "Recording/encoder", "libx264" },
		{ "Recording/fps", 25 }, { "Recording/crf", 23 },
		{ "Recording/preset", "veryfast" },
		{ "Files/historyLimit", 10 },
		{ "Properties/colorStep", .01 }, { "Properties/lineWidthStep", .1 },
		{ "Properties/pointSizeStep", .1 }, { "Properties/opacityStep", .05 },
		{ "Properties/ambientStep", .05 }, { "Properties/diffuseStep", .05 },
		{ "Properties/specularStep", .05 }, { "Properties/specularPowerStep", .05 }
	};
	for (const auto& style : HighlightSettings)
	{
		values[style.color_key] = QString::fromLatin1(style.color);
		values[style.width_key] = style.width;
	}
	for (const auto* axis : { "X", "Y", "Z" })
	{
		const auto prefix = QString("Axes/%1/").arg(axis);
		values[prefix + "grid"] = false;
		values[prefix + "innerGrid"] = false;
		values[prefix + "lineColor"] = "#ffffff";
		values[prefix + "textColor"] = "#ffffff";
	}
	QJsonObject bindings{ { "LeftButton+Move", "Rotate" }, { "Shift+LeftButton+Move", "Pan" },
		{ "Ctrl+LeftButton+Move", "Spin" }, { "Ctrl+Shift+LeftButton+Move", "Dolly" },
		{ "MiddleButton+Move", "Pan" }, { "RightButton+Move", "Dolly" },
		{ "WheelForward", "DollyIn" }, { "WheelBackward", "DollyOut" }, { "RightButton", "ContextMenu" } };
	for (int mask = 0; mask < 8; ++mask)
	{
		QString key;
		if (mask & 1)
			key += "Ctrl+";
		if (mask & 2)
			key += "Shift+";
		if (mask & 4)
			key += "Alt+";
		key += "LeftButton";
		QString function = mask & 1 ? "Mul" : "";
		function += (mask & 6) == 6 ? "Rel2Pick" : mask & 4 ? "Rel1Pick"
			: mask & 2										? "Rel0Pick"
															: "Pick";
		bindings[key] = function;
	}
	values["Mouse/bindings"] = WriteYaml(bindings);
	return values;
}

QSettings::SettingsMap DecodeSettings(const QByteArray& bytes)
{
	const auto root = ReadYaml(bytes, YamlKeys::ApplicationSettings);
	QSettings::SettingsMap result;
	auto append = [&](const QString& key, const QJsonValue& value)
	{
		if (value.isObject() && value.toObject().contains("base64"))
			result[key] = QByteArray::fromBase64(value.toObject()["base64"].toString().toLatin1());
		else if (key == "Mouse/bindings" && value.isObject())
			result[key] = WriteYaml(value.toObject());
		else
			result[key] = value.toVariant();
	};
	// 以前の環境設定エクスポートも読み込める。通常保存はセクションごとのYAMLにする。
	if (root["settingsVersion"].toInt() == 1 && root["values"].isObject())
	{
		const auto values = root["values"].toObject();
		for (auto it = values.begin(); it != values.end(); ++it)
			append(it.key(), *it);
	}
	else
	{
		auto visit = [&](auto&& self, const QString& prefix, const QJsonObject& object) -> void
		{
			for (auto it = object.begin(); it != object.end(); ++it)
			{
				const auto key = prefix.isEmpty() ? it.key() : prefix + '/' + it.key();
				if (it->isObject() && key != "Mouse/bindings" && !it->toObject().contains("base64"))
					self(self, key, it->toObject());
				else
					append(key, *it);
			}
		};
		for (auto group = root.begin(); group != root.end(); ++group)
		{
			if (!group->isObject())
				throw std::runtime_error("Each settings section must be a mapping.");
			visit(visit, group.key() == "General" ? QString() : group.key(), group->toObject());
		}
	}
	ValidateSettings(result);
	return result;
}

QByteArray EncodeSettings(const QSettings::SettingsMap& values)
{
	QJsonObject root;
	auto insert = [&](auto&& self, QJsonObject& object, const QStringList& path, qsizetype depth, const QJsonValue& value) -> void
	{
		if (depth + 1 == path.size())
			object[path[depth]] = value;
		else
		{
			auto child = object[path[depth]].toObject();
			self(self, child, path, depth + 1, value);
			object[path[depth]] = child;
		}
	};
	for (auto it = values.begin(); it != values.end(); ++it)
	{
		auto path = it.key().split('/');
		if (path.size() == 1)
			path.prepend("General");
		QJsonValue value;
		if (it.key() == "Mouse/bindings" && it->metaType().id() == QMetaType::QByteArray)
			value = ReadYaml(it->toByteArray());
		else if (it->metaType().id() == QMetaType::QByteArray)
			value = QJsonObject{ { "base64", QString::fromLatin1(it->toByteArray().toBase64()) } };
		else
			value = QJsonValue::fromVariant(*it);
		insert(insert, root, path, 0, value);
	}
	return WriteYaml(root, YamlKeys::ApplicationSettings);
}

void ValidateSettings(const QSettings::SettingsMap& values)
{
	auto number = [&](const QString& key, double minimum, double maximum, bool integer = false)
	{
		if (!values.contains(key))
			return;
		bool valid = false;
		const auto value = values[key].toDouble(&valid);
		if (!valid || !std::isfinite(value) || value < minimum || value > maximum ||
			(integer && value != std::floor(value)))
			throw std::runtime_error(("Invalid setting: " + key).toStdString());
	};
	number("Selection/listLimit", 0, 1000000, true);
	number("Selection/highlightLimit", 0, 1000000, true);
	for (const auto& style : HighlightSettings)
	{
		number(style.width_key, 1, 20, true);
		if (values.contains(style.color_key) && !QColor(values.value(style.color_key).toString()).isValid())
			throw std::runtime_error(std::string("Invalid color: ") + style.color_key);
	}
	number("View/maxPeels", 1, 1000, true);
	number("View/occlusionRatio", 0, 1);
	number("View/scaleFactor", 0, 8);
	number("Axes/flyMode", 0, 4, true);
	number("Axes/gridLineLocation", 0, 2, true);
	number("Files/historyLimit", 0, 10000, true);
	number("Recording/fps", 1, 120, true);
	number("Recording/crf", 0, 51, true);
	for (auto it = values.begin(); it != values.end(); ++it)
	{
		if (it.key().startsWith("Properties/") && it.key().endsWith("Step"))
			number(it.key(), 1e-9, 100);
		if (it.key().startsWith("Axes/") && it.key().endsWith("Color") && !QColor(it->toString()).isValid())
			throw std::runtime_error(("Invalid color: " + it.key()).toStdString());
	}
	if (values.contains("View/background"))
	{
		const auto colors = values["View/background"].toStringList();
		if (colors.size() != 2 || !QColor(colors[0]).isValid() || !QColor(colors[1]).isValid())
			throw std::runtime_error("View/background must contain two colors.");
	}
}

static QSettings::Format RegisterYamlFormat(const QString& extension)
{
	return QSettings::registerFormat(extension, [](QIODevice& device, QSettings::SettingsMap& values)
		{
			try
			{
				const auto bytes = device.readAll();
				values = bytes.trimmed().isEmpty() ? QSettings::SettingsMap{} : DecodeSettings(bytes);
				return true;
			}
			catch (...)
			{
				return false;
			}
		},
		[](QIODevice& device, const QSettings::SettingsMap& values)
		{
			try
			{
				const auto bytes = EncodeSettings(values);
				return device.write(bytes) == bytes.size();
			}
			catch (...)
			{
				return false;
			}
		},
		Qt::CaseSensitive);
}

QSettings::Format YamlSettingsFormat()
{
	// アプリケーション名と保存フォルダは共通にし、ローカル設定と通常設定を拡張子で区別する。
	static const auto format = RegisterYamlFormat("user.yaml");
	return format;
}

void InitializeSettings()
{
	// 通常起動時だけ、保存先を切り替える前に移行元を取得する。
	const bool migrate = UserDataDirectoryOverride().isEmpty();
	const auto previous_name = PreviousApplicationName();
	QString previous_path;
	if (migrate)
	{
		static const auto previous_format = RegisterYamlFormat("yaml");
		const QSettings previous(previous_format, QSettings::UserScope, "OpenADAPT", previous_name);
		previous_path = previous.fileName();
	}
	QSettings::setDefaultFormat(YamlSettingsFormat());
	const auto root = UserResourceRoot();
	QSettings::setPath(YamlSettingsFormat(), QSettings::UserScope, QFileInfo(root).absolutePath());
	const auto path = QSettings().fileName();
	if (migrate && !QFileInfo::exists(path) && QFileInfo::exists(previous_path))
	{
		// 通常設定も追加ファイルと同じLocal領域へ移す。バックアップは作成しない。
		QSettings previous(previous_path, YamlSettingsFormat());
		if (previous.status() != QSettings::NoError)
			throw std::runtime_error(("Cannot read settings: " + previous_path).toStdString());
		if (!QDir().mkpath(root) || !QFile::rename(previous_path, path))
			throw std::runtime_error(("Cannot move settings: " + previous_path + " -> " + path).toStdString());
	}
	QSettings settings;
	const bool first = !QFileInfo::exists(settings.fileName());
	if (settings.status() != QSettings::NoError)
		throw std::runtime_error(("Cannot read settings: " + settings.fileName()).toStdString());
	// 別環境の初回起動ではレジストリ等からも設定を引き継がず、既定値から始める。
	if (migrate && first)
	{
		QSettings previous(QSettings::NativeFormat, QSettings::UserScope,
			"OpenADAPT", previous_name);
		for (const auto& key : previous.allKeys())
			settings.setValue(key, previous.value(key));
		// 移行版の既定の青い背景だけを置換し、利用者が保存した他の色は維持する。
		if (settings.value("View/background").toStringList() == QStringList{ "#0e121a", "#242e3b" })
			settings.remove("View/background");
	}
	const auto defaults = DefaultSettings();
	for (auto it = defaults.begin(); it != defaults.end(); ++it)
		if (!settings.contains(it.key()))
			settings.setValue(it.key(), *it);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		const auto message = "Cannot save settings: " + settings.fileName() + ". Set IVE_USER_DATA_DIR to a writable absolute directory.";
		throw std::runtime_error(message.toStdString());
	}
}
} // namespace adapt::ive
