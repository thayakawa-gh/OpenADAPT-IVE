#include <IVE/Application/UserDataTransfer.h>
#include <IVE/Core/ApplicationSettings.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Commands/Instances.h>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QTemporaryFile>
#include <stdexcept>

namespace adapt::ive
{
namespace
{
void Fail(const QString& message)
{
	throw std::runtime_error(message.toStdString());
}

void MakeDirectory(const QString& path)
{
	if (!QDir().mkpath(path))
		Fail("Cannot create directory: " + path);
}

// 起動時と同じロックを使い、検査後に別のウィンドウが登録されるのを防ぐ。
class LocationLock
{
public:
	explicit LocationLock(const QDir& root)
		: m_guard(root.filePath("instances/startup.guard"))
	{
		// 上書き確認や大きなReaderのコピー中も、経過時間だけでロックを解除しない。
		m_guard.setStaleLockTime(0);
		const QDir directory(root.filePath("instances"));
		MakeDirectory(directory.path());
		if (!m_guard.tryLock() || Instances(directory).HasOtherProcesses())
			Fail("Close other ADAPT-IVE windows using this folder and try again: " + root.path());
	}

private:
	QLockFile m_guard;
};

struct TransferFiles
{
	QStringList directories;
	QStringList files;
	QStringList conflicts;
};

// 付属DLLやサブフォルダを保つ。外部へのリンクや実行中のロックは移行対象にしない。
void Collect(const QDir& source, const QDir& destination, const QString& relative, TransferFiles& result)
{
	const QFileInfo from(source.filePath(relative)), to(destination.filePath(relative));
	if (from.isSymLink() || from.isJunction() || to.isSymLink() || to.isJunction())
		Fail("Cannot migrate a linked resource: " + relative);
	if (!from.exists())
		return;
	if (!from.isReadable() || (to.exists() && from.isDir() != to.isDir()))
		Fail("Cannot transfer resource: " + relative);
	if (from.isDir())
	{
		result.directories.append(relative);
		const QDir folder(from.filePath());
		for (const auto& name : folder.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
			Collect(source, destination, relative + "/" + name, result);
		return;
	}
	if (!from.isFile())
		Fail("Unsupported resource: " + from.filePath());
	result.files.append(relative);
	if (to.exists())
		result.conflicts.append(to.filePath());
}

TransferFiles Resources(const QDir& source, const QDir& destination)
{
	TransferFiles result;
	for (const auto& root : { source, destination })
	{
		const QFileInfo plugins(root.filePath("plugins"));
		if (plugins.isSymLink() || plugins.isJunction())
			Fail("Cannot migrate linked plugins: " + plugins.filePath());
	}
	for (const auto& name : { "workflows", "calculations", "plugins/readers" })
		Collect(source, destination, name, result);
	return result;
}

void CopyFile(const QString& source, const QString& destination)
{
	// ファイル単位で置き換える。書き込み途中のファイルを次回起動時に読み込ませない。
	QFile input(source);
	QSaveFile output(destination);
	if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly))
		Fail("Cannot copy " + source + " to " + destination);
	QByteArray buffer(1024 * 1024, Qt::Uninitialized);
	for (;;)
	{
		const auto count = input.read(buffer.data(), buffer.size());
		if (count < 0 || output.write(buffer.constData(), count) != count)
			Fail("Cannot copy " + source + " to " + destination);
		if (!count)
			break;
	}
	if (!output.commit())
		Fail("Cannot save " + destination);
}

void ValidateFile(const QString& path)
{
	QFile file(path);
	if (!file.exists())
		return;
	if (!file.open(QIODevice::ReadOnly))
		Fail("Cannot read " + path);
	const auto bytes = file.readAll();
	if (file.error() != QFile::NoError)
		Fail("Cannot read " + path);
	if (!bytes.trimmed().isEmpty())
		DecodeSettings(bytes);
}
} // namespace

void MigratePreviousUserData(const QString& root)
{
	// 環境変数やlocal.yamlを指定した場合も、同じ親の旧配置だけを参照する。
	const QDir destination(root);
	const QDir source(QFileInfo(root).dir().filePath("OpenADAPT-IVE"));
	const auto previous = source.filePath("OpenADAPT-IVE.yaml");
	const auto settings = destination.filePath("ADAPT-IVE.user.yaml");
	if (!source.exists() || QFileInfo::exists(settings) || source == destination)
		return;
	if (!QFileInfo::exists(previous) && !source.exists("workflows") && !source.exists("calculations") && !source.exists("plugins/readers"))
		return;

	LocationLock lock(source);
	ValidateFile(previous);
	const auto resources = Resources(source, destination);
	if (!resources.conflicts.isEmpty())
		Fail("Cannot migrate existing files:\n" + resources.conflicts.join('\n'));
	for (const auto& directory : resources.directories)
		MakeDirectory(destination.filePath(directory));
	// 設定を最後に移す。途中で失敗しても次回起動時に残ったファイルから再開できる。
	for (const auto& file : resources.files)
		if (!QFile::rename(source.filePath(file), destination.filePath(file)))
			Fail("Cannot migrate " + source.filePath(file));
	if (QFileInfo::exists(previous) && !QFile::rename(previous, settings))
		Fail("Cannot migrate " + previous);
	for (auto it = resources.directories.crbegin(); it != resources.directories.crend(); ++it)
		source.rmdir(*it);
	source.rmdir("plugins");
}

