#include <IVE/Commands/Instances.h>
#include <IVE/Application/UserDataTransfer.h>
#include <QFile>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

using namespace adapt::ive;
namespace
{
void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}

void Write(const QString& path, const QByteArray& bytes)
{
	Check(QDir().mkpath(QFileInfo(path).absolutePath()), "Create resource folder");
	QFile file(path);
	Check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "Write resource");
}

void CheckLocations(const QDir& directory)
{
	// 実行場所から独立した相対指定と、旧名称の環境からの一回限りの移行を再現する。
	const auto file = directory.filePath("ADAPT-IVE.local.yaml");
	Write(file, "UserDataDirectory: ./first\nOther: {Keep: true}\n");
	const auto first = ReadUserDataLocation(file);
	const QDir source(first.Root());
	Check(source.path() == directory.filePath("first/ADAPT-IVE"), "Local path is relative to the executable");
	const QDir previous(directory.filePath("first/OpenADAPT-IVE"));
	const auto workflow = QStringLiteral("workflows/sub/test.yaml");
	const auto settings = QStringLiteral("ADAPT-IVE.user.yaml");
	Write(previous.filePath("OpenADAPT-IVE.yaml"), "Selection: {ListLimit: 17}\n");
	Write(previous.filePath(workflow), "test");
	Write(previous.filePath("calculations/test.yaml"), "test");
	Write(previous.filePath("plugins/readers/sample.dll"), "test");
	Write(previous.filePath("instances/skipped"), "test");
	Check(QDir().mkpath(source.path()), "Create destination");
	MigratePreviousUserData(first.Root());
	Check(source.exists(settings) && source.exists(workflow) && !previous.exists(workflow) && previous.exists("instances/skipped"),
		"Only user files migrate from the previous layout");
	Write(source.filePath("instances/skipped"), "test");
	Write(source.filePath("other.txt"), "test");
	const QDir destination(directory.filePath("second/ADAPT-IVE"));
	Write(destination.filePath(workflow), "old");
	bool overwrite = false;
	auto confirm = [&](const QStringList& conflicts)
	{
		Check(conflicts == QStringList{ destination.filePath(workflow) }, "Show only conflicting files");
		return overwrite;
	};
	QStringList remaining;
	Check(!ChangeUserDataLocation(first, "second", UserDataTransfer::Copy, confirm, remaining), "Cancel overwrite");
	Check(ReadUserDataLocation(file).Root() == first.Root() && !destination.exists(settings), "Cancellation keeps original selection");
	overwrite = true;
	Check(ChangeUserDataLocation(first, "second", UserDataTransfer::Copy, confirm, remaining), "Copy");
	const auto second = ReadUserDataLocation(file);
	Check(second.Root() == destination.path() && second.settings["Other"].toObject()["Keep"].toBool(), "Preserve other settings");
	Check(destination.exists(settings) && destination.exists("calculations/test.yaml") && destination.exists("plugins/readers/sample.dll") &&
			!destination.exists("instances/skipped") && !destination.exists("other.txt") && source.exists(workflow),
		"Copy user data only");
	Check(ChangeUserDataLocation(second, directory.filePath("third"), UserDataTransfer::Move, confirm, remaining), "Move");
	const auto third = ReadUserDataLocation(file);
	Check(remaining.isEmpty() && !destination.exists(settings) && QDir(third.Root()).exists(workflow), "Remove originals only after transfer");
	Check(ChangeUserDataLocation(third, "fourth", UserDataTransfer::None, confirm, remaining), "Start fresh");
	Check(!QDir(ReadUserDataLocation(file).Root()).exists(settings) && QDir(third.Root()).exists(settings), "No implicit copy");

	// ファイルが置かれている場所にディレクトリを作れない場合は、移行元と保存先指定を維持する。
	const auto fourth = ReadUserDataLocation(file);
	const QDir original(fourth.Root());
	Write(original.filePath(workflow), "keep");
	Write(directory.filePath("blocked"), "not a directory");
	bool blocked = false;
	try
	{
		ChangeUserDataLocation(fourth, "blocked", UserDataTransfer::Move, confirm, remaining);
	}
	catch (const std::runtime_error&)
	{
		blocked = true;
	}
	Check(blocked && original.exists(workflow) && ReadUserDataLocation(file).Root() == fourth.Root(), "Failed move keeps source and location");
	qputenv("IVE_USER_DATA_DIR", directory.filePath("override").toUtf8());
	const auto override = ReadUserDataLocation(file);
	qunsetenv("IVE_USER_DATA_DIR");
	Check(override.environment && override.Root() == directory.filePath("override/ADAPT-IVE"), "Environment takes precedence");
}

