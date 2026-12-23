#include <IVE/Tests/ReaderFixture.h>
#include <IVE/Core/ResourcePaths.h>
#include <IVE/Calculation/CalculationPreset.h>
#include <IVE/Core/ApplicationSettings.h>
#include <IVE/Core/FileReaders.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Workflow.h>
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <iostream>
#include <algorithm>

using namespace adapt;
using namespace adapt::ive;

namespace
{
void Check(bool value, const char* message)
{
	if (!value)
		throw InvalidArg(message);
}
template <class Action>
void Rejects(Action action, const QString& first, const QString& second)
{
	try
	{
		action();
	}
	catch (const adapt::Exception& error)
	{
		const auto message = QString::fromUtf8(error.what());
		Check(message.contains(first) && message.contains(second), "Conflict must identify both files");
		return;
	}
	throw InvalidArg("Expected duplicate resource rejection.");
}
void Write(const QString& path, const QByteArray& bytes)
{
	QFile file(path);
	Check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "Write test resource");
}
}
int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	QTemporaryDir directory;
	QCoreApplication::setApplicationName("IVE-resources-" + QFileInfo(directory.path()).fileName());
	QCoreApplication::setOrganizationName(QCoreApplication::applicationName());
	QSettings::setDefaultFormat(YamlSettingsFormat());
	QSettings::setPath(YamlSettingsFormat(), QSettings::UserScope, directory.path());
	const auto previous_root = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
		.filePath("OpenADAPT/" + QCoreApplication::applicationName());
	const auto cleanup = qScopeGuard([&]
		{
			QDir(UserResourceRoot()).removeRecursively();
			QDir(previous_root).removeRecursively();
		});
	try
	{
		// 通常設定の旧QSettings配置と追加ファイルの旧Local配置を別々に再現する。
		QString previous_settings;
		{
			// 旧配置は拡張子が.yamlだった。試験専用の組織・アプリ名で実際の設定と分ける。
			const QSettings location(QSettings::IniFormat, QSettings::UserScope, "OpenADAPT", QCoreApplication::applicationName());
			const auto path = QFileInfo(location.fileName()).dir().filePath(QCoreApplication::applicationName() + ".yaml");
			QSettings settings(path, YamlSettingsFormat());
			settings.setValue("Selection/listLimit", 123);
			settings.sync();
			Check(settings.status() == QSettings::NoError, "Create legacy settings");
			previous_settings = settings.fileName();
		}
		for (const auto& subdirectory : { "workflows/nested", "calculations", "plugins/readers" })
		{
			const auto folder = QDir(previous_root).filePath(subdirectory);
			Check(QDir().mkpath(folder), "Create legacy resource directory");
			Write(QDir(folder).filePath("migration.txt"), "unchanged content");
		}
		InitializeSettings();
		Check(QSettings().fileName() == QDir(UserResourceRoot()).filePath(QCoreApplication::applicationName() + ".user.yaml"),
			"Settings and resources share one application folder without an organization parent");
		Check(!QFile::exists(previous_settings) && QSettings().value("Selection/listLimit").toInt() == 123,
			"Settings move without losing values or leaving a snapshot");
		InitializeUserResources();
		Check(!QDir(previous_root).exists(), "Migration removes empty legacy application directories");
		for (const auto& subdirectory : { "workflows/nested", "calculations", "plugins/readers" })
		{
			QFile moved(QDir(UserResourceRoot()).filePath(QString(subdirectory) + "/migration.txt"));
			Check(moved.open(QIODevice::ReadOnly) && moved.readAll() == "unchanged content", "Resources move with their names and contents intact");
		}
		InitializeSettings();
		InitializeUserResources();
		Check(QSettings().value("Selection/listLimit").toInt() == 123, "Repeated startup preserves migrated settings");
		for (const auto kind : { ResourceKind::Workflow, ResourceKind::Calculation, ResourceKind::Reader })
			Check(ResourceDirectories(kind) == QStringList{ BundledResourceDirectory(kind), UserResourceDirectory(kind) }, "Only bundled and user locations are searched");
		CalculationPreset preset;
		preset.id = "pair-test";
		preset.name = "Pair test";
		preset.settings.expressions = { "r0:x-r1:x" };
		preset.settings.mode = CalculationMode::Combined;
		preset.selection = { { { "tracks", "draw" }, { "tracks", "draw" } }, 0, true };
		CalculationAction output;
		output.kind = CalculationAction::Kind::Text;
		preset.actions = { output };
		CalculationEditorState last;
		last.preset = preset;
		last.inputs = { { { "tracks", "draw" }, { "First extract", "Second extract" }, 2, "Track row 1" } };
		SaveLastCalculation(last);
		QSettings().sync();
		QFile settings_file(QSettings().fileName());
		Check(settings_file.open(QIODevice::ReadOnly), "Read persisted editor state");
		const auto saved_settings = DecodeSettings(settings_file.readAll());
		settings_file.close();
		Check(saved_settings.value("Calculate/lastRun") == QSettings().value("Calculate/lastRun"),
			"Editor state survives the application's YAML key conversion");
		const auto restored = LastCalculation();
		Check(restored && EncodeCalculationPreset(restored->preset) == EncodeCalculationPreset(last.preset) &&
			restored->inputs.size() == 1 && restored->inputs[0].type == last.inputs[0].type && restored->inputs[0].context == 2 &&
			restored->inputs[0].extracts == last.inputs[0].extracts && restored->inputs[0].object == "Track row 1",
			"Last run retains preset identity, definitions, actions and calculation data choices");
		const auto path = UserCalculationPath(preset.id, preset.name);
		Check(QFileInfo(path).fileName() == "Pair test (pair-test).yaml", "Initial filename identifies the preset by name");
		Check(QFileInfo(UserCalculationPath("japanese", "最短距離:/試験")).fileName() == "最短距離__試験 (japanese).yaml",
			"Portable filenames preserve Japanese names and replace only forbidden characters");
		WriteCalculationPreset(preset, path);
		auto files = FileCalculations({ UserResourceDirectory(ResourceKind::Calculation) });
		Check(files.size() == 1 && EncodeCalculationPreset(files.front().preset) == EncodeCalculationPreset(preset), "A dropped YAML file is immediately discoverable");
		preset.settings.expressions = { "r0:x+r1:x" };
		WriteCalculationPreset(preset, path);
		Check(FileCalculations({ UserResourceDirectory(ResourceKind::Calculation) }).front().preset.settings.expressions == preset.settings.expressions,
			"Overwriting a file updates the next discovery without importing or restarting");
		const auto duplicate = QDir(UserResourceDirectory(ResourceKind::Calculation)).filePath("duplicate.yaml");
		WriteCalculationPreset(preset, duplicate);
		Rejects([&] { FileCalculations({ UserResourceDirectory(ResourceKind::Calculation) }); }, path, duplicate);
		QFile::remove(duplicate);
		Rejects([&] { WriteCalculationPreset(preset, QDir(BundledResourceDirectory(ResourceKind::Calculation)).filePath("blocked.yaml")); }, "read-only", "Bundled");
		// 環境設定からの移行は一度だけ。再実行でも複製を作らず、失敗時には旧値を残す。
		QJsonObject legacy{ { "name", "Legacy" }, { "expression", "1+2" }, { "mode", 0 }, { "format", "{:d}" } };
		QSettings().setValue("Calculate/presets", QJsonArray{ legacy }.toVariantList());
		MigrateCalculationPresets();
		Check(!QSettings().contains("Calculate/presets"), "Migration removes the old setting after success");
		files = FileCalculations({ UserResourceDirectory(ResourceKind::Calculation) });
		Check(files.size() == 2, "Migration writes one file per preset");
		QSettings().setValue("Calculate/presets", QJsonArray{ legacy }.toVariantList());
		MigrateCalculationPresets();
		Check(FileCalculations({ UserResourceDirectory(ResourceKind::Calculation) }).size() == 2, "Interrupted migration can resume without duplicate files");
		legacy["expression"] = "5";
		QSettings().setValue("Calculate/presets", QJsonArray{ legacy }.toVariantList());
		Rejects([] { MigrateCalculationPresets(); }, "conflicts", "legacy-");
		Check(QSettings().contains("Calculate/presets"), "Failed migration retains the old data");
		QSettings().remove("Calculate/presets");

		WorkflowDocument document;
		document.id = "resource-test";
		document.name = "User workflow";
		WorkflowNode node;
		node.id = "reader";
		ReaderSettings reader;
		reader.library = "IVEFixture";
		node.settings = reader;
		document.nodes[node.id] = node;
		test::ReaderFixture fixture;
		fixture.Set(document, node.id, "[{\"x\":1}]");
		const auto workflow_path = QDir(UserResourceDirectory(ResourceKind::Workflow)).filePath("user.yaml");
		Write(workflow_path, WriteWorkflow(document));
		const auto workflows = FileWorkflows();
		Check(std::ranges::any_of(workflows, [](const auto& workflow) { return workflow.id == "resource-test"; }), "Default workflow discovery includes user files");
		const auto duplicate_workflow = QDir(UserResourceDirectory(ResourceKind::Workflow)).filePath("duplicate.yaml");
		Write(duplicate_workflow, WriteWorkflow(document));
		Rejects([] { FileWorkflows(); }, workflow_path, duplicate_workflow);
		QFile::remove(duplicate_workflow);

		const auto readers = DiscoverFileReaders({ BundledResourceDirectory(ResourceKind::Reader) });
		Check(!readers.empty(), "Bundled Reader fixture exists");
		const auto reader_path = QDir(UserResourceDirectory(ResourceKind::Reader)).filePath(QFileInfo(readers.front().library).fileName());
		Check(QFile::copy(readers.front().library, reader_path), "Place a user Reader");
		Rejects([] { DiscoverFileReaders(); }, reader_path, readers.front().library);
		const auto renamed = QDir(UserResourceDirectory(ResourceKind::Reader)).filePath("User-" + QFileInfo(reader_path).fileName());
		Check(QFile::rename(reader_path, renamed), "Rename user Reader");
		Check(ResolveFileReader(DiscoverFileReaders(), QFileInfo(renamed).fileName()).library == QFileInfo(renamed).canonicalFilePath(), "User Reader is resolved from the default location");
		std::cout << "Resource file tests passed\n";
		return 0;
	}
	catch (const adapt::Exception& error)
	{
		std::cerr << error.what() << '\n';
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
	}
	return 1;
}
