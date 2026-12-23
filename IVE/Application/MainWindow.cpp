#include <IVE/Application/AppInfo.h>
#include <Renderer/Actor/Volume.h>
#include <IVE/Application/MainWindow.h>
#include <IVE/Plot/PlotView.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Editor/WorkflowParameters.h>
#include <IVE/Application/VideoRecorder.h>
#include <IVE/Core/FileReaders.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Application/InteractorStyle.h>
#include <IVE/RawValueView/RawValueTree.h>
#include <Renderer/Core/Renderer.h>
#include <Renderer/Actor/Polygon.h>
#include <Renderer/Actor/Glyph3D.h>
#include <Renderer/Interactor/Silhouette.h>
#include <QVTKOpenGLNativeWidget.h>
#include <QVTKInteractor.h>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <IVE/Widgets/FileDialogs.h>
#include <QFileInfo>
#include <QInputDialog>
#include <QImage>
#include <QLabel>
#include <QPlainTextEdit>
#include <QFile>
#include <QLineEdit>
#include <QLockFile>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QProgressBar>
#include <QTimer>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QTreeView>
#include <QTreeWidget>
#include <QTabWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <vtkCamera.h>
#include <OpenADAPT/Parser.h>
#include <limits>
#include <future>
#include <atomic>
namespace adapt::ive
{

namespace
{
QString ChooseFileWorkflow(QWidget* parent, const QList<FileWorkflow>& workflows)
{
	if (workflows.isEmpty())
		throw InvalidArg("No file workflows found in the workflows directory.");
	QStringList names;
	for (const auto& workflow : workflows)
		names << workflow.name;
	bool accepted = false;
	auto choice = QInputDialog::getItem(parent, "Open data", "Workflow", names, 0, false, &accepted);
	return accepted ? workflows.at(names.indexOf(choice)).id : QString{};
}
} // namespace
MainWindow::MainWindow(QWidget* parent)
	: QMainWindow(parent), m_renderer(std::make_unique<renderer::Renderer>())
{
	setWindowTitle(QString::fromUtf8(app_info::Name) + " " + app_info::Version);
	resize(1280, 800);
	m_view = new QVTKOpenGLNativeWidget(this);
	setCentralWidget(m_view);
	auto window = vtkGenericOpenGLRenderWindow::New();
	// 透明描画ではMSAAを使えないため、最終画像にFXAAを適用する。
	window->SetMultiSamples(0);
	m_renderer->GetRenderer()->UseFXAAOn();
	auto interactor = QVTKInteractor::New();
	m_renderer->SetRenderWindowInteractor(interactor);
	m_renderer->SetRenderWindow(window);
	// 初回のリサイズ・描画より先にInteractorを初期化し、VTKの表示用フレームバッファを確保する。
	interactor->Initialize();
	m_view->setRenderWindow(window);
	m_style = InteractorStyle::New();
	m_style->ClearShortcutKey();
	m_renderer->SetInteractorStyle(m_style);
	m_style->on_pick = [this](const auto* actor, vtkIdType id)
	{
		Pick(actor, id);
	};
	m_renderer->SetBackground(0, 0, 0);
	m_renderer->SetBackground2(0, 0, 0);
	m_renderer->SetParallelProjection(true);
	m_renderer->SetAxesVisibility(true);
	m_renderer->SetLegendScaleVisibility(false);
	if (!QCoreApplication::arguments().contains("--smoke-test"))
	{
		QSettings settings;
		auto colors = settings.value("View/background").toStringList();
		if (colors.size() == 2)
		{
			QColor a(colors[0]), b(colors[1]);
			m_renderer->SetBackground(a.redF(), a.greenF(), a.blueF());
			m_renderer->SetBackground2(b.redF(), b.greenF(), b.blueF());
		}
		m_renderer->EnableDepthPeeling(settings.value("View/depthPeeling", true).toBool());
		m_renderer->SetMaxPeels(settings.value("View/maxPeels", 100).toInt());
		m_renderer->SetOcclusionRatio(settings.value("View/occlusionRatio", .1).toDouble());
		const bool grid = settings.value("View/grid", false).toBool();
		m_renderer->SetDrawXGridlines(grid);
		m_renderer->SetDrawYGridlines(grid);
		m_renderer->SetDrawZGridlines(grid);
	}
	SetupUi();
	if (!QCoreApplication::arguments().contains("--smoke-test"))
	{
		QSettings settings;
		for (auto action : findChildren<QAction*>())
			if (!action->shortcut().isEmpty() && !settings.contains("Shortcuts/" + action->text()))
				settings.setValue("Shortcuts/" + action->text(), action->shortcut().toString(QKeySequence::PortableText));
		ApplyEnvironment();
	}
	if (!QCoreApplication::arguments().contains("--smoke-test"))
	{
		QSettings settings;
		restoreGeometry(settings.value("Window/geometry").toByteArray());
		// 以前の細分化されたドック配置は読み戻さず、新しい配置を別キーで保存する。
		restoreState(settings.value("Window/layoutV2").toByteArray(), 2);
		m_plot_view->RestoreWindowSettings(settings);
		if (!settings.value("Window/filesWithWorkflow", false).toBool())
		{
			auto collections = findChild<QDockWidget*>("collectionsDock");
			tabifyDockWidget(collections, findChild<QDockWidget*>("filesDock"));
			collections->raise();
			settings.setValue("Window/filesWithWorkflow", true);
		}
		if (!settings.value("Window/legacyCameraOutput", false).toBool())
		{
			splitDockWidget(findChild<QDockWidget*>("cameraDock"), findChild<QDockWidget*>("consoleDock"), Qt::Horizontal);
			settings.setValue("Window/legacyCameraOutput", true);
		}
		if (!settings.value("Window/selectedRowsWithProperties", false).toBool())
		{
			auto properties = findChild<QDockWidget*>("propertiesDock");
			tabifyDockWidget(properties, findChild<QDockWidget*>("selectedRowsDock"));
			properties->raise();
			settings.setValue("Window/selectedRowsWithProperties", true);
		}
	}
	UpdateRecent();
	SelectCurrent();
	statusBar()->showMessage(
		"Open data. Left-click to select; Ctrl toggles selection; Shift/Alt selects related rows. Right-click for actions.");
}
MainWindow::~MainWindow()
{
	m_style->on_pick = {};
	ClearPick();
	m_renderer->RemoveAllPagedActors();
	m_renderer->RemoveAllActors();
	m_actor_states.clear();
	m_sources.clear();
	m_view->setRenderWindow(static_cast<vtkGenericOpenGLRenderWindow*>(nullptr));
	m_renderer.reset();
}

void MainWindow::Refresh()
{
	m_renderer->Refresh();
}

void MainWindow::InitializeRendering()
{
	m_renderer->Render(false);
}

void MainWindow::ShowError(const char* message)
{
	statusBar()->showMessage(QString::fromUtf8(message));
	if (m_console)
		m_console->appendPlainText(QString::fromUtf8(message));
	if (m_test_mode)
		throw std::runtime_error(message);
	QMessageBox::warning(this, app_info::Name, QString::fromUtf8(message));
}

QTreeWidgetItem* MainWindow::CurrentSourceItem() const
{
	auto item = m_collections->currentItem();
	return SourceItem(item);
}
MainWindow::ActorState* MainWindow::CurrentActorState() const
{
	auto item = m_collections->currentItem();
	if (!item || m_sources.contains(item))
		return nullptr;
	if (auto found = m_actor_states.find(item); found != m_actor_states.end())
		return found->second.get();
	// Sceneの代表は3D Actorだけから選ぶ。Plot行とPlotだけのSceneでは3D操作を無効にする。
	ActorState* selected = nullptr;
	for (int i = 0; i < item->childCount(); ++i)
	{
		auto found = m_actor_states.find(item->child(i));
		if (found == m_actor_states.end())
			continue;
		auto child = found->second.get();
		if (!selected || (dynamic_cast<renderer::Polygon*>(child->actor) && (!dynamic_cast<renderer::Polygon*>(selected->actor) || child->plan->PageCount() > selected->plan->PageCount())))
			selected = child;
	}
	return selected;
}

void MainWindow::SelectCurrent()
{
	ClearPick();
	UpdatePlotView();
	UpdateCollectionItems();
	m_updating = true;
	auto source = CurrentSourceItem();
	auto actor_state = CurrentActorState();
	if (m_find_actor_state != actor_state)
	{
		m_find_actor_state = nullptr;
		m_find_last.reset();
	}
	// 検索画面の候補一覧だけで、削除した描画やその入力を保持し続けない。
	if (!m_find_actor_state)
	{
		m_find_sources.clear();
		if (m_find_source)
		{
			const QSignalBlocker block(m_find_source);
			m_find_source->clear();
		}
	}
	m_rerun_workflow->setEnabled(SelectedWorkflow() != nullptr);
	m_actions.workflow->setEnabled(source && m_collections->currentItem() != source && SelectedWorkflow());
	m_actions.focus_actor->setEnabled(actor_state && m_actor_states.contains(m_collections->currentItem()));
	m_remove->setEnabled(source != nullptr);
	const auto data = CurrentDataSources();
	m_selection->setText(data.size() == 1 ? data.front()->name : source ? m_collections->currentItem()->text(0)
																		: "No selection");
	size_t count = actor_state ? actor_state->plan->PageCount() : 1;
	m_page->setEnabled(actor_state && count > 1);
	m_page->setRange(0,
		static_cast<int>(std::min<size_t>(std::max<size_t>(1, count) - 1, std::numeric_limits<int>::max())));
	m_page->setValue(actor_state ? static_cast<int>(actor_state->page) : 0);
	m_property_group->setChecked(actor_state && !m_actor_states.contains(m_collections->currentItem()));
	m_page_count->setText(QString(" / %1 ").arg(count));
	if (actor_state && actor_state->page < size_t(actor_state->event_keys.size()))
		m_page_count->setText(QString(" / %1   Event %2 ").arg(count).arg(actor_state->event_keys.at(actor_state->page)));
	auto polygon = actor_state ? dynamic_cast<renderer::Polygon*>(actor_state->actor) : nullptr;
	for (QWidget* widget : std::array<QWidget*, 4>{ m_opacity, m_lighting, m_representation, m_line_width })
		widget->setEnabled(polygon != nullptr);
	if (polygon)
	{
		m_opacity->setValue(polygon->GetOpacity());
		m_lighting->setChecked(polygon->GetLighting());
		m_representation->setCurrentIndex(polygon->GetRepresentation());
		m_line_width->setValue(polygon->GetLineWidth());
	}
	if (auto volume = actor_state ? dynamic_cast<renderer::VolumeActor*>(actor_state->actor) : nullptr)
	{
		m_opacity->setEnabled(true);
		m_lighting->setEnabled(true);
		m_opacity->setValue(volume->GetOpacity());
		m_lighting->setChecked(volume->GetLighting());
	}
	UpdateDrawingProperties();
	UpdateMixedProperties();
	// ツリー通知を止めた読み込み中も、Actor以外のScene選択を正しく反映する。
	for (auto action : { m_actions.save_extracted, m_actions.find, m_actions.previous, m_actions.next, m_actions.focus_scene })
		action->setEnabled(actor_state != nullptr);
	m_updating = false;
}

std::vector<std::shared_ptr<const DataSource>> MainWindow::CurrentDataSources() const
{
	std::vector<std::shared_ptr<const DataSource>> sources;
	auto append = [&](std::shared_ptr<const DataSource> source)
	{
		if (std::ranges::find(sources, source) == sources.end())
			sources.push_back(std::move(source));
	};
	auto item = m_collections->currentItem();
	if (auto plot = item ? item->data(0, PlotRole).value<PlotOutput>() : PlotOutput{})
	{
		for (const auto& series : plot->series)
			append(series->source);
	}
	else if (auto found = m_actor_states.find(item); found != m_actor_states.end())
		append(found->second->plan->SharedSource());
	else if (auto found = m_sources.find(item); found != m_sources.end())
		for (const auto& source : found->second)
			append(source);
	else if (item && !item->childCount() && item->data(0, WorkflowDefinitionRole).isValid())
	{
		// 読込のみの実行を選んだときも、Raw Value Viewでその入力を確認できる。
		for (const auto& source : m_sources.at(item->parent()))
			append(source);
	}
	else if (item)
		for (int i = 0; i < item->childCount(); ++i)
		{
			if (auto found = m_actor_states.find(item->child(i)); found != m_actor_states.end())
				append(found->second->plan->SharedSource());
			else if (auto plot = item->child(i)->data(0, PlotRole).value<PlotOutput>())
				for (const auto& series : plot->series)
					append(series->source);
		}
	return sources;
}

QTreeWidgetItem* MainWindow::AddSourceGroup(const QMap<QString, std::shared_ptr<DataSource>>& sources)
{
	QSignalBlocker blocker(m_collections);
	QStringList labels, details;
	QSet<const DataSource*> listed;
	for (const auto& source : sources)
	{
		// 同じコンテナを複数ノードから参照しても、一覧には一度だけ載せる。
		if (listed.contains(source.get()))
			continue;
		listed.insert(source.get());
		if (source->reader_library.isEmpty())
		{
			labels.append(source->name);
			details.append(source->name + (source->path.isEmpty() ? QString{} : "\n" + source->path));
			continue;
		}
		const auto reader = QFileInfo(source->reader_library).completeBaseName();
		const auto output = source->reader_output.isEmpty() ? QString{} : " · " + source->reader_output;
		const auto argument = source->reader_argument == source->path && QDir::isAbsolutePath(source->path) ? QFileInfo(source->path).fileName() : source->reader_argument;
		labels.append(reader + "(" + argument + ")" + output);
		details.append(source->reader_library + "(" + source->reader_argument + ")" + output);
	}
	auto item = new QTreeWidgetItem(m_collections, { labels.join(" + ") });
	item->setData(0, ViewIdRole, QUuid::createUuid().toString(QUuid::WithoutBraces));
	item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
	item->setCheckState(2, Qt::Checked);
	item->setToolTip(0, "<qt><pre>" + details.join("\n").toHtmlEscaped() + "</pre></qt>");
	if (listed.size() == 1 && sources.first()->tree.GetMaxLayer() >= 0)
		item->setText(1, QString::number(sources.first()->tree.GetSize()));
	else
		item->setText(1, QString("%1 inputs").arg(listed.size()));
	m_sources.emplace(item, sources);
	UpdateFileTable();
	m_collections->setCurrentItem(item);
	SelectCurrent();
	return item;
}

QTreeWidgetItem* MainWindow::AddSource(std::shared_ptr<DataSource> source, bool anchor)
{
	auto item = AddSourceGroup({ { QString{}, source } });
	if (anchor)
	{
		m_anchor_sources.insert(item);
		// Scene管理と選択処理には共通の項目を使うが、AnchorはWorkflowの出力一覧には表示しない。
		// 利用者の操作窓口はUpdateAnchorsで作るAnchor Viewだけにする。
		item->setHidden(true);
		UpdateAnchors();
	}
	SelectCurrent();
	return item;
}

bool MainWindow::ConfirmDrawing(const RenderPlan& plan, size_t page)
{
	// 大きい描画の確認はActor構築前に行う。描画処理自体にはWidgetを持ち込まない。
	if (!m_test_mode && plan.Spec().shape != Shape::Volume && plan.PageCount() > 0)
	{
		// 件数は索引構築時に集計済み。確認のためだけに全行のBpos配列を作らない。
		const auto count = plan.PageRowCount(page);
		if (count > 1000000 &&
			QMessageBox::question(this, "Large drawing",
				QString("This page contains %1 rows. Build the drawing?").arg(count)) !=
				QMessageBox::Yes)
			return false;
	}
	return true;
}
QTreeWidgetItem* MainWindow::AddActor(QTreeWidgetItem* source, std::unique_ptr<RenderPlan> plan, size_t scene_id, size_t page)
{
	page = std::min(page, std::max<size_t>(1, plan->PageCount()) - 1);
	if (!ConfirmDrawing(*plan, page))
		return nullptr;
	auto result = plan->Build(page);
	return AddPreparedActor(source, std::move(plan), std::move(result), scene_id, page);
}

QTreeWidgetItem* MainWindow::AddPreparedActor(QTreeWidgetItem* source, std::unique_ptr<RenderPlan> plan,
	RenderResult result, size_t scene_id, size_t page)
{
	source = SourceItem(source);
	const bool anchor = m_anchor_sources.contains(source);
	auto actor_state = std::make_unique<ActorState>();
	actor_state->inputs = m_sources.at(source);
	actor_state->scene_id = scene_id ? scene_id : m_next_scene_id++;
	InstallResult(*actor_state, std::move(result), !anchor);
	actor_state->plan = std::move(plan);
	actor_state->page = page;
	QSignalBlocker blocker(m_collections);
	const QStringList shapes{ "Sphere", "Cube", "Arrow", "Cylinder", "Plane", "Line", "Tube", "Delaunay", "Label", "Volume" };
	auto item = new QTreeWidgetItem(
		source, { shapes[static_cast<int>(actor_state->plan->Spec().shape)], QString::number(actor_state->plan->Spec().shape == Shape::Volume ? static_cast<renderer::VolumeActor*>(actor_state->actor)->GetSampleCount() : actor_state->positions.size()) });
	item->setData(0, ViewIdRole, QUuid::createUuid().toString(QUuid::WithoutBraces));
	item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
	// ValueRefで計算した真偽値は数値で届く。Actorと一覧で同じ値を使用する。
	const auto visibility = actor_state->plan->Spec().properties.value("Visibility");
	const bool visible = visibility.isDouble() ? visibility.toDouble() != 0 : visibility.toBool(true);
	item->setCheckState(2, visible ? Qt::Checked : Qt::Unchecked);
	item->setToolTip(0, QString::fromStdString(actor_state->plan->Spec().filter));
	actor_state->actor->SetVisibility(visible && source->checkState(2) == Qt::Checked);
	m_actor_states.emplace(item, std::move(actor_state));
	GroupActorsByScene();
	UpdateAnchors();
	item->parent()->setExpanded(true);
	source->setExpanded(true);
	m_collections->setCurrentItem(item);
	SelectCurrent();
	// Anchorは現在の視点に置く注釈であり、通常のデータ追加のFitを実行しない。
	if (!anchor)
		m_renderer->ResetCameraView();
	Refresh();
	return item;
}

void MainWindow::RemoveRenderedActor(ActorState& actor_state)
{
	if (actor_state.paged_actor)
		m_renderer->RemovePagedActor(actor_state.paged_actor);
	else if (actor_state.actor)
		m_renderer->RemoveActor(actor_state.actor);
	actor_state.paged_actor = nullptr;
	actor_state.actor = nullptr;
}

void MainWindow::InstallResult(ActorState& actor_state, RenderResult result, bool reset_camera)
{
	// Rendererに登録できた後で旧Actorを外す。PagedActorの内部Actorを二重所有しない。
	if (result.paged_actor)
		m_renderer->AddPagedActor(result.paged_actor.get(), reset_camera);
	else
		m_renderer->AddActor(result.actor.get(), reset_camera);
	RemoveRenderedActor(actor_state);
	actor_state.actor = result.Actor();
	actor_state.paged_actor = result.paged_actor.release();
	if (!actor_state.paged_actor)
		result.actor.release();
	actor_state.positions = std::move(result.positions);
}

void MainWindow::ReplaceActor(ActorState& actor_state, std::unique_ptr<RenderPlan> plan, size_t page)
{
	// 先に新しい描画を構築し、式の評価に失敗した場合は元の描画を維持する。
	plan->UpdateIndex(actor_state.excluded);
	page = std::min(page, std::max<size_t>(1, plan->PageCount()) - 1);
	auto result = plan->Build(page, actor_state.excluded);
	if (auto previous = dynamic_cast<renderer::Polygon*>(actor_state.actor))
		if (auto next = dynamic_cast<renderer::Polygon*>(result.Actor()))
		{
			CopyProperties(*previous, *next);
		}
	ApplyProperties(*result.Actor(), plan->Spec().properties);
	if (actor_state.actor)
		result.Actor()->SetVisibility(actor_state.actor->IsVisible());
	ClearPick();
	InstallResult(actor_state, std::move(result));
	if (m_find_actor_state == &actor_state)
		m_find_last.reset();
	actor_state.plan = std::move(plan);
	actor_state.page = page;
}

void MainWindow::OpenFiles(bool draw_default, QString workflow_id)
{
	OpenFile({}, draw_default, workflow_id);
}

void MainWindow::OpenFile(const QString& path, bool draw_default, QString workflow_id)
{
	try
	{
		const auto workflows = FileWorkflows();
		if (workflow_id.isEmpty())
			workflow_id = ChooseFileWorkflow(this, workflows);
		if (workflow_id.isEmpty())
			return;
		const auto selected = std::ranges::find(workflows, workflow_id, &FileWorkflow::id);
		if (selected == workflows.end())
			throw InvalidArg(("Workflow not found: " + workflow_id).toStdString());
		auto workflow = *selected;
		QString input_path = path;
		if (!path.isEmpty())
		{
			// 履歴には公開入力だけを保持する。複数パスや文字列引数も再入力せず復元する。
			const auto key = "Files/parameters/" + QString::fromLatin1(QFileInfo(path).absoluteFilePath().toUtf8().toHex());
			const auto parameters = QJsonDocument::fromJson(QSettings().value(key).toByteArray()).object();
			for (auto it = parameters.begin(); it != parameters.end(); ++it)
				if (workflow.document.nodes.contains(it.key()) && workflow.document.nodes[it.key()].edit_on_open)
				{
					auto& node = workflow.document.nodes[it.key()];
					node.settings = DecodeWorkflowSettings(node.Type(), it.value().toObject());
				}
			if (!parameters.isEmpty())
				input_path.clear();
		}
		auto cache = m_workflow_cache;
		const auto result = OpenFileWorkflow(this, workflow, input_path, cache, draw_default, path.isEmpty() && !m_test_mode);
		if (!result)
			return;
		PresentWorkflow(*result);
		m_workflow_cache = std::move(cache);
		const auto& opened_document = result->workflow->document;
		// 入力画面で確定したパスとWorkflowの組を履歴へ保存する。
		QStringList opened;
		QJsonObject parameters;
		for (const auto& node : opened_document.nodes)
		{
			if (!node.edit_on_open)
				continue;
			auto settings = node.settings;
			if (auto input = WorkflowPath(settings); input && !input->isEmpty())
			{
				*input = workflow.base.absoluteFilePath(*input);
				if (node.Type() == "FilePath")
					opened.append(*input);
			}
			parameters[node.id] = EncodeWorkflowSettings(settings);
		}
		if (!opened.isEmpty())
		{
			// 読み出しから保存までを一単位にし、別のIVEが追加した直後の履歴も取り込む。
			QSettings settings;
			QLockFile history(settings.fileName() + ".history.lock");
			if (!history.tryLock(3000))
				throw InvalidArg("File opened, but the recent file list is busy.");
			settings.sync();
			auto recent = settings.value("Files/recent").toStringList();
			const auto encoded = QJsonDocument(parameters).toJson(QJsonDocument::Compact);
			for (const auto& opened_path : opened)
			{
				const auto absolute = QFileInfo(opened_path).absoluteFilePath();
				recent.removeAll(absolute);
				recent.prepend(absolute);
				const auto key = QString::fromLatin1(absolute.toUtf8().toHex());
				settings.setValue("Files/workflows/" + key, workflow_id);
				settings.setValue("Files/parameters/" + key, encoded);
				settings.setValue("Files/lastDirectory", QFileInfo(absolute).absolutePath());
			}
			while (recent.size() > settings.value("Files/historyLimit", 10).toInt())
				recent.removeLast();
			settings.setValue("Files/recent", recent);
			settings.sync();
			if (settings.status() != QSettings::NoError)
				throw InvalidArg("File opened, but the recent file list could not be saved.");
		}
		UpdateRecent();
		statusBar()->showMessage("Opened with " + selected->name);
	}
	catch (const adapt::Exception& e)
	{
		ShowError(e.what());
	}
	catch (const std::exception& e)
	{
		ShowError(e.what());
	}
}
void MainWindow::UpdateRecent()
{
	QSettings settings;
	settings.sync();
	m_recent->clear();
	for (const auto& path : settings.value("Files/recent").toStringList())
		connect(m_recent->addAction(path), &QAction::triggered, this,
			[this, path]
			{
				OpenFile(path, true, QSettings().value("Files/workflows/" + QString::fromLatin1(path.toUtf8().toHex())).toString());
			});
}

void MainWindow::UpdateVisibility()
{
	for (const auto& [item, actor_state] : m_actor_states)
	{
		bool visible = true;
		for (auto ancestor = item; ancestor; ancestor = ancestor->parent())
			visible &= ancestor->checkState(2) == Qt::Checked;
		actor_state->actor->SetVisibility(visible);
	}
	if (m_picked_actor_state && !m_picked_actor_state->actor->IsVisible())
		ClearPick();
	UpdateAnchors();
	Refresh();
}

void MainWindow::FocusCurrent()
{
	if (m_picked_actor_state)
	{
		auto p = m_picked_actor_state->actor->GetCenter(m_picked_index);
		m_style->Focus(p[0], p[1], p[2]);
	}
	else if (auto actor_state = CurrentActorState(); actor_state && !actor_state->positions.empty())
	{
		auto p = actor_state->actor->GetCenterOfActor();
		m_style->Focus(p[0], p[1], p[2]);
	}
	else if (auto source = CurrentSourceItem())
	{
		std::array<double, 3> lo{ 1e300, 1e300, 1e300 }, hi{ -1e300, -1e300, -1e300 };
		bool any = false;
		for (const auto& [item, actor_state] : m_actor_states)
			if (SourceItem(item) == source && !actor_state->positions.empty())
			{
				const std::array<std::pair<double, double>, 3> bounds{
					actor_state->actor->GetXrange(), actor_state->actor->GetYrange(), actor_state->actor->GetZrange()
				};
				for (int axis = 0; axis < 3; ++axis)
				{
					lo[axis] = std::min(lo[axis], bounds[axis].first);
					hi[axis] = std::max(hi[axis], bounds[axis].second);
				}
				any = true;
			}
		if (any)
			m_style->Focus((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2);
		else
			m_renderer->ResetCameraView();
	}
	else
		m_renderer->ResetCameraView();
	Refresh();
}

void MainWindow::RemoveSelected()
{
	auto item = m_collections->currentItem();
	if (!item)
		return;
	std::vector<QTreeWidgetItem*> removed;
	for (const auto& [child, actor_state] : m_actor_states)
		for (auto ancestor = child; ancestor; ancestor = ancestor->parent())
			if (ancestor == item)
			{
				removed.push_back(child);
				break;
			}
	if (!m_test_mode && removed.size() > 1 &&
		QMessageBox::question(this, "Remove collection", QString("Remove this collection and its %1 actors?").arg(removed.size()),
			QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
		return;
	ClearPick();
	// 表示結果とグラフ定義は別の寿命を持つ。同じノードの過去の実行結果を消しても、
	// 他のSceneや次回実行に必要なノードを削除しない。
	QSignalBlocker blocker(m_collections);
	auto root = SourceItem(item);
	for (auto child : removed)
	{
		if (m_find_actor_state == m_actor_states.at(child).get())
			m_find_actor_state = nullptr;
		RemoveRenderedActor(*m_actor_states.at(child));
		m_actor_states.erase(child);
	}
	m_sources.erase(item);
	m_source_workflows.erase(item);
	auto parent = item->parent();
	m_anchor_sources.remove(item);
	delete item;
	if (parent && !m_sources.contains(parent) && !parent->childCount())
		delete parent;
	else if (parent && !m_sources.contains(parent))
	{
		// 最後のDrawだけを削除したときは、残ったPlotを保持し、Sceneの目を取り除く。
		bool has_actor = false;
		for (int i = 0; i < parent->childCount(); ++i)
			has_actor |= m_actor_states.contains(parent->child(i));
		if (!has_actor)
			parent->setData(2, Qt::CheckStateRole, {});
	}
	// 入力はSourceを明示的に削除するまで保持し、Sceneの有無では寿命を変えない。
	// Anchor専用の非表示Sourceには削除操作がないため、最後のAnchorとともに片付ける。
	if (root != item && m_anchor_sources.contains(root) && !root->childCount())
	{
		m_sources.erase(root);
		m_source_workflows.erase(root);
		m_anchor_sources.remove(root);
		delete root;
	}
	UpdateAnchors();
	SelectCurrent();
	Refresh();
}

void MainWindow::ExportScene()
{
	auto path =
		SaveFileDialog(this, "Export scene", "scene.obj", "OBJ (*.obj);;VRML (*.wrl);;X3D (*.x3d)");
	if (path.isEmpty())
		return;
	struct RestoreGpu
	{
		std::vector<renderer::Glyph3D*> actors;
		std::vector<renderer::AbstractActor*> highlights;
		~RestoreGpu()
		{
			for (auto actor : actors)
				actor->EnableGpuInstancing(true);
			for (auto actor : highlights)
				actor->SetVisibility(true);
		}
	} restore;
	try
	{
		for (auto actor : m_highlights)
			if (actor->IsVisible())
			{
				restore.highlights.push_back(actor);
				actor->SetVisibility(false);
			}
		auto suffix = QFileInfo(path).suffix().toLower();
		for (const auto& [item, actor_state] : m_actor_states)
			if (auto glyph = dynamic_cast<renderer::Glyph3D*>(actor_state->actor); glyph && glyph->GpuInstancingEnabled())
			{
				restore.actors.push_back(glyph);
				glyph->EnableGpuInstancing(false);
			}
		if (suffix == "wrl")
			m_renderer->ExportVRML(path.toStdString());
		else if (suffix == "x3d")
			m_renderer->ExportX3D(path.toStdString());
		else
			m_renderer->ExportObj(path.toStdString());
		statusBar()->showMessage("Exported " + path);
	}
	catch (const adapt::Exception& e)
	{
		ShowError(e.what());
	}
	catch (const std::exception& e)
	{
		ShowError(e.what());
	}
}

void MainWindow::closeEvent(QCloseEvent* event)
{
	if (!PrepareClose())
	{
		event->ignore();
		return;
	}
	QMainWindow::closeEvent(event);
}

bool MainWindow::PrepareClose()
{
	// 保存先変更による再起動でも、編集中の文書を確認してから最後の画面状態を移行する。
	if (m_workflow && m_workflow->isVisible() && !m_workflow->close())
		return false;
	if (m_recording)
		Recording();
	if (!m_test_mode)
	{
		QSettings settings;
		settings.setValue("Window/geometry", saveGeometry());
		settings.setValue("Window/layoutV2", saveState(2));
		m_plot_view->SaveWindowSettings(settings);
		settings.setValue("Paging/focus", m_page_focus->isChecked());
	}
	return true;
}

} // namespace adapt::ive
