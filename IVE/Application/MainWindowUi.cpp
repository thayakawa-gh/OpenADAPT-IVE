#include <IVE/Application/AppInfo.h>
#include <IVE/Application/MainWindow.h>
#include <IVE/Plot/PlotView.h>
#include <IVE/Application/UserDataDialog.h>
#include <IVE/Widgets/ParameterHelp.h>
#include <IVE/Widgets/PropertySpinBox.h>
#include <IVE/Core/ResourcePaths.h>
#include <IVE/Workflow/Workflow.h>
#include <IVE/Application/InteractorStyle.h>
#include <IVE/RawValueView/RawValueTree.h>
#include <Renderer/Core/Renderer.h>
#include <IVE/Widgets/FileDialogs.h>
#include <IVE/Core/Yaml.h>
#include <QAction>
#include <QButtonGroup>
#include <QRadioButton>
#include <QSlider>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QDesktopServices>
#include <QUrl>
#include <Renderer/Actor/Polygon.h>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <vtkRenderer.h>
#include <cmath>
#include <numbers>

namespace adapt::ive
{

namespace
{
void ShowLicenses(QDialog* parent)
{
	// 配布物に含まれる文書を直接表示する。ビルド先と単体のGUI試験では実行ファイルの隣に置く。
	const QDir executable(QCoreApplication::applicationDirPath());
	QDir directory(executable.filePath(app_info::LicenseDirectory));
	if (!directory.exists("Qt.txt"))
		directory = QDir(executable.filePath("licenses"));

	auto dialog = new QDialog(parent);
	dialog->setWindowTitle("Third-party licenses");
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->resize(860, 520);
	auto layout = new QVBoxLayout(dialog);
	auto documents = new QHBoxLayout;
	auto list = new QListWidget;
	list->setObjectName("licenseList");
	auto text = new QPlainTextEdit;
	text->setReadOnly(true);
	text->setObjectName("licenseText");
	documents->addWidget(list, 1);
	documents->addWidget(text, 3);
	layout->addLayout(documents);

	// Qtの利用条件と参照先を先頭にし、MCPなど構成によって異なる文書は同梱時だけ列挙する。
	auto files = directory.entryList({ "*.txt" }, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase);
	for (const auto& file : { "GPL-3.0-only.txt", "LGPL-3.0-only.txt", "Qt.txt" })
	{
		files.removeAll(file);
		files.prepend(file);
	}
	for (const auto& file : files)
		list->addItem(QFileInfo(file).completeBaseName());
	QObject::connect(list, &QListWidget::currentRowChanged, dialog, [directory, files, text](int row)
		{
			if (row < 0)
				return;
			QFile file(directory.filePath(files.at(row)));
			// ライセンス中の山括弧やURLも原文のまま表示し、外部コンテンツは読み込まない。
			if (file.open(QIODevice::ReadOnly | QIODevice::Text))
				text->setPlainText(QString::fromUtf8(file.readAll()));
			else
				text->setPlainText(file.fileName() + "\n" + file.errorString());
		});
	list->setCurrentRow(0);
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
	QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	layout->addWidget(buttons);
	dialog->open();
}
} // namespace

void MainWindow::SetupUi()
{
	// メニューで作成した操作をツールバーと各Viewから直接参照する。
	SetupFileMenu();
	SetupWorkflowMenu();
	SetupActorMenu();
	SetupStageMenu();
	SetupCameraMenu();
	SetupToolsAndHelp();
	SetupToolBar();
	SetupSelectionViews();
	SetupWorkflowView();
	SetupFileView();
	SetupRawValueView();
	SetupPropertyView();
	SetupMouseBindings();
	SetupDefaultLayout();

	// 個人設定のキーは従来の表示名を保つ。
	for (auto action : findChildren<QAction*>())
		action->setProperty("defaultShortcut", action->shortcut().toString(QKeySequence::PortableText));
	if (!QCoreApplication::arguments().contains("--smoke-test"))
	{
		QSettings settings;
		for (auto action : findChildren<QAction*>())
			if (settings.contains("Shortcuts/" + action->text()))
				action->setShortcut(QKeySequence::fromString(settings.value("Shortcuts/" + action->text()).toString(),
					QKeySequence::PortableText));
	}
}

void MainWindow::SetupFileMenu()
{
	auto file = menuBar()->addMenu("&File");
	m_actions.open = new QAction("&Open data…", this);
	m_actions.open->setShortcut(QKeySequence::Open);
	connect(m_actions.open, &QAction::triggered, this,
		[this]
		{
			OpenFiles();
		});
	addAction(m_actions.open);
	m_actions.open_menu = file->addMenu("Open");
	// 同じDLLを使う描画でも、ファイルから開始するWorkflowごとに選べるようにする。
	connect(m_actions.open_menu, &QMenu::aboutToShow, this,
		[this]
		{
			m_actions.open_menu->clear();
			try
			{
				for (const auto& entry : FileWorkflows())
					connect(m_actions.open_menu->addAction(entry.name), &QAction::triggered, this,
						[this, id = entry.id]
						{
							OpenFiles(true, id);
						});
			}
			catch (const adapt::Exception& e)
			{
				ShowError(e.what());
			}
			catch (const std::exception& e)
			{
				ShowError(e.what());
			}
		});
	auto without = file->addAction("Open without drawing…");
	connect(without, &QAction::triggered, this,
		[this]
		{
			OpenFiles(false);
		});
	m_recent = file->addMenu("Recent files");
	// 別のIVEで開いたファイルも、次にFileメニューを表示するときに選べるようにする。
	connect(file, &QMenu::aboutToShow, this, &MainWindow::UpdateRecent);

	auto save_menu = file->addMenu("Save data");
	m_actions.save_extracted = save_menu->addAction("Save extracted data (all pages)…");
	m_actions.save_extracted->setShortcut(QKeySequence::SaveAs);
	connect(m_actions.save_extracted, &QAction::triggered, this,
		[this]
		{
			SaveExtraction(false);
		});
	connect(save_menu->addAction("Save selected data…"), &QAction::triggered, this,
		[this]
		{
			SaveExtraction(true);
		});
	m_actions.save_extracted->setObjectName("saveExtracted");
	m_actions.export_menu = file->addMenu("Export view");
	m_actions.export_scene = m_actions.export_menu->addAction("Export scene…");
	connect(m_actions.export_scene, &QAction::triggered, this, &MainWindow::ExportScene);
	connect(m_actions.export_menu->addAction("Save screenshot…"), &QAction::triggered, this,
		[this]
		{
			auto path = SaveFileDialog(this, "Screenshot", "capture.png", "PNG (*.png)");
			if (!path.isEmpty() && !CaptureView().save(path))
				ShowError("Cannot save screenshot.");
		});
	file->addSeparator();
	auto quit = file->addAction("Exit");
	quit->setShortcut(QKeySequence::Quit);
	connect(quit, &QAction::triggered, this, &QWidget::close);
}

void MainWindow::SetupWorkflowMenu()
{
	auto edit = menuBar()->addMenu("&Workflow");
	m_actions.new_workflow = edit->addAction("New workflow…");
	m_actions.new_workflow->setObjectName("newWorkflow");
	connect(m_actions.new_workflow, &QAction::triggered, this, &MainWindow::NewWorkflow);
	m_actions.workflow = edit->addAction("Edit source workflow…");
	m_actions.workflow->setObjectName("editWorkflow");
	connect(m_actions.workflow, &QAction::triggered, this, &MainWindow::OpenWorkflow);
	m_rerun_workflow = edit->addAction("Rerun with conditions…");
	m_rerun_workflow->setShortcut(QKeySequence("Ctrl+D"));
	connect(m_rerun_workflow, &QAction::triggered, this, &MainWindow::RerunWorkflow);
	edit->addSeparator();
	m_remove = edit->addAction("Remove selected output");
	m_remove->setShortcut(QKeySequence("Ctrl+Shift+Delete"));
	connect(m_remove, &QAction::triggered, this, &MainWindow::RemoveSelected);
}

void MainWindow::SetupActorMenu()
{
	auto actors = menuBar()->addMenu("&Actor");
	m_actions.find = actors->addAction("Find…");
	m_actions.find->setShortcut(QKeySequence::Find);
	connect(m_actions.find, &QAction::triggered, this, &MainWindow::Find);
	m_actions.find->setObjectName("findDrawing");
	auto deselect = actors->addAction("Deselect");
	deselect->setShortcut(QKeySequence(Qt::Key_Escape));
	connect(deselect, &QAction::triggered, this,
		[this]
		{
			ClearPick();
			Refresh();
		});
	actors->addSeparator();
	m_remove_picked = actors->addAction("Remove picked shape from drawing");
	connect(m_remove_picked, &QAction::triggered, this, &MainWindow::RemovePicked);
	m_remove_picked->setShortcut(QKeySequence(Qt::Key_Backspace));
	m_actions.remove_other = actors->addAction("Remove non-selected shapes (current page)");
	m_actions.remove_other->setShortcut(QKeySequence(Qt::Key_Delete));
	connect(m_actions.remove_other, &QAction::triggered, this, &MainWindow::RemoveNonPicked);
	connect(actors->addAction("Restore removed rows"), &QAction::triggered, this,
		[this]
		{
			if (auto actor_state = CurrentActorState())
			{
				auto excluded = actor_state->excluded;
				try
				{
					auto plan = std::make_unique<RenderPlan>(*actor_state->plan);
					plan->UpdateIndex({});
					const auto page = actor_state->plan->Spec().page_layer >= 0 && actor_state->plan->PageCount() > 0
						? plan->PageIndex(actor_state->plan->PagePosition(actor_state->page))
						: 0;
					actor_state->excluded.clear();
					ReplaceActor(*actor_state, std::move(plan), page);
					SelectCurrent();
					Refresh();
				}
				catch (const adapt::Exception& e)
				{
					actor_state->excluded = excluded;
					ShowError(e.what());
				}
				catch (const std::exception& e)
				{
					actor_state->excluded = excluded;
					ShowError(e.what());
				}
			}
		});
	actors->addSeparator();
	m_actions.previous = actors->addAction("Previous");
	m_actions.previous->setObjectName("previousPage");
	m_actions.previous->setShortcuts({ QKeySequence("PgUp"), QKeySequence(",") });
	connect(m_actions.previous, &QAction::triggered, this,
		[this]
		{
			if (m_page->value() > 0)
				m_page->setValue(m_page->value() - 1);
		});
	m_actions.next = actors->addAction("Next");
	m_actions.next->setObjectName("nextPage");
	m_actions.next->setShortcuts({ QKeySequence("PgDown"), QKeySequence(".") });
	connect(m_actions.next, &QAction::triggered, this,
		[this]
		{
			m_page->setValue(m_page->value() + 1);
		});
	m_page_focus = actors->addAction("Focus after page change");
	m_page_focus->setCheckable(true);
	if (!QCoreApplication::arguments().contains("--smoke-test"))
		m_page_focus->setChecked(QSettings().value("Paging/focus", false).toBool());
}

void MainWindow::SetupStageMenu()
{
	auto view = menuBar()->addMenu("&Stage");
	m_actions.anchor = view->addAction("Put anchor…");
	connect(m_actions.anchor, &QAction::triggered, this, &MainWindow::PutAnchor);
	// 旧版のドロップダウンを戻し、切替だけでなくOn/Offを直接指定できるようにする。
	m_actions.lighting_menu = view->addMenu("Lighting");
	m_actions.lighting = m_actions.lighting_menu->addAction("Toggle all lighting");
	m_actions.lighting->setShortcut(QKeySequence("L"));
	connect(m_actions.lighting, &QAction::triggered, this,
		[this]
		{
			m_renderer->InvertLightingAll();
			StoreActorProperties();
			SelectCurrent();
			Refresh();
		});
	for (bool enabled : { true, false })
	{
		auto item = m_actions.lighting_menu->addAction(enabled ? "Lighting on" : "Lighting off");
		connect(item, &QAction::triggered, this, [this, enabled]
			{
				for (const auto& [item, actor_state] : m_actor_states)
					if (auto polygon = dynamic_cast<renderer::Polygon*>(actor_state->actor))
					{
						polygon->SetLighting(enabled);
						auto properties = actor_state->plan->Spec().properties;
						properties["Lighting"] = enabled;
						actor_state->plan->SetProperties(properties);
					}
				SelectCurrent();
				Refresh();
			});
	}
	m_actions.axes_menu = view->addMenu("Axes and scale");
	m_actions.axes = m_actions.axes_menu->addAction("Axes");
	m_actions.axes->setCheckable(true);
	m_actions.axes->setChecked(true);
	m_actions.axes->setShortcut(QKeySequence("A"));
	connect(m_actions.axes, &QAction::toggled, this,
		[this](bool checked)
		{
			m_renderer->SetAxesVisibility(checked);
			Refresh();
		});
	auto sticky = m_actions.axes_menu->addAction("Sticky axes");
	sticky->setCheckable(true);
	sticky->setShortcut(QKeySequence("S"));
	connect(sticky, &QAction::toggled, this,
		[this](bool b)
		{
			m_renderer->SetStickyAxes(b);
			Refresh();
		});
	auto legend = m_actions.axes_menu->addAction("Scale legend");
	legend->setCheckable(true);
	legend->setShortcut(QKeySequence("M"));
	connect(legend, &QAction::toggled, this,
		[this](bool checked)
		{
			m_renderer->SetLegendScaleVisibility(checked);
			Refresh();
		});
	auto opacity_menu = view->addMenu("Opacity");
	for (const auto& [key, amount] : std::initializer_list<std::pair<const char*, float>>{ { "+", .05f }, { "-", -.05f } })
	{
		auto action = opacity_menu->addAction(amount > 0 ? "Increase opacity" : "Decrease opacity");
		action->setShortcut(QKeySequence(key));
		connect(action, &QAction::triggered, this,
			[this, amount]
			{
				m_renderer->IncreaseOpacityAll(amount);
				StoreActorProperties();
				SelectCurrent();
				Refresh();
			});
	}
}

void MainWindow::SetupCameraMenu()
{
	auto camera = menuBar()->addMenu("&Camera");
	m_actions.fit = camera->addAction("Fit all");
	m_actions.fit->setShortcut(QKeySequence("Home"));
	connect(m_actions.fit, &QAction::triggered, this,
		[this]
		{
			m_renderer->ResetCameraView();
			Refresh();
		});
	m_actions.focus = camera->addAction("Focus picked object");
	m_actions.focus->setShortcut(QKeySequence("F"));
	m_actions.focus->setObjectName("focusPicked");
	connect(m_actions.focus, &QAction::triggered, this, [this]
		{
			if (m_picked_actor_state)
				FocusCurrent();
		});
	m_actions.focus_actor = camera->addAction("Focus current actor");
	m_actions.focus_actor->setObjectName("focusActor");
	connect(m_actions.focus_actor, &QAction::triggered, this, &MainWindow::FocusActor);
	m_actions.focus_scene = camera->addAction("Focus current scene");
	m_actions.focus_scene->setObjectName("focusScene");
	connect(m_actions.focus_scene, &QAction::triggered, this, &MainWindow::FocusScene);
	camera->addSeparator();
	m_actions.projection = camera->addAction("Parallel projection");
	m_actions.projection->setCheckable(true);
	m_actions.projection->setChecked(true);
	m_actions.projection->setShortcut(QKeySequence("C"));
	connect(m_actions.projection, &QAction::toggled, this,
		[this](bool checked)
		{
			m_renderer->SetParallelProjection(checked);
			QSettings().setValue("View/parallelProjection", checked);
			Refresh();
		});
	using Operation = void (renderer::InteractorStyle::*)();
	const std::array<Operation, 12> operations{ &renderer::InteractorStyle::UnscaledYZPlaneView,
		&renderer::InteractorStyle::UnscaledZXPlaneView,
		&renderer::InteractorStyle::UnscaledXYPlaneView,
		&renderer::InteractorStyle::YZPlaneView,
		&renderer::InteractorStyle::ZXPlaneView,
		&renderer::InteractorStyle::XYPlaneView,
		&renderer::InteractorStyle::OppSideUnscaledYZPlaneView,
		&renderer::InteractorStyle::OppSideUnscaledZXPlaneView,
		&renderer::InteractorStyle::OppSideUnscaledXYPlaneView,
		&renderer::InteractorStyle::OppSideYZPlaneView,
		&renderer::InteractorStyle::OppSideZXPlaneView,
		&renderer::InteractorStyle::OppSideXYPlaneView };
	const QStringList keys{ "X", "Y", "Z", "Shift+X", "Shift+Y", "Shift+Z",
		"Ctrl+X", "Ctrl+Y", "Ctrl+Z", "Ctrl+Shift+X", "Ctrl+Shift+Y", "Ctrl+Shift+Z" };
	auto directions = camera->addMenu("View direction");
	const QStringList direction_names{ "+X", "+Y", "+Z", "+X (fit)", "+Y (fit)", "+Z (fit)",
		"−X", "−Y", "−Z", "−X (fit)", "−Y (fit)", "−Z (fit)" };
	for (int i = 0; i < 12; ++i)
	{
		auto action = directions->addAction(direction_names[i]);
		action->setShortcut(QKeySequence(keys[i]));
		connect(action, &QAction::triggered, this,
			[this, op = operations[i]]
			{
				(m_style->*op)();
				Refresh();
			});
	}
	camera->addSeparator();
	connect(camera->addAction("Camera properties"), &QAction::triggered, this,
		&MainWindow::CameraProperties);
}

void MainWindow::SetupToolsAndHelp()
{
	auto tools = menuBar()->addMenu("&Tools");
	connect(tools->addAction("Calculate / output selection…"), &QAction::triggered, this, [this]
		{
			Calculate();
		});
	AddCalculationPresets(tools);
	tools->addSeparator();
	m_actions.recording = tools->addAction("Start / stop recording…");
	connect(m_actions.recording, &QAction::triggered, this, &MainWindow::Recording);
	tools->addSeparator();
	auto settings = tools->addMenu("Settings");
	connect(settings->addAction("Background / grid / transparency…"), &QAction::triggered, this, &MainWindow::Appearance);
	connect(settings->addAction("Highlights…"), &QAction::triggered, this, &MainWindow::EditHighlights);
	connect(settings->addAction("Application settings (YAML)…"), &QAction::triggered, this, &MainWindow::EditSettings);
	connect(settings->addAction("Reload settings from YAML"), &QAction::triggered, this, &MainWindow::ReloadSettings);
	connect(settings->addAction("User data location…"), &QAction::triggered, this, [this]
		{
			if (EditUserDataLocation(this))
				QCoreApplication::exit(RestartAfterLocationChange);
		});
	connect(settings->addAction("Keyboard shortcuts…"), &QAction::triggered, this, &MainWindow::ConfigureShortcuts);
	connect(settings->addAction("Mouse bindings…"), &QAction::triggered, this, &MainWindow::ConfigureMouse);
	connect(settings->addAction("Export application settings…"), &QAction::triggered, this,
		[this]
		{
			SettingsFile(true);
		});
	connect(settings->addAction("Import application settings…"), &QAction::triggered, this,
		[this]
		{
			SettingsFile(false);
		});
	m_actions.windows = menuBar()->addMenu("&Window");
	auto help = menuBar()->addMenu("&Help");
	connect(m_actions.windows->addAction("Reset layout"), &QAction::triggered, this, &MainWindow::ResetLayout);
	m_actions.windows->addSeparator();
	connect(help->addAction("Mouse and keyboard controls…"), &QAction::triggered, this,
		[this]
		{
			QMessageBox::information(this, "Controls",
				"Left click: select one object\nCtrl + click: toggle an object in the selection\n"
				"Shift / Alt + click: select related rows at layer 0 / 1\n"
				"Drag: rotate; Shift + drag or middle drag: pan; wheel: zoom\n"
				"Right click: selection actions\n\n"
				"Rerun with conditions: edit a workflow condition and run again\n"
				"Workflow editor: edit the selected workflow\n"
				"Page arrows: change the displayed group\n"
				"Double-click a raw value: open its full text\n\n"
				"Custom key and mouse bindings are available in Tools > Settings.");
		});
	// 未設定のリンクはメニューにもAboutにも出さない。設定済みのローカルWikiも利用できる。
	const auto wiki = QSettings().value("Help/wiki", app_info::WikiUrl).toString().trimmed();
	const auto issues = QSettings().value("Help/issues", app_info::IssuesUrl).toString().trimmed();
	const auto name = QString::fromUtf8(app_info::Name);
	if (!wiki.isEmpty())
		connect(help->addAction(name + " Wiki…"), &QAction::triggered, this, [wiki]
			{
				QDesktopServices::openUrl(QUrl(wiki));
			});
	if (!issues.isEmpty())
		connect(help->addAction("Report issues…"), &QAction::triggered, this, [issues]
			{
				QDesktopServices::openUrl(QUrl(issues));
			});
	help->addSeparator();
	connect(help->addAction("About " + name + "…"), &QAction::triggered, this, [this, name, wiki]
		{
			// 文字入りロゴを見出しとし、標準のAboutで左側に表示されるアイコンとの重複を避ける。
			QDialog dialog(this);
			dialog.setWindowTitle("About " + name);
			auto layout = new QVBoxLayout(&dialog);
			layout->setContentsMargins(24, 20, 24, 16);
			layout->setSpacing(14);
			auto logo = new QLabel;
			logo->setAccessibleName(name);
			logo->setPixmap(QIcon(":/app/adapt-ive-logo-with-text.svg").pixmap(QSize(352, 112), devicePixelRatioF()));
			layout->addWidget(logo, 0, Qt::AlignHCenter);

			// CMakeの正式名称は1行のまま保ち、表示するときだけToolkitの直後で改行する。
			auto title = QString::fromUtf8(app_info::Title).toHtmlEscaped();
			title.replace(" - ", "<br>- ");
			const auto link = wiki.toHtmlEscaped();
			const auto documentation = link.isEmpty() ? QString{} : "<p>Wiki: <a href=\"" + link + "\">" + link + "</a></p>";
			auto details = new QLabel("<b>" + title + "</b><p>Version " +
				QString::fromUtf8(app_info::Version).toHtmlEscaped() + "<br>" +
				QString::fromUtf8(app_info::Copyright).toHtmlEscaped() + "<br>"
				"<b>Licensed under the MIT License</b></p>" + documentation +
				"<p><b>Credits</b><br>Built with OpenADAPT, <a href=\"https://www.qt.io/\">Qt</a> " +
				QString::fromLatin1(qVersion()) + ", <a href=\"https://vtk.org/\">VTK</a>, "
				"<a href=\"https://github.com/paceholder/nodeeditor\">QtNodes</a>, "
				"<a href=\"https://github.com/biojppm/rapidyaml\">rapidyaml</a> and ColorM.</p>");
			details->setAlignment(Qt::AlignCenter);
			details->setTextInteractionFlags(Qt::TextBrowserInteraction);
			details->setOpenExternalLinks(true);
			layout->addWidget(details);

			// 本体のMIT表記と分けてQtの利用条件を示し、一覧からLGPL・GPLの両方を参照できるようにする。
			auto licenses = new QLabel("Qt © The Qt Company Ltd. and other contributors<br>"
				"Qt is used under the GNU LGPLv3.<p><a href=\"licenses\">Third-party licenses</a></p>");
			licenses->setAlignment(Qt::AlignCenter);
			licenses->setTextInteractionFlags(Qt::TextBrowserInteraction);
			connect(licenses, &QLabel::linkActivated, &dialog, [&dialog]
				{
					ShowLicenses(&dialog);
				});
			layout->addWidget(licenses);
			auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok);
			connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
			layout->addWidget(buttons);
			layout->setSizeConstraint(QLayout::SetFixedSize);
			dialog.exec();
		});
}

