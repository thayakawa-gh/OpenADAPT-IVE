#ifndef ADAPT_IVE_INSTANCES_H
#define ADAPT_IVE_INSTANCES_H

#include <QDir>
#include <QJsonObject>
#include <QLockFile>
#include <memory>

class QLocalServer;

namespace adapt::ive
{
// 起動順と通信先は各プロセスのロックから復元する。先頭が終了しても残りのIDは変わらない。
class Instances
{
public:
	explicit Instances(const QDir& directory);
	void Register(QLocalServer& server);
	void ForwardFiles(const QStringList& files) const;
	QJsonObject Query(const QStringList& arguments, const QJsonObject& payload = {}) const;
	bool IsEmpty() const { return m_entries.isEmpty(); }
	bool HasOtherProcesses() const;
	const QString& Id() const { return m_id; }

private:
	struct Entry
	{
		QString id;
		qint64 pid;
	};
	QDir m_directory;
	QList<Entry> m_entries;
	quint64 m_next = 1;
	QString m_id;
	std::unique_ptr<QLockFile> m_registration;
};
} // namespace adapt::ive
#endif
