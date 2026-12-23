#include <IVE/Application/UserDataDialog.h>
#include <IVE/Application/UserDataTransfer.h>
#include <IVE/Application/MainWindow.h>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace adapt::ive
{
bool EditUserDataLocation(MainWindow* window)
{
	QDialog dialog(window);
	dialog.setWindowTitle("User data location");
	dialog.setMinimumWidth(560);
	QFormLayout form(&dialog);
	UserDataLocation current;
	try
	{
		if (QStandardPaths::isTestModeEnabled())
			current.file = QDir(UserResourceRoot()).filePath("ADAPT-IVE.local.yaml");
		else
			current = CurrentUserDataLocation();
	}
	catch (const std::exception& e)
	{
		// 壊れたYAMLを空の設定で上書きしない。OSで直接開いて修正できるようにする。
		const auto file = QDir(QCoreApplication::applicationDirPath()).filePath("ADAPT-IVE.local.yaml");
		QMessageBox::warning(window, "User data location", file + "\n" + QString::fromUtf8(e.what()));
		QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file).absolutePath()));
		return false;
	}

	const auto root = current.Root();
	auto folder = new QHBoxLayout;
	auto location = new QLabel(QDir::toNativeSeparators(root), &dialog);
	location->setTextInteractionFlags(Qt::TextSelectableByMouse);
	location->setWordWrap(true);
	folder->addWidget(location, 1);
	auto open = new QPushButton("Open", &dialog);
	folder->addWidget(open);
	form.addRow("Current location", folder);
	QObject::connect(open, &QPushButton::clicked, &dialog, [&]
		{
			if (!QDesktopServices::openUrl(QUrl::fromLocalFile(root)))
				QMessageBox::warning(&dialog, "User data location", "Cannot open " + root);
		});
	QString origin = "System default";
	if (current.environment)
		origin = "IVE_USER_DATA_DIR";
	else if (!current.directory.isEmpty())
		origin = QDir::toNativeSeparators(current.file);
	form.addRow("Specified by", new QLabel(origin, &dialog));
	if (current.environment)
	{
		// 環境変数はファイルより優先する。反映されない変更を保存させない。
		form.addRow(new QLabel("Unset IVE_USER_DATA_DIR and restart ADAPT-IVE to change the location.", &dialog));
		auto close = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
		form.addRow(close);
		QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		dialog.exec();
		return false;
	}

	QRadioButton standard("Use system default"), custom("Use custom directory");
	form.addRow(&standard);
	form.addRow(&custom);
	standard.setChecked(current.directory.isEmpty());
	custom.setChecked(!current.directory.isEmpty());
	// 初回はキーが存在しない。表示のために空の項目を追加すると、保存時に外部変更と誤判定する。
	const auto original = current.settings.value("UserDataDirectory").toString();
	QLineEdit path(QDir::toNativeSeparators(original));
	QPushButton browse("Browse…");
	auto entry = new QHBoxLayout;
	entry->addWidget(&path);
	entry->addWidget(&browse);
	form.addRow("Parent folder", entry);
	QCheckBox relative("Store relative to ADAPT-IVE.local.yaml");
	relative.setChecked(!original.isEmpty() && QDir::isRelativePath(original));
	form.addRow(&relative);
	QLabel preview;
	preview.setWordWrap(true);
	preview.setTextInteractionFlags(Qt::TextSelectableByMouse);
	form.addRow("New location", &preview);

	QComboBox mode;
	mode.addItem("Use destination as is", int(UserDataTransfer::None));
	if (window)
	{
		mode.addItem("Copy current user data", int(UserDataTransfer::Copy));
		mode.addItem("Move current user data", int(UserDataTransfer::Move));
		form.addRow("Existing user data", &mode);
	}
	QLabel note;
	note.setWordWrap(true);
	form.addRow(&note);
	// 保存に成功した時点で再起動する。手動で終了する必要があるかどうかを操作前に伝える。
	QLabel restart("After saving, ADAPT-IVE will restart automatically and use the new location.");
	restart.setWordWrap(true);
	form.addRow(&restart);
	QDialogButtonBox buttons(QDialogButtonBox::Cancel);
	auto apply = buttons.addButton("Apply and restart", QDialogButtonBox::AcceptRole);
	form.addRow(&buttons);

	// 選択するのは環境変数と同じ親ディレクトリ。実際に作るアプリ名付きの保存先も表示する。
	const auto base = QFileInfo(current.file).dir();
	auto value = [&]() -> QString
	{
		if (standard.isChecked())
			return {};
		const auto absolute = current.Resolve(QDir::fromNativeSeparators(path.text()));
		const auto result = relative.isChecked() ? base.relativeFilePath(absolute) : absolute;
		if (relative.isChecked() && QDir::isAbsolutePath(result))
			throw std::runtime_error("Select a folder on the same drive to store a relative path.");
		return result;
	};
	auto update = [&]
	{
		path.setEnabled(custom.isChecked());
		browse.setEnabled(custom.isChecked());
		relative.setEnabled(custom.isChecked());
		try
		{
			const auto selected = value();
			auto next = current;
			next.directory = selected.isEmpty() ? QString{} : current.Resolve(selected);
			preview.setText(QDir::toNativeSeparators(next.Root()));
			mode.setEnabled(QDir(next.Root()) != QDir(root));
			apply->setEnabled(selected != original);
		}
		catch (const std::exception& e)
		{
			preview.setText(QString::fromUtf8(e.what()));
			apply->setEnabled(false);
		}
		note.setText(mode.isEnabled() && mode.currentIndex() ? "Settings, Workflows, Calculations and Readers will be transferred. External files stay in place. "
															   "Check relative paths in your Workflows after restarting."
															 : "Existing files stay in place. An empty destination starts with default settings.");
	};
	QObject::connect(&custom, &QRadioButton::toggled, &dialog, update);
	QObject::connect(&path, &QLineEdit::textChanged, &dialog, update);
	QObject::connect(&relative, &QCheckBox::toggled, &dialog, update);
	QObject::connect(&mode, &QComboBox::currentIndexChanged, &dialog, update);
	QObject::connect(&browse, &QPushButton::clicked, &dialog, [&]
		{
			const auto folder = QFileDialog::getExistingDirectory(&dialog, "Choose parent folder", current.directory);
			if (!folder.isEmpty())
				path.setText(QDir::toNativeSeparators(folder));
		});
	update();

	QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			try
			{
				if (window)
				{
					if (!window->PrepareClose())
						return;
					QSettings settings;
					settings.sync();
					if (settings.status() != QSettings::NoError)
						throw std::runtime_error("Cannot save the current settings.");
				}
				auto confirm = [&](const QStringList& files)
				{
					QMessageBox question(QMessageBox::Question, "User data location",
						"Overwrite the following existing files?\n" + files.mid(0, 5).join('\n'),
						QMessageBox::Yes | QMessageBox::Cancel, &dialog);
					question.setDefaultButton(QMessageBox::Cancel);
					question.setDetailedText(files.join('\n'));
					return question.exec() == QMessageBox::Yes;
				};
				QStringList remaining;
				if (!ChangeUserDataLocation(current, value(), UserDataTransfer(mode.currentData().toInt()), confirm, remaining, !window))
					return;
				if (!remaining.isEmpty())
					QMessageBox::warning(&dialog, "User data location", "The following originals could not be removed:\n" + remaining.join('\n'));
				dialog.accept();
			}
			catch (const std::exception& e)
			{
				QMessageBox::warning(&dialog, "User data location",
					"ADAPT-IVE could not apply the new location and did not restart.\n\n" + QString::fromUtf8(e.what()));
			}
		});
	return dialog.exec() == QDialog::Accepted;
}
} // namespace adapt::ive