void MainWindow::SetupToolBar()
{
	auto icon = [](QAction* item, const char* name)
	{
		item->setProperty("actionIcon", name);
		item->setToolTip(item->text().remove('&') +
			(item->shortcut().isEmpty() ? "" : " (" + item->shortcut().toString() + ")"));
	};
	icon(m_actions.new_workflow, "workflow");
	icon(m_page_focus, "auto_focus");
	auto remove_menu = new QMenu("Remove elements", this);
	remove_menu->addActions({ m_remove_picked, m_actions.remove_other });
	icon(m_actions.open, "open");
	icon(m_actions.export_scene, "export");
	icon(m_actions.find, "finder");
	icon(m_rerun_workflow, "filter");
	icon(m_remove, "remove");
	icon(m_actions.save_extracted, "save");
	icon(m_remove_picked, "remove_picked");
	icon(m_actions.previous, "left");
	icon(m_actions.next, "right");
	icon(m_actions.lighting, "lighting");
	icon(m_actions.anchor, "anchor");
	icon(m_actions.axes, "axis");
	icon(m_actions.projection, "perspective");
	icon(m_actions.fit, "fit");
	icon(m_actions.focus, "auto_focus");
	icon(m_actions.recording, "record");
	m_actions.recording->setProperty("recordingAction", true);
	m_actions.recording->setCheckable(true);
	connect(m_actions.recording, &QAction::triggered, this, &MainWindow::UpdateActionIcons);
	m_rerun_workflow->setToolTip("Change exposed processing conditions and add a result using the same input data (Ctrl+D)");
	m_remove->setToolTip("Remove the selected drawing, scene or source");
	m_remove_picked->setToolTip("Remove selected objects from the drawing (Backspace)");
	auto toolbar = addToolBar("Main toolbar");
	toolbar->setObjectName("mainToolbar");
	// 旧版はツールバー全体が24px。アイコンだけを22pxにすると余白込みで大きくなる。
	toolbar->setIconSize(QSize(16, 16));
	toolbar->setFixedHeight(24);
	toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
	auto open_button = new QToolButton(toolbar);
	open_button->setObjectName("openFileWorkflow");
	open_button->setIconSize(toolbar->iconSize());
	open_button->setDefaultAction(m_actions.open);
	open_button->setMenu(m_actions.open_menu);
	open_button->setPopupMode(QToolButton::InstantPopup);
	toolbar->addWidget(open_button);
	// メニューバーの左から右、各メニューの上から下と同じ順序に並べる。
	toolbar->addAction(m_actions.save_extracted);
	auto export_button = new QToolButton(toolbar);
	export_button->setIconSize(toolbar->iconSize());
	export_button->setDefaultAction(m_actions.export_scene);
	export_button->setMenu(m_actions.export_menu);
	export_button->setPopupMode(QToolButton::MenuButtonPopup);
	toolbar->addWidget(export_button);
	toolbar->addSeparator();
	for (auto item : { m_actions.new_workflow, m_rerun_workflow, m_remove })
		toolbar->addAction(item);
	toolbar->addSeparator();
	toolbar->addAction(m_actions.find);
	auto dropdown = [toolbar](QAction* action, QMenu* menu)
	{
		auto button = new QToolButton(toolbar);
		button->setIconSize(toolbar->iconSize());
		button->setDefaultAction(action);
		button->setMenu(menu);
		button->setPopupMode(QToolButton::MenuButtonPopup);
		toolbar->addWidget(button);
	};
	dropdown(m_remove_picked, remove_menu);
	toolbar->addAction(m_actions.previous);
	m_page = new QSpinBox(toolbar);
	m_page->setRange(0, 0);
	m_page->setPrefix("Page ");
	m_page->setButtonSymbols(QAbstractSpinBox::NoButtons);
	m_page->setFixedWidth(100);
	m_page->setObjectName("pageIndex");
	toolbar->addWidget(m_page);
	m_page_count = new QLabel(" / 1 ", toolbar);
	toolbar->addWidget(m_page_count);
	toolbar->addAction(m_actions.next);
	connect(m_page, &QSpinBox::valueChanged, this,
		[this](int page)
		{
			if (!m_updating)
				SetPage(static_cast<size_t>(page));
		});
	toolbar->addAction(m_page_focus);
	toolbar->addSeparator();
	toolbar->addAction(m_actions.anchor);
	dropdown(m_actions.lighting, m_actions.lighting_menu);
	dropdown(m_actions.axes, m_actions.axes_menu);
	toolbar->addSeparator();
	for (auto item : { m_actions.fit, m_actions.projection })
		toolbar->addAction(item);
	toolbar->addSeparator();
	toolbar->addAction(m_actions.recording);
	m_actions.windows->addAction(toolbar->toggleViewAction());
}