bool ChangeUserDataLocation(const UserDataLocation& current, const QString& path, UserDataTransfer transfer,
	const std::function<bool(const QStringList&)>& confirm, QStringList& remaining, bool recovery)
{
	if (current.environment || (recovery && transfer != UserDataTransfer::None))
		Fail("Cannot change the active environment override or migrate unavailable data.");
	auto next = current;
	next.directory = path.isEmpty() ? QString{} : current.Resolve(path);
	if (path.isEmpty())
		next.settings.remove("UserDataDirectory");
	else
		next.settings["UserDataDirectory"] = path;

	// 移行先が移行元の内部にある場合は再帰的な取り込みや削除を防ぐ。
	const QDir source(current.Root()), destination(next.Root());
	MakeDirectory(destination.path());
	const bool same = source == destination;
	if (!recovery && !same)
	{
		const QDir from(source.canonicalPath()), to(destination.canonicalPath());
		auto contains = [](const QDir& outer, const QDir& inner)
		{
			const auto relative = outer.relativeFilePath(inner.path());
			return !QDir::isAbsolutePath(relative) && relative != ".." && !relative.startsWith("../");
		};
		if (contains(from, to) || contains(to, from))
			Fail("Select independent user data folders.");
	}

	// 同じインストールの別画面でも切り替え直後に旧設定を書き戻さないようにする。
	std::unique_ptr<LocationLock> active;
	if (!recovery && !same)
		active = std::make_unique<LocationLock>(source);
	LocationLock target(destination);
	if (ReadUserDataLocation(current.file).settings != current.settings)
		Fail("Local settings changed. Restart ADAPT-IVE and try again.");
	QTemporaryFile probe(destination.filePath(".write-XXXXXX"));
	if (!probe.open())
		Fail("Cannot write to " + destination.path());
	// 起動後に必要な配置先と既存の通常設定を、ローカル設定の更新前に確認する。
	const auto settings = QStringLiteral("ADAPT-IVE.user.yaml");
	const QFileInfo target_settings(destination.filePath(settings));
	if (target_settings.exists() && (!target_settings.isFile() || !target_settings.isWritable()))
		Fail("Cannot update " + target_settings.filePath());
	for (const auto& name : { "workflows", "calculations", "plugins/readers" })
	{
		const QFileInfo folder(destination.filePath(name));
		if (folder.exists() && (!folder.isDir() || !folder.isWritable()))
			Fail("Cannot use " + folder.filePath());
	}

	QSaveFile local(current.file);
	if (!local.open(QIODevice::WriteOnly))
		Fail("Cannot update " + current.file + ". Use IVE_USER_DATA_DIR to select a writable location.");
	const auto bytes = WriteYaml(next.settings, YamlKeys::Literal);
	if (local.write(bytes) != bytes.size())
		Fail("Cannot write " + current.file);

	TransferFiles resources;
	if (!same && transfer != UserDataTransfer::None)
	{
		resources = Resources(source, destination);
		Collect(source, destination, settings, resources);
		ValidateFile(source.filePath(settings));
		if (!resources.conflicts.isEmpty() && !confirm(resources.conflicts))
			return false;
		for (const auto& directory : resources.directories)
			MakeDirectory(destination.filePath(directory));
		for (const auto& file : resources.files)
			CopyFile(source.filePath(file), destination.filePath(file));
	}
	else
	{
		ValidateFile(destination.filePath(settings));
		for (const auto& name : { "workflows", "calculations", "plugins/readers" })
			MakeDirectory(destination.filePath(name));
	}

	// 保存先の確定までは移行元を消さない。確定後に削除できなかったファイルは利用者へ知らせる。
	if (!local.commit())
		Fail("Cannot update " + current.file);
	if (transfer == UserDataTransfer::Move && !same)
	{
		for (const auto& file : resources.files)
			if (!QFile::remove(source.filePath(file)))
				remaining.append(source.filePath(file));
		for (auto it = resources.directories.crbegin(); it != resources.directories.crend(); ++it)
			source.rmdir(*it);
		source.rmdir("plugins");
	}
	return true;
}
} // namespace adapt::ive
