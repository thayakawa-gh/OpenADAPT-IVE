#include <QStandardPaths>
#include <IVE/Core/ApplicationSettings.h>
#include <IVE/Calculation/CalculationSelection.h>
#include <IVE/Core/Yaml.h>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonArray>
#include <iostream>
#include <stdexcept>

using namespace adapt::ive;
void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}
int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		QTemporaryDir directory;
		const auto path = directory.filePath("settings.yaml");
		auto values = DefaultSettings();
		values["Window/geometry"] = QByteArray("\x00\xff\x42", 3);
		values["Window/plotFloatingWidth"] = 560;
		values["Window/plotFloatingHeight"] = 370;
		values["Window/plotKeepFloating"] = true;
		values["Shortcuts/Save / export"] = "Ctrl+Shift+S";
		values["Mouse/bindings"] = WriteYaml(QJsonObject{ { "Ctrl+LeftButton", "MulPick" } });
		const CalculationObjectType first{ "tracks", "draw" }, second{ "other_tracks", "draw" };
		const CalculationSelectionRule rule{ { first, second }, 0, true };
		values["Calculate/presets"] = QJsonArray{ QJsonObject{
													  { "name", "Angle" }, { "expression", "atan2(ay, ax)\nax" }, { "mode", 0 },
													  { "delimiter", "\t" }, { "prefix", "<" }, { "stdout", true },
													  { "selection", EncodeCalculationSelection(rule) } } }
										  .toVariantList();
		{
			QSettings settings(path, YamlSettingsFormat());
			for (auto it = values.begin(); it != values.end(); ++it)
				settings.setValue(it.key(), *it);
			settings.sync();
			Check(settings.status() == QSettings::NoError, "Save YAML settings");
		}
		QFile file(path);
		Check(file.open(QIODevice::ReadOnly), "Read YAML file");
		auto bytes = file.readAll();
		Check(bytes.contains("\"DepthPeeling\"") && bytes.contains("\"Geometry\"") && bytes.contains("\"Base64\""), "Settings keys are PascalCase");
		auto parsed = DecodeSettings(bytes);
		file.close();
		Check(parsed["Window/geometry"].toByteArray() == values["Window/geometry"], "Binary layout survives");
		Check(bytes.contains("\"PlotFloatingWidth\"") && bytes.contains("\"PlotFloatingHeight\"") && bytes.contains("\"PlotKeepFloating\"") &&
				parsed["Window/plotFloatingWidth"].toInt() == 560 && parsed["Window/plotFloatingHeight"].toInt() == 370 &&
				parsed["Window/plotKeepFloating"].toBool(),
			"Plot View floating size and docking preference survive the settings round trip");
		Check(parsed["View/background"].toStringList() == QStringList{ "#000000", "#000000" }, "Black default");
		// 再起動時に既定値を補っても、PlotのX・Yと同名の3D軸設定が重複してはならない。
		Check(parsed.contains("Axes/X/grid") && parsed.contains("Axes/Y/grid") && parsed.contains("Plot/gnuplot"),
			"Axis groups and the Gnuplot path survive the settings round trip");
		auto reloaded = DefaultSettings();
		reloaded.insert(parsed);
		Check(!EncodeSettings(reloaded).isEmpty(), "Settings can be saved again after filling defaults");
		Check(bytes.contains("\"CurrentWidth\"") && bytes.contains("\"AllWidth\"") && bytes.contains("\"HighlightWidth\"") &&
				parsed["Find/currentWidth"].toInt() == 5 && parsed["Find/allWidth"].toInt() == 5 && parsed["Selection/highlightWidth"].toInt() == 3,
			"Independent highlight widths survive the settings round trip");
		Check(parsed["Shortcuts/Save / export"] == values["Shortcuts/Save / export"], "Action names preserve slash");
		Check(ReadYaml(parsed["Mouse/bindings"].toByteArray())["Ctrl+LeftButton"] == "MulPick", "Editable mouse map");
		Check(parsed["Calculate/presets"].toList() == values["Calculate/presets"].toList(), "Calculation preset round trip");
		// メモリ内の比較だけではなく、保存されたYAMLを読み直した条件で照合する。
		const auto presets = QJsonArray::fromVariantList(parsed["Calculate/presets"].toList());
		const auto restored_rule = DecodeCalculationSelection(presets.first().toObject()["selection"].toObject());
		Check(MatchCalculationSelection(restored_rule, { second, first }) == std::vector<size_t>{ 1, 0 },
			"Reloaded selection conditions preserve workflow identity and AnyOrder");
		const auto exported = WriteYaml(QJsonObject{ { "calculations", presets } });
		Check(exported.contains("\"Selection\"") && exported.contains("\"Workflow\"") && exported.contains("\"AnyOrder\""),
			"Calculation export uses PascalCase keys");
		Check(ReadYaml(exported)["calculations"].toArray() == presets, "Calculation export and import preserve selection conditions");
		QSettings settings(path, YamlSettingsFormat());
		Check(settings.value("Selection/listLimit").toInt() == 1000, "Initial list limit");
		parsed["Selection/listLimit"] = 7;
		parsed["Axes/Z/lineColor"] = "#ff0000";
		Check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "External editor open");
		file.write(EncodeSettings(parsed));
		file.close();
		settings.sync();
		Check(settings.value("Selection/listLimit").toInt() == 7, "External edit reload");
		Check(settings.value("Axes/Z/lineColor").toString() == "#ff0000", "Axis settings reload");
		for (const auto& text : { "Selection: {listLimit: -1}", "View: {background: [red]}", "Recording: {fps: 0}", "Axes: {flyMode: 9}",
				 "Find: {CurrentWidth: 0}", "Find: {AllWidth: 21}", "Selection: {HighlightWidth: 2.5}" })
		{
			bool rejected = false;
			try
			{
				(void)DecodeSettings(text);
			}
			catch (const std::exception&)
			{
				rejected = true;
			}
			Check(rejected, "Invalid external settings rejected");
		}
		std::cout << "Settings passed\n";
		return 0;
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << '\n';
		return 1;
	}
}
