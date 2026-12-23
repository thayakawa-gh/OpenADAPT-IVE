#include <IVE/Application/AppInfo.h>
#include <IVE/Application/MainWindow.h>
#include <IVE/Commands/Instances.h>
#include <IVE/Application/UserDataDialog.h>
#include <IVE/Application/UserDataTransfer.h>
#include <IVE/Commands/WorkflowApi.h>
#include <IVE/Commands/CalculationApi.h>
#include <IVE/Core/ApplicationSettings.h>
#include <IVE/Core/ResourcePaths.h>
#include <IVE/Calculation/CalculationPreset.h>
#include <IVE/Core/ExpressionCatalog.h>
#include <QApplication>
#include <QMessageBox>
#include <QProcess>
#include <QSurfaceFormat>
#include <QIcon>
#include <QTimer>
#include <QTemporaryDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QScopedValueRollback>
#include <QVTKOpenGLNativeWidget.h>
#include <iostream>
#include <optional>
#ifdef IVE_GUI_SMOKE_TEST
namespace adapt::ive
{
void TestLocationRestart(MainWindow& window);
}
#endif
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

namespace
{
int Restart(const QStringList& arguments)
{
	QProcess next;
	next.setProgram(QCoreApplication::applicationFilePath());
	next.setArguments(arguments);
	if (next.startDetached())
		return 0;
	// 保存済みの設定は次の手動起動にも有効。保存自体の失敗と区別して知らせる。
	QMessageBox::warning(nullptr, adapt::ive::app_info::Name,
		"The new location was saved, but ADAPT-IVE could not restart. Please start ADAPT-IVE manually.\n\n" + next.errorString());
	return 1;
}

int RecoverLocation(const QApplication& app, const std::string& error)
{
	QMessageBox::warning(nullptr, adapt::ive::app_info::Name, QString::fromStdString(error));
	if (!qEnvironmentVariableIsSet("IVE_USER_DATA_DIR") && adapt::ive::EditUserDataLocation(nullptr))
		return Restart(app.arguments().mid(1));
	return 1;
}
} // namespace

