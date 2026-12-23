#ifndef ADAPT_IVE_CORE_RESOURCEPATHS_H
#define ADAPT_IVE_CORE_RESOURCEPATHS_H

#include <QStringList>
#include <QJsonObject>

namespace adapt::ive
{
enum class ResourceKind
{
	Workflow,
	Calculation,
	Reader
};
// local.yamlはインストール単位。環境変数による一時指定はファイルへ書き戻さない。
struct UserDataLocation
{
	QString file;
	QJsonObject settings;
	QString directory;
	bool environment = false;

	QString Root() const;
	QString Resolve(const QString& path) const;
};
UserDataLocation ReadUserDataLocation(const QString& file);
const UserDataLocation& CurrentUserDataLocation();
QString UserDataDirectoryOverride();
QString PreviousApplicationName();
QString UserResourceRoot();
QString UserResourceDirectory(ResourceKind kind);
QString BundledResourceDirectory(ResourceKind kind);
QStringList ResourceDirectories(ResourceKind kind);
void InitializeUserResources();
bool IsBundledResource(const QString& path, ResourceKind kind);
} // namespace adapt::ive
#endif
