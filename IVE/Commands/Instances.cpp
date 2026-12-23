#include <IVE/Commands/Instances.h>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace adapt::ive
{
namespace
{
// ファイル名の辞書順を起動順と一致させるため、通し番号をquint64の最大桁数に揃える。
constexpr int OrderDigits = 20;

QString ServerName(const QString& id)
{
	return "ADAPT-IVE-" + id;
}

// 接続先は登録済みのIDから選ぶ。終了直後に接続が失敗しても別の画面には送り直さない。
QJsonObject Request(const QString& id, const QJsonDocument& request, int timeout = 3000)
{
	QLocalSocket socket;
	socket.connectToServer(ServerName(id));
	if (!socket.waitForConnected(3000))
		throw std::runtime_error("Cannot connect to the selected IVE instance.");
	socket.write(request.toJson(QJsonDocument::Compact) + '\n');
	while (!socket.canReadLine())
		if (!socket.waitForReadyRead(timeout))
			throw std::runtime_error("No response from the selected IVE instance.");
	const auto reply = QJsonDocument::fromJson(socket.readLine()).object();
	if (reply.value("instance_id").toString() != id)
		throw std::runtime_error("Invalid IVE instance response.");
	if (reply.contains("error"))
		throw std::runtime_error(reply.value("error").toString().toStdString());
	return reply;
}
} // namespace

Instances::Instances(const QDir& directory)
	: m_directory(directory)
{
	// 呼出側で起動処理を直列化している間に調べる。長時間の解析中も経過時間では登録を破棄しない。
	for (const auto& file : directory.entryInfoList({ "*.lock" }, QDir::Files, QDir::Name))
	{
		const auto name = file.completeBaseName();
		const auto order = name.left(OrderDigits).toULongLong();
		const auto id = name.mid(OrderDigits + 1);
		if (!order || name.indexOf('-') != OrderDigits || id.size() != 36 || QUuid::fromString(id).isNull())
			continue;
		QLockFile registration(file.filePath());
		registration.setStaleLockTime(0);
		// 異常終了後に残ったロックはQtが回収する。この場合はスコープを抜ける際に削除される。
		if (registration.tryLock())
			continue;
		qint64 pid = 0;
		if (!registration.getLockInfo(&pid, nullptr, nullptr))
		{
			if (!QFileInfo::exists(file.filePath()))
				continue;
			throw std::runtime_error("Cannot read IVE instance registration.");
		}
		m_entries.append({ id, pid });
		m_next = order + 1;
	}
}

bool Instances::HasOtherProcesses() const
{
	return std::ranges::any_of(m_entries, [](const Entry& entry)
		{
			return entry.pid != QCoreApplication::applicationPid();
		});
}

void Instances::Register(QLocalServer& server)
{
	// PIDは再利用されるので、問い合わせには起動ごとに生成するUUIDを使う。
	m_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	server.setSocketOptions(QLocalServer::UserAccessOption);
	if (!server.listen(ServerName(m_id)))
		throw std::runtime_error(server.errorString().toStdString());
	const auto name = QString("%1-%2.lock").arg(m_next, OrderDigits, 10, QChar('0')).arg(m_id);
	m_registration = std::make_unique<QLockFile>(m_directory.filePath(name));
	m_registration->setStaleLockTime(0);
	if (!m_registration->tryLock())
		throw std::runtime_error("Cannot register this IVE instance.");
}

void Instances::ForwardFiles(const QStringList& files) const
{
	// 相対パスは送信元の作業ディレクトリを基準に解決する。
	QJsonArray paths;
	for (const auto& file : files)
		paths.append(QFileInfo(file).absoluteFilePath());
	Request(m_entries.first().id, QJsonDocument(paths));
}

QJsonObject Instances::Query(const QStringList& arguments, const QJsonObject& payload) const
{
	if (arguments == QStringList{ "--list-instances" })
	{
		QJsonArray instances;
		for (const auto& entry : m_entries)
			instances.append(QJsonObject{ { "instance_id", entry.id }, { "pid", entry.pid }, { "primary", instances.isEmpty() } });
		return { { "instances", instances } };
	}
	const bool run = arguments.value(0) == "--run-workflow";
	const bool inspect = arguments.value(0) == "--inspect-view";
	const bool control = arguments.value(0) == "--control-view";
	if ((!run && !inspect && !control && arguments.value(0) != "--describe-view") || arguments.size() > 2)
		throw std::runtime_error("Expected --list-instances, --describe-view, --inspect-view, --control-view or --run-workflow.");

	// 明示されたIDが失効した場合は、残りが一つでも省略時の規則を適用しない。
	if (arguments.size() == 2)
	{
		if (std::ranges::find(m_entries, arguments.last(), &Entry::id) == m_entries.end())
			throw std::runtime_error("The requested IVE instance is not running. Call list_instances again.");
	}
	else if (m_entries.isEmpty())
		throw std::runtime_error("Cannot connect to ADAPT-IVE. Start IVE first.");
	else if (m_entries.size() > 1)
		throw std::runtime_error("Multiple IVE instances are running. Call list_instances and specify instance_id.");
	const auto id = arguments.size() == 2 ? arguments.last() : m_entries.first().id;
	if (run || inspect || control)
	{
		// 読取専用の問い合わせから操作には切り替えない。検索・描画等はGUIでの処理完了を待つ。
		auto request = payload;
		request["method"] = run ? "run_workflow" : control ? "control_view"
														   : "inspect_view";
		return Request(id, QJsonDocument(request), inspect && request.value("operation") != "preview_calculation" ? 15000 : -1);
	}
	return Request(id, QJsonDocument(QJsonObject{ { "method", "describe_view" } }));
}
} // namespace adapt::ive
