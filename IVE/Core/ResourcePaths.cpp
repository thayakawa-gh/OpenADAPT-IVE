#include <IVE/Core/ResourcePaths.h>
#include <IVE/Core/Yaml.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QStandardPaths>
#include <filesystem>
#include <stdexcept>

namespace adapt::ive
{
namespace
{
QString Subdirectory(ResourceKind kind)
{
	switch (kind)
	{
	case ResourceKind::Workflow:
		return "workflows";
	case ResourceKind::Calculation:
		return "calculations";
	case ResourceKind::Reader:
		return "plugins/readers";
	}
	throw std::logic_error("Unknown resource kind.");
}

void MoveResources(const QDir& previous, const QDir& destination)
{
	if (!previous.exists())
		return;
	if (!QDir().mkpath(destination.absolutePath()))
		throw std::runtime_error(("Cannot create resource directory: " + destination.absolutePath()).toStdString());
	// ファイル名とサブフォルダを維持して移動する。移行途中からの再開時も複製を残さない。
	for (const auto& entry : previous.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
	{
		const auto target = destination.filePath(entry.fileName());
		if (entry.isDir() && !entry.isSymLink())
			MoveResources(QDir(entry.absoluteFilePath()), QDir(target));
		else if (!QFile::rename(entry.absoluteFilePath(), target))
			throw std::runtime_error(("Cannot move resource: " + entry.absoluteFilePath() + " -> " + target).toStdString());
	}
	// 空になった旧フォルダだけを除去する。他アプリのファイルには触れない。
	QDir().rmdir(previous.absolutePath());
}
} // namespace
QString PreviousApplicationName()
{
	// 試験は固有のアプリケーション名を使う。実際の旧設定を探索・移動しない。
	const auto name = QCoreApplication::applicationName();
	return name == "ADAPT-IVE" && !QStandardPaths::isTestModeEnabled() ? QStringLiteral("OpenADAPT-IVE") : name;
}
QString UserDataLocation::Resolve(const QString& path) const
{
	// ドライブだけを指定した相対パスやルートだけの指定は起動元により意味が変わる。
	const auto native = std::filesystem::path(path.toStdU16String());
	if (path.trimmed().isEmpty() || (native.has_root_path() && !native.is_absolute()))
		throw std::runtime_error("Specify an absolute path or a path relative to ADAPT-IVE.local.yaml.");
	return QDir::cleanPath(QFileInfo(file).dir().absoluteFilePath(path));
}
QString UserDataLocation::Root() const
{
	const auto base = directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) : directory;
	if (base.isEmpty())
		throw std::runtime_error("Cannot determine the system user data directory.");
	return QDir(base).filePath(QCoreApplication::applicationName());
}
UserDataLocation ReadUserDataLocation(const QString& file)
{
	UserDataLocation location;
	location.file = file;
	if (qEnvironmentVariableIsSet("IVE_USER_DATA_DIR"))
	{
		const auto path = QDir::fromNativeSeparators(qEnvironmentVariable("IVE_USER_DATA_DIR"));
		if (!std::filesystem::path(path.toStdU16String()).is_absolute())
			throw std::runtime_error("IVE_USER_DATA_DIR must be an absolute directory path.");
		location.directory = QDir::cleanPath(path);
		location.environment = true;
		return location;
	}

	QFile local(file);
	if (local.exists())
	{
		if (!local.open(QIODevice::ReadOnly))
			throw std::runtime_error(("Cannot read " + file).toStdString());
		const auto bytes = local.readAll();
		if (local.error() != QFile::NoError)
			throw std::runtime_error(("Cannot read " + file).toStdString());
		if (!bytes.trimmed().isEmpty())
			location.settings = ReadYaml(bytes, YamlKeys::Literal);
		if (location.settings.contains("UserDataDirectory"))
			location.directory = location.Resolve(QDir::fromNativeSeparators(location.settings["UserDataDirectory"].toString()));
	}
	return location;
}
const UserDataLocation& CurrentUserDataLocation()
{
	// 終了時の設定は起動時の場所に保存する。別プロセスや外部エディタの変更は次回起動時に反映する。
	static const auto location = ReadUserDataLocation(QDir(QCoreApplication::applicationDirPath()).filePath("ADAPT-IVE.local.yaml"));
	return location;
}
QString UserDataDirectoryOverride()
{
	// GUI試験は終了時に自分の資源を削除する。親の環境変数と配布先のlocal.yamlを参照しない。
	return QStandardPaths::isTestModeEnabled() ? QString{} : CurrentUserDataLocation().directory;
}
QString UserResourceRoot()
{
	return QStandardPaths::isTestModeEnabled() ? UserDataLocation{}.Root() : CurrentUserDataLocation().Root();
}
QString UserResourceDirectory(ResourceKind kind)
{
	return QDir(UserResourceRoot()).filePath(Subdirectory(kind));
}
QString BundledResourceDirectory(ResourceKind kind)
{
	QDir directory(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
	// .app内の実行ファイルと、同梱データ／プラグインの標準配置を区別する。
	if (directory.dirName() == "MacOS")
	{
		directory.cdUp();
		if (directory.dirName() == "Contents")
			return directory.filePath(kind == ResourceKind::Reader ? "PlugIns/readers" : "Resources/" + Subdirectory(kind));
	}
#endif
	return directory.filePath(Subdirectory(kind));
}
QStringList ResourceDirectories(ResourceKind kind)
{
	return { BundledResourceDirectory(kind), UserResourceDirectory(kind) };
}
void InitializeUserResources()
{
	// 保存先を明示した環境へ通常環境のファイルを移動しない。
	if (UserDataDirectoryOverride().isEmpty())
	{
		const QDir base(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
		const auto previous = base.filePath("OpenADAPT/" + PreviousApplicationName());
		for (const auto kind : { ResourceKind::Workflow, ResourceKind::Calculation, ResourceKind::Reader })
			MoveResources(QDir(QDir(previous).filePath(Subdirectory(kind))), QDir(UserResourceDirectory(kind)));
		QDir(previous).rmdir("plugins");
		QDir().rmdir(previous);
		QDir().rmdir(QFileInfo(previous).absolutePath());
	}
	// 空の配置先だけを用意し、同梱設定の複製やスナップショットは作らない。
	for (const auto kind : { ResourceKind::Workflow, ResourceKind::Calculation, ResourceKind::Reader })
		if (!QDir().mkpath(UserResourceDirectory(kind)))
			throw std::runtime_error(("Cannot create resource directory: " + UserResourceDirectory(kind)).toStdString());
}
bool IsBundledResource(const QString& path, ResourceKind kind)
{
	const auto relative = QDir(BundledResourceDirectory(kind)).relativeFilePath(QFileInfo(path).absoluteFilePath());
	return relative != ".." && !relative.startsWith("../") && !QDir::isAbsolutePath(relative);
}
} // namespace adapt::ive