void MainWindow::AddDock(const QString& title, const char* name, QWidget* widget, Qt::DockWidgetArea area)
{
	auto dock = new QDockWidget(title, this);
	dock->setObjectName(name);
	dock->setWidget(widget);
	addDockWidget(area, dock);
}

void MainWindow::SetupSelectionViews()
{
	auto selection_dock = new QDockWidget("Selected rows", this);
	selection_dock->setObjectName("selectedRowsDock");
	m_selected_rows = new QTreeWidget(selection_dock);
	m_selected_rows->setHeaderLabels({ "Source", "Branch" });
	auto selected_panel = new QWidget(selection_dock);
	auto selected_layout = new QVBoxLayout(selected_panel);
	auto selected_controls = new QHBoxLayout();
	auto list_limit = new QSpinBox(selected_panel);
	list_limit->setObjectName("selectedRowsLimit");
	list_limit->setRange(0, 1000000);
	list_limit->setValue(QSettings().value("Selection/listLimit", 1000).toInt());
	list_limit->setKeyboardTracking(false);
	list_limit->setToolTip("Display limit only. All selected objects remain available to calculations and exports. Zero hides all rows.");
	selected_controls->addWidget(new QLabel("Display limit", selected_panel));
	selected_controls->addWidget(list_limit);
	selected_layout->addLayout(selected_controls);
	selected_layout->addWidget(m_selected_rows);
	selection_dock->setWidget(selected_panel);
	connect(list_limit, &QSpinBox::valueChanged, this, [this](int limit)
		{
			QSettings().setValue("Selection/listLimit", limit);
			UpdateHighlights();
		});
	addDockWidget(Qt::RightDockWidgetArea, selection_dock);
	auto anchors_dock = new QDockWidget("Anchor View", this);
	anchors_dock->setObjectName("anchorsDock");
	m_anchors = new QTreeWidget(anchors_dock);
	m_anchors->setHeaderLabels({ "Name", "Type", "Focal point", "Visible" });
	m_anchors->setRootIsDecorated(false);
	m_anchors->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
	m_anchors->header()->setStretchLastSection(false);
	m_anchors->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	connect(m_anchors, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column)
		{
			if (column != 3)
				return;
			auto actor_item = reinterpret_cast<QTreeWidgetItem*>(item->data(0, AnchorActorRole).value<quintptr>());
			if (m_actor_states.contains(actor_item))
				actor_item->setCheckState(2, item->checkState(3));
		});
	anchors_dock->setWidget(m_anchors);
	addDockWidget(Qt::LeftDockWidgetArea, anchors_dock);
	connect(m_anchors, &QTreeWidget::itemClicked, this,
		[this](QTreeWidgetItem* item, int)
		{
			auto source = reinterpret_cast<QTreeWidgetItem*>(item->data(0, Qt::UserRole).value<quintptr>());
			if (m_sources.contains(source))
				m_collections->setCurrentItem(reinterpret_cast<QTreeWidgetItem*>(item->data(0, AnchorActorRole).value<quintptr>()));
		});
	connect(m_anchors, &QTreeWidget::itemDoubleClicked, this,
		[this](QTreeWidgetItem*, int)
		{
			FocusCurrent();
		});
	m_anchors->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(m_anchors, &QTreeWidget::customContextMenuRequested, this,
		[this](const QPoint& point)
		{
			auto item = m_anchors->itemAt(point);
			if (!item)
				return;
			auto source = reinterpret_cast<QTreeWidgetItem*>(item->data(0, Qt::UserRole).value<quintptr>());
			if (!m_sources.contains(source))
				return;
			m_collections->setCurrentItem(reinterpret_cast<QTreeWidgetItem*>(item->data(0, AnchorActorRole).value<quintptr>()));
			QMenu menu(this);
			connect(menu.addAction("Focus"), &QAction::triggered, this, &MainWindow::FocusCurrent);
			connect(menu.addAction("Remove anchor collection"), &QAction::triggered, this,
				[this, source]
				{
					m_collections->setCurrentItem(source);
					RemoveSelected();
				});
			menu.exec(m_anchors->viewport()->mapToGlobal(point));
		});
	connect(m_selected_rows, &QTreeWidget::itemClicked, this,
		[this](QTreeWidgetItem* item, int)
		{
			const auto index = item->data(0, Qt::UserRole).toULongLong();
			if (index >= m_selected.size())
				return;
			const auto& s = m_selected[size_t(index)];
			UpdateRawSelection();
			auto raw_index = m_raw_model->IndexForPosition(&s.actor_state->plan->Source(), s.position);
			m_raw->setCurrentIndex(raw_index);
			m_raw->scrollTo(raw_index);
			m_selection->setText(s.actor_state->plan->Source().name + " " + PositionText(s.position));
		});
	auto console_dock = new QDockWidget("Output", this);
	console_dock->setObjectName("consoleDock");
	m_console = new QPlainTextEdit(console_dock);
	m_console->setReadOnly(true);
	m_console->setMaximumBlockCount(10000);
	console_dock->setWidget(m_console);
	addDockWidget(Qt::BottomDockWidgetArea, console_dock);
}

