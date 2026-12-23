#ifndef ADAPT_IVE_USERDATATRANSFER_H
#define ADAPT_IVE_USERDATATRANSFER_H

#include <IVE/Core/ResourcePaths.h>
#include <functional>

namespace adapt::ive
{
enum class UserDataTransfer
{
	None,
	Copy,
	Move
};

// 同じ親フォルダにある旧名称の設定だけを引き継ぐ。呼出側は新配置の起動ロックを保持する。
void MigratePreviousUserData(const QString& root);
bool ChangeUserDataLocation(const UserDataLocation& current, const QString& path, UserDataTransfer transfer,
	const std::function<bool(const QStringList&)>& confirm, QStringList& remaining, bool recovery = false);
} // namespace adapt::ive
#endif
