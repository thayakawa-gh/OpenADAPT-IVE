#include <IVE/Tests/ReaderFixture.h>
#include <IVE/Application/AppInfo.h>
#include <IVE/Application/MainWindow.h>
#include <IVE/Application/UserDataDialog.h>
#include <IVE/Core/ApplicationSettings.h>
#include <IVE/Core/ResourcePaths.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Tests/DrawingFixture.h>
#include <IVE/Commands/WorkflowApi.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Application/InteractorStyle.h>
#include <IVE/RawValueView/RawValueTree.h>
#include <Renderer/Core/Renderer.h>
#include <Renderer/Actor/Polygon.h>
#include <Renderer/Interactor/Silhouette.h>
#include <QVTKOpenGLNativeWidget.h>
#include <QVTKInteractor.h>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QScrollBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTabBar>
#include <IVE/Plot/PlotView.h>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QTableView>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <vtkCamera.h>
#include <cmath>
#include <iostream>

namespace adapt::ive
{
namespace
{
void ApplyLocation(MainWindow& window, const QString& destination)
{
	QTimer::singleShot(0, &window, [destination]
		{
			auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			if (!dialog)
				return;
			for (auto radio : dialog->findChildren<QRadioButton*>())
				if (radio->text() == "Use custom directory")
					radio->click();
			dialog->findChild<QLineEdit*>()->setText(QDir::toNativeSeparators(destination));
			// 保存エラーが発生した場合も警告を閉じ、タイムアウトを待たずに失敗理由を残す。
			QTimer::singleShot(0, dialog, []
				{
					if (auto warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
					{
						std::cerr << warning->text().toStdString() << std::endl;
						warning->reject();
					}
				});
			for (auto button : dialog->findChildren<QPushButton*>())
				if (button->text() == "Apply and restart")
					button->click();
			if (dialog->isVisible())
				dialog->reject();
		});
}

#ifdef Q_OS_WIN
void CheckLocationRestart()
{
	// 実行ファイルとlocal.yamlを一時領域に隔離する。親の試験用設定も通常のユーザー設定も使わない。
	QTemporaryDir directory;
	const auto executable = directory.filePath("IVEGuiSmokeTest.exe");
	if (!directory.isValid() || !QFile::copy(QCoreApplication::applicationFilePath(), executable))
		throw std::runtime_error("Cannot prepare restart test");
	QFile local(directory.filePath("ADAPT-IVE.local.yaml"));
	const QByteArray initial("UserDataDirectory: ./before\n");
	if (!local.open(QIODevice::WriteOnly) || local.write(initial) != initial.size())
		throw std::runtime_error("Cannot prepare initial location");
	local.close();
	auto environment = QProcessEnvironment::systemEnvironment();
	environment.remove("IVE_USER_DATA_DIR");
	environment.insert("IVE_TEST_RESTART_DIR", directory.path());
	// 再起動する試験プロセスにも、本体に配備したQtの探索先を渡す。
	environment.insert("PATH", QString(IVE_RUNTIME_DIR) + ";" + environment.value("PATH"));
	environment.insert("QT_PLUGIN_PATH", IVE_RUNTIME_DIR);
	QProcess first;
	first.setProcessEnvironment(environment);
	first.setProcessChannelMode(QProcess::ForwardedErrorChannel);
	first.start(executable, {});
	if (!first.waitForStarted())
		throw std::runtime_error("Cannot start restart test");
	const auto pid = first.processId();
	if (!first.waitForFinished(15000) || first.exitStatus() != QProcess::NormalExit || first.exitCode() != 0)
		throw std::runtime_error("Original process did not exit after applying location");

	// 再起動は独立プロセス。新しいウィンドウが描画され、実行ファイルが解放されるまで待つ。
	QFile result(directory.filePath("restarted.pid"));
	for (int i = 0; i < 150; ++i)
	{
		if (result.exists() && QFile::remove(executable))
			break;
		QThread::msleep(100);
	}
	if (QFile::exists(executable) || !result.open(QIODevice::ReadOnly))
		throw std::runtime_error("Restarted window did not open at the new location");
	const auto restarted = result.readAll().toLongLong();
	if (restarted <= 0 || restarted == pid)
		throw std::runtime_error("Expected a new process after changing location");
	std::cout << "User data location restart: " << pid << " -> " << restarted << std::endl;
}
#endif
} // namespace

void TestLocationRestart(MainWindow& window)
{
	const QDir directory(qEnvironmentVariable("IVE_TEST_RESTART_DIR"));
	const auto destination = directory.filePath("after");
	if (directory == QDir(QCoreApplication::applicationDirPath()) && window.isVisible())
	{
		if (UserResourceRoot() == directory.filePath("before/ADAPT-IVE"))
		{
			for (auto action : window.findChildren<QAction*>())
				if (action->text() == "User data location…")
				{
					ApplyLocation(window, destination);
					action->trigger();
					return;
				}
		}
		// 新しい保存先と設定ファイルの両方を、再起動されたプロセス自身が確認する。
		if (UserResourceRoot() == directory.filePath("after/ADAPT-IVE") &&
			QSettings().fileName() == directory.filePath("after/ADAPT-IVE/ADAPT-IVE.user.yaml"))
		{
			QFile result(directory.filePath("restarted.pid"));
			if (result.open(QIODevice::WriteOnly))
				result.write(QByteArray::number(QCoreApplication::applicationPid()));
			window.close();
			return;
		}
	}
	QCoreApplication::exit(1);
}

// 実際のウィンドウと描画を使う回帰検証。--smoke-testから従来と同じ経路で呼び出す。
bool MainWindow::RunSmokeTest()
{
	m_test_mode = true;
	try
	{
		auto require = [](bool value, const char* message)
		{
			if (!value)
				throw std::runtime_error(message);
		};
		// タイトルとHelpは同じ製品情報で構築する。リンク未設定の配布でも空の項目を残さない。
		const auto name = QString::fromUtf8(app_info::Name);
		require(windowTitle() == name + " " + app_info::Version && QCoreApplication::applicationVersion() == app_info::Version,
			"Window and application versions must match the build");
		const auto has_action = [&](const QString& text)
		{
			for (auto action : findChildren<QAction*>())
				if (action->text() == text)
					return true;
			return false;
		};
		require(has_action("About " + name + "…") &&
				has_action(name + " Wiki…") == !QSettings().value("Help/wiki", app_info::WikiUrl).toString().trimmed().isEmpty() &&
				has_action("Report issues…") == !QSettings().value("Help/issues", app_info::IssuesUrl).toString().trimmed().isEmpty(),
			"Help must only offer configured links");
		// Helpから実際のAboutを開き、ロゴの読み込みと正式名称の改行を確認する。
		require(!windowIcon().pixmap(32, 32).isNull(), "Window icon is available");
		const auto review = qEnvironmentVariable("IVE_UI_REVIEW_DIRECTORY");
		if (!review.isEmpty())
			windowIcon().pixmap(32, 32).save(QDir(review).filePath("window-icon.png"));
		bool logo_found = false, title_found = false;
		bool mit_found = false, licenses_found = false;
		QTimer::singleShot(0, this, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (!dialog)
					return;
				for (auto label : dialog->findChildren<QLabel*>())
				{
					if (label->accessibleName() == name && !label->pixmap().isNull())
						logo_found = true;
					if (label->text().contains("Toolkit<br>- Interactive Visualization") &&
						!label->text().contains("<h2>" + name + "</h2>"))
						title_found = true;
					// 本体のライセンスは著作権表示と一緒に示し、Qtの利用条件と区別する。
					if (label->text().contains(QString::fromUtf8(app_info::Copyright).toHtmlEscaped()) &&
						label->text().contains("Licensed under the MIT License"))
						mit_found = true;
				}
				if (!review.isEmpty())
					dialog->grab().save(QDir(review).filePath("about.png"));

				// Aboutのリンクからオフラインで両ライセンスの原文に切り替えられることを確認する。
				for (auto label : dialog->findChildren<QLabel*>())
					if (label->text().contains("The Qt Company Ltd.") && label->text().contains("Qt is used under the GNU LGPLv3.") &&
						label->text().contains("<a href=\"licenses\">Third-party licenses</a>"))
						label->linkActivated("licenses");
				auto list = dialog->findChild<QListWidget*>("licenseList");
				auto text = dialog->findChild<QPlainTextEdit*>("licenseText");
				if (list && text)
				{
					auto contains = [&](const QString& name, const QString& expected)
					{
						const auto items = list->findItems(name, Qt::MatchExactly);
						if (items.size() != 1)
							return false;
						list->setCurrentItem(items.front());
						return text->toPlainText().contains(expected);
					};
					if (!review.isEmpty())
						list->window()->grab().save(QDir(review).filePath("licenses.png"));
					licenses_found = contains("ADAPT-IVE", "MIT License") && contains("Qt", "https://download.qt.io/") &&
						contains("LGPL-3.0-only", "GNU LESSER GENERAL PUBLIC LICENSE") &&
						contains("GPL-3.0-only", "GNU GENERAL PUBLIC LICENSE") &&
						contains("VTK", "Ken Martin") && contains("OpenADAPT", "MIT License");
					list->window()->close();
				}
				dialog->accept();
			});
		for (auto action : findChildren<QAction*>())
			if (action->text() == "About " + name + "…")
			{
				action->trigger();
				break;
			}
		require(mit_found, "About identifies the application license as MIT");
		require(licenses_found, "About links to the bundled third-party licenses");
		require(logo_found && title_found, "About contains the logo and two-line title");
		auto toolbar = findChild<QToolBar*>("mainToolbar");
		require(DescribeView()["sources"].toArray().isEmpty(), "Empty Workflow View before opening data");
		// 削除した補助機能を、別メニューや右クリックに残さない。
		const QStringList removed_actions{ "Open user resources folder…", "Edit drawing…", "Drawing presets", "Save source JSON as…",
			"Save drawing preset / source's drawings…", "Load drawing preset…",
			"Import using an external JSON converter…", "Link source's drawings as one scene", "Extract into a new source" };
		for (auto action : findChildren<QAction*>())
			require(!removed_actions.contains(action->text()), "Removed auxiliary actions must not remain available");
		// 保存先の確認と変更はSettingsの一箇所から行う。キャンセルで再起動や移行を行わない。
		bool location_checked = false;
		for (auto action : findChildren<QAction*>())
			if (action->text() == "User data location…")
			{
				QTimer::singleShot(0, this, [&]
					{
						auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
						if (!dialog)
							return;
						auto path = dialog->findChild<QLineEdit*>();
						auto mode = dialog->findChild<QComboBox*>();
						location_checked = dialog->windowTitle() == "User data location" && path && !path->isEnabled() && mode && mode->count() == 3;
						dialog->reject();
					});
				action->trigger();
				break;
			}
		require(location_checked, "User data location dialog");
		// 初回はローカル設定ファイルも保存先キーもない。再起動を要求するメニューの手前まで実際に操作する。
		QTemporaryDir destination;
		QFile local(QDir(UserResourceRoot()).filePath("ADAPT-IVE.local.yaml"));
		require(destination.isValid() && !local.exists(), "Start with no local settings");
		ApplyLocation(*this, destination.path());
		require(EditUserDataLocation(this), "Apply the first custom user data location");
		require(local.open(QIODevice::ReadOnly) && ReadYaml(local.readAll(), YamlKeys::Literal).value("UserDataDirectory") == destination.path(),
			"First custom directory is persisted in local settings");
		local.close();
		// 起動時と同じ処理で再読込する。環境変数を指定した利用者の保存先は試験に使わない。
		if (!qEnvironmentVariableIsSet("IVE_USER_DATA_DIR"))
			require(ReadUserDataLocation(local.fileName()).Root() == destination.filePath(QCoreApplication::applicationName()),
				"Next startup resolves the selected user data folder");
#ifdef Q_OS_WIN
		CheckLocationRestart();
#endif
		require(toolbar && toolbar->iconSize() == QSize(16, 16) && toolbar->height() == 24,
			"Compact legacy toolbar dimensions");
		auto camera = m_renderer->GetRenderer()->GetActiveCamera();
		auto saved_camera = vtkSmartPointer<vtkCamera>::New();
		saved_camera->DeepCopy(camera);
		CameraProperties();
		require(!QApplication::activeModalWidget(), "Camera properties use the existing dock");
		auto camera_value = [this](int index)
		{
			return findChild<QDoubleSpinBox*>("cameraValue_" + QString::number(index));
		};
		camera_value(3)->setValue(10);
		camera_value(4)->setValue(20);
		camera_value(5)->setValue(30);
		findChild<QRadioButton*>("cameraSpherical")->setChecked(true);
		camera_value(0)->setValue(5);
		camera_value(1)->setValue(90);
		camera_value(2)->setValue(0);
		auto camera_position = m_renderer->GetCameraPosition();
		require(std::abs(camera_position[0] - 15) < 1e-6 && std::abs(camera_position[1] - 20) < 1e-6 &&
				std::abs(camera_position[2] - 30) < 1e-6,
			"Spherical edits apply immediately relative to focal point");
		findChild<QRadioButton*>("cameraOrthogonal")->setChecked(true);
		require(std::abs(camera_value(0)->value() - 5) < 1e-6 && std::abs(camera_value(2)->value()) < 1e-6,
			"Orthogonal editors show relative coordinates");
		camera_value(2)->setValue(5);
		require(std::abs(m_renderer->GetCameraPosition()[2] - 35) < 1e-6, "Relative position applies without a dialog or Apply button");
		findChild<QDoubleSpinBox*>("cameraRotationStep_0")->setValue(10);
		camera_position = m_renderer->GetCameraPosition();
		findChild<QPushButton*>("cameraAzimuthPlus")->click();
		const auto rotated_position = m_renderer->GetCameraPosition();
		require(std::hypot(rotated_position[0] - camera_position[0], rotated_position[1] - camera_position[1],
					rotated_position[2] - camera_position[2]) > .1,
			"Rotation plus button moves camera");
		findChild<QPushButton*>("cameraAzimuthMinus")->click();
		require(std::abs(m_renderer->GetCameraPosition()[0] - camera_position[0]) < 1e-6, "Rotation minus button reverses the step");
		findChild<QPushButton*>("cameraAnimate")->click();
		findChild<QPushButton*>("cameraAzimuthPlus")->click();
		findChild<QPushButton*>("cameraStop")->click();
		camera->DeepCopy(saved_camera);
		QCoreApplication::processEvents();
		require(std::abs(camera_value(0)->value() - (camera->GetPosition()[0] - camera->GetFocalPoint()[0])) < 1e-6,
			"Camera modification notifications update the dock");
		bool anchor_controls = false;
		// 最初のActorがAnchorでも、焦点・向き・拡大率を変えてはならない。
		camera->SetPosition(13, 17, 29);
		camera->SetFocalPoint(2, 3, 5);
		camera->SetViewUp(0, 1, 0);
		camera->SetParallelScale(23);
		saved_camera->DeepCopy(camera);
		auto same_camera = [&]
		{
			for (int axis = 0; axis < 3; ++axis)
				if (camera->GetPosition()[axis] != saved_camera->GetPosition()[axis] ||
					camera->GetFocalPoint()[axis] != saved_camera->GetFocalPoint()[axis] ||
					camera->GetViewUp()[axis] != saved_camera->GetViewUp()[axis])
					return false;
			return camera->GetParallelScale() == saved_camera->GetParallelScale() &&
				camera->GetParallelProjection() == saved_camera->GetParallelProjection();
		};
		QTimer::singleShot(0, this, [this, &anchor_controls]
			{
				auto dialog = findChild<QDialog*>("putAnchorDialog");
				if (!dialog)
					return;
				anchor_controls = dialog->findChildren<QDoubleSpinBox*>().size() == 13;
				dialog->findChild<QComboBox*>("anchorRotationMode")->setCurrentIndex(2);
				dialog->findChild<QComboBox*>("anchorScaleMode")->setCurrentIndex(1);
				dialog->findChild<QDoubleSpinBox*>("anchorScale1")->setValue(3);
				dialog->findChild<QComboBox*>("anchorColorMode")->setCurrentIndex(1);
				dialog->findChild<QComboBox*>("anchorChannels")->setCurrentIndex(2);
				dialog->findChild<QDoubleSpinBox*>("anchorColor3")->setValue(.4);
				dialog->accept();
			});
		PutAnchor();
		require(anchor_controls && CurrentActorState() && CurrentActorState()->plan->Spec().rotation_mode == renderer::RotationMode::EULER_ZXZ &&
				CurrentActorState()->plan->Spec().scale[1] == "3" && std::abs(std::stod(CurrentActorState()->plan->Spec().alpha) - .4) < 1e-12,
			"One anchor dialog preserves orientation, anisotropic scale and alpha");
		require(m_anchors->topLevelItemCount() == 1 && m_anchors->columnCount() == 4, "Anchor summary and visibility columns");
		require(DescribeView()["anchors"].toArray().size() == 1 && DescribeView()["sources"].toArray().isEmpty(),
			"Anchors have separate Actor IDs outside the workflow tree");
		require(same_camera(), "Putting the first anchor must preserve the camera");
		require(CurrentSourceItem()->isHidden() && !CurrentActorState()->workflow && !findChild<QAction*>("editWorkflow")->isEnabled(),
			"Anchors are shown only in Anchor View and have no workflow");
		// Anchor Viewからの選択・表示切替・編集も、非表示の共通管理項目に正しく届く。
		auto anchor_scene = CurrentActorState();
		m_collections->setCurrentItem(nullptr);
		m_anchors->itemClicked(m_anchors->topLevelItem(0), 0);
		require(CurrentActorState() == anchor_scene, "Anchor View selection remains available");
		m_anchors->topLevelItem(0)->setCheckState(3, Qt::Unchecked);
		require(!anchor_scene->actor->IsVisible(), "Anchor View can hide an anchor");
		m_anchors->topLevelItem(0)->setCheckState(3, Qt::Checked);
		require(anchor_scene->actor->IsVisible(), "Anchor View can show an anchor");
		m_collections->setCurrentItem(CurrentSourceItem());
		RemoveSelected();
		require(m_anchors->topLevelItemCount() == 0, "Removing an anchor removes its Anchor View entry");
		auto source = test::LoadFixture(
			R"({"run":5,"events":[{"hits":[{"x":1,"y":2,"z":3},{"x":4,"y":5,"z":6}]},{"hits":[]},{"hits":[{"x":7,"y":8,"z":9}]}]})",
			"GUI smoke");
		auto root = AddSource(source, false);
		require(!findChild<QAction*>("saveExtracted")->isEnabled(), "Extraction requires a drawing");
		require(!tabifiedDockWidgets(findChild<QDockWidget*>("collectionsDock"))
					.contains(findChild<QDockWidget*>("propertiesDock")),
			"Drawing properties remain separate from the collection tabs");
		require(m_raw_model->rowCount() == 1 && !m_raw_model->canFetchMore({}),
			"Unselected source shows metadata without enumerating layer zero");
		auto branch = m_raw_model->IndexForPosition(source.get(), Bpos{ 0 });
		m_raw_model->fetchMore(branch);
		require(m_raw_model->rowCount(branch) == 2, "Lazy child branches");
		require(m_raw_model->parent(m_raw_model->index(0, 0, branch)) == branch, "Model parent identity");
		auto spec = RenderSpec{};
		spec.layer = 1;
		spec.position = { "hits_x", "hits_y", "hits_z" };
		spec.page_layer = 0;
		auto filtered_spec = spec;
		filtered_spec.variables = DecodeDefinitions({ { "cut", 5 } });
		filtered_spec.filter = "hits_x > ${cut}";
		auto filtered_item = AddActor(root, std::make_unique<RenderPlan>(source, filtered_spec));
		auto filtered_actor_state = CurrentActorState();
		require(filtered_actor_state->plan->PageCount() == 1 && filtered_actor_state->positions == std::vector<Bpos>{ Bpos{ 2, 0 } } &&
				filtered_item->parent()->toolTip(0).contains("NumOfEntries: [ 1 1 ]") &&
				filtered_item->parent()->toolTip(0).contains("cut: 5"),
			"Filtered scene tooltip describes its extraction and parameters");
		Pick(filtered_actor_state->actor, 0);
		require(m_selected.size() == 1 && m_selected[0].position == Bpos{ 2, 0 }, "Pick on compacted filtered page uses original source position");
		RemoveSelected();
		// 最後の描画を消しても入力は保持し、同じSourceから再び描画できる。
		require(m_sources.contains(root) && !root->childCount(), "Removing the final drawing retains its Source");
		auto item = AddActor(root, std::make_unique<RenderPlan>(source, spec));
		auto actor_state = CurrentActorState();
		require(actor_state && actor_state->positions.size() == 2, "Initial drawing");
		require(findChild<QAction*>("saveExtracted")->isEnabled() &&
				m_property_details->isEnabled(),
			"Drawing actions update even while tree signals are blocked");
		auto property_scroll = qobject_cast<QScrollArea*>(findChild<QDockWidget*>("propertiesDock")->widget());
		require(property_scroll && property_scroll->isAncestorOf(m_property_details),
			"Detailed properties are embedded in the scrollable dock");
		for (auto button : property_scroll->findChildren<QPushButton*>())
			require(button->text() != "Edit drawing…", "Polygon Property must not duplicate drawing configuration actions");
		const auto image = m_view->grabFramebuffer();
		bool rendered = false;
		for (int y = 0; y < image.height() && !rendered; y += 4)
			for (int x = 0; x < image.width(); x += 4)
			{
				const auto pixel = image.pixelColor(x, y);
				if (pixel.blue() > 100 && pixel.green() > 60)
				{
					rendered = true;
					break;
				}
			}
		require(rendered, "VTK framebuffer contains rendered geometry");
		require(m_renderer->GetRenderer()->GetUseFXAA(), "FXAA enabled for Qt rendering");
		m_renderer->EnableDepthPeeling(true);
		require(m_renderer->GetRenderer()->GetUseFXAA(), "FXAA survives transparent rendering settings");
		auto vtk_renderer = m_renderer->GetRenderer();
		vtk_renderer->SetWorldPoint(4, 5, 6, 1);
		vtk_renderer->WorldToDisplay();
		const auto display = vtk_renderer->GetDisplayPoint();
		m_view->interactor()->SetEventPosition(static_cast<int>(display[0]), static_cast<int>(display[1]));
		m_style->Pick();
		require(m_picked_actor_state == actor_state && m_picked_index == 1, "VTK hit maps to source row");
		auto last_highlight = [this]
		{
			return m_highlights.empty() ? nullptr : m_highlights.back();
		};
		require(dynamic_cast<renderer::Silhouette*>(last_highlight()) && m_actor_highlights.size() == 1,
			"Pick displays a silhouette and retains its source geometry");
		auto outline_actor = vtkActor::SafeDownCast(const_cast<vtkProp*>(last_highlight()->GetActor_const()));
		auto outline_mapper = vtkPolyDataMapper::SafeDownCast(outline_actor->GetMapper());
		auto outline_filter = vtkPolyDataSilhouette::SafeDownCast(outline_mapper->GetInputAlgorithm());
		require(outline_filter && !outline_filter->GetEnableFeatureAngle() &&
				outline_filter->GetCamera() == vtk_renderer->GetActiveCamera(),
			"Outline follows the camera without internal feature edges");
		require(outline_mapper->GetInput()->GetNumberOfLines() > 0 && !outline_mapper->GetScalarVisibility() &&
				!last_highlight()->IsPickable(),
			"Visible outline uses its own color and cannot intercept picks");
		auto appearance_actor = actor_state->actor;
		auto appearance_plan = actor_state->plan.get();
		auto specular = m_property_details->findChild<QDoubleSpinBox*>("drawingProperty_Specular");
		auto radius = m_property_details->findChild<QDoubleSpinBox*>("drawingProperty_Radius");
		require(specular && radius && !radius->keyboardTracking(), "Inline appearance and geometry editors");
		specular->setValue(.35);
		require(std::abs(dynamic_cast<renderer::Polygon*>(actor_state->actor)->GetSpecular() - .35) < .001 &&
				actor_state->actor == appearance_actor && actor_state->plan.get() == appearance_plan &&
				m_selected.size() == 1 && last_highlight() && last_highlight()->GetActor_const() == outline_actor,
			"Appearance changes keep the extraction, actor and selection");
		radius->setValue(.75);
		require(actor_state->actor == appearance_actor && actor_state->plan.get() == appearance_plan &&
				m_selected.size() == 1 && actor_state->plan->Spec().properties["Radius"].toDouble() == .75,
			"Geometry changes preserve the drawing and selection");
		radius->setValue(.5);
		ClearPick();
		require(m_actor_highlights.empty(), "Deselect releases silhouette source geometry");
		auto gpu_spec = spec;
		gpu_spec.gpu = true;
		ReplaceActor(*actor_state, std::make_unique<RenderPlan>(source, gpu_spec), 0);
		Refresh();
		vtk_renderer->SetWorldPoint(4, 5, 6, 1);
		vtk_renderer->WorldToDisplay();
		const auto gpu_display = vtk_renderer->GetDisplayPoint();
		m_view->interactor()->SetEventPosition(int(gpu_display[0]), int(gpu_display[1]));
		m_style->Pick();
		require(m_picked_actor_state == actor_state && m_picked_index == 1, "GPU hardware pick maps to source row");
		FocusCurrent();
		auto shared_outline = last_highlight();
		Pick(actor_state->actor, 0, false, 0);
		require(m_selected.size() == 2, "Related selection includes both objects");
		QSettings().setValue("Selection/listLimit", 1);
		UpdateHighlights();
		require(m_selected_rows->topLevelItemCount() == 1 && m_selected.size() == 2,
			"List limit preserves the full selection");
		require(tabifiedDockWidgets(findChild<QDockWidget*>("propertiesDock"))
					.contains(findChild<QDockWidget*>("selectedRowsDock")),
			"Selected rows shares the properties area");
		// Workflowを持たない試験用Actorは手動計算する。名前付きの直接実行はWorkflow試験で検証する。
		QTimer::singleShot(0, this, []
			{
				auto dialog = QApplication::activeModalWidget();
				auto expressions = dialog->findChild<QTableWidget*>("calculationExpressions");
				expressions->setRowCount(1);
				expressions->setItem(0, 0, new QTableWidgetItem("1+2"));
				dialog->findChild<QComboBox*>("calculationMode")->setCurrentIndex(0);
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		Calculate();
		require(m_console->toPlainText().contains("3\n3"), "Calculation runs on the full selection despite the list limit");
		// 出力を含む定義のプレビューでも、クリップボードやコンソール、描画には触れない。
		// クリップボードの内容は読み出さず、変更通知だけを監視する。
		{
			const auto console_text = m_console->toPlainText();
			bool copied = false;
			QObject monitor;
			connect(QApplication::clipboard(), &QClipboard::dataChanged, &monitor, [&]
				{
					copied = true;
				});
			const auto calculation = QStringLiteral("Name: Test\nMode: 0\nExpressions: ['6*7']\n"
													"Actions: [{Kind: text, Clipboard: true}, {Kind: anchor, Anchor: {Version: 1, Shape: 0}}]");
			const auto preview = InspectView({ { "operation", "preview_calculation" }, { "calculation_yaml", calculation } });
			require(preview["action_count"].toInt() == 2 && preview["total"].toInt() == 2 && !copied &&
					m_console->toPlainText() == console_text && m_anchors->topLevelItemCount() == 0,
				"Calculation preview skips all actions");
			// 実行時にだけ出力する。試験ではコンソールのみに限定する。
			const auto output = QStringLiteral("Name: Test\nMode: 0\nExpressions: ['6*7']\n"
											   "Actions: [{Kind: text, Console: true, Clipboard: false, Stdout: false}]");
			ControlView({ { "operation", "run_calculation" }, { "calculation_yaml", output } });
			require(m_console->toPlainText().contains("42\n42"), "Calculation run executes the requested text output");
		}
		QSettings().remove("Selection/listLimit");
		UpdateHighlights();
		require(m_highlights.size() == 1 && last_highlight() == shared_outline && m_actor_highlights.size() == 1,
			"Related objects share and reuse one outline actor");
		auto selected_first = m_raw_model->IndexForPosition(source.get(), Bpos{ 0, 0 });
		auto selected_second = m_raw_model->IndexForPosition(source.get(), Bpos{ 0, 1 });
		auto unselected_branch = m_raw_model->index(2, 0);
		require(!unselected_branch.isValid(), "Unrelated layer zero branches are not listed");
		require(m_raw->isExpanded(selected_first) && !m_raw->isExpanded(selected_second) &&
				m_raw->isExpanded(selected_first.parent()) && !m_raw->isExpanded(unselected_branch),
			"Exhaustive pick expands only the clicked object and ancestors");
		require(m_raw_model->rowCount() == 2, "Only the selected layer zero branch is listed");
		// 必要なときだけ、ツールバー・輪郭・Raw valueの配置を目視確認できるよう保存する。
		if (const auto path = qEnvironmentVariable("IVE_SMOKE_SNAPSHOT"); !path.isEmpty())
		{
			QApplication::processEvents();
			require(m_property_details->height() > 100 && !m_property_details->isHidden(),
				"Dynamic property sections participate in the dock layout");
			const auto viewport_image = m_view->grabFramebuffer();
			require(viewport_image.save(path + ".viewport.png"), "Save rendered viewport snapshot");
			// ハードウェアOpenGLの子ウィジェットは、親のgrabだけでは黒くなる場合がある。
			auto snapshot = grab();
			{
				QPainter painter(&snapshot);
				painter.drawImage(QRect(m_view->mapTo(this, QPoint{}), m_view->size()), viewport_image);
			}
			require(snapshot.save(path), "Save GUI verification snapshot");
			require(m_property_details->grab().save(path + ".properties.png"), "Save property editor snapshot");
			// メニューの実際の配置も、通常のユーザー設定を変えずに目視確認する。
			for (auto item : menuBar()->actions())
				if (auto menu = item->menu())
				{
					menu->popup(menuBar()->mapToGlobal(menuBar()->actionGeometry(item).bottomLeft()));
					QApplication::processEvents();
					menu->grab().save(path + "." + menu->title().remove('&') + ".png");
					menu->close();
				}
		}
		Pick(actor_state->actor, 1, true, 0);
		selected_first = m_raw_model->IndexForPosition(source.get(), Bpos{ 0, 0 });
		selected_second = m_raw_model->IndexForPosition(source.get(), Bpos{ 0, 1 });
		require(m_selected.size() == 2 && !m_raw->isExpanded(selected_first) && m_raw->isExpanded(selected_second),
			"Appended exhaustive pick keeps selection but closes the previous object's values");
		// 複数Actor間では輪郭を混ぜず、Actorの数だけ共有パイプラインを持つ。
		auto second_spec = spec;
		second_spec.shape = Shape::Tube;
		auto second_item = AddActor(root, std::make_unique<RenderPlan>(source, second_spec));
		auto second_actor_state = CurrentActorState();
		m_property_group->setChecked(true);
		m_property_details->findChild<QDoubleSpinBox*>("drawingProperty_Specular")->setValue(.2);
		require(std::abs(dynamic_cast<renderer::Polygon*>(actor_state->actor)->GetSpecular() - .35) < .001,
			"Common properties do not affect unrelated scenes in the same source");
		ApplyDrawingProperty("AmbientColor", QJsonArray{ .2, .3, .4 });
		second_actor_state->scene_id = actor_state->scene_id;
		GroupActorsByScene();
		m_collections->setCurrentItem(second_item->parent());
		require(CurrentSourceItem() == root && CurrentActorState() && m_property_group->isChecked() && item->parent() == second_item->parent(),
			"Source / scene / actor hierarchy and scene property scope");
		require(findChild<QAction*>("findDrawing")->isEnabled(),
			"Scene selection enables search without editing an arbitrary actor");
		require(m_property_details->findChild<QDoubleSpinBox*>("drawingProperty_Specular")->text().isEmpty(),
			"Mixed scene property values are blank");
		m_property_details->findChild<QDoubleSpinBox*>("drawingProperty_AmbientColor_0")->setValue(.7);
		const auto second_color = dynamic_cast<renderer::Polygon*>(second_actor_state->actor)->GetAmbientColor();
		require(std::abs(second_color[0] - .7) < .001 && std::abs(second_color[1] - .3) < .001 && std::abs(second_color[2] - .4) < .001,
			"Changing one common color channel preserves each actor's other channels");
		m_property_details->findChild<QDoubleSpinBox*>("drawingProperty_Specular")->setValue(.25);
		require(std::abs(dynamic_cast<renderer::Polygon*>(actor_state->actor)->GetSpecular() - .25) < .001 &&
				std::abs(dynamic_cast<renderer::Polygon*>(second_actor_state->actor)->GetSpecular() - .25) < .001,
			"Scene properties apply to its actors");
		m_property_details->findChild<QDoubleSpinBox*>("drawingProperty_Specular")->setValue(.2);
		second_actor_state->scene_id = m_next_scene_id++;
		GroupActorsByScene();
		m_collections->setCurrentItem(item);
		m_property_group->setChecked(false);
		Pick(actor_state->actor, 0);
		Pick(second_actor_state->actor, 0, true);
		require(m_selected.size() == 2 && m_highlights.size() == 2 && m_actor_highlights.size() == 2,
			"Different source actors receive separate shared outlines");
		// 同じ入力、同じ行を選んでも、選択したActorの順序はCalculateと一致する。
		const auto selected_rows = InspectView({ { "operation", "read_selection" } })["rows"].toArray();
		const auto actor_id = ViewId(item);
		const auto other_id = ViewId(second_item);
		require(actor_id != other_id && selected_rows.size() == 2 &&
				selected_rows.at(0).toObject()["actor_id"] == actor_id && selected_rows.at(1).toObject()["actor_id"] == other_id,
			"Selected rows refer to their own Actor in pick order");
		m_collections->setCurrentItem(second_item);
		RemoveSelected();
		bool stale_rejected = false;
		try
		{
			InspectView({ { "operation", "read_actor_rows" }, { "actor_id", other_id } });
		}
		catch (const adapt::Exception&)
		{
			stale_rejected = true;
		}
		require(stale_rejected, "Removed Actor ID must not resolve to another Actor");
		require(m_actor_highlights.empty(), "Removing a drawing clears shared outline references");
		m_collections->setCurrentItem(item);
		Pick(actor_state->actor, 1);
		require(DescribeView()["selection_count"].toInt() == 1, "View reports the picked object");
		const auto picked_rows = InspectView({ { "operation", "read_selection" } })["rows"].toArray();
		require(picked_rows.at(0).toObject()["bpos"].toArray() == QJsonArray{ 0, 1 }, "Pick preserves hierarchical position");
		require(!m_raw->isExpanded(m_raw_model->IndexForPosition(source.get(), Bpos{ 0, 0 })),
			"Replacing selection collapses previously selected branches");
		require(m_picked_actor_state == actor_state && m_raw_model->rowCount() == 2, "Picked row and ancestor fields");
		RemovePicked();
		require(actor_state->positions.size() == 1 && actor_state->positions[0] == Bpos{ 0, 0 }, "Removal mapping");
		m_opacity->setValue(.45);
		SetPage(1);
		require(actor_state->positions.at(0) == Bpos{ 2, 0 }, "Page mapping");
		const auto page_rows = InspectView({ { "operation", "read_actor_rows" }, { "actor_id", actor_id } });
		require(page_rows["page"].toInt() == 1 && page_rows["rows"].toArray().at(0).toObject()["bpos"].toArray() == QJsonArray{ 2, 0 },
			"Actor ID follows the GUI page after exclusions");
		// MCPのページ指定で先頭へ戻り、除外後の二ページ目にある行をGUIと同じ検索条件で選択する。
		const auto group_condition = InspectView({ { "operation", "validate_expression" }, { "data_id", source->data_id },
			{ "expression", "exist(hits_x > 5)" } });
		require(group_condition["layer"].toInt(-1) == 0 && group_condition["numeric"].toBool() && actor_state->page == 1,
			"Expression validation reports the parent layer without moving pages");
		ControlView({ { "operation", "set_page" }, { "actor_id", actor_id }, { "page", 0 } });
		require(actor_state->page == 0 && actor_state->positions.at(0) == Bpos{ 0, 0 }, "Control activates the first page");
		// 最初の一致をMCPで選び、検索画面を開き直しても先頭へ戻らず二ページ目を検索できる。
		QJsonObject search{ { "operation", "find_rows" }, { "actor_id", actor_id },
			{ "expression", "hits_x >= 1" }, { "advance_layer", 0 }, { "focus", false } };
		const auto found = ControlView(search);
		require(found["first_bpos"].toArray() == QJsonArray{ 0, 0 } && !m_finder->isVisible(),
			"Remote search keeps the dialog hidden");
		Find();
		Find();
		require(m_find_expression->toPlainText() == "hits_x >= 1" && !m_find_focus->isChecked() &&
				m_find_move_layer->value() == 0 && m_find_source->currentIndex() == 0,
			"Find inherits the search condition and controls");
		FindMatches(FindMode::Next);
		require(actor_state->page == 1 && m_selected.size() == 1 && m_selected.front().position == Bpos{ 2, 0 },
			"Find next continues the remote search across pages");
		// 実際のボタンで前のページへ戻る。先頭で折り返さなければ同じ行から再び進める。
		auto previous_button = m_finder->findChild<QPushButton*>("findPrevious");
		require(previous_button != nullptr, "Find previous is available in the search dialog");
		previous_button->click();
		require(actor_state->page == 0 && m_selected.size() == 1 && m_selected.front().position == Bpos{ 0, 0 } && m_selection_kind == 1,
			"Find previous returns to the previous matching page");
		previous_button->click();
		require(actor_state->page == 0 && m_find_last == Bpos{ 0, 0 } && m_selected.front().position == Bpos{ 0, 0 },
			"Declining to wrap preserves the first match");
		FindMatches(FindMode::Next);
		require(actor_state->page == 1 && m_find_last == Bpos{ 2, 0 }, "Find next resumes after reversing direction");

		// 既に検索画面が開いているときも同期する。全件選択の後は一件目から個別に確認する。
		search["all_matches"] = true;
		search["expression"] = "hits_x > 0";
		search["advance_layer"] = -1;
		ControlView(search);
		require(m_finder->isVisible() && m_find_expression->toPlainText() == "hits_x > 0" &&
				m_find_move_layer->value() == -1 && m_selected.size() == 2 && m_selection_kind == 2,
			"Find all updates the open dialog");
		// 輪郭のみを変更し、キャンセルで元の表示に戻す。色の初期化は保存済みの旧設定にも適用できる。
		{
			auto outline = vtkActor::SafeDownCast(const_cast<vtkProp*>(last_highlight()->GetActor_const()));
			const auto width = outline->GetProperty()->GetLineWidth();
			bool previewed = false;
			QTimer::singleShot(0, this, [&]
				{
					auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					auto editor = dialog->findChild<QSpinBox*>("Find/allWidth");
					editor->setValue(9);
					previewed = outline->GetProperty()->GetLineWidth() == 9;
					dialog->reject();
				});
			EditHighlights();
			require(previewed && outline->GetProperty()->GetLineWidth() == width && m_selected.size() == 2,
				"Highlight preview can be cancelled without losing the search");
			QSettings().setValue("Find/allColor", "#4d4dff");
			QTimer::singleShot(0, this, []
				{
					auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					auto buttons = dialog->findChild<QDialogButtonBox*>();
					buttons->button(QDialogButtonBox::RestoreDefaults)->click();
					dialog->findChild<QSpinBox*>("Find/allWidth")->setValue(7);
					dialog->findChild<QSpinBox*>("Find/currentWidth")->setValue(6);
					buttons->button(QDialogButtonBox::Ok)->click();
				});
			EditHighlights();
			require(QSettings().value("Find/allColor").toString() == "#00ffff" && outline->GetProperty()->GetLineWidth() == 7 &&
					outline->GetProperty()->GetColor()[1] == 1 && last_highlight()->GetActor_const() == outline,
				"Highlight settings update the existing silhouette");
		}
		FindMatches(FindMode::Next);
		require(actor_state->page == 0 && m_selected.size() == 1 && m_selected.front().position == Bpos{ 0, 0 },
			"Find next starts at the first individual match after Find all");
		FindMatches(FindMode::Next);
		require(actor_state->page == 1 && m_selected.front().position == Bpos{ 2, 0 } &&
				vtkActor::SafeDownCast(const_cast<vtkProp*>(last_highlight()->GetActor_const()))->GetProperty()->GetLineWidth() == 6,
			"New pages use the saved single-match width");
		m_finder->close();
		ControlView({ { "operation", "clear_selection" } });
		require(actor_state->plan->PageCount() == 2 && item->parent()->toolTip(0).contains("NumOfEntries: [ 2 2 ]"),
			"Scene tooltip counts all filtered layers after removal, independent of current page");
		require(std::abs(dynamic_cast<renderer::Polygon*>(actor_state->actor)->GetOpacity() - .45) < .001,
			"Properties survive page changes");
		require(std::abs(m_property_details->findChild<QDoubleSpinBox*>("drawingProperty_Specular")->value() - .2) < .001,
			"Detailed editors follow the current page's saved properties");
		item->setCheckState(2, Qt::Unchecked);
		require(!actor_state->actor->IsVisible(), "Visibility off");
		// GUIの操作後に問い合わせると、新しいページと非表示状態が同じActorに反映されている。
		QJsonObject current_actor;
		for (const auto& input : DescribeView()["sources"].toArray())
			for (const auto& group : input.toObject()["scenes"].toArray())
				for (const auto& actor : group.toObject()["actors"].toArray())
					if (actor.toObject()["current"].toBool())
						current_actor = actor.toObject();
		require(current_actor["page"].toInt() == 1 && current_actor["page_count"].toInt() == 2 &&
				!current_actor["visible"].toBool(true),
			"View follows the current actor, page and visibility");
		item->setCheckState(2, Qt::Checked);
		require(actor_state->actor->IsVisible(), "Visibility on");
		auto previous = actor_state->actor;
		try
		{
			SetPage(99);
		}
		catch (const adapt::Exception&)
		{
		}
		catch (const std::exception&)
		{
		}
		require(actor_state->actor == previous && actor_state->page == 1, "Failed page keeps scene");
		SetPage(0);
		require(actor_state->positions.size() == 1 && actor_state->positions[0] == Bpos{ 0, 0 },
			"Removed rows stay removed after paging");
		Find();
		// 単一の数式欄は改行を保ち、三行分を下限としてダイアログとともに広がる。
		QApplication::processEvents();
		const auto expression_size = m_find_expression->size();
		require(m_find_expression->viewport()->height() >= m_find_expression->fontMetrics().lineSpacing() * 3,
			"Find initially shows at least three expression lines");
		m_finder->resize(m_finder->width() + 120, m_finder->height() + 90);
		QApplication::processEvents();
		require(m_find_expression->width() > expression_size.width() && m_find_expression->height() > expression_size.height(),
			"Find expression grows in both dimensions with its dialog");
		m_find_expression->setPlainText(QString("1\n").repeated(30));
		require(m_find_expression->verticalScrollBar()->maximum() > 0, "Long Find expressions scroll inside the editor");
		m_find_expression->setPlainText("hits_x >= 1");
		m_find_focus->setChecked(false);
		FindMatches(FindMode::All);
		require(m_selected.size() == 2, "Find all spans pages and excludes removed rows");
		previous_button->click();
		require(actor_state->page == 1 && m_selected.size() == 1 && m_selected.front().position == Bpos{ 2, 0 },
			"Find previous starts at the last individual match after Find all");
		m_find_expression->setPlainText("(hits_x >= 1) &&\n(hits_x > 5)");
		if (!review.isEmpty())
		{
			m_finder->grab().save(QDir(review).filePath("find-expression.png"));
			findChild<QToolButton*>("rerunWorkflowButton")->parentWidget()->grab().save(QDir(review).filePath("workflow-actions.png"));
		}
		FindMatches(FindMode::Next);
		require(m_selected.size() == 1 && m_selected[0].position == Bpos{ 2, 0 } && m_selection_kind == 1,
			"Find evaluates one multiline expression and advances across pages");
		m_finder->close();
		require(m_selected.empty() && m_actor_highlights.empty(), "Closing Find deselects results");
		Find();
		m_find_expression->setPlainText("hits_x >= 1");
		FindMatches(FindMode::All);
		RemovePicked();
		require(actor_state->plan->Rows({}, actor_state->excluded).empty(), "Remove multiple selected rows across pages");
		require(actor_state->plan->PageCount() == 0 && actor_state->positions.empty() && actor_state->page == 0 &&
				item->parent()->toolTip(0).contains("NumOfEntries: [ 2 0 ]"),
			"Deleting all rows removes every page and updates the scene tooltip");
		m_finder->hide();
		actor_state->excluded.clear();
		ReplaceActor(*actor_state, std::make_unique<RenderPlan>(source, spec), 0);
		Pick(actor_state->actor, 0, false, 0);
		require(m_selected.size() == 2, "Related selection by parent");
		ClearPick();
		Pick(actor_state->actor, 0);
		Pick(actor_state->actor, 1, true);
		require(m_selected.size() == 2, "Additive selection");
		Pick(actor_state->actor, 1, true);
		require(m_selected.size() == 1 && m_selected[0].position == Bpos{ 0, 0 }, "Ctrl click toggles a selected object off");
		ClearPick();
		Pick(actor_state->actor, 1);
		RemoveNonPicked();
		require(actor_state->positions.size() == 1 && actor_state->positions[0] == Bpos{ 0, 1 },
			"Remove non-selected current-page rows");
		require(actor_state->plan->Rows({}, actor_state->excluded).size() == 2, "Non-selected removal preserves other pages");
		auto linked_spec = spec;
		linked_spec.shape = Shape::Line;
		auto linked_item = AddActor(root, std::make_unique<RenderPlan>(source, linked_spec));
		auto linked = m_actor_states.at(linked_item).get();
		actor_state->scene_id = linked->scene_id = m_next_scene_id++;
		m_collections->setCurrentItem(item);
		Pick(actor_state->actor, 0);
		require(m_selected.size() == 2, "Linked actors select corresponding rows");
		RemovePicked();
		require(linked->excluded.contains(PositionText(Bpos{ 0, 1 })) && linked->positions.size() == 1,
			"Linked actors share row removal");
		QTemporaryDir video_directory;
		m_collections->setCurrentItem(root);
		RemoveSelected();
		require(m_renderer->GetActors().empty() && m_sources.empty() && m_actor_states.empty(),
			"Source removal releases scenes");
		const auto series_path = video_directory.filePath("smoke.series");
		{
			QFile data(series_path);
			require(data.open(QIODevice::WriteOnly), "series GUI fixture");
			data.write("10 20 30\n");
		}
		auto native = DataSource::Load(series_path, {}, "IVESeries");
		auto native_root = AddSource(native);
		// ReaderのTreeを直接使うこの検証では、Workflowの抽出後と同じ全行描画にする。
		auto native_spec = test::SampleDrawing("series");
		native_spec.filter = "1";
		AddActor(native_root, std::make_unique<RenderPlan>(native, native_spec));
		require(CurrentActorState()->paged_actor != nullptr && m_renderer->GetPagedActors().size() == 1,
			"Paged reader registered with Renderer");
		Pick(CurrentActorState()->actor, 0);
		auto native_selected = m_raw_model->IndexForPosition(native.get(), Bpos{ 0, 0, 0 });
		require(native_selected.isValid() && native_selected.parent().parent().isValid() &&
				m_raw->isExpanded(native_selected) && m_raw->isExpanded(native_selected.parent()),
			"Layer two selection retains the complete hierarchy");
		require(m_actor_states.size() == 1 && CurrentActorState()->plan->Spec().shape == Shape::Tube &&
				CurrentActorState()->positions.size() == 1,
			"Reader default preset integrated with GUI");
		require(native->tree.GetMaxLayer() == 2 && m_raw_model->rowCount() > 0,
			"Reader hierarchy integrated with raw view");
		Refresh();
		m_collections->setCurrentItem(native_root);
		RemoveSelected();
		require(m_sources.empty() && m_actor_states.empty() && m_renderer->GetPagedActors().empty(), "Reader source and paged actor are released");

		// 0層が100万行あっても、選択した最後の1行に属する枝だけを表示する。
		{
			auto large = std::make_shared<DataSource>();
			large->name = "Large raw value scope";
			large->tree.SetTopLayer({ { "run", FieldType::I64 } });
			large->tree.AddLayer({ { "event", FieldType::I64 } });
			large->tree.AddLayer({ { "value", FieldType::I64 } });
			large->tree.VerifyStructure();
			large->tree.Resize(1000000);
			large->tree.GetBranch(999999).Resize(3);
			RawValueTreeModel model;
			model.SetSource(large);
			require(model.rowCount() == 1 && !model.canFetchMore({}),
				"Million-row source does not enumerate from layer minus one");
			auto selected = model.IndexForPosition(large.get(), Bpos{ 999999, 1 });
			require(selected.isValid() && model.rowCount() == 2 && model.rowCount(selected.parent()) == 2,
				"Single selection reaches a distant row without enumerating siblings");
			model.SetSources({ large }, true);
			selected = model.IndexForPosition(large.get(), Bpos{ 999999, 1 });
			require(model.rowCount() == 2 && model.rowCount(selected.parent()) == 4,
				"Exhaustive selection enumerates only inside the selected layer zero row");
			auto other = model.IndexForPosition(large.get(), Bpos{ 999999, 2 });
			require(other.parent() == selected.parent() && model.rowCount() == 2,
				"Selections sharing a layer zero row reuse its subtree");
			model.IndexForPosition(large.get(), Bpos{ 12 });
			require(model.rowCount() == 3, "Multiple groups add only their selected layer zero roots");
			model.SetSource(nullptr);
			require(model.rowCount() == 0, "Clearing selection releases the scoped raw nodes");
		}

		// 先頭フィールドが長い複数行文字列でも、一覧の全行が巨大化しないことを確認する。
		QString long_text = QStringLiteral("header\nsecond\r\n<third>\t") + QString(20000, 'x');
		QJsonObject long_object{ { "header", long_text }, { "rows", QJsonArray{ QJsonObject{ { "x", 0 }, { "y", 0 }, { "z", 0 } } } } };
		auto text_source = test::LoadFixture(QJsonDocument(long_object).toJson(), "Multiline raw value");
		auto text_root = AddSource(text_source, false);
		// 異なるソースの選択も一方を捨てず、ソース別のルートにまとめる。
		m_raw_model->SetSources({ native, text_source });
		auto native_index = m_raw_model->IndexForPosition(native.get(), Bpos{ 0, 0, 0 });
		auto text_index = m_raw_model->IndexForPosition(text_source.get(), Bpos{ 0 });
		require(m_raw_model->rowCount() == 2 && native_index.isValid() && text_index.isValid() &&
				native_index.parent().parent().parent() != text_index.parent(),
			"Multiple sources keep independent trees");
		m_raw_model->SetSource(text_source);
		auto value_index = m_raw_model->index(0, 2);
		const auto preview = value_index.data().toString();
		require(!preview.contains('\n') && !preview.contains('\r') && preview.size() <= 257,
			"Raw value preview is bounded and single-line");
		require(value_index.data(RawValueTreeModel::FullValueRole).toString() == long_text,
			"Raw value keeps the original full text");
		m_raw->doItemsLayout();
		require(m_raw->visualRect(value_index).height() < m_raw->fontMetrics().height() * 3,
			"Multiline first row does not change all row heights");
		bool full_text_visible = false;
		QTimer::singleShot(0, this,
			[&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (dialog != nullptr)
				{
					auto text = dialog->findChild<QPlainTextEdit*>("rawValueFullText");
					// QTextDocumentは表示時にCRLFをLFへ正規化する。元の値は専用ロールで保持する。
					auto displayed_text = long_text;
					displayed_text.replace("\r\n", "\n");
					full_text_visible = text && text->toPlainText() == displayed_text &&
						text->lineWrapMode() == QPlainTextEdit::NoWrap;
					dialog->reject();
				}
			});
		ShowRawValue(value_index);
		require(full_text_visible, "Full raw text is available in a scrollable dialog");
		m_collections->setCurrentItem(text_root);
		RemoveSelected();

		// モデル上のIDだけでなく、実際の画面座標から各オブジェクトをPickする。
		auto pick_source = test::LoadFixture(R"([{"x":0,"y":0,"z":0},{"x":30,"y":0,"z":0},{"x":60,"y":0,"z":0}])",
			"Triangle pick regression");
		for (auto shape : { Shape::Cube, Shape::Arrow, Shape::Cylinder, Shape::Plane, Shape::Tube })
		{
			auto pick_spec = RenderSpec{};
			pick_spec.position = { "rows_x", "rows_y", "rows_z" };
			pick_spec.shape = shape;
			pick_spec.scale = { "6", "6", "6" };
			// 正面から面をクリックできる姿勢に固定する。Arrowの原点は矢印の根元にある。
			pick_spec.rotation_mode = renderer::RotationMode::EULER_XYZ;
			pick_spec.direction = { "0", "0", "0" };
			pick_spec.position[1] = "-4";
			pick_spec.end = { "rows_x", "4", "0" };
			auto pick_root = AddSource(pick_source, false);
			auto pick_item = AddActor(pick_root, std::make_unique<RenderPlan>(pick_source, pick_spec));
			auto pick_actor_state = CurrentActorState();
			auto camera = m_renderer->GetRenderer()->GetActiveCamera();
			camera->SetPosition(30, 0, 200);
			camera->SetFocalPoint(30, 0, 0);
			camera->SetViewUp(0, 1, 0);
			camera->ParallelProjectionOn();
			camera->SetParallelScale(45);
			m_renderer->GetRenderer()->ResetCameraClippingRange();
			Refresh();
			for (size_t row = 0; row < 3; ++row)
			{
				const double x = double(row) * 30 + (shape == Shape::Arrow ? 3 : 0);
				const double y = shape == Shape::Tube ? 0 : -4;
				vtk_renderer->SetWorldPoint(x, y, 0, 1);
				vtk_renderer->WorldToDisplay();
				const auto point = vtk_renderer->GetDisplayPoint();
				m_view->interactor()->SetEventPosition(int(point[0]), int(point[1]));
				m_style->Pick();
				if (m_picked_actor_state != pick_actor_state || m_picked_index != row)
					std::cerr << "Pick regression: shape=" << static_cast<int>(shape) << " row=" << row
							  << " selected=" << m_picked_index << " display=" << point[0] << ',' << point[1] << '\n';
				require(m_picked_actor_state == pick_actor_state && m_picked_index == row, "Clicked shape maps to its own source row");
			}
			m_collections->setCurrentItem(pick_item);
			RemoveSelected();
		}
		TestWorkflowWindow();

		// 配布手引きの例そのものを実行し、サンプルReaderの4点から原点を除いた3点を描く。
		// 一時フォルダーの相対パスは、未保存のWorkflowをEditorへ引き継ぐ際にも必要になる。
		const QDir sdk(QString(IVE_RUNTIME_DIR) + "/SDK");
		QFile guide(sdk.filePath("Workflow/DevelopmentGuide.md"));
		require(guide.open(QIODevice::ReadOnly | QIODevice::Text), "Workflow development guide");
		auto yaml = QString::fromUtf8(guide.readAll()).section("```yaml\n", 1, 1).section("\n```", 0, 0);
		// 手引きのWindows用ファイル名を、ビルドした共有ライブラリの名前に合わせる。
		const auto library = QFileInfo(IVE_READER_EXAMPLE).fileName();
		yaml.replace("./ExampleIVEReader.dll", "./" + library);
		QTemporaryDir work;
		require(work.isValid() && QFile::copy(IVE_READER_EXAMPLE, work.filePath(library)) &&
				QFile::copy(sdk.filePath("Reader/examples/reader-plugin/points.xyz"), work.filePath("points.xyz")),
			"Prepare Reader and Workflow example");
		const QJsonObject request{ { "workflow_yaml", yaml }, { "base_directory", work.path() } };
		Workflow().SetDocument({}, QDir{}, false);
		const auto reply = RunWorkflowRequest(*this, request);
		const auto actors = reply["actors"].toArray();
		require(actors.size() == 1 && actors.at(0).toObject()["node"] == "Spheres" &&
				actors.at(0).toObject()["page_rows"].toInt() == 3 && CurrentActorState()->positions.size() == 3,
			"Workflow request draws the selected rows");
		require(Workflow().Document().nodes.isEmpty() && SelectedWorkflow()->base == QDir(work.path()),
			"Running keeps the editor and retains the workflow base");

		// 描画式の誤りは構造検証だけでは判明しない。描画に失敗したら元の選択とSceneを残す。
		const auto previous_view = DescribeView();
		auto invalid = request;
		invalid["workflow_yaml"] = QString(yaml).replace("[px, py, pz]", "[missing_coordinate, py, pz]");
		bool failed = false;
		try
		{
			RunWorkflowRequest(*this, invalid);
		}
		catch (const adapt::Exception&)
		{
			failed = true;
		}
		require(failed && DescribeView() == previous_view, "Failed drawing must not publish a Scene");
		OpenWorkflow();
		const auto opened_nodes = Workflow().Document().nodes;
		require(opened_nodes.contains("Coordinates") && opened_nodes.contains("Spheres"),
			"Open the generated Workflow from its Actor");
		Workflow().hide();

		// Gnuplotの有無によらず、空のPlot Viewでも配置を変更できる。
		require(m_plot_view->isFloating() && m_plot_view->isHidden(), "Plot View starts hidden and floating");
		{
			QMainWindow host;
			auto view = new PlotView(&host);
			host.addDockWidget(Qt::RightDockWidgetArea, view);
			host.show();
			auto keep = view->findChild<QAction*>("plotKeepFloating");
			require(keep && keep->isEnabled() && !keep->isChecked(), "Keep floating is available before plotting");
			keep->trigger();
			require(view->isFloating() && view->allowedAreas() == Qt::NoDockWidgetArea, "Keep floating undocks Plot View");
			keep->trigger();
			require(view->isFloating() && view->allowedAreas() == Qt::AllDockWidgetAreas, "Unlock without docking");

			// 結合アニメーションで一時的に細長くなっても、その寸法を次回のフロートに引き継がない。
			view->resize(560, 370);
			QEventLoop loop;
			QTimer::singleShot(300, &loop, &QEventLoop::quit);
			loop.exec();
			view->resize(240, 600);
			view->setFloating(false);
			require(!view->isFloating(), "Dock Plot View");
			// Workflowの作業フォルダには、入力以外のファイルが増えていないことを後で検査する。
			QTemporaryDir preferences;
			require(preferences.isValid(), "Prepare temporary Plot View settings");
			QSettings settings(preferences.filePath("plot-window.yaml"), YamlSettingsFormat());
			const auto docked_layout = host.saveState(2);
			view->SaveWindowSettings(settings);
			view->setFloating(true);
			require(view->size() == QSize(560, 370), "Restore the last floating size after docking");

			// ドックしたまま終了した場合も、再起動後に切り離した時点で以前の寸法に戻す。
			QMainWindow next;
			auto restored = new PlotView(&next);
			next.addDockWidget(Qt::RightDockWidgetArea, restored);
			restored->hide();
			restored->setFloating(true);
			require(next.restoreState(docked_layout, 2), "Load docked Plot View layout");
			restored->RestoreWindowSettings(settings);
			require(!restored->isFloating(), "Preserve a saved docked layout");
			restored->setFloating(true);
			require(restored->size() == QSize(560, 370), "Recover floating size from settings");
			keep->trigger();
			view->SaveWindowSettings(settings);
			restored->RestoreWindowSettings(settings);
			QMouseEvent double_click(QEvent::NonClientAreaMouseButtonDblClick, QPointF(), QPointF(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
			QApplication::sendEvent(restored, &double_click);
			require(restored->isFloating() && restored->allowedAreas() == Qt::NoDockWidgetArea, "Remember Keep floating");
		}

		// 配布例のExtractをそのまま使い、外部描画の失敗時には既存の実行結果を維持する。
		const auto plot_yaml = QString("\n  - Id: XY\n    Type: Plot\n    Inputs: [Coordinates]\n"
									   "    Settings: {Style: Points, Layer: 0, X: px, Y: py, Title: \"Reader's XY\"}\n");
		auto plot_request = request;
		plot_request["workflow_yaml"] = yaml + plot_yaml;
		QSettings().setValue("Plot/gnuplot", work.filePath("missing-gnuplot.exe"));
		// 同じ文書を読込のみで開く。Gnuplotが見つからなくても入力を参照でき、
		// その後の条件再実行で描画に失敗したときにも、現在のSceneを失わない。
		auto read_only = yaml + plot_yaml;
		read_only.replace("./" + library, work.filePath(library));
		read_only.replace("EditOnRerun: true", "EditOnRerun: false");
		QFile input_workflow(QDir(UserResourceDirectory(ResourceKind::Workflow)).filePath("read-only-plot.yaml"));
		const auto bytes = read_only.toUtf8();
		require(input_workflow.open(QIODevice::WriteOnly) && input_workflow.write(bytes) == bytes.size(), "Prepare mixed workflow");
		input_workflow.close();
		OpenFile(work.filePath("points.xyz"), false, "read-only-plot");
		require(SelectedWorkflow() && !m_collections->currentItem()->childCount() && CurrentDataSources().size() == 1 &&
				m_plot_view->isHidden(),
			"Open without drawing must suppress both Draw and Plot");
		const auto before_plot = DescribeView();
		bool reported = false;
		try
		{
			RerunWorkflow();
		}
		catch (const std::runtime_error& error)
		{
			// 試験時のShowErrorはメッセージボックスの代わりに例外を返す。
			reported = QString::fromUtf8(error.what()).contains("Gnuplot");
		}
		require(reported && DescribeView() == before_plot, "Rerun reports drawing errors without changing the view");
		bool rejected = false;
		try
		{
			RunWorkflowRequest(*this, plot_request);
		}
		catch (const adapt::Exception& error)
		{
			rejected = QString::fromUtf8(error.what()).contains("Gnuplot");
		}
		QSettings().remove("Plot/gnuplot");
		require(rejected && DescribeView() == before_plot, "Missing Gnuplot must not publish partial results");
		if (const auto executable = qEnvironmentVariable("IVE_TEST_GNUPLOT"); !executable.isEmpty())
		{
			QSettings().setValue("Plot/gnuplot", executable);
			RunWorkflowRequest(*this, plot_request);
			const auto mixed = m_collections->currentItem()->parent();
			const auto selected_actor = m_collections->currentItem();
			require(m_collections->columnCount() == 3 && mixed->childCount() == 2 && mixed->isExpanded() &&
					mixed->checkState(2) == Qt::Checked && !m_collections->itemWidget(mixed, 2),
				"Mixed Scene keeps a single visibility column and one child per output");
			const auto xy = mixed->child(1);
			const auto plot = xy->data(0, PlotRole).value<PlotOutput>();
			require(plot && CurrentActorState() && plot->series.front()->source == CurrentActorState()->plan->SharedSource() &&
					plot->series.front()->positions == CurrentActorState()->positions && !plot->image.isNull() &&
					plot->pixels.isValid() && QRectF(plot->image.rect()).contains(plot->pixels),
				"Draw and Plot use the same rows and retain PNG and axis bounds");
			// 同じ列でも、Plotのアイコンは3Dの表示状態を変更しない。
			auto open_xy = qobject_cast<QToolButton*>(m_collections->itemWidget(xy, 2));
			require(open_xy && !open_xy->icon().isNull() && !xy->data(2, Qt::CheckStateRole).isValid() &&
					xy->text(0) == "XY" && xy->text(1) == "3" && m_plot_view->close(),
				"Plot row has a graph icon and count");
			mixed->setCheckState(2, Qt::Unchecked);
			open_xy->click();
			require(!m_plot_view->isHidden() && m_collections->currentItem() == xy && mixed->checkState(2) == Qt::Unchecked &&
					!CurrentActorState() && SelectedWorkflow() && CurrentDataSources().size() == 1 && CurrentDataSources().front() == plot->series.front()->source,
				"Plot selection uses its own Tree and the parent Workflow without a 3D Actor");
			mixed->setCheckState(2, Qt::Checked);

			// 同じScene内では行とタブを対応させ、別の実行の同名Plotとは区別する。
			// 経路を絞る再実行も試すため、この実行では条件の入力ダイアログを省略する。
			plot_request["workflow_yaml"] = yaml.section("  - Id: Spheres", 0, 0).replace("EditOnRerun: true", "EditOnRerun: false") + plot_yaml +
				"  - Id: Line\n    Type: Plot\n    Inputs: [Coordinates]\n    Settings: {Style: Lines, X: px, Y: 'py + pz'}\n";
			const auto reply_plots = RunWorkflowRequest(*this, plot_request);
			auto tabs = m_plot_view->findChild<QTabBar*>("plotTabs");
			const auto summaries = reply_plots["plots"].toArray();
			require(summaries.size() == 2 && summaries[0].toObject()["rows"].toInt() == 3 && summaries[1].toObject()["rows"].toInt() == 3,
				"Run reports both plots and their row counts");
			const auto standalone = m_collections->currentItem();
			require(reply_plots["actors"].toArray().isEmpty() && !CurrentActorState() && SelectedWorkflow() &&
					tabs && tabs->count() == 2 && standalone->childCount() == 2 && !standalone->data(2, Qt::CheckStateRole).isValid(),
				"Plot-only Scene has two output rows and no eye");
			auto open_second = qobject_cast<QToolButton*>(m_collections->itemWidget(standalone->child(1), 2));
			require(open_second && m_plot_view->close(), "Close Plot View");
			open_second->click();
			require(!m_plot_view->isHidden() && tabs->currentIndex() == 1 && m_collections->currentItem() == standalone->child(1),
				"Open the tab of the clicked output");
			tabs->setCurrentIndex(0);
			require(m_collections->currentItem() == standalone->child(0), "Plot selection follows tabs");
			m_collections->setCurrentItem(standalone->child(1));
			require(tabs->currentIndex() == 1, "Selecting a Plot row changes tabs");
			if (!review.isEmpty())
			{
				m_collections->scrollToItem(standalone->child(1));
				QApplication::processEvents();
				m_plot_view->grab().save(QDir(review).filePath("plot-view.png"));
				m_collections->grab().save(QDir(review).filePath("plot-outputs.png"));
			}

			// 再実行したSceneには選択したPlotだけが追加され、元の実行には両方のグラフが残る。
			const auto rerun_target = standalone->child(1);
			RerunWorkflow();
			const auto rerun_plot = m_collections->currentItem();
			require(rerun_plot && rerun_plot->parent() && rerun_plot->parent() != standalone && rerun_plot->data(0, PlotRole).isValid() &&
					rerun_plot->text(0) == rerun_target->text(0) && tabs->count() == 1 && standalone->childCount() == 2,
				"Rerun follows only the selected Plot route");
			m_collections->setCurrentItem(rerun_target);
			// 個別削除で他の出力や実行時の定義を失わない。最後のDrawを削除した後もPlotを開ける。
			RemoveSelected();
			m_collections->setCurrentItem(standalone);
			require(standalone->childCount() == 1 && DescribePlots(standalone).size() == 1 && tabs->count() == 1 &&
					tabs->tabText(0) == standalone->child(0)->text(0) && SelectedWorkflow()->document.nodes.contains("XY"),
				"Removing one Plot keeps its sibling and the original Workflow");
			m_collections->setCurrentItem(selected_actor);
			RemoveSelected();
			require(mixed->childCount() == 1 && mixed->child(0) == xy && !mixed->data(2, Qt::CheckStateRole).isValid() &&
					DescribeActors(mixed).isEmpty() && m_plot_view->close(),
				"Removing the last Actor clears only the Scene eye");
			open_xy->click();
			require(!m_plot_view->isHidden() && tabs->count() == 1 && tabs->tabText(0) == "XY", "Previous run restores its own plot");
			m_collections->setCurrentItem(standalone);
			RemoveSelected();

			// 既存のサンプルから実際にGnuplotを呼び、誤差列の各組合せとヒストグラムで画像まで生成する。
			auto styles = yaml.section("  - Id: Spheres", 0, 0);
			auto add_plot = [&](const QString& name, const QString& settings)
			{
				styles += "  - Id: " + name + "\n    Type: Plot\n    Inputs: [Coordinates]\n    Settings: {" + settings + "}\n";
			};
			add_plot("Counts", "Style: Histogram, X: px, BinCount: 3, BinMin: -2.5, BinMax: 12.5, Color: '#287db8', LineWidth: 2");
			add_plot("Single", "Style: Histogram, X: 'px - px', BinCount: 1, Color: '#287db8'");
			add_plot("Poisson", "Style: Histogram, X: px, BinCount: 3, BinError: Poisson68");
			add_plot("Normal", "Style: Histogram, X: px, BinCount: 4, BinError: Normal95");
			add_plot("Both", "Style: Points, X: px, Y: py, XError: '1', YError: '2', PointType: 5, PointSize: 1.5, Color: '#cc4422'");
			add_plot("Horizontal", "Style: Points, X: px, Y: py, XError: '2'");
			add_plot("Vertical", "Style: LinesPoints, X: px, Y: py, YError: '1'");
			// 固定色・サイズも指定し、可変列が優先されることを描画結果から確認する。
			add_plot("Mapped", "Style: Points, X: px, Y: py, VariableColor: 'px - 5', VariableSize: '1 + px * 0.3', "
							   "Palette: BlueWhiteRed, ColorRange: [-5, 5], ColorLabel: 'Difference', Color: '#00ff00', PointSize: 9");
			add_plot("SizeOnly", "Style: LinesPoints, X: px, Y: py, VariableSize: '1 + px * 0.3', Color: '#2266aa'");
			add_plot("ColorError", "Style: Points, X: px, Y: py, XError: '1', YError: '2', VariableColor: pz, Palette: Heat, ColorBox: false");
			add_plot("GrayScale", "Style: Boxes, X: 'px + py * 2', Y: 'pz + 1', VariableColor: px, Palette: Gray");
			add_plot("Helix", "Style: Lines, X: px, Y: py, VariableColor: 'px - py', Palette: Cubehelix");
			for (const auto& style : { QString("Steps"), QString("FSteps"), QString("HiSteps"), QString("Impulses"), QString("Boxes") })
				add_plot(style, "Style: " + style + ", X: 'px + py * 2', Y: 'pz + 1'");
			// 同じ座標の点を数える図と、欠けたセルを含む格子の値を描く図を区別する。
			add_plot("Density", "Style: Histogram2D, X: px, Y: 'py + pz', BinCount: 2, BinMin: -5, BinMax: 15, "
								"YBinCount: 3, YBinMin: -5, YBinMax: 25, Palette: BlueWhiteRed, ColorRange: [0, 2]");
			add_plot("Field", "Style: Heatmap, X: px, Y: py, Z: 'px - py', Palette: BlueWhiteRed, ColorRange: [-10, 10]");
			// 同じ座標に帯、ベクトル、ラベルを重ねる。入力順にXが0、10、20になる式を使う。
			add_plot("Band", "Style: FilledCurves, X: 'py + 2 * pz', Y: '6 + 0.2 * py', YBelow: '2 + 0.2 * py', "
							 "Color: '#2468bc', FillOpacity: 0.65");
			add_plot("Arrows", "Style: Vectors, X: 'py + 2 * pz', Y: '6 + 0.2 * py', DeltaX: '-2', DeltaY: '3', "
							   "ArrowHead: Head, ArrowFill: Filled, Color: '#cc3311', LineWidth: 4");
			add_plot("Names", R"(Style: Labels, X: 'py + 2 * pz', Y: '6 + 0.2 * py', Label: '"Data point"', LabelOffsetY: -1, Color: '#008000')");
			add_plot("Polygon", "Style: FilledCurves, X: px, Y: py, Closed: true, FillOpacity: 1, Color: '#2468bc'");
			styles += "  - Id: Annotations\n    Type: Canvas\n    Inputs: [Band, Arrows, Names]\n"
					  "    Settings: {XRange: [-4, 24], YRange: [0, 13], Legend: None, Width: 840, Height: 480}\n";
			// 凡例と軸範囲はCanvasで共有し、点と線はそれぞれ別の系列として取り出す。
			add_plot("Samples", "Style: Points, X: px, Y: py, PointSize: 2, Color: '#cc4422', Title: 'Samples'");
			add_plot("Trend", "Style: Lines, X: px, Y: 'px + 1', LineWidth: 2, Color: '#2266aa'");
			styles += "  - Id: Overlay\n    Type: Canvas\n    Inputs: [Trend, Samples]\n"
					  "    Settings: {Title: 'Comparison', XLabel: 'X', YLabel: 'Y', Legend: BottomRight, "
					  "XRange: [-2, 12], YRange: [-2, 14], Width: 800, Height: 600}\n";
			plot_request["workflow_yaml"] = styles;
			const auto rendered = RunWorkflowRequest(*this, plot_request);
			require(rendered["plots"].toArray().size() == 22 && tabs->count() == 22, "Histogram, errors and additional plot styles render");
			auto style_group = m_collections->currentItem();
			for (int i = 0; i < style_group->childCount(); ++i)
			{
				auto child = style_group->child(i);
				const auto image = child->data(0, PlotRole).value<PlotOutput>();
				require(image && !image->image.isNull() && image->pixels.isValid(), "Plot image and axes");
				// 凡例から離れた座標を調べ、後の系列によって先の描画が消えていないことを確かめる。
				auto sample = [&](double x, double y)
				{
					const double u = (x - image->x_min) / (image->x_max - image->x_min);
					const double v = (y - image->y_min) / (image->y_max - image->y_min);
					return image->image.pixelColor(qRound(image->pixels.left() + u * image->pixels.width()),
						qRound(image->pixels.bottom() - v * image->pixels.height()));
				};
				if (child->text(0) == "Overlay")
				{
					require(image->image.size() == QSize(800, 600) && image->x_min == -2. && image->x_max == 12. &&
							image->y_min == -2. && image->y_max == 14.,
						"Canvas uses shared ranges and image size");
					const auto point = sample(0., 10.);
					const auto line = sample(5., 6.);
					require(point.red() > point.blue() + 40 && line.blue() > line.red() + 40, "Both series appear on the same axes");

					tabs->setCurrentIndex(i);
					bool copied = false;
					QTimer::singleShot(0, this, [&]
						{
							auto dialog = QApplication::activeModalWidget();
							auto selector = dialog->findChild<QComboBox*>();
							auto table = dialog->findChild<QTableView*>();
							if (selector && table && selector->currentText() == "Trend")
							{
								selector->setCurrentIndex(1);
								table->selectAll();
								for (auto button : dialog->findChildren<QPushButton*>())
									if (button->text() == "Copy selection")
										button->click();
								const auto rows = QApplication::clipboard()->text().split('\n');
								copied = selector->currentText() == "Samples" && rows.size() == 4 && rows.first() == "x\ty\tbpos" && rows[1].endsWith("[0]");
							}
							dialog->close();
						});
					m_plot_view->findChild<QAction*>("plotData")->trigger();
					require(copied, "Switch Canvas series and copy the selected rows");
				}
				if (child->text(0) == "Counts")
					require(image->x_min <= -2.5 && image->x_max >= 12.5 && image->y_max >= 2., "Both outer bin edges are visible");
				if (child->text(0) == "Single")
				{
					require(image->x_min <= -.5 && image->x_max >= .5 && image->y_max >= 3., "Single bin includes all rows");
					// 軸だけの空画像でも範囲は正しい。ビン内部に指定した青の塗りがあることも確認する。
					const auto color = image->image.pixelColor(image->pixels.center().toPoint());
					require(color.blue() > color.red() + 20, "Single bin is filled");
				}
				if (child->text(0) == "Both")
					require(image->x_min <= -1. && image->x_max >= 11. && image->y_min <= -2. && image->y_max >= 12., "Both error extents");
				if (!review.isEmpty())
					image->image.save(QDir(review).filePath("style-" + child->text(0) + ".png"));
				if (child->text(0) == "Annotations")
				{
					// 帯の下側は塗らない。変位は終点座標と区別し、線分の中央で色を確かめる。
					const auto band = sample(5., 5.);
					const auto outside = sample(5., 1.);
					const auto arrow = sample(9., 9.5);
					require(band.blue() > band.red() + 40 && outside.red() > 200 && arrow.red() > arrow.blue() + 60,
						"Fill between curves and draw signed displacements");
					int letters = 0;
					for (int y = 0; y < image->image.height(); ++y)
						for (int x = 0; x < image->image.width(); ++x)
						{
							const auto color = image->image.pixelColor(x, y);
							if (color.green() > color.red() + 40 && color.green() > color.blue() + 40)
								++letters;
						}
					require(letters > 100, "Labels appear on the Canvas");
				}
				if (child->text(0) == "Polygon")
					require(sample(2., 2.).red() < 100 && sample(8., 8.).red() > 200, "Close polygon in input order");
				if (child->text(0) == "Density" || child->text(0) == "Field")
				{
					const bool density = child->text(0) == "Density";
					const auto red = density ? sample(0., 10.) : sample(10., 0.);
					const auto blue = density ? sample(10., 20.) : sample(0., 10.);
					require(red.red() > red.blue() + 50 && blue.blue() > blue.red() + 50,
						"Map color and orientation agree with the input coordinates");
				}
				if (child->text(0) == "Mapped")
				{
					// カラーバーを除くプロット領域では、赤い大きな1点が青い小さな2点より広い。
					int red = 0, blue = 0;
					const auto area = image->pixels.toAlignedRect().intersected(image->image.rect());
					for (int y = area.top(); y <= area.bottom(); ++y)
						for (int x = area.left(); x <= area.right(); ++x)
						{
							const auto color = image->image.pixelColor(x, y);
							if (color.red() > color.blue() + 60)
								++red;
							if (color.blue() > color.red() + 60)
								++blue;
						}
					require(blue > 0 && red > blue * 2, "Mapped color and size reach the plotted points");
				}
			}
			QSettings().remove("Plot/gnuplot");
		}
		require(QDir(work.path()).entryList(QDir::Files).size() == 2, "Running does not save the Workflow or temporary plots");
		std::cout << "IVE GUI smoke test passed\n";
		return true;
	}
	catch (const adapt::Exception& e)
	{
		std::cerr << e.what() << '\n';
		return false;
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << '\n';
		return false;
	}
}
} // namespace adapt::ive