void MainWindow::SetupWorkflowView()
{
	m_collections = new QTreeWidget(this);
	m_collections->setHeaderLabels({ "Workflow output", "Rows", "Visible" });
	m_collections->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	m_collections->setMinimumWidth(230);
	m_collections->header()->setStretchLastSection(false);
	m_collections->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_collections->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	m_collections->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(m_collections, &QTreeWidget::currentItemChanged, this,
		[this]
		{
			if (!m_updating)
				SelectCurrent();
		});
	connect(m_collections, &QTreeWidget::itemChanged, this,
		[this](QTreeWidgetItem*, int column)
		{
			if (!m_updating)
			{
				if (column == 0)
					UpdateCollectionItems();
				UpdateVisibility();
			}
		});
	connect(m_collections, &QTreeWidget::itemDoubleClicked, this,
		[this](QTreeWidgetItem*, int column)
		{
			if (column == 2)
				return;
			if (CurrentActorState() && !m_actor_states.contains(m_collections->currentItem()))
				FocusScene();
			else if (SelectedWorkflow())
				OpenWorkflow();
		});
	connect(m_collections, &QTreeWidget::customContextMenuRequested, this,
		[this](const QPoint& point)
		{
			if (auto item = m_collections->itemAt(point))
				m_collections->setCurrentItem(item);
			QMenu menu(this);
			menu.addAction(m_rerun_workflow);
			menu.addAction(m_actions.save_extracted);
			menu.addSeparator();
			menu.addActions({ m_actions.focus_actor, m_actions.focus_scene, m_actions.find, m_actions.previous, m_actions.next });
			menu.addSeparator();
			menu.addAction(m_remove);
			menu.exec(m_collections->viewport()->mapToGlobal(point));
		});
	auto workflow_panel = new QWidget;
	auto workflow_layout = new QVBoxLayout(workflow_panel);
	workflow_layout->setContentsMargins(0, 0, 0, 0);
	auto graph_buttons = new QHBoxLayout;
	// メニューでは正式名、View内では文脈に合わせた短いラベルを同じActionから表示する。
	m_actions.new_workflow->setIconText("New…");
	m_rerun_workflow->setIconText("Rerun…");
	m_actions.workflow->setIconText("Edit…");
	auto new_graph = new QToolButton;
	new_graph->setObjectName("newWorkflowButton");
	new_graph->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	new_graph->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	new_graph->setDefaultAction(m_actions.new_workflow);
	graph_buttons->addWidget(new_graph, 1);
	auto rerun_graph = new QToolButton;
	rerun_graph->setObjectName("rerunWorkflowButton");
	rerun_graph->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	rerun_graph->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	rerun_graph->setDefaultAction(m_rerun_workflow);
	graph_buttons->addWidget(rerun_graph, 1);
	auto open_graph = new QToolButton;
	open_graph->setObjectName("editWorkflowButton");
	open_graph->setToolButtonStyle(Qt::ToolButtonTextOnly);
	open_graph->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	open_graph->setDefaultAction(m_actions.workflow);
	graph_buttons->addWidget(open_graph, 1);
	// 三つの操作を同じ幅に揃え、選択に伴う有効・無効も各Actionに追従させる。
	const auto graph_button_width = std::max({ new_graph->sizeHint().width(), rerun_graph->sizeHint().width(), open_graph->sizeHint().width() });
	for (auto button : { new_graph, rerun_graph, open_graph })
		button->setMinimumWidth(graph_button_width);
	workflow_layout->addLayout(graph_buttons);
	workflow_layout->addWidget(m_collections, 1);
	AddDock("Workflow View", "collectionsDock", workflow_panel, Qt::LeftDockWidgetArea);
}