// ウィンドウの代わりに別プロセスで一度だけ転送を受ける。登録と接続には本体と同じ処理を使う。
void ReceiveFiles(const QDir& directory)
{
	QLocalServer server;
	Instances instance(directory);
	instance.Register(server);
	std::cout << instance.Id().toStdString() << std::endl;
	Check(server.waitForNewConnection(10000), "No file transfer");
	auto socket = server.nextPendingConnection();
	while (!socket->canReadLine())
		Check(socket->waitForReadyRead(3000), "Incomplete request");
	const auto paths = QJsonDocument::fromJson(socket->readLine()).array();
	Check(paths == QJsonArray{ QFileInfo("入力 1.json").absoluteFilePath(), QFileInfo("2.json").absoluteFilePath() }, "Transferred paths");
	socket->write(QJsonDocument(QJsonObject{ { "instance_id", instance.Id() } }).toJson(QJsonDocument::Compact) + '\n');
	socket->disconnectFromServer();
	if (socket->state() != QLocalSocket::UnconnectedState)
		Check(socket->waitForDisconnected(3000), "Cannot send acknowledgement");
}

QString StartInstance(QProcess& process, const QDir& directory)
{
	process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
	process.start(QCoreApplication::applicationFilePath(), { directory.absolutePath() });
	Check(process.waitForReadyRead(5000), "Instance registration");
	return QString::fromUtf8(process.readLine()).trimmed();
}

void CheckRejected(const Instances& instances, const QStringList& arguments, const QString& reason)
{
	try
	{
		instances.Query(arguments);
	}
	catch (const std::runtime_error& e)
	{
		Check(QString::fromUtf8(e.what()).contains(reason), e.what());
		return;
	}
	throw std::runtime_error("Unexpected connection");
}
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	try
	{
		if (argc == 2)
		{
			ReceiveFiles(QDir(app.arguments().last()));
			return 0;
		}
		// 通常起動中のIVEやユーザー設定とは独立した場所で登録順と終了後の引き継ぎを調べる。
		QTemporaryDir temporary;
		Check(temporary.isValid(), "Temporary directory");
		QCoreApplication::setApplicationName("ADAPT-IVE");
		qunsetenv("IVE_USER_DATA_DIR");
		CheckLocations(QDir(temporary.path()));
		const auto current = ReadUserDataLocation(temporary.filePath("ADAPT-IVE.local.yaml"));
		const QDir directory(QDir(current.Root()).filePath("instances"));
		QProcess first, second;
		const auto first_id = StartInstance(first, directory);
		const auto second_id = StartInstance(second, directory);
		Instances both(directory);
		Check(both.HasOtherProcesses(), "Other processes block user data transfer");
		bool blocked = false;
		try
		{
			QStringList remaining;
			ChangeUserDataLocation(current, "busy", UserDataTransfer::Move, {}, remaining);
		}
		catch (const std::runtime_error& error)
		{
			blocked = QString::fromUtf8(error.what()).contains("Close other");
		}
		Check(blocked && ReadUserDataLocation(current.file).Root() == current.Root(), "Refuse to move active user data");
		const auto entries = both.Query({ "--list-instances" })["instances"].toArray();
		Check(entries.size() == 2 && first_id != second_id, "Distinct instances");
		Check(entries[0].toObject()["instance_id"] == first_id && entries[0].toObject()["primary"].toBool(), "First instance");
		Check(entries[1].toObject()["instance_id"] == second_id && !entries[1].toObject()["primary"].toBool(), "Second instance");
		CheckRejected(both, { "--describe-view" }, "Multiple");
		CheckRejected(both, { "--run-workflow" }, "Multiple");
		CheckRejected(both, { "--inspect-view" }, "Multiple");
		CheckRejected(both, { "--control-view" }, "Multiple");
		const QStringList files{ "入力 1.json", "2.json" };
		both.ForwardFiles(files);
		Check(first.waitForFinished(5000) && first.exitCode() == 0, "First recipient");

		// 転送先が変わっても明示された古いIDを残りの画面に読み替えてはならない。
		Instances remaining(directory);
		const auto after = remaining.Query({ "--list-instances" })["instances"].toArray();
		Check(after.size() == 1 && after[0].toObject()["instance_id"] == second_id && after[0].toObject()["primary"].toBool(), "Successor");
		CheckRejected(remaining, { "--describe-view", first_id }, "not running");
		CheckRejected(remaining, { "--run-workflow", first_id }, "not running");
		CheckRejected(remaining, { "--inspect-view", first_id }, "not running");
		CheckRejected(remaining, { "--control-view", first_id }, "not running");
		remaining.ForwardFiles(files);
		Check(second.waitForFinished(5000) && second.exitCode() == 0, "Second recipient");
		Check(Instances(directory).IsEmpty(), "All instances closed");
		return 0;
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << std::endl;
		return 1;
	}
}
