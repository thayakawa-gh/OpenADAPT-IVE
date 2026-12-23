#ifndef ADAPT_IVE_CORE_APPLICATIONSETTINGS_H
#define ADAPT_IVE_CORE_APPLICATIONSETTINGS_H

#include <QSettings>
#include <QByteArray>
#include <array>

namespace adapt::ive
{
// 通常選択、Find next、Find allの順。初期設定、設定画面、描画時の既定値を同じ表から取得する。
struct HighlightSetting
{
	const char* color_key;
	const char* width_key;
	const char* color;
	int width;
};
inline constexpr std::array<HighlightSetting, 3> HighlightSettings{ {
	{ "Selection/color", "Selection/highlightWidth", "#ffffff", 3 },
	{ "Find/currentColor", "Find/currentWidth", "#ffff00", 5 },
	{ "Find/allColor", "Find/allWidth", "#00ffff", 5 },
} };

QSettings::Format YamlSettingsFormat();
QSettings::SettingsMap DecodeSettings(const QByteArray& bytes);
QByteArray EncodeSettings(const QSettings::SettingsMap& values);
QSettings::SettingsMap DefaultSettings();
void InitializeSettings();
void ValidateSettings(const QSettings::SettingsMap& values);
} // namespace adapt::ive

#endif