void MainWindow::SetupFileView()
{
	auto collections = findChild<QDockWidget*>("collectionsDock");
	auto files = new QDockWidget("File View", this);
	files->setObjectName("filesDock");
	m_files = new QTableWidget(files);
	m_files->setObjectName("loadedFiles");
	m_files->setColumnCount(4);
	m_files->setHorizontalHeaderLabels({ "Name", "Path / reader input", "Nodes", "Rows (layer 0)" });
	m_files->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_files->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_files->setSelectionMode(QAbstractItemView::SingleSelection);
	m_files->setAlternatingRowColors(true);
	m_files->setWordWrap(false);
	m_files->verticalHeader()->hide();
	m_files->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
	m_files->setColumnWidth(0, 150);
	m_files->setColumnWidth(1, 340);
	m_files->setSortingEnabled(true);
	files->setWidget(m_files);
	addDockWidget(Qt::LeftDockWidgetArea, files);
	// 一覧の行から、その入力を保持しているWorkflow ViewのSourceへ移動できる。
	connect(m_files, &QTableWidget::cellDoubleClicked, this, [this, collections](int row, int)
		{
			const auto source = m_files->item(row, 0)->data(Qt::UserRole).value<quintptr>();
			for (const auto& [item, inputs] : m_sources)
				for (const auto& input : inputs)
					if (reinterpret_cast<quintptr>(input.get()) == source)
					{
						m_collections->setCurrentItem(item);
						collections->raise();
						return;
					}
		});
}