int main(int argc, char** argv)
{
#ifdef Q_OS_WIN
	// Qt同梱のソフトウェアOpenGLへ自動退避すると、VTKが要求する3.2を満たさないことがある。
	// 明示的な利用者設定は優先し、通常起動ではGPUドライバーのDesktop OpenGLを使用する。
	if (qEnvironmentVariableIsEmpty("QT_OPENGL") && qEnvironmentVariableIsEmpty("QT_OPENGL_DLL"))
		QCoreApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
#endif
	QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
	QCoreApplication::setOrganizationName("ADAPT-IVE");
	QCoreApplication::setApplicationName("ADAPT-IVE");
	QCoreApplication::setApplicationVersion(adapt::ive::app_info::Version);
	bool smoke_mode = false;
	bool check_settings = false;
	for (int i = 1; i < argc; ++i)
	{
		smoke_mode |= QByteArray(argv[i]) == "--smoke-test";
		check_settings |= QByteArray(argv[i]) == "--check-settings";
	}
	// 初回の設定移行とインスタンスの登録を直列化する。起動後の操作中はこのロックを保持しない。
	QDir directory;
	std::optional<QLockFile> startup;
	bool recover_location = false;
	try
	{
		const auto command = argc > 1 ? QByteArray(argv[1]) : QByteArray{};
		const bool run = command == "--run-workflow";
		const bool inspect = command == "--inspect-view";
		const bool control = command == "--control-view";
		const bool calculation = command == "--validate-calculation";
		const bool check = command == "--validate-workflow";
		QJsonObject payload;
		if (run || check || inspect || control || calculation)
		{
			// 長いYAMLや日本語のパスはコマンドラインを経由させない。標準入力待ちの間は起動を妨げない。
			std::string line;
			if (!std::getline(std::cin, line))
				throw std::runtime_error("Expected an IVE request on standard input.");
			payload = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
			if (payload.isEmpty())
				throw std::runtime_error("Expected a JSON request object.");
		}
		if (command == "--workflow-spec" || command == "--expression-spec" || check || calculation)
		{
			QCoreApplication app(argc, argv);
			// 仕様の取得にはGUIの初期化もユーザー設定の読み込みも必要ない。
			QJsonObject result;
			if (calculation)
				result = adapt::ive::CheckCalculationRequest(payload);
			else if (check)
				result = adapt::ive::CheckWorkflowRequest(payload);
			else if (command == "--expression-spec")
				result = adapt::ive::ExpressionCatalog();
			else
				result = adapt::ive::WorkflowSpecification();
			std::cout << QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString() << '\n';
			return 0;
		}
		const bool query = command == "--list-instances" || command == "--describe-view" || run || inspect || control;
		if (!smoke_mode || query)
		{
			// GUIの倍率を読む前に実行ファイルの場所を確定する。GUI用の引数はここで消費しない。
			int count = 1;
			QCoreApplication core(count, argv);
			recover_location = !query && !check_settings;
			// 設定と同じ領域でだけウィンドウを探す。書き込めない場合も別環境へは転送しない。
			const auto root = adapt::ive::UserResourceRoot();
			directory = QDir(root + "/instances");
			startup.emplace(directory.filePath("startup.guard"));
			if (!directory.mkpath(".") || !startup->tryLock(5000))
			{
				const auto message = "Cannot lock the IVE instance directory: " + directory.path() + ". Check permissions and IVE_USER_DATA_DIR.";
				throw std::runtime_error(message.toStdString());
			}
			if (query)
			{
				// 問い合わせはGUIや設定の初期化を行わず、選んだ接続先からの応答だけを待つ。
				// コマンドとUUIDはASCIIのみ。Qtによる引数の除去でID指定が省略扱いになるのを防ぐ。
				QStringList arguments;
				for (int i = 1; i < argc; ++i)
					arguments.append(QString::fromLatin1(argv[i]));
				adapt::ive::Instances instances(directory);
				startup->unlock();
				auto result = instances.Query(arguments, payload);
				if (command == "--list-instances")
					result["user_resource_root"] = root;
				std::cout << QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString() << '\n';
				return 0;
			}
			// ロック取得待ちの間に別の画面が保存先を変更していたら旧配置へ書き戻さない。
			const auto& location = adapt::ive::CurrentUserDataLocation();
			if (adapt::ive::ReadUserDataLocation(location.file).Root() != root)
				throw std::runtime_error("User data location changed. Restart ADAPT-IVE.");
			adapt::ive::MigratePreviousUserData(root);
			adapt::ive::InitializeSettings();
			if (check_settings)
			{
				std::cout << QSettings().fileName().toStdString() << std::endl;
				return 0;
			}
			const auto scale = QSettings().value("View/scaleFactor", 0).toDouble();
			if (scale > 0)
				qputenv("QT_SCALE_FACTOR", QByteArray::number(scale));
		}
	}
	catch (const adapt::Exception& e)
	{
		std::cerr << e.what() << std::endl;
		return 1;
	}
	catch (const std::exception& e)
	{
		if (recover_location)
		{
			startup.reset();
			QApplication app(argc, argv);
			return RecoverLocation(app, e.what());
		}
		std::cerr << e.what() << std::endl;
		return 1;
	}
	QApplication app(argc, argv);
	// メインウィンドウと各ダイアログのタイトルバーに同じマークを使う。
	app.setWindowIcon(QIcon(":/app/adapt-ive-icon-light.svg"));
#ifdef Q_OS_LINUX
	// Waylandでも起動中のウィンドウをインストール済みのアプリに対応付ける。
	app.setDesktopFileName("org.openadapt.ive");
#endif
	QTemporaryDir smoke_settings;
	if (smoke_mode)
	{
		QSettings::setDefaultFormat(adapt::ive::YamlSettingsFormat());
		QSettings::setPath(adapt::ive::YamlSettingsFormat(), QSettings::UserScope, smoke_settings.path());
	}
#ifdef _MSC_VER
	if (app.arguments().contains("--smoke-test"))
	{
		_set_error_mode(_OUT_TO_STDERR);
		_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
		_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
	}
#endif
	QCoreApplication::setOrganizationName("ADAPT-IVE");
	QCoreApplication::setApplicationName("ADAPT-IVE");
	QCoreApplication::setApplicationVersion(adapt::ive::app_info::Version);
	// 通常起動ではコンソールがなくても失敗の理由を伝える。自動試験ではダイアログの応答を待たない。
	const auto report_error = [&](const char* message)
	{
		std::cerr << message << '\n';
		if (!smoke_mode)
			QMessageBox::critical(nullptr, adapt::ive::app_info::Name, QString::fromUtf8(message));
		return 1;
	};
	try
	{
		const bool smoke = app.arguments().contains("--smoke-test");
		if (smoke)
		{
			// GUI試験のファイル配置先は実際のユーザー領域から隔離し、実行ごとに分ける。
			QStandardPaths::setTestModeEnabled(true);
			QCoreApplication::setApplicationName("ADAPT-IVE-test-" + QFileInfo(smoke_settings.path()).fileName());
		}
		QLocalServer server;
		std::unique_ptr<adapt::ive::Instances> instances;
		QStringList pending = app.arguments().mid(1);
		if (!smoke)
		{
			instances = std::make_unique<adapt::ive::Instances>(directory);
			if (!pending.isEmpty() && !instances->IsEmpty())
			{
				startup->unlock();
				instances->ForwardFiles(pending);
				return 0;
			}
			// 旧配置からの移行は最初の起動に限る。後続のウィンドウは同じ設定と資源を使う。
			if (instances->IsEmpty())
			{
				// 通常設定は読めても、追加ファイルのディレクトリを作れない場合も選び直せるようにする。
				try
				{
					adapt::ive::InitializeUserResources();
				}
				catch (const std::exception& e)
				{
					startup.reset();
					return RecoverLocation(app, e.what());
				}
				adapt::ive::MigrateCalculationPresets();
			}
		}
		else
		{
			adapt::ive::InitializeUserResources();
			// 配布先ではWorkflowがなくても起動できる。配置されていれば参照先のReaderまで検査する。
			const auto workflows = adapt::ive::FileWorkflows();
#ifdef IVE_GUI_SMOKE_TEST
			// ビルド先でのGUI試験には試験用Workflowが必要。
			if (workflows.isEmpty())
				throw std::runtime_error("No bundled workflows found.");
#endif
			const auto readers = adapt::ive::DiscoverFileReaders();
			for (const auto& workflow : workflows)
				for (const auto& node : workflow.document.nodes)
					if (const auto* reader = std::get_if<adapt::ive::ReaderSettings>(&node.settings))
						adapt::ive::DescribeReaderOutputs(adapt::ive::ResolveFileReader(readers, reader->library, workflow.base));
		}
		adapt::ive::MainWindow window;

		// 起動直後とファイル選択ダイアログの表示中に届いた転送も、受信順に一度ずつ処理する。
		bool ready = false;
		auto open_pending = [&]
		{
			if (!ready)
				return;
			ready = false;
			while (!pending.isEmpty())
				window.OpenFile(pending.takeFirst());
			ready = true;
		};
		QObject::connect(&server, &QLocalServer::newConnection, &window,
			[&]
			{
				while (auto socket = server.nextPendingConnection())
				{
					QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
					QObject::connect(socket, &QLocalSocket::readyRead, &window,
						[&, socket]
						{
							if (!socket->canReadLine())
								return;
							// 1接続1要求。進捗ダイアログ内のイベント処理中に送信元が終了する場合もある。
							QObject::disconnect(socket, &QLocalSocket::readyRead, &window, nullptr);
							const QPointer<QLocalSocket> connection(socket);
							const auto request = QJsonDocument::fromJson(socket->readLine());
							const auto method = request.object().value("method").toString();
							QJsonObject reply;
							if (request.isArray())
							{
								for (const auto& value : request.array())
									pending.append(value.toString());
							}
							else if (method == "describe_view")
								reply = window.DescribeView();
							else if (method == "run_workflow" || method == "inspect_view" || method == "control_view")
							{
								// 描画の初期化前やダイアログ表示中に別の実行を割り込ませない。
								if (!ready || QApplication::activeModalWidget())
									reply["error"] = "IVE is busy or starting. Finish the current operation and try again.";
								else
								{
									const QScopedValueRollback guard(ready, false);
									try
									{
										if (method == "inspect_view")
											reply = window.InspectView(request.object());
										else if (method == "control_view")
											reply = window.ControlView(request.object());
										else
											reply = adapt::ive::RunWorkflowRequest(window, request.object());
									}
									catch (const adapt::Exception& e)
									{
										reply["error"] = QString::fromUtf8(e.what());
									}
									catch (const std::exception& e)
									{
										reply["error"] = QString::fromUtf8(e.what());
									}
								}
								// 実行中に届いたファイルは、結果の応答を返してから開く。
								if (!pending.isEmpty())
									QTimer::singleShot(0, &window, open_pending);
							}
							else
							{
								socket->disconnectFromServer();
								return;
							}
							// ファイル転送の応答は受領確認。利用者がWorkflowを選び終えるまで送信元を待たせない。
							if (!connection)
								return;
							reply["instance_id"] = instances->Id();
							reply["pid"] = app.applicationPid();
							socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
							socket->disconnectFromServer();
							if (request.isArray())
							{
								window.showNormal();
								window.raise();
								window.activateWindow();
								open_pending();
							}
						});
				}
			});
		if (!smoke)
		{
			// 接続を受け取れるようになってから、他のプロセスにこの画面を公開する。
			window.setWindowTitle(window.windowTitle() + QString(" [PID %1]").arg(app.applicationPid()));
			instances->Register(server);
			startup->unlock();
		}
		window.show();
		QTimer::singleShot(200, &window,
			[&]
			{
				window.InitializeRendering();
				if (smoke)
				{
#ifdef IVE_GUI_SMOKE_TEST
					app.exit(window.RunSmokeTest() ? 0 : 1);
#else
					// 本体では描画の初期化までを確認し、操作を伴う回帰試験は専用の実行ファイルで行う。
					std::cout << "IVE startup smoke test passed\n";
					app.quit();
#endif
					return;
				}
				ready = true;
				open_pending();
#ifdef IVE_GUI_SMOKE_TEST
				// 再起動の試験は通常起動と同じ登録・描画の完了後にメニューから操作する。
				if (qEnvironmentVariableIsSet("IVE_TEST_RESTART_DIR"))
					adapt::ive::TestLocationRestart(window);
#endif
			});
		const int result = app.exec();
		if (result == adapt::ive::RestartAfterLocationChange)
		{
			// 新しいプロセスへ古い起動登録やファイル引数を引き継がない。
			server.close();
			instances.reset();
			return Restart({});
		}
		if (smoke)
			QDir(adapt::ive::UserResourceRoot()).removeRecursively();
		return result;
	}
	catch (const adapt::Exception& e)
	{
		return report_error(e.what());
	}
	catch (const std::exception& e)
	{
		return report_error(e.what());
	}
}
