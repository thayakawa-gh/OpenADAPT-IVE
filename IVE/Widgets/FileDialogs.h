#ifndef ADAPT_IVE_FILEDIALOGS_H
#define ADAPT_IVE_FILEDIALOGS_H

#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>

namespace adapt::ive
{
// 呼出元の作業フォルダではなく、直前に利用者が選んだフォルダを優先する。
// 保存時の既定ファイル名だけは呼出元から引き継ぐ。キャンセルでは履歴を変更しない。
inline QString FileDialogLocation(const QString& initial, bool save)
{
	const auto directory = QSettings().value("Files/lastDirectory").toString();
	if (directory.isEmpty() || !QDir(directory).exists())
		return initial;
	return save && !initial.isEmpty() ? QDir(directory).filePath(QFileInfo(initial).fileName()) : directory;
}
inline QString OpenFileDialog(QWidget* parent, const QString& title, const QString& initial = {}, const QString& filter = {})
{
	const auto path = QFileDialog::getOpenFileName(parent, title, FileDialogLocation(initial, false), filter);
	if (!path.isEmpty())
		QSettings().setValue("Files/lastDirectory", QFileInfo(path).absolutePath());
	return path;
}
inline QString SaveFileDialog(QWidget* parent, const QString& title, const QString& initial = {}, const QString& filter = {})
{
	const auto path = QFileDialog::getSaveFileName(parent, title, FileDialogLocation(initial, true), filter,
		nullptr, QFileDialog::DontConfirmOverwrite);
	if (!path.isEmpty())
		QSettings().setValue("Files/lastDirectory", QFileInfo(path).absolutePath());
	return path;
}
inline QString OpenDirectoryDialog(QWidget* parent, const QString& title, const QString& initial = {})
{
	const auto path = QFileDialog::getExistingDirectory(parent, title, FileDialogLocation(initial, false));
	if (!path.isEmpty())
		QSettings().setValue("Files/lastDirectory", QDir(path).absolutePath());
	return path;
}
} // namespace adapt::ive

#endif