void MainWindow::SetupRawValueView()
{
	auto raw_panel = new QWidget(this);
	auto raw_layout = new QVBoxLayout(raw_panel);
	m_selection = new QLabel("No selection", raw_panel);
	raw_layout->addWidget(m_selection);
	m_raw_source = new QComboBox(raw_panel);
	m_raw_source->setObjectName("rawValueSource");
	m_raw_source->setAccessibleName("Displayed tree");
	m_raw_source->setToolTip("Choose an input Tree or an intermediate Extract. Only the selected Tree is displayed.");
	m_raw_source->setEnabled(false);
	raw_layout->addWidget(m_raw_source);
	connect(m_raw_source, &QComboBox::currentIndexChanged, this, &MainWindow::ShowRawSource);
	m_raw = new QTreeView(raw_panel);
	m_raw->setMinimumWidth(330);
	m_raw->setUniformRowHeights(true);
	m_raw->setAlternatingRowColors(true);
	m_raw_model = new RawValueTreeModel(m_raw);
	m_raw->setModel(m_raw_model);
	m_raw->header()->setSectionResizeMode(QHeaderView::Interactive);
	m_raw->setColumnWidth(0, 140);
	m_raw->setColumnWidth(1, 70);
	raw_layout->addWidget(m_raw);
	AddDock("Raw Value View", "rawValuesDock", raw_panel, Qt::RightDockWidgetArea);
	// 文字列の大きさではなく列幅を基準に表示する。全文は別ダイアログへ逃がす。
	m_raw->setObjectName("rawValueTree");
	m_raw->setWordWrap(false);
	m_raw->setTextElideMode(Qt::ElideRight);
	m_raw->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
	m_selection->setWordWrap(false);
	m_selection->setTextFormat(Qt::PlainText);
	m_selection->setMaximumHeight(m_selection->fontMetrics().height() * 2 + 8);
	m_selection->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	connect(m_raw, &QTreeView::doubleClicked, this, &MainWindow::ShowRawValue);
	auto copy = new QShortcut(QKeySequence::Copy, m_raw);
	copy->setContext(Qt::WidgetWithChildrenShortcut);
	connect(copy, &QShortcut::activated, this,
		[this]
		{
			auto index = m_raw->currentIndex().siblingAtColumn(2);
			if (index.isValid())
				QApplication::clipboard()->setText(index.data(RawValueTreeModel::FullValueRole).toString());
		});
}

void MainWindow::SetupPropertyView()
{
	auto properties = new QWidget(this);
	auto form = new QFormLayout(properties);
	form->setSizeConstraint(QLayout::SetMinAndMaxSize);
	form->setFormAlignment(Qt::AlignTop);
	form->setRowWrapPolicy(QFormLayout::WrapLongRows);
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	m_opacity = new QDoubleSpinBox(properties);
	m_opacity->setRange(0, 1);
	m_opacity->setSingleStep(0.05);
	m_opacity->setKeyboardTracking(false);
	auto opacity_row = new QWidget(properties);
	auto opacity_layout = new QHBoxLayout(opacity_row);
	opacity_layout->setContentsMargins(0, 0, 0, 0);
	auto opacity_slider = new QSlider(Qt::Horizontal, opacity_row);
	opacity_slider->setRange(0, 100);
	opacity_slider->setObjectName("opacitySlider");
	opacity_layout->addWidget(opacity_slider);
	opacity_layout->addWidget(m_opacity);
	form->addRow("Opacity", opacity_row);
	connect(opacity_slider, &QSlider::valueChanged, this, [this](int value)
		{
			m_opacity->setValue(value / 100.);
		});
	connect(m_opacity, &QDoubleSpinBox::valueChanged, opacity_slider, [opacity_slider](double value)
		{
			QSignalBlocker blocker(opacity_slider);
			opacity_slider->setValue(qRound(value * 100));
		});
	m_lighting = new QCheckBox(properties);
	form->addRow("Lighting", m_lighting);
	m_representation = new QComboBox(properties);
	m_representation->addItems({ "Points", "Wireframe", "Surface" });
	m_representation->hide();
	auto representations = new QWidget(properties);
	auto representation_layout = new QHBoxLayout(representations);
	representation_layout->setContentsMargins(0, 0, 0, 0);
	auto representation_group = new QButtonGroup(representations);
	representation_group->setObjectName("representationButtons");
	for (int i = 0; i < m_representation->count(); ++i)
	{
		auto button = new QRadioButton(m_representation->itemText(i), representations);
		representation_group->addButton(button, i);
		representation_layout->addWidget(button);
	}
	connect(representation_group, &QButtonGroup::idClicked, m_representation, &QComboBox::setCurrentIndex);
	connect(m_representation, &QComboBox::currentIndexChanged, representations, [representation_group](int index)
		{
			if (index < 0)
			{
				representation_group->setExclusive(false);
				for (auto button : representation_group->buttons())
					button->setChecked(false);
				representation_group->setExclusive(true);
			}
			if (auto button = representation_group->button(index))
				button->setChecked(true);
		});
	form->addRow(representations);
	m_line_width = new QDoubleSpinBox(properties);
	m_line_width->setRange(0.1, 100);
	m_line_width->setSingleStep(0.5);
	m_line_width->setKeyboardTracking(false);
	form->addRow("Line width", m_line_width);
	m_property_group = new QCheckBox("Apply to scene's actors", properties);
	m_property_group->setToolTip("Apply common polygon properties to the actors in the current scene.");
	form->insertRow(0, m_property_group);
	m_property_details = new QWidget(properties);
	m_property_details->setObjectName("drawingProperties");
	auto details_layout = new QVBoxLayout(m_property_details);
	details_layout->setContentsMargins(0, 0, 0, 0);
	form->addRow(m_property_details);
	auto scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidget(properties);
	AddDock("Polygon Property", "propertiesDock", scroll, Qt::LeftDockWidgetArea);
	connect(m_opacity, &QDoubleSpinBox::valueChanged, this,
		[this](double value)
		{
			ApplyDrawingProperty("Opacity", value);
		});
	connect(m_lighting, &QCheckBox::checkStateChanged, this, [this](Qt::CheckState state)
		{
			if (state != Qt::PartiallyChecked)
				ApplyDrawingProperty("Lighting", state == Qt::Checked);
		});
	connect(m_representation, &QComboBox::currentIndexChanged, this,
		[this](int value)
		{
			if (value >= 0)
				ApplyDrawingProperty("Representation", value);
		});
	connect(m_line_width, &QDoubleSpinBox::valueChanged, this,
		[this](double value)
		{
			ApplyDrawingProperty("LineWidth", value);
		});
	for (const auto& [spin, key] : std::initializer_list<std::pair<QDoubleSpinBox*, QString>>{ { m_opacity, "Opacity" }, { m_line_width, "LineWidth" } })
	{
		connect(spin, &QDoubleSpinBox::valueChanged, spin, [spin]
			{
				spin->setProperty("mixed", false);
			});
		connect(spin, &QDoubleSpinBox::editingFinished, this, [this, spin, key]
			{
				if (spin->property("mixed").toBool() && !spin->text().isEmpty())
				{
					spin->setProperty("mixed", false);
					ApplyDrawingProperty(key, spin->value());
				}
			});
	}
	connect(m_property_group, &QCheckBox::toggled, this, [this]
		{
			if (!m_updating)
			{
				m_updating = true;
				UpdateDrawingProperties();
				UpdateMixedProperties();
				m_updating = false;
			}
		});
	m_opacity->setToolTip(ParameterHelp("Opacity"));
	m_lighting->setToolTip(ParameterHelp("Lighting"));
	m_representation->setToolTip(ParameterHelp("Representation"));
	m_line_width->setToolTip(ParameterHelp("LineWidth"));
	m_property_group->setToolTip("Apply property changes to all compatible actors in the selected Scene.");
}

void MainWindow::SetupMouseBindings()
{
	for (int mask = 0; mask < 8; ++mask)
	{
		std::string button;
		if (mask & 1)
			button += "Ctrl+";
		if (mask & 2)
			button += "Shift+";
		if (mask & 4)
			button += "Alt+";
		button += "LeftButton";
		m_style->SetMouseButton(button,
			[this, mask]
			{
				auto [actor, id] = m_style->PickObject();
				const int relation = (mask & 6) == 6 ? 2 : (mask & 4) ? 1
					: (mask & 2)									  ? 0
																	  : -1;
				try
				{
					Pick(actor, id, bool(mask & 1), relation);
				}
				catch (const adapt::Exception& e)
				{
					ShowError(e.what());
				}
				catch (const std::exception& e)
				{
					ShowError(e.what());
				}
			});
	}
	m_style->SetMouseButton(
		"RightButton",
		[this]
		{
			QMenu menu(this);
			PopulateDrawingContextMenu(&menu);
			menu.exec(QCursor::pos());
		});
	if (!QCoreApplication::arguments().contains("--smoke-test"))
	{
		try
		{
			const auto bindings = QSettings().value("Mouse/bindings").toByteArray();
			if (!bindings.isEmpty())
				ApplyMouseBindings(ReadYaml(bindings));
		}
		catch (const adapt::Exception& e)
		{
			m_console->appendPlainText(e.what());
		}
		catch (const std::exception& e)
		{
			m_console->appendPlainText(e.what());
		}
	}
}

void MainWindow::SetupDefaultLayout()
{
	auto collections = findChild<QDockWidget*>("collectionsDock");
	auto anchors = findChild<QDockWidget*>("anchorsDock");
	auto properties = findChild<QDockWidget*>("propertiesDock");
	auto raw = findChild<QDockWidget*>("rawValuesDock");
	auto selected = findChild<QDockWidget*>("selectedRowsDock");
	auto output = findChild<QDockWidget*>("consoleDock");
	auto files = findChild<QDockWidget*>("filesDock");
	// 3D表示と並べて閲覧できるようにする。最初のPlot実行までは表示領域を消費しない。
	m_plot_view = new PlotView(this);
	connect(m_plot_view, &PlotView::PlotSelected, this, [this](const QString& node)
		{
			// Plot行の選択中だけタブに追従する。3D操作中のActorや選択点はタブ切替で解除しない。
			const auto item = m_collections->currentItem();
			if (!item || !item->data(0, PlotRole).isValid())
				return;
			const auto group = item->parent();
			for (int i = 0; i < group->childCount(); ++i)
			{
				auto child = group->child(i);
				if (child->data(0, PlotRole).isValid() && child->data(0, OutputNodeRole).toString() == node)
				{
					m_collections->setCurrentItem(child);
					break;
				}
			}
		});
	addDockWidget(Qt::RightDockWidgetArea, m_plot_view);
	tabifyDockWidget(raw, m_plot_view);
	// 初期配置ではPlotを独立したウィンドウで開く。保存済みの配置はこの後で復元する。
	m_plot_view->hide();
	m_plot_view->setFloating(true);
	setCorner(Qt::TopLeftCorner, Qt::LeftDockWidgetArea);
	setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
	setCorner(Qt::TopRightCorner, Qt::RightDockWidgetArea);
	setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
	// 最初に分割する。タブ化済みのドックをsplitすると、Qtは分割先も同じタブへ追加する。
	splitDockWidget(collections, properties, Qt::Vertical);
	tabifyDockWidget(collections, anchors);
	tabifyDockWidget(collections, files);
	collections->raise();
	tabifyDockWidget(properties, selected);
	properties->raise();
	raw->raise();
	SetupCameraDock();
	auto camera_dock = findChild<QDockWidget*>("cameraDock");
	// ドックの生成順ではなく、画面上の配置順で一覧を表示する。
	m_actions.windows->addSeparator();
	for (auto dock : { collections, anchors, files, properties, selected, raw, static_cast<QDockWidget*>(m_plot_view), camera_dock, output })
	{
		// Viewの外周はWorkflow Viewと同じ余白にする。フォーム内の項目間隔は維持する。
		auto content = dock->widget();
		if (auto scroll = qobject_cast<QScrollArea*>(content))
			content = scroll->widget();
		if (content->layout())
			content->layout()->setContentsMargins(collections->widget()->layout()->contentsMargins());
		m_actions.windows->addAction(dock->toggleViewAction());
	}
	splitDockWidget(camera_dock, output, Qt::Horizontal);
	camera_dock->raise();
	output->show();
	resizeDocks({ collections, raw }, { 260, 340 }, Qt::Horizontal);
	resizeDocks({ collections, properties }, { 340, 340 }, Qt::Vertical);
	resizeDocks({ camera_dock }, { 220 }, Qt::Vertical);
	for (auto tree : { m_collections, m_anchors, m_selected_rows })
	{
		tree->setUniformRowHeights(true);
		tree->setAlternatingRowColors(true);
		tree->setWordWrap(false);
	}
	UpdateActionIcons();
	m_default_layout = saveState(2);
}

void MainWindow::UpdateActionIcons()
{
	// OSの配色が変わっても視認性を保つため、ウィンドウの明るさに合わせてアイコンを切り替える。
	const bool dark = palette().color(QPalette::Window).lightness() < 128;
	// 両Viewの表示切替を同じ目のアイコンにする。チェック状態と操作はQtへ任せる。
	for (auto tree : { m_collections, m_anchors })
	{
		if (!tree)
			continue;
		const auto path = dark ? QString(":/icons-dark/%1.svg") : QString(":/icons/%1.svg");
		tree->setStyleSheet(QString(
			"QTreeWidget::indicator { width: 16px; height: 16px; }"
			"QTreeWidget::indicator:checked { image: url(%1); }"
			"QTreeWidget::indicator:unchecked { image: url(%2); }")
				.arg(path.arg("visible"), path.arg("invisible")));
		// テキスト見出しや最終列のStretchによる空白を作らず、16pxのアイコンと左右余白だけにする。
		const int column = tree == m_collections ? 2 : 3;
		tree->headerItem()->setText(column, {});
		tree->headerItem()->setIcon(column, QIcon(path.arg("visible")));
		tree->headerItem()->setToolTip(column, "Visible");
		tree->header()->setMinimumSectionSize(24);
		tree->header()->setSectionResizeMode(column, QHeaderView::Fixed);
		tree->setColumnWidth(column, 24);
		if (tree == m_collections)
		{
			const QIcon plot(path.arg("show_plot"));
			tree->headerItem()->setToolTip(2, "Toggle 3D visibility or show a plot");
			for (auto button : tree->findChildren<QToolButton*>("showPlot"))
				button->setIcon(plot);
		}
	}
	for (auto action : findChildren<QAction*>())
	{
		auto name = action->property("actionIcon").toString();
		if (name.isEmpty())
			continue;
		if (action->property("recordingAction").toBool())
		{
			name = m_recording ? "now_on_recording" : "record";
			action->setChecked(m_recording);
		}
		action->setIcon(QIcon(QString(dark ? ":/icons-dark/%1.svg" : ":/icons/%1.svg").arg(name)));
	}
}

void MainWindow::changeEvent(QEvent* event)
{
	QMainWindow::changeEvent(event);
	if (event->type() == QEvent::PaletteChange)
		UpdateActionIcons();
}

void MainWindow::ResetLayout()
{
	restoreState(m_default_layout, 2);
	m_plot_view->RestoreFloatingSize();
	statusBar()->showMessage("Restored the default layout", 3000);
}

void MainWindow::ShowRawValue(const QModelIndex& index)
{
	if (!index.isValid())
		return;
	const auto value = index.siblingAtColumn(2).data(RawValueTreeModel::FullValueRole).toString();
	QDialog dialog(this);
	dialog.setWindowTitle(index.siblingAtColumn(0).data().toString());
	dialog.resize(760, 460);
	auto layout = new QVBoxLayout(&dialog);
	auto text = new QPlainTextEdit(&dialog);
	text->setObjectName("rawValueFullText");
	text->setReadOnly(true);
	text->setLineWrapMode(QPlainTextEdit::NoWrap);
	text->setPlainText(value);
	layout->addWidget(text);
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
	auto copy = buttons->addButton("Copy full value", QDialogButtonBox::ActionRole);
	connect(copy, &QPushButton::clicked, &dialog,
		[value]
		{
			QApplication::clipboard()->setText(value);
		});
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
	dialog.exec();
}

} // namespace adapt::ive
