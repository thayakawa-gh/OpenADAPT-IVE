#include <IVE/Tests/ReaderFixture.h>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <IVE/Calculation/CalculationActionsEditor.h>
#include <IVE/Calculation/Calculation.h>
#include <IVE/Calculation/CalculationSelection.h>
#include <QInputDialog>
#include <QHeaderView>
#include <QTableWidget>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Application/MainWindow.h>
#include <IVE/Tests/WorkflowFile.h>
#include <IVE/RawValueView/RawValueTree.h>
#include <Renderer/Actor/Volume.h>
#include <Renderer/Core/Renderer.h>
#include <IVE/Tests/GridFixture.h>
#include <IVE/Tests/DrawingFixture.h>
#include <QDoubleSpinBox>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QTreeWidget>
#include <QTreeView>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QTableWidget>
#include <QTimer>
#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QToolBar>
#include <QToolButton>
#include <QLineEdit>
#include <QFileDialog>
#include <QDockWidget>
#include <QLayout>
#include <QScrollArea>
#include <QMessageBox>
#include <QCheckBox>
#include <QSpinBox>
#include <QPlainTextEdit>
#include <QClipboard>
#include <QTabWidget>
#include <QSettings>
#include <IVE/Core/Yaml.h>

namespace adapt::ive
{
void MainWindow::TestWorkflowWindow()
{
	const char* stage = "open workflow";
	try
	{
		// ページ操作はActorメニューとツールバーで共有し、非表示の旧Dockへは依存しない。
		auto toolbar = findChild<QToolBar*>("mainToolbar");
		if (!toolbar || toolbar->findChildren<QSpinBox*>().size() != 1 || !toolbar->actions().contains(m_page_focus) ||
			findChild<QDockWidget*>("pagingDock"))
			throw InvalidArg("Page controls must be created only once.");
		auto open = findChild<QToolButton*>("openFileWorkflow");
		if (!open || open->popupMode() != QToolButton::InstantPopup)
			throw InvalidArg("Open icon must show workflows on the first click.");
		auto menu = open->menu();
		menu->popup(open->mapToGlobal(open->rect().bottomLeft()));
		QStringList entries;
		for (auto item : menu->actions())
			entries << item->text();
		menu->close();
		if (!entries.contains("Series (all rows)") || !entries.contains("Series (paged)") || !entries.contains("JSON") || entries.contains("series"))
			throw InvalidArg("Open icon did not list the test workflows.");
		NewWorkflow();
		test::OpenWorkflowFile(*m_workflow, QString(IVE_SOURCE_DIR) + "/IVE/Tests/Data/workflow/example.yaml");
		m_workflow->findChild<QPushButton*>("workflowRun")->click();
		if (m_workflow->isVisible() || !m_workflow->Document().nodes.isEmpty())
			throw InvalidArg("Successful workflow run must close and clear the editor.");
		// 閉じたEditorではなく、実行結果に保持された文書を再び開く。
		OpenWorkflow();
		m_workflow->FocusNodes({});
		stage = "select initial results";
		auto select = [&](const QString& name) -> ActorState&
		{
			QTreeWidgetItem* latest = nullptr;
			for (const auto& [item, actor_state] : m_actor_states)
				if (item->data(0, OutputNodeRole).toString() == name && (!latest || item->data(0, WorkflowRunRole).toULongLong() > latest->data(0, WorkflowRunRole).toULongLong()))
					latest = item;
			if (latest)
			{
				m_collections->setCurrentItem(latest);
				return *m_actor_states.at(latest);
			}
			throw InvalidArg("Workflow drawing missing: " + name.toStdString());
		};
		auto& corrected = select("draw_hits");
		auto corrected_root = CurrentSourceItem();
		auto& raw = select("raw_hits");
		auto raw_root = CurrentSourceItem();
		if (raw.scene_id != corrected.scene_id || corrected.plan->PageCount() != 3)
			throw InvalidArg("Workflow scene event grouping failed.");
		if (corrected_root != raw_root || m_sources.at(raw_root).size() != 3 || raw_root->childCount() != 1 || raw_root->child(0)->childCount() != 2)
			throw InvalidArg("Joined and direct drawings must share their upstream Source and Scene.");
		if (!raw_root->child(0)->text(0).contains("example") || !raw_root->child(0)->text(0).contains("Standard") ||
			!SelectedWorkflow()->document.name.isEmpty())
			throw InvalidArg("A Scene must show the YAML filename and preset while preserving the unnamed document.");
		m_collections->setCurrentItem(raw_root);
		if (CurrentDataSources().size() != 3)
			throw InvalidArg("Source must expose all upstream containers.");
		select("draw_hits");
		if (CurrentDataSources().size() != 1 || CurrentDataSources().front() != corrected.plan->SharedSource())
			throw InvalidArg("Draw selection must expose its extracted input.");
		Pick(corrected.actor, 0, false);
		if (m_selected.size() != 1 || m_selected.front().actor_state != &corrected)
			throw InvalidArg("Picking an extracted row must not select unrelated raw rows.");
		// 通常の保存ダイアログでrankを切り替え、ファイル選択まで通して実出力を検証する。
		QTemporaryDir export_directory;
		auto save_extraction = [&](int input, bool selected_only, const QString& path, bool supported, bool choose_rank = true)
		{
			const bool native_dialogs_disabled = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
			QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
			bool chosen = false, saved = false, format_matches = false;
			int attempts = 0;
			QTimer timer;
			connect(&timer, &QTimer::timeout, this, [&]
				{
					auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					if (!dialog)
						return;
					if (++attempts > 500)
					{
						dialog->reject();
						return;
					}
					if (!chosen && dialog->objectName() == "extractionDialog")
					{
						auto inputs = dialog->findChild<QComboBox*>("extractionInput");
						auto format = dialog->findChild<QLabel*>("extractionFormat");
						auto save_button = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save);
						inputs->setCurrentIndex(input);
						format_matches = save_button->isEnabled() == supported &&
							(supported ? format->text().contains("series") : format->text() == "Not available") &&
							inputs->findText("Drawing data (after Extract)") == -1;
						chosen = true;
						if (supported && save_button->isEnabled())
							save_button->click();
						else
							dialog->reject();
					}
					else if (auto file_dialog = qobject_cast<QFileDialog*>(dialog); file_dialog && !saved)
					{
						// 単一入力はrank選択を経ずに保存先へ進み、Readerの形式が設定される。
						if (!choose_rank)
							format_matches = file_dialog->selectedNameFilter().contains("series");
						file_dialog->selectFile(path);
						saved = true;
						QMetaObject::invokeMethod(file_dialog, "accept", Qt::QueuedConnection);
					}
				});
			timer.start(10);
			SaveExtraction(selected_only);
			timer.stop();
			QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_dialogs_disabled);
			if (chosen != choose_rank || saved != supported || !format_matches || QFileInfo::exists(path) != supported)
				throw InvalidArg("Extraction must enable saving only when the selected Reader supplies a writer.");
		};
		const auto rank_path = export_directory.filePath("rank.json");
		// JSON Readerにも保存関数は未定義。元データがJSONでも、本体側の代替経路は使わない。
		save_extraction(0, false, rank_path, false);
		save_extraction(1, true, rank_path, false);
		save_extraction(2, true, rank_path, false);
		if (m_raw_source->count() != 4 || !m_raw_sources.at(size_t(m_raw_source->currentIndex()))->input_sources.empty())
			throw InvalidArg("Raw Value View must default to an input Tree and offer each Extract separately.");
		// Joinの各入力を一つずつ切り替え、記録した実位置の行を展開する。
		QJsonArray joined_position;
		for (LayerType layer = 0; layer <= corrected.positions.front().GetLayer(); ++layer)
			joined_position.append(qint64(corrected.positions.front()[layer]));
		const auto joined_reply = InspectView({ { "operation", "trace_row" },
			{ "data_id", corrected.plan->Source().data_id }, { "bpos", joined_position } });
		const auto joined_trace = joined_reply["rows"].toArray();
		const auto ranks = joined_trace.at(0).toObject()["inputs"].toArray();
		const auto inputs_by_rank = corrected.plan->Source().InputRows(corrected.positions.front());
		if (ranks.size() != 3 || size_t(ranks.size()) != inputs_by_rank.size())
			throw InvalidArg("Trace must include all three Join ranks.");
		for (int rank = 0; rank < ranks.size(); ++rank)
		{
			const auto row = joined_trace.at(ranks.at(rank).toInt()).toObject();
			const auto& input_row = inputs_by_rank[size_t(rank)];
			QJsonArray original_position;
			for (LayerType layer = 0; layer <= input_row.position.GetLayer(); ++layer)
				original_position.append(qint64(input_row.position[layer]));
			if (row["data_id"] != input_row.source->data_id || row["bpos"].toArray() != original_position)
				throw InvalidArg("Trace must preserve input positions in rank order.");
		}
		for (const auto& row : corrected.plan->Source().OriginalRows(corrected.positions.front()))
		{
			const auto found = std::ranges::find(m_raw_sources, row.source);
			if (found == m_raw_sources.end())
				throw InvalidArg("Original Tree missing from the Raw Value View selector.");
			m_raw_source->setCurrentIndex(int(found - m_raw_sources.begin()));
			const auto index = m_raw_model->IndexForPosition(row.source.get(), row.position);
			if (!index.isValid() || !m_raw->isExpanded(index))
				throw InvalidArg("Raw Value View did not expand the original input row after Extract.");
			if (m_raw_model->IndexForPosition(corrected.plan->SharedSource().get(), corrected.positions.front()).isValid())
				throw InvalidArg("Raw Value View mixed extracted and input Trees.");
		}
		m_raw_source->setCurrentIndex(3);
		if (!m_raw_model->IndexForPosition(corrected.plan->SharedSource().get(), corrected.positions.front()).isValid())
			throw InvalidArg("Raw Value View cannot switch to extracted values.");
		ClearPick();
		auto separate_root = AddSourceGroup(raw.inputs);
		auto separate_spec = raw.plan->Spec();
		separate_spec.properties["Visibility"] = 0.;
		auto separate_item = AddActor(separate_root, std::make_unique<RenderPlan>(raw.plan->SharedSource(), separate_spec));
		if (separate_item->checkState(2) != Qt::Unchecked)
			throw InvalidArg("Calculated visibility must also be reflected in Workflow View.");
		select("raw_hits");
		SetPage(2);
		if (!corrected.positions.empty() || !raw.positions.empty() || m_actor_states.at(separate_item)->page != 0)
			throw InvalidArg("Empty workflow event displayed unrelated rows.");
		m_collections->setCurrentItem(m_collections->currentItem()->parent());
		QTimer::singleShot(0, this, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (!dialog)
					return;
				dialog->findChild<QLineEdit*>("charge_cut/parameters/threshold")->setText("10");
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		const auto workflow_nodes = m_workflow->Document().nodes.size();
		findChild<QToolButton*>("rerunWorkflowButton")->click();
		if (m_workflow->Document().nodes.size() != workflow_nodes)
			throw InvalidArg("Rerun with conditions must update the existing workflow without adding a branch.");
		stage = "select appended results";
		auto& changed = select("draw_hits");
		if (changed.plan->Source().tree.GetSize(1) != 1 || changed.event_keys.at(changed.page) != "102")
			throw InvalidArg("Condition rerun failed to add the workflow result.");
		if (&changed == &corrected || changed.scene_id == corrected.scene_id || corrected.plan->Source().tree.GetSize(1) != 2)
			throw InvalidArg("Workflow rerun modified the previous Scene.");
		if (CurrentSourceItem() != corrected_root)
			throw InvalidArg("Re-extraction must retain the upstream Source.");
		SetPage(0);
		if (corrected.page != 2 || raw.page != 2)
			throw InvalidArg("Page synchronization crossed workflow runs.");
		auto previous_count = m_actor_states.size();
		OpenWorkflow();
		m_workflow->findChild<QPushButton*>("workflowRun")->click();
		if (m_actor_states.size() != previous_count + 2 || corrected.page != 2)
			throw InvalidArg("Run workflow must append independent Scenes.");
		select("raw_hits");
		if (CurrentSourceItem() != raw_root || raw_root->childCount() != 3 ||
			!m_collections->currentItem()->text(0).contains("Sphere", Qt::CaseInsensitive) ||
			!m_collections->currentItem()->parent()->toolTip(0).contains("threshold"))
			throw InvalidArg("Editor Run must append a Scene with its conditions and typed Actors under the shared Source.");
		auto node = [&](const QString& id)
		{
			for (const auto& value : EncodeWorkflow(SelectedWorkflow()->document)["nodes"].toArray())
				if (value.toObject()["id"] == id)
					return value.toObject();
			return QJsonObject{};
		};
		QTemporaryDir dir;
		QFile file(dir.filePath("input.series"));
		if (!file.open(QIODevice::WriteOnly))
			throw InvalidArg("Cannot create series fixture.");
		file.write("10 20 30\n");
		file.close();
		auto count = m_actor_states.size();
		stage = "open readers";
		for (auto reader : { QString("series"), QString("series-all") })
		{
			OpenFile(file.fileName(), true, reader);
			auto actor = m_collections->currentItem();
			auto source = CurrentSourceItem();
			if (!actor || !source || m_actor_states.size() != ++count || !CurrentActorState() ||
				(CurrentActorState()->plan->Spec().page_layer >= 0) != (reader == "series") ||
				node(SelectedWorkflow()->inputs.firstKey())["settings"].toObject()["reader"].toString() != "IVESeries" ||
				node(actor->data(0, OutputNodeRole).toString())["type"] != "Draw")
				throw InvalidArg("Opening a file did not preserve its reader and drawing in the graph.");
		}
		auto edited_id = m_collections->currentItem()->data(0, OutputNodeRole).toString();
		const auto series_output = export_directory.filePath("selected.series");
		save_extraction(0, false, series_output, true, false);
		const auto saved_series = DataSource::Load(series_output, {}, "IVESeries");
		if (saved_series->tree.GetSize(2) != BindexType(CurrentActorState()->plan->Rows({}, CurrentActorState()->excluded).size()))
			throw InvalidArg("GUI series export must save the full drawing selection through its original Reader writer.");
		Pick(CurrentActorState()->actor, 0, false);
		save_extraction(0, true, series_output, true, false);
		ClearPick();
		// 一つのJoin内で未対応rankから対応rankへ切り替える。rank 0への固定や対応状態の持越しを防ぐ。
		auto series_scene_item = m_collections->currentItem();
		auto joined_export = std::make_shared<DataSource>();
		joined_export->name = "Writer availability by rank";
		joined_export->tree.SetTopLayer({});
		joined_export->tree.AddLayer({ { "x", FieldType::F64 }, { "origin", FieldType::Jbp } });
		joined_export->tree.VerifyStructure();
		joined_export->tree.Push(0., JBpos(Bpos{ 0, 0 }, Bpos{ 0, 0, 0 }));
		joined_export->input_sources = { raw.plan->SharedSource(), saved_series };
		joined_export->input_positions = { "origin" };
		joined_export->joined_input = true;
		joined_export->SetNativeSchema();
		auto export_root = AddSource(joined_export, false);
		RenderSpec export_spec;
		export_spec.position[0] = "x";
		AddActor(export_root, std::make_unique<RenderPlan>(joined_export, export_spec));
		save_extraction(0, false, rank_path, false);
		save_extraction(1, false, series_output, true);
		if (DataSource::Load(series_output, {}, "IVESeries")->tree.GetSize(2) != 1)
			throw InvalidArg("A supported nonzero rank must save using its Reader writer.");
		m_collections->setCurrentItem(export_root);
		RemoveSelected();
		m_collections->setCurrentItem(series_scene_item);
		// 履歴操作も通常のメニュー経路で検証し、入力画面が出た場合は失敗として閉じる。
		const auto nodes_before_recent = m_workflow->Document().nodes.size();
		bool prompted = false;
		QTimer dismiss_input;
		connect(&dismiss_input, &QTimer::timeout, this, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (dialog && (qobject_cast<QFileDialog*>(dialog) || dialog->objectName() == "workflowParameters"))
				{
					prompted = true;
					dialog->reject();
				}
			});
		dismiss_input.start(10);
		m_test_mode = false;
		m_recent->actions().front()->trigger();
		m_test_mode = true;
		dismiss_input.stop();
		if (prompted || m_actor_states.size() != ++count || m_workflow->Document().nodes.size() != nodes_before_recent)
			throw InvalidArg("Recent files must open without input dialogs or duplicate workflow branches.");
		int file_rows = 0;
		for (int row = 0; row < m_files->rowCount(); ++row)
			if (m_files->item(row, 1)->text() == QFileInfo(file.fileName()).absoluteFilePath())
				++file_rows;
		if (file_rows != 1)
			throw InvalidArg("File View must list a shared loaded file only once across workflows and runs.");
		auto workflow_dock = findChild<QDockWidget*>("collectionsDock");
		if (!tabifiedDockWidgets(workflow_dock).contains(findChild<QDockWidget*>("filesDock")))
			throw InvalidArg("File View must share the Workflow View tab group.");
		for (auto dock : findChildren<QDockWidget*>())
		{
			auto content = dock->widget();
			if (auto scroll = qobject_cast<QScrollArea*>(content))
				content = scroll->widget();
			if (content && content->layout() && content->layout()->contentsMargins() != workflow_dock->widget()->layout()->contentsMargins())
				throw InvalidArg("View outer margins must match Workflow View.");
		}
		auto previous = EncodeWorkflow(SelectedWorkflow()->document);
		auto filter_id = node(node(edited_id)["inputs"].toArray().first().toString())["inputs"].toArray().first().toString();
		auto change = [&](QString expression, bool accept)
		{
			QTimer::singleShot(0, this, [=]
				{
					auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					if (!dialog)
						return;
					if (auto edit = dialog->findChild<QLineEdit*>(filter_id + "/expression"))
						edit->setText(expression);
					dialog->findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
				});
			m_rerun_workflow->trigger();
		};
		change("x > 500", false);
		if (EncodeWorkflow(SelectedWorkflow()->document) != previous)
			throw InvalidArg("Cancelling Rerun with conditions changed the workflow.");
		QTreeWidgetItem* filtered_snapshot = nullptr;
		stage = "append filtered results";
		for (const auto& expr : { QString("x > 500"), QString("x >= 0") })
		{
			auto original_actor_state = CurrentActorState();
			auto original_plan = original_actor_state->plan.get();
			auto original_page = original_actor_state->page;
			change(expr, true);
			auto expected = previous["nodes"].toArray();
			for (qsizetype i = 0; i < expected.size(); ++i)
			{
				auto n = expected[i].toObject();
				if (n["id"] != filter_id)
					continue;
				auto settings = n["settings"].toObject();
				settings["expression"] = expr;
				n["settings"] = settings;
				expected[i] = n;
			}
			if (EncodeWorkflow(SelectedWorkflow()->document)["nodes"].toArray() != expected)
			{
				for (const auto& value : expected)
				{
					const auto saved = value.toObject();
					const auto actual = node(saved["id"].toString());
					if (saved != actual)
						throw InvalidArg("Rerun with conditions changed settings outside the edited expression.\nExpected:\n" +
							WriteYaml(saved).toStdString() + "Actual:\n" + WriteYaml(actual).toStdString());
				}
				throw InvalidArg("Rerun with conditions changed the workflow's node list.");
			}
			if (m_actor_states.size() <= count || CurrentActorState() == original_actor_state)
				throw InvalidArg("Rerun with conditions did not append a new Scene.");
			if (m_collections->currentItem()->data(0, OutputNodeRole).toString() != edited_id)
				throw InvalidArg("Rerun with conditions did not retain the selected Draw node.");
			if (CurrentActorState()->positions.empty() != (expr == "x > 500"))
				throw InvalidArg("Rerun with conditions did not evaluate the edited expression.");
			if (original_actor_state->plan.get() != original_plan || original_actor_state->page != original_page)
				throw InvalidArg("Rerun with conditions changed an earlier result.");
			if (SourceItem(m_collections->currentItem())->childCount() < 2)
				throw InvalidArg("Filter changes must add Scenes under the existing Source.");
			count = m_actor_states.size();
			if (expr == "x > 500")
				filtered_snapshot = m_collections->currentItem();
		}
		auto latest_actor_state = CurrentActorState();
		stage = "edit previous result";
		auto latest_plan = latest_actor_state->plan.get();
		m_collections->setCurrentItem(filtered_snapshot);
		bool snapshot_settings = false;
		QTimer::singleShot(0, this, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				if (!dialog)
					return;
				auto expression = dialog->findChild<QLineEdit*>(filter_id + "/expression");
				snapshot_settings = expression && expression->text() == "x > 500";
				if (expression)
					expression->setText("x >= 0");
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		m_rerun_workflow->trigger();
		if (!snapshot_settings || m_actor_states.size() != count + 1 || latest_actor_state->plan.get() != latest_plan || CurrentActorState() == latest_actor_state)
			throw InvalidArg("Rerunning a previous result must use its saved settings and leave other runs unchanged.");
		select(edited_id);
		stage = "remove result";
		RemoveSelected();
		if (node(edited_id).isEmpty())
			throw InvalidArg("Deleting a rendered result removed its reusable workflow node.");
		count = m_actor_states.size();
		// 同じ点列を読込のみ、描画ありの順で開く。負の座標は既定のFilterで除かれる。
		QFile filtered(dir.filePath("filtered.series"));
		if (!filtered.open(QIODevice::WriteOnly))
			throw InvalidArg("Cannot create filtered series.");
		filtered.write("1 2 3\n-1 2 3\n");
		filtered.close();
		OpenFile(filtered.fileName(), false, "series");
		stage = "open filtered series";
		if (!CurrentSourceItem() || CurrentActorState() || CurrentDataSources().size() != 1 || m_actor_states.size() != count ||
			node(SelectedWorkflow()->inputs.firstKey())["settings"].toObject()["reader"].toString() != "IVESeries")
			throw InvalidArg("A reader-only import did not produce the selected source.");
		OpenFile(filtered.fileName(), true, "series");
		auto filtered_actor_state = CurrentActorState();
		if (!filtered_actor_state || filtered_actor_state->plan->PageCount() != 1 || filtered_actor_state->positions.size() != 1 ||
			m_actor_states.size() != count + 1)
			throw InvalidArg("Opening the series did not apply its default filter and paged drawing.");
		auto document = EncodeWorkflow(SelectedWorkflow()->document);
		if (ReadYaml(WriteYaml(document)) != document)
			throw InvalidArg("Workflow editing failed its YAML round trip.");
		stage = "publish volume workflow";
		QDir volume_folder(dir.filePath("volume"));
		if (!volume_folder.mkpath("."))
			throw InvalidArg("Cannot create volume directory.");
		const auto volume_input = test::MakeGridFixture(volume_folder.path());
		QFile volume_example(QString(IVE_SOURCE_DIR) + "/IVE/Tests/Data/volume.yaml");
		if (!volume_example.open(QIODevice::ReadOnly))
			throw InvalidArg("Missing volume example.");
		auto volume_document = ReadYaml(volume_example.readAll());
		auto volume_nodes = volume_document["nodes"].toArray();
		for (qsizetype i = 0; i < volume_nodes.size(); ++i)
		{
			auto n = volume_nodes[i].toObject();
			if (n["id"] == "input")
			{
				n["settings"] = QJsonObject{ { "path", volume_input } };
				volume_nodes[i] = n;
			}
		}
		// 生のReaderを使うTubeとExtract後のVolumeを同じSceneへ出力する。
		QJsonArray volume_columns;
		for (const auto& name : { "intensity", "intensity_max", "y_index", "z_index" })
			volume_columns.append(QJsonObject{ { "name", name }, { "expression", name } });
		volume_nodes.append(QJsonObject{ { "id", "pixels" }, { "type", "Extract" }, { "inputs", QJsonArray{ "reader" } },
			{ "settings", QJsonObject{ { "columns", volume_columns }, { "granularity", 1 } } } });
		RenderSpec tube_spec;
		tube_spec.shape = Shape::Tube;
		tube_spec.layer = 0;
		tube_spec.page_layer = -1;
		// 格子の原点からZ方向へ線を引き、同じ入力から異なる形状を描画する。
		tube_spec.position = { "origin_x", "origin_y", "origin_z + z_index * spacing_z" };
		tube_spec.end = { "origin_x", "origin_y", "origin_z + (z_index + 1) * spacing_z" };
		volume_nodes.append(QJsonObject{ { "id", "track" }, { "type", "Draw" }, { "inputs", QJsonArray{ "reader" } },
			{ "settings", SpecToJson(tube_spec) } });
		for (qsizetype i = 0; i < volume_nodes.size(); ++i)
		{
			auto n = volume_nodes[i].toObject();
			if (n["id"] == "volume")
				n["inputs"] = QJsonArray{ "pixels" };
			if (n["id"] == "scene")
				n["inputs"] = QJsonArray{ "track", "volume" };
			volume_nodes[i] = n;
		}
		volume_document["nodes"] = volume_nodes;
		auto volume_workflow = DecodeWorkflow(volume_document);
		// 読込時の補完には頼らず、選択と描画式の実体化をそれぞれ明示する。
		WorkflowNode track_filter, track_extract;
		track_filter.id = "track_filter";
		track_filter.inputs = { "reader" };
		track_filter.settings = FilterSettings{ "pos(0) == 0" };
		track_extract.id = "track_extract";
		track_extract.inputs = { track_filter.id };
		auto& track_draw = volume_workflow.nodes["track"];
		ExtractSettings track_columns;
		track_columns.columns = { { "row", "pos(0)" } };
		auto& track_mapping = track_draw.Get<DrawSettings>().mapping;
		for (int axis = 0; axis < 3; ++axis)
		{
			const auto position = "p" + QString::number(axis), end = "e" + QString::number(axis);
			track_columns.columns.append({ position, QString::fromStdString(track_mapping.position[axis]) });
			track_columns.columns.append({ end, QString::fromStdString(track_mapping.end[axis]) });
			track_mapping.position[axis] = position.toStdString();
			track_mapping.end[axis] = end.toStdString();
		}
		track_extract.settings = track_columns;
		track_draw.inputs = { track_extract.id };
		volume_workflow.nodes[track_filter.id] = track_filter;
		volume_workflow.nodes[track_extract.id] = track_extract;
		PresentWorkflow(ExecuteWorkflow(volume_workflow, volume_folder));
		auto& track_actor_state = select("track");
		// 別々のExtractで生成した出力が同じ入力に紐付くことを確認する。
		auto track_root = CurrentSourceItem();
		select("volume");
		if (CurrentSourceItem() != track_root || track_actor_state.scene_id != CurrentActorState()->scene_id ||
			m_sources.at(track_root).keys() != QStringList{ "reader" } || track_root->child(0)->childCount() != 2 ||
			CurrentActorState()->plan->Source().name != "pixels" || track_actor_state.plan->SharedSource() == CurrentActorState()->plan->SharedSource())
			throw InvalidArg("Tube and extracted Volume must share the original Reader Source and Scene.");
		auto volume_actor_state = CurrentActorState();
		auto volume_actor = volume_actor_state ? dynamic_cast<renderer::VolumeActor*>(volume_actor_state->actor) : nullptr;
		if (!volume_actor || volume_actor->GetSampleCount() != 144 || !volume_actor_state->positions.empty() || !m_opacity->isEnabled())
			throw InvalidArg("Workflow volume was not published into the main renderer.");
		auto image_data = volume_actor->GetImageData();
		m_opacity->setValue(.4);
		if (std::abs(volume_actor->GetOpacity() - .4f) > 1e-6 || image_data != volume_actor->GetImageData())
			throw InvalidArg("Volume property changes must update the transfer function without rebuilding data.");

		// 二段のExtractを通した場合も、入力・中間・最終の各Treeを独立して閲覧する。
		WorkflowDocument tracing;
		tracing.id = "calculation_trace";
		WorkflowNode input, cut, first, second, draw;
		input.id = "raw_input";
		test::ReaderFixture fixture;
		fixture.Set(tracing, input.id, R"({"rows":[{"x":1},{"x":4}]})");
		input = tracing.nodes[input.id];
		cut.id = "raw_cut";
		cut.inputs = { input.id };
		cut.settings = FilterSettings{ "rows_x > 1" };
		first.id = "first_extract";
		first.inputs = { cut.id };
		ExtractSettings projection;
		projection.columns = { { "x", "rows_x" } };
		first.settings = projection;
		second.id = "second_extract";
		second.inputs = { first.id };
		projection.columns = { { "x", "x * 2" } };
		second.settings = projection;
		draw.id = "trace_draw";
		draw.inputs = { second.id };
		draw.settings = WorkflowDefaults("Draw");
		for (const auto& traced_node : { input, cut, first, second, draw })
			tracing.nodes[traced_node.id] = traced_node;
		const auto traced = ExecuteWorkflow(tracing, QDir{}, draw.id);
		PresentWorkflow(traced);
		auto trace_item = m_collections->currentItem();
		auto trace_actor_state = CurrentActorState();
		Pick(trace_actor_state->actor, 0);
		// 選択した最終行から各Extractと入力の行へ、Raw Value Viewと同じ順路で戻れる。
		const auto trace_reply = InspectView({ { "operation", "trace_row" },
			{ "data_id", trace_actor_state->plan->Source().data_id }, { "bpos", QJsonArray{ 0 } } });
		const auto trace_rows = trace_reply["rows"].toArray();
		if (trace_rows.size() != 3 || trace_rows.at(0).toObject()["values"].toObject()["x"].toInt() != 8 ||
			trace_rows.at(1).toObject()["values"].toObject()["x"].toInt() != 4 ||
			trace_rows.at(2).toObject()["bpos"].toArray() != QJsonArray{ 1 })
			throw InvalidArg("Tracing an Actor must retain intermediate Extract rows.");
		if (m_raw_source->count() != 3 || m_raw_source->currentIndex() != 0)
			throw InvalidArg("Multistage extraction must initially display the original input Tree.");
		for (int choice = 0; choice < 3; ++choice)
		{
			m_raw_source->setCurrentIndex(choice);
			const auto position = choice == 0 ? Bpos{ 1 } : Bpos{ 0 };
			const auto index = m_raw_model->IndexForPosition(m_raw_sources[choice].get(), position);
			if (!index.isValid() || !m_raw->isExpanded(index) ||
				m_raw_model->index(0, 2, index).data().toString() != (choice == 2 ? "8" : "4"))
				throw InvalidArg("Switching Raw Value View lost the selected stage's row or value.");
		}
		m_raw_source->setCurrentIndex(1);
		Pick(trace_actor_state->actor, 0);
		if (m_raw_source->currentIndex() != 1 || m_selected.size() != 1 || m_selected.front().position != Bpos{ 0 })
			throw InvalidArg("Raw Tree choice must persist without changing the graphics selection.");
		m_workflow->hide();
		stage = "calculation source and formatting";
		QSettings().remove("Calculate/lastRun");
		QSize calculation_size;
		// キャンセルしてもサイズを記憶し、次回の編集で復元する。
		QTimer::singleShot(0, this, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (!dialog)
					return;
				dialog->resize(920, 690);
				calculation_size = dialog->size();
				dialog->reject();
			});
		Calculate();
		if (!calculation_size.isValid() || QSettings().value("Calculate/dialogSize").toSize() != calculation_size)
			throw InvalidArg("Cancelling Calculate must preserve the resized dialog size.");
		// 描画位置0は入力位置1に対応する。Raw Viewで中間Treeを選んでいてもCalculateは入力から始める。
		for (int choice = 0; choice < 3; ++choice)
		{
			bool inspected = false;
			QTimer::singleShot(0, this, [&]
				{
					auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					if (!dialog)
						return;
					auto source = dialog->findChild<QComboBox*>("calculationContext0");
					auto expressions = dialog->findChild<QTableWidget*>("calculationExpressions");
					auto schema = dialog->findChild<QTreeWidget*>("calculationSchema");
					auto actions = static_cast<CalculationActionsEditor*>(dialog->findChild<QWidget*>("calculationActionsEditor"));
					inspected = source && source->count() == 3 && source->currentIndex() == std::max(0, choice - 1) && expressions && schema && actions && dialog->size() == calculation_size;
					if (!inspected)
					{
						dialog->reject();
						return;
					}
					// Calculateで確定した場合も、次の呼出しでこのサイズを使う。
					if (choice == 0)
					{
						dialog->resize(960, 740);
						calculation_size = dialog->size();
					}
					source->setCurrentIndex(choice);
					const QString field = choice == 0 ? "rows_x" : "x";
					inspected = !schema->findItems(field, Qt::MatchExactly | Qt::MatchRecursive).isEmpty();
					expressions->setRowCount(2);
					expressions->setVerticalHeaderLabels({ "{0}", "{1}" });
					expressions->setItem(0, 0, new QTableWidgetItem(field + " * 1.0"));
					auto definitions = static_cast<ExpressionDefinitionsEditor*>(dialog->findChild<QWidget*>("calculationDefinitions"));
					definitions->SetDefinitions({ { "half", ScalarValue(.5) } });
					expressions->setItem(1, 0, new QTableWidgetItem(field + " + ${half}"));
					auto output = actions->Actions().front();
					output.text.format = "{:>7.4f} {:>7.4f}";
					actions->SetActions({ output });
					// 必要なときだけ、通常のダイアログを画像にしてレイアウト確認に使う。
					const auto screenshots = qEnvironmentVariable("IVE_CALCULATION_SCREENSHOTS");
					if (choice == 0 && !screenshots.isEmpty())
					{
						auto tabs = dialog->findChild<QTabWidget*>();
						for (int index = 0; index < tabs->count(); ++index)
						{
							tabs->setCurrentIndex(index);
							dialog->grab().save(QDir(screenshots).filePath(QString("calculation-%1.png").arg(index)));
						}
					}
					dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
				});
			Calculate();
			const auto expected = choice == 2 ? " 8.0000  8.5000" : " 4.0000  4.5000";
			if (!inspected || QApplication::clipboard()->text() != expected)
				throw InvalidArg(QString("Calculate input %1: inspected=%2, expected '%3', actual '%4'.")
						.arg(choice)
						.arg(inspected)
						.arg(expected, QApplication::clipboard()->text())
						.toStdString());
		}
		stage = "calculation preset validation and text action editor";
		// Save asのQtコールバックを通す。誤った参照記法を名前に入力しても例外を外へ漏らさない。
		bool invalid_reported = false, saved = false, previewed = false, restored = false;
		const auto previous_preset_count = FileCalculations().size();
		QString saved_preset_id;
		QTimer::singleShot(0, this, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				if (!dialog)
					return;
				auto definitions = static_cast<ExpressionDefinitionsEditor*>(dialog->findChild<QWidget*>("calculationDefinitions"));
				auto actions = static_cast<CalculationActionsEditor*>(dialog->findChild<QWidget*>("calculationActionsEditor"));
				auto expressions = dialog->findChild<QTableWidget*>("calculationExpressions");
				// 前回のExtract選択が復元されるため、この試験で使う元入力へ明示的に戻す。
				dialog->findChild<QComboBox*>("calculationContext0")->setCurrentIndex(0);
				expressions->setRowCount(1);
				expressions->setItem(0, 0, new QTableWidgetItem("rows_x + ${gain}"));
				definitions->SetDefinitions({ { "${gain}", ScalarValue(qint64(2)) } });
				auto click = [](QWidget* parent, const QString& text)
				{
					for (auto button : parent->findChildren<QPushButton*>())
						if (button->text() == text)
						{
							button->click();
							return;
						}
				};
				QTimer::singleShot(0, this, [&]
					{
						if (auto warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
						{
							invalid_reported = warning->text().contains("${gain}") && warning->text().contains("row 1");
							warning->accept();
						}
					});
				click(dialog, "Save as…");
				invalid_reported = invalid_reported && FileCalculations().size() == previous_preset_count && dialog->isVisible();
				definitions->findChild<QTableWidget*>("definitionsTable")->item(0, 0)->setText("gain");
				// Text formattingの編集・プレビューも通常のactionダイアログから行う。
				actions->findChild<QTableWidget*>("calculationActions")->selectRow(0);
				QTimer::singleShot(0, this, [&]
					{
						auto text_dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
						if (!text_dialog || text_dialog->objectName() != "calculationActionSettings")
							return;
						text_dialog->findChild<QPlainTextEdit*>("calculationFormat")->setPlainText("value={0:d}");
						text_dialog->findChild<QPlainTextEdit*>("calculationPrefix")->setPlainText("[\n");
						text_dialog->findChild<QPlainTextEdit*>("calculationSuffix")->setPlainText("\n]");
						text_dialog->findChild<QCheckBox*>("actionTextConsole")->setChecked(false);
						click(text_dialog, "Preview output");
						previewed = text_dialog->findChild<QPlainTextEdit*>("calculationOutputPreview")->toPlainText() == "[\nvalue=6\n]";
						if (const auto path = qEnvironmentVariable("IVE_CALCULATION_SCREENSHOTS"); !path.isEmpty())
							text_dialog->grab().save(QDir(path).filePath("calculation-text-action.png"));
						text_dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
					});
				click(actions, "Edit…");
				const auto expected_actions = EncodeCalculationActions(actions->Actions());
				auto any_order_option = dialog->findChild<QCheckBox*>("calculationAnyOrder");
				any_order_option->setChecked(true);
				QTimer::singleShot(0, this, [&]
					{
						if (auto name = qobject_cast<QInputDialog*>(QApplication::activeModalWidget()))
						{
							name->setTextValue("Calculation save regression");
							name->accept();
						}
					});
				click(dialog, "Save as…");
				auto presets = dialog->findChild<QComboBox*>("calculationPresets");
				saved_preset_id = presets->currentData().toString();
				const auto files = FileCalculations();
				const auto found = std::ranges::find_if(files, [&](const auto& file)
					{
						return file.preset.id == saved_preset_id;
					});
				if (found == files.end())
					throw InvalidArg("Save as must create a discoverable calculation file.");
				const auto& saved_rule = found->preset.selection;
				saved = presets->currentText() == "Calculation save regression" && EncodeCalculationActions(found->preset.actions) == expected_actions &&
					saved_rule.any_order && saved_rule.objects == std::vector<CalculationObjectType>{ { tracing.id, draw.id } };
				actions->SetActions({});
				any_order_option->setChecked(false);
				presets->setCurrentIndex(0);
				presets->setCurrentText("Calculation save regression");
				restored = EncodeCalculationActions(actions->Actions()) == expected_actions && any_order_option->isChecked();
				// 保存内容とは異なる条件で実行し、次回は実行時の値が戻ることを確認する。
				definitions->SetDefinitions({ { "gain", ScalarValue(qint64(3)) } });
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		Calculate();
		if (!invalid_reported || !saved || !previewed || !restored || QApplication::clipboard()->text() != "[\nvalue=7\n]")
			throw InvalidArg("Invalid definition names must keep Calculate open; text actions must preview, save, restore and execute through the GUI.");
		// Preset選択を含む前回の実行を復元する。キャンセルした編集では上書きしない。
		for (int attempt = 0; attempt < 2; ++attempt)
		{
			bool resumed = false;
			QTimer::singleShot(0, this, [&]
				{
					auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					auto presets = dialog->findChild<QComboBox*>("calculationPresets");
					auto expressions = dialog->findChild<QTableWidget*>("calculationExpressions");
					auto definitions = static_cast<ExpressionDefinitionsEditor*>(dialog->findChild<QWidget*>("calculationDefinitions"));
					auto actions = static_cast<CalculationActionsEditor*>(dialog->findChild<QWidget*>("calculationActionsEditor"));
					resumed = presets->currentData().toString() == saved_preset_id && expressions->rowCount() == 1 &&
						expressions->item(0, 0)->text() == "rows_x + ${gain}" &&
						definitions->Definitions() == ExpressionDefinitions{ { "gain", ScalarValue(qint64(3)) } } &&
						actions->Actions().size() == 1 && actions->Actions().front().text.format == "value={0:d}" &&
						dialog->findChild<QCheckBox*>("calculationAnyOrder")->isChecked();
					expressions->item(0, 0)->setText("999");
					dialog->reject();
				});
			Calculate();
			if (!resumed)
				throw InvalidArg("Calculate must resume the complete last successful run, including the selected preset, and discard cancelled edits.");
		}
		QFile::remove(UserCalculationPath(saved_preset_id, "Calculation save regression"));

		// 無関係な入力を持つObjectを同時選択し、GUIの順序変更がrankの割当てへ反映される。
		stage = "calculation crossjoin GUI";
		WorkflowDocument other_workflow;
		other_workflow.id = "calculation_other";
		auto other_input = input, other_extract = first, other_draw = draw;
		fixture.Set(other_workflow, other_input.id, R"([{"y":100}])");
		other_input = other_workflow.nodes[other_input.id];
		other_extract.inputs = { other_input.id };
		std::get<ExtractSettings>(other_extract.settings).columns = { { "x", "rows_y" } };
		other_draw.inputs = { other_extract.id };
		for (const auto& node : { other_input, other_extract, other_draw })
			other_workflow.nodes[node.id] = node;
		PresentWorkflow(ExecuteWorkflow(other_workflow, QDir{}, other_draw.id));
		auto unrelated_root = CurrentSourceItem();
		auto unrelated_actor_state = CurrentActorState();
		// メニューに直接並ぶ候補と、実行時に並べ直されたrankの両方を確認する。
		stage = "calculation selection menu";
		CalculationSelectionRule selection_rule{ { { tracing.id, draw.id }, { other_workflow.id, other_draw.id } } };
		CalculationAction menu_text_action;
		menu_text_action.kind = CalculationAction::Kind::Text;
		QJsonObject ordered{ { "id", "test-ordered" }, { "name", "Ordered calculation" }, { "mode", int(CalculationMode::Combined) },
			{ "expression", "r0:rows_x-r1:rows_y" }, { "selection", EncodeCalculationSelection(selection_rule) },
			{ "actions", EncodeCalculationActions({ menu_text_action }) } };
		auto any_order = ordered;
		selection_rule.any_order = true;
		any_order["name"] = "AnyOrder calculation";
		any_order["id"] = "test-any-order";
		any_order["selection"] = EncodeCalculationSelection(selection_rule);
		const auto ordered_path = UserCalculationPath("test-ordered", "Ordered calculation");
		const auto any_order_path = UserCalculationPath("test-any-order", "AnyOrder calculation");
		WriteCalculationPreset(DecodeCalculationPreset(ordered), ordered_path);
		WriteCalculationPreset(DecodeCalculationPreset(any_order), any_order_path);
		Pick(unrelated_actor_state->actor, 0);
		Pick(trace_actor_state->actor, 0, true);
		QMenu calculation_menu;
		PopulateDrawingContextMenu(&calculation_menu);
		const auto candidates = calculation_menu.findChildren<QAction*>("calculationPreset");
		if (candidates.size() != 1 || candidates.front()->text() != "AnyOrder calculation" || candidates.front()->menu() ||
			calculation_menu.findChild<QAction*>("focusSelection")->isEnabled())
			throw InvalidArg("Context menu must show only matching presets directly and disable multi-object Focus.");
		for (auto action : calculation_menu.actions())
			if (action->text().contains("Put anchor") || action->menu())
				throw InvalidArg("Drawing context menu must not contain Put anchor or a presets submenu.");
		candidates.front()->trigger();
		if (QApplication::clipboard()->text() != "-96")
			throw InvalidArg("AnyOrder must execute in preset order, regardless of click order.");
		ClearPick();
		QMenu empty_menu;
		PopulateDrawingContextMenu(&empty_menu);
		if (empty_menu.findChild<QAction*>("focusSelection")->isEnabled() || !empty_menu.findChildren<QAction*>("calculationPreset").empty())
			throw InvalidArg("Empty selection must have neither Focus nor matching calculation presets.");
		Pick(trace_actor_state->actor, 0);
		QMenu single_menu;
		PopulateDrawingContextMenu(&single_menu);
		if (!single_menu.findChild<QAction*>("focusSelection")->isEnabled())
			throw InvalidArg("Focus remains available for a single selected object.");
		Pick(unrelated_actor_state->actor, 0, true);
		QMenu ordered_menu;
		PopulateDrawingContextMenu(&ordered_menu);
		if (ordered_menu.findChildren<QAction*>("calculationPreset").size() != 2)
			throw InvalidArg("Correct click order must enable both ordered and AnyOrder presets.");
		// 条件のない既存プリセットを開いても、現在の二個の選択を編集・保存用に残す。
		auto unbound = ordered;
		unbound.remove("selection");
		WriteCalculationPreset(DecodeCalculationPreset(unbound), ordered_path);
		QFile::remove(any_order_path);
		bool captured = false;
		QTimer::singleShot(0, this, [&]
			{
				auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
				auto types = dialog->findChild<QTableWidget*>("calculationSelectionTypes");
				captured = types && types->rowCount() == 2 && types->item(0, 0)->text() == tracing.id &&
					types->item(1, 0)->text() == other_workflow.id;
				dialog->reject();
			});
		Calculate("test-ordered");
		const auto remaining_presets = FileCalculations();
		const auto unbound_file = std::ranges::find_if(remaining_presets, [](const auto& file)
			{
				return file.preset.id == "test-ordered";
			});
		if (!captured || unbound_file == remaining_presets.end() || !unbound_file->preset.selection.objects.empty())
			throw InvalidArg("Opening an unbound preset must capture the current selection without changing stored settings on Cancel.");
		QFile::remove(ordered_path);
		Pick(trace_actor_state->actor, 0);
		Pick(unrelated_actor_state->actor, 0, true);
		auto run_combined = [&](const QString& expression_text, const QString& expected, bool reorder)
		{
			QSettings().remove("Calculate/lastRun");
			bool inspected = false;
			QTimer::singleShot(0, this, [&]
				{
					auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					if (!dialog)
						return;
					auto objects = dialog->findChild<QTableWidget*>("calculationObjects");
					auto mode = dialog->findChild<QComboBox*>("calculationMode");
					inspected = objects && objects->rowCount() == int(m_selected.size()) && mode && mode->currentIndex() == int(CalculationMode::Combined);
					if (!inspected)
					{
						dialog->reject();
						return;
					}
					if (reorder)
					{
						objects->selectRow(0);
						for (auto button : dialog->findChildren<QPushButton*>())
							if (button->text() == "Move object down")
								button->click();
					}
					auto expressions = dialog->findChild<QTableWidget*>("calculationExpressions");
					expressions->setRowCount(1);
					expressions->setItem(0, 0, new QTableWidgetItem(expression_text));
					if (const auto path = qEnvironmentVariable("IVE_CALCULATION_SCREENSHOTS"); !path.isEmpty())
						dialog->grab().save(QDir(path).filePath("calculation-crossjoin.png"));
					dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
				});
			Calculate();
			if (!inspected || QApplication::clipboard()->text() != expected)
				throw InvalidArg("Calculate must join unrelated selected objects and preserve the displayed rank order.");
		};
		run_combined("r1:rows_x-r0:rows_y", "-96", true);
		// Anchorを混在させてもデータrankは変わらず、現在位置を参照表から利用できる。
		auto anchor_input = DataSource::FromJson("[{\"x\":5}]", "Calculation anchor");
		auto anchor_root = AddSource(anchor_input, true);
		RenderSpec anchor_spec;
		anchor_spec.position = { "rows_x", "0", "0" };
		AddActor(anchor_root, std::make_unique<RenderPlan>(anchor_input, anchor_spec));
		auto calculation_anchor = CurrentActorState();
		Pick(trace_actor_state->actor, 0);
		Pick(unrelated_actor_state->actor, 0, true);
		Pick(calculation_anchor->actor, 0, true);
		run_combined("r0:rows_x+r1:rows_y-@Position0(0)", "99", false);
		m_collections->setCurrentItem(anchor_root);
		RemoveSelected();
		m_collections->setCurrentItem(unrelated_root);
		RemoveSelected();
		Pick(trace_actor_state->actor, 0);
		QSettings().remove("Calculate/lastRun");
		QSettings().remove("Calculate/format");
		// 一覧は履歴ではなく、表示中のSourceが保持する入力を反映する。
		const auto listed = m_files->rowCount();
		QFile extra_file(dir.filePath("file-view.json"));
		if (!extra_file.open(QIODevice::WriteOnly))
			throw InvalidArg("Cannot create File View fixture.");
		extra_file.write("[{\"x\":1}]");
		extra_file.close();
		auto extra_source = AddSource(DataSource::Load(extra_file.fileName(), {}, "IVEFixture"));
		if (m_files->rowCount() != listed + 1)
			throw InvalidArg("File View did not add a newly loaded source.");
		m_collections->setCurrentItem(extra_source);
		RemoveSelected();
		if (m_files->rowCount() != listed)
			throw InvalidArg("File View retained a source removed from Workflow View.");

		stage = "independent workflow documents";
		// ツールバーにある操作だけを取り出して、メニューを辿った順序と比較する。
		QList<QAction*> menu_actions;
		auto collect_actions = [&](auto&& self, const QList<QAction*>& actions) -> void
		{
			for (auto action : actions)
			{
				menu_actions.append(action);
				if (action->menu())
					self(self, action->menu()->actions());
			}
		};
		collect_actions(collect_actions, menuBar()->actions());
		qsizetype previous_index = -1;
		for (auto action : toolbar->actions())
		{
			if (action->isSeparator())
				continue;
			if (auto button = qobject_cast<QToolButton*>(toolbar->widgetForAction(action)))
				action = button == open ? open->menu()->menuAction() : button->defaultAction();
			const auto index = menu_actions.indexOf(action);
			if (index < 0)
				continue;
			if (index <= previous_index)
				throw InvalidArg("Toolbar actions must follow the menu order.");
			previous_index = index;
		}
		auto new_graph = findChild<QToolButton*>("newWorkflowButton");
		auto rerun_graph = findChild<QToolButton*>("rerunWorkflowButton");
		auto edit_graph = findChild<QToolButton*>("editWorkflowButton");
		if (!rerun_graph || rerun_graph->defaultAction() != m_rerun_workflow || rerun_graph->isEnabled() != m_rerun_workflow->isEnabled() ||
			new_graph->toolButtonStyle() != Qt::ToolButtonTextBesideIcon ||
			std::abs(new_graph->width() - edit_graph->width()) > 1 || std::abs(new_graph->width() - rerun_graph->width()) > 1 ||
			!(new_graph->x() < rerun_graph->x() && rerun_graph->x() < edit_graph->x()))
			throw InvalidArg("New, Rerun and Edit workflow buttons must share actions and appear in order with equal widths.");
		m_collections->setCurrentItem(trace_item);
		m_workflow->SetDocument({}, QDir{}, false);
		OpenWorkflow();
		if (m_workflow->Document() != tracing || !findChild<QAction*>("editWorkflow")->isEnabled())
			throw InvalidArg("Editing a Scene must open its own generating workflow.");
		// 作業中のグラフは別のファイルを開いても、描画を検索しても書き換えない。
		const auto editing = m_workflow->Document();
		const auto original_actor = trace_actor_state->actor;
		OpenFile(file.fileName(), true, "series");
		if (m_workflow->Document() != editing || trace_actor_state->actor != original_actor)
			throw InvalidArg("Opening another workflow changed the editor draft or an existing actor.");
		m_collections->setCurrentItem(trace_item);
		Find();
		m_find_focus->setChecked(false);
		m_find_definitions = { { "target", ScalarValue(qint64(4)) } };
		m_find_expression->setPlainText("rows_x == ${target}");
		FindMatches(FindMode::All);
		if (m_find_source->currentIndex() != 0 || m_find_sources[0] != traced.origins[draw.id].first() ||
			m_selected.size() != 1 || m_selected[0].position != Bpos{ 0 })
			throw InvalidArg("Find must default to the original input and map hits back to the drawing.");
		m_find_source->setCurrentIndex(1);
		m_find_expression->setPlainText("x == 4");
		FindMatches(FindMode::All);
		if (m_selected.size() != 1)
			throw InvalidArg("Find cannot search the intermediate Extract.");
		m_find_source->setCurrentIndex(2);
		m_find_expression->setPlainText("x == 8");
		FindMatches(FindMode::All);
		if (m_selected.size() != 1 || m_workflow->Document() != editing)
			throw InvalidArg("Find cannot search the final Extract without changing the workflow.");
		// 画面で最後に選んだ最終Extractより、MCPで明示した中間Extractを優先する。
		ControlView({ { "operation", "find_rows" }, { "actor_id", ViewId(trace_item) },
			{ "data_id", m_find_sources[1]->data_id }, { "expression", "x == 4" }, { "focus", false } });
		Find();
		if (m_find_source->currentIndex() != 1 || m_find_expression->toPlainText() != "x == 4" || !m_find_last)
			throw InvalidArg("Remote search must preserve the intermediate Extract and the matching position.");
		m_finder->hide();
		m_collections->setCurrentItem(SourceItem(trace_item));
		if (findChild<QAction*>("editWorkflow")->isEnabled() || !findChild<QAction*>("newWorkflow")->isEnabled())
			throw InvalidArg("Only Scene/Actor selection may enable editing its workflow.");
		NewWorkflow();
		if (!m_workflow->Document().nodes.isEmpty())
			throw InvalidArg("New workflow must open an empty document.");
		auto add_node = m_workflow->findChild<QToolButton*>("addWorkflowNode");
		if (!add_node || add_node->popupMode() != QToolButton::InstantPopup)
			throw InvalidArg("Add node must offer its types in a dropdown menu.");
		add_node->menu()->actions().first()->trigger();
		if (m_workflow->Document().nodes.size() != 1)
			throw InvalidArg("Node dropdown did not add the selected type.");
		QTimer::singleShot(0, this, []
			{
				if (auto question = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
					question->button(QMessageBox::Yes)->click();
			});
		m_workflow->findChild<QPushButton*>("clearWorkflowNodes")->click();
		if (!m_workflow->Document().nodes.isEmpty() || trace_actor_state->actor != original_actor || m_page->buttonSymbols() != QAbstractSpinBox::NoButtons)
			throw InvalidArg("Clearing editor nodes must leave rendered data intact; page controls must have no spin arrows.");
		m_workflow->close();
		NewWorkflow();
		add_node->menu()->actions().first()->trigger();
		// アプリ終了もEditor終了と同じ確認を経由し、キャンセルなら両方とも残す。
		bool warned = false;
		QTimer::singleShot(0, this, [&]
			{
				if (auto question = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
				{
					warned = true;
					question->button(QMessageBox::Cancel)->click();
				}
			});
		if (close() || !warned || !m_workflow->isVisible() || m_workflow->Document().nodes.isEmpty())
			throw InvalidArg("Cancelling an unsaved workflow close must keep the application and document open.");
		QTimer::singleShot(0, this, []
			{
				if (auto question = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
					question->button(QMessageBox::Discard)->click();
			});
		if (!m_workflow->close() || !m_workflow->Document().nodes.isEmpty())
			throw InvalidArg("Discard must close and clear the editor.");

		stage = "shared input lifetime";
		// Openと編集後のRunを同じSourceに並べ、各Sceneと入力実体の寿命を個別に確認する。
		const auto lifetime_path = dir.filePath("lifetime.series");
		if (!QFile::copy(file.fileName(), lifetime_path))
			throw InvalidArg("Cannot create input lifetime fixture.");
		OpenFile(lifetime_path, true, "series");
		const auto first_item = m_collections->currentItem();
		const auto first_root = CurrentSourceItem();
		std::weak_ptr<DataSource> lifetime = m_sources.at(first_root).first();
		OpenFile(lifetime_path, true, "series");
		const auto second_item = m_collections->currentItem();
		if (m_actor_states.at(second_item)->scene_id != m_actor_states.at(first_item)->scene_id + 1)
			throw InvalidArg("Draws without a Scene node must consume exactly one Scene number per run.");
		if (CurrentSourceItem() != first_root || m_sources.at(CurrentSourceItem()).first() != lifetime.lock())
			throw InvalidArg("Independent opens must share the same loaded input.");
		OpenWorkflow();
		auto edited_document = m_workflow->Document();
		edited_document.name = "Edited input lifetime workflow";
		for (auto& value : edited_document.nodes)
			if (value.Type() == "Filter")
				value.Get<FilterSettings>().expression = "1";
		m_workflow->SetDocument(edited_document, SelectedWorkflow()->base, false);
		m_workflow->findChild<QPushButton*>("workflowRun")->click();
		const auto third_item = m_collections->currentItem();
		const auto third_root = CurrentSourceItem();
		if (third_root != first_root || m_sources.at(third_root).first() != lifetime.lock() ||
			!third_item->parent()->text(0).contains(edited_document.name) || third_root->text(0).contains(edited_document.name) ||
			!third_root->text(0).contains("IVESeries") || !third_root->toolTip(0).contains(lifetime_path))
			throw InvalidArg("Editing and running a workflow must not reread shared input.");
		m_collections->setCurrentItem(first_item);
		RemoveSelected();
		if (lifetime.expired() || !m_sources.contains(first_root))
			throw InvalidArg("Removing the last Scene must retain its Source and input.");
		m_collections->setCurrentItem(second_item);
		RemoveSelected();
		m_collections->setCurrentItem(third_item);
		// Raw Value Viewと検索候補を開いた場合も、最後のSource削除時には参照を解放する。
		Find();
		if (CurrentActorState()->positions.size())
			Pick(CurrentActorState()->actor, 0);
		RemoveSelected();
		if (lifetime.expired() || !m_sources.contains(first_root) || first_root->childCount() != 0)
			throw InvalidArg("The Source must retain its input after all three Scenes are removed.");
		m_collections->setCurrentItem(first_root);
		RemoveSelected();
		if (!lifetime.expired())
			throw InvalidArg("Deleting every Source must release input, including view and search references.");
		m_finder->hide();

		stage = "independent inputs within one group";
		// 複数入力の一部だけが描画に残っていても、Sourceは全入力を保持する。
		WorkflowDocument independent;
		for (const auto& id : { QString("left"), QString("right") })
		{
			const auto path = dir.filePath(id + ".series");
			if (!QFile::copy(file.fileName(), path))
				throw InvalidArg("Cannot create independent input fixture.");
			WorkflowNode input;
			input.id = id + "_path";
			input.settings = FilePathSettings{ path };
			independent.nodes[input.id] = input;
			WorkflowNode reader;
			reader.id = id;
			reader.settings = ReaderSettings{ "IVESeries" };
			reader.inputs = { input.id };
			independent.nodes[reader.id] = reader;
			WorkflowNode drawing;
			drawing.id = id + "_draw";
			// 入力の共有を調べるReader直結のDrawには、標準WorkflowのFilter条件を持ち込まない。
			auto spec = test::SampleDrawing("series");
			spec.filter = "1";
			drawing.settings = DrawingSettings(spec);
			drawing.inputs = { reader.id };
			independent.nodes[drawing.id] = drawing;
		}
		PresentWorkflow(ExecuteWorkflow(independent, QDir{}, {}, &m_workflow_cache));
		const auto independent_root = CurrentSourceItem();
		std::weak_ptr<DataSource> left = m_sources.at(independent_root).value("left");
		std::weak_ptr<DataSource> right = m_sources.at(independent_root).value("right");
		select("left_draw");
		if (independent_root->childCount() != 1 || independent_root->child(0)->childCount() != 2)
			throw InvalidArg("Independent Draw nodes from one execution belong to one Scene.");
		// 片側だけを実行した場合は、同じコンテナを共有していても別の入力集合になる。
		PresentWorkflow(ExecuteWorkflow(independent, QDir{}, "left_draw", &m_workflow_cache));
		const auto subset = CurrentSourceItem();
		if (subset == independent_root || m_sources.at(subset).size() != 1)
			throw InvalidArg("An input subset must have its own Source.");
		auto duplicate = independent;
		duplicate.nodes["right"].inputs = { "left_path" };
		PresentWorkflow(ExecuteWorkflow(duplicate, QDir{}, {}, &m_workflow_cache));
		if (CurrentSourceItem() != subset || subset->childCount() != 2 || SelectedWorkflow()->inputs.size() != 2)
			throw InvalidArg("Two Reader aliases for one container must match the singleton Source.");
		m_collections->setCurrentItem(subset);
		RemoveSelected();
		// ノード名を入れ替えた別文書でもSourceを共有し、固定入力にはその文書の対応を使う。
		auto renamed = independent;
		renamed.nodes["left"].inputs = { "right_path" };
		renamed.nodes["right"].inputs = { "left_path" };
		PresentWorkflow(ExecuteWorkflow(renamed, QDir{}, {}, &m_workflow_cache));
		if (CurrentSourceItem() != independent_root || SelectedWorkflow()->inputs["left"] != right.lock() ||
			SelectedWorkflow()->inputs["right"] != left.lock())
			throw InvalidArg("Renamed inputs must retain their run-local bindings under the same Source.");
		const auto renamed_scene = m_collections->currentItem()->parent();
		m_collections->setCurrentItem(renamed_scene);
		RerunWorkflow();
		if (CurrentSourceItem() != independent_root || m_collections->currentItem() == renamed_scene ||
			m_collections->currentItem()->childCount() != 2 || SelectedWorkflow()->inputs["left"] != right.lock())
			throw InvalidArg("Rerunning a Scene must restore all Draw branches and its own Reader bindings.");
		RemoveSelected();
		m_collections->setCurrentItem(renamed_scene);
		RemoveSelected();
		select("left_draw");
		RemoveSelected();
		if (left.expired() || right.expired() || m_sources.at(independent_root).size() != 2)
			throw InvalidArg("Removing a Scene must preserve every input retained by its Source.");
		select("right_draw");
		RemoveSelected();
		if (left.expired() || right.expired() || !m_sources.contains(independent_root))
			throw InvalidArg("An empty Source must retain all of its inputs.");
		m_collections->setCurrentItem(independent_root);
		RemoveSelected();
		if (!left.expired() || !right.expired())
			throw InvalidArg("Explicit Source removal must release all independent inputs.");

		stage = "calculation actions";
		CalculationSettings calculations;
		calculations.expressions = { "rows_x", "rows_x+1", "rows_x+2", "rows_x+3", "9007199254740993i64", "\"日本語\"" };
		const auto calculation_input = traced.origins[draw.id].first();
		const auto calculated = CalculateRows({ { { calculation_input, Bpos{ 0 } }, {} },
												  { { calculation_input, Bpos{ 1 } }, {} } },
			calculations);
		CalculationAction anchor_action;
		anchor_action.name = "Mapped calculation anchors";
		anchor_action.anchor.shape = Shape::Cube;
		anchor_action.anchor.position = { "${VAR1}", "${VAR2}", "${VAR3}" };
		anchor_action.anchor.scale = { "${VAR0}", "${VAR1}", "2" };
		anchor_action.anchor.direction = { "0", "1", "0" };
		anchor_action.anchor.color = { "0.2", "0.4", "0.6" };
		anchor_action.anchor.alpha = "0.25";
		const auto saved_actions = EncodeCalculationActions({ anchor_action, anchor_action });
		if (EncodeCalculationActions(DecodeCalculationActions(saved_actions)) != saved_actions)
			throw InvalidArg("Calculation action presets must preserve command order and all anchor attributes.");
		const auto previous_clipboard = QApplication::clipboard()->text();
		const auto anchor_camera = m_renderer->GetCameraPosition(), anchor_focal = m_renderer->GetFocalPoint();
		const auto anchor_zoom = m_renderer->GetParallelScale();
		ApplyCalculationActions({ anchor_action }, calculated);
		if (m_renderer->GetCameraPosition() != anchor_camera || m_renderer->GetFocalPoint() != anchor_focal ||
			m_renderer->GetParallelScale() != anchor_zoom || !CurrentSourceItem()->isHidden() || CurrentActorState()->workflow)
			throw InvalidArg("Calculated anchors must preserve the view and remain outside Workflow View.");
		if (QApplication::clipboard()->text() != previous_clipboard)
			throw InvalidArg("An anchor action must not perform implicit text output.");
		const auto anchors_actor_state = CurrentActorState();
		for (auto tree : { m_collections, m_anchors })
		{
			const int column = tree == m_collections ? 2 : 3;
			if (tree->header()->stretchLastSection() || tree->columnWidth(column) != 24 ||
				!tree->headerItem()->text(column).isEmpty() || tree->headerItem()->icon(column).isNull() ||
				!tree->styleSheet().contains("invisible.svg"))
				throw InvalidArg("Workflow and Anchor visibility columns must share compact eye indicators without trailing stretch.");
		}
		// リソースに埋め込まれた画像も検証し、素材だけ更新して古い画像が残ることを防ぐ。
		const QDir resources(QFileInfo(QString::fromUtf8(__FILE__)).absoluteDir().filePath("../Resources"));
		if (resources.exists())
			for (const auto& theme : { QString("Icons"), QString("IconsDark") })
			{
				QFile source(resources.filePath(theme + "/invisible.svg"));
				QFile embedded(theme == "Icons" ? ":/icons/invisible.svg" : ":/icons-dark/invisible.svg");
				if (!source.open(QIODevice::ReadOnly) || !embedded.open(QIODevice::ReadOnly) || source.readAll() != embedded.readAll())
					throw InvalidArg("The application must embed the current invisible icon for both themes.");
			}
		if (const auto path = qEnvironmentVariable("IVE_CALCULATION_SCREENSHOTS"); !path.isEmpty())
		{
			findChild<QDockWidget*>("anchorsDock")->raise();
			QApplication::processEvents();
			m_anchors->grab().save(QDir(path).filePath("anchor-visibility.png"));
			findChild<QDockWidget*>("collectionsDock")->raise();
			QApplication::processEvents();
			m_collections->grab().save(QDir(path).filePath("workflow-visibility.png"));
		}
		const auto center = anchors_actor_state->actor->GetCenter(0);
		const auto& result_tree = anchors_actor_state->plan->Source().tree;
		if (result_tree[0][result_tree.GetPlaceholder("rows_v4")].i64() != INT64_C(9007199254740993) ||
			result_tree[0][result_tree.GetPlaceholder("rows_v5")].str() != "日本語")
			throw InvalidArg("Action inputs must preserve integer precision and text without serialization.");
		if (anchors_actor_state->positions.size() != 2 || center[0] != 2 || center[1] != 3 || center[2] != 4 ||
			anchors_actor_state->plan->Spec().shape != Shape::Cube || anchors_actor_state->plan->Spec().alpha != "0.25")
			throw InvalidArg("Calculated anchors must map arbitrary result indices to shape, position and opacity.");
		m_collections->setCurrentItem(CurrentSourceItem());
		RemoveSelected();

		// 同じ計算結果を異なる書式・出力先で利用でき、クリップボードは最後の指定actionに従う。
		CalculationAction text_action;
		text_action.kind = CalculationAction::Kind::Text;
		text_action.name = "JSON output";
		text_action.text = { "{{\"x\":{0},\"y\":{1}}}", ",\n", "\t", "[\n", "\n]" };
		text_action.to_clipboard = false;
		auto second_text = text_action;
		second_text.name = "First result";
		second_text.each_result = false;
		second_text.text = { "{4:d}|{5}", "\n", "\t", "", "" };
		second_text.to_console = false;
		second_text.to_clipboard = true;
		const auto text_actions = EncodeCalculationActions({ text_action, second_text });
		if (EncodeCalculationActions(DecodeCalculationActions(text_actions)) != text_actions)
			throw InvalidArg("Text actions must preserve formats, scopes, destinations and order.");
		const auto formatted = FormatCalculationResult(calculated, text_action.text);
		ApplyCalculationActions({ text_action, second_text }, calculated);
		if (!m_console->toPlainText().endsWith(formatted) || QApplication::clipboard()->text() != "9007199254740993|日本語")
			throw InvalidArg("Text actions must independently format the original typed results for each destination.");
		// 後続の不正な書式は、先行するAnchorやテキスト出力を変更する前に検出する。
		auto invalid_text = text_action;
		invalid_text.text.format = "{99}";
		const auto console_before = m_console->toPlainText();
		const auto scenes_before = m_actor_states.size();
		bool format_rejected = false;
		try
		{
			ApplyCalculationActions({ text_action, anchor_action, invalid_text }, calculated);
		}
		catch (const adapt::Exception&)
		{
			format_rejected = true;
		}
		if (!format_rejected || m_actor_states.size() != scenes_before || m_console->toPlainText() != console_before)
			throw InvalidArg("Invalid text formats must be checked before applying any calculation actions.");

		// 計算元とは別の入力グループを選び、名前付き条件と計算値を確認してから再実行する。
		auto action_document = tracing;
		action_document.id = "calculation_action_target";
		action_document.name = "Calculation action target";
		auto& action_filter = action_document.nodes[cut.id].Get<FilterSettings>();
		action_filter.presets = { { "Above", "rows_x > ${threshold}", { { "threshold", ScalarValue(qint64(0)) } } } };
		PresentWorkflow(ExecuteWorkflow(action_document, QDir{}));
		const auto action_root = CurrentSourceItem();
		const auto action_input = m_sources.at(action_root).first();
		CalculationAction drawing_action;
		drawing_action.kind = CalculationAction::Kind::Drawing;
		drawing_action.each_result = false;
		drawing_action.workflow = action_document.id;
		drawing_action.drawing = draw.id;
		drawing_action.filter = cut.id;
		drawing_action.preset = "Above";
		drawing_action.parameters = { { "threshold", ScalarValue(QString("${VAR2}")) } };
		bool source_chosen = false, parameters_confirmed = false;
		QTimer respond;
		respond.setInterval(5);
		connect(&respond, &QTimer::timeout, this, [&]
			{
				auto modal = QApplication::activeModalWidget();
				if (auto source = qobject_cast<QInputDialog*>(modal))
				{
					source_chosen = true;
					source->accept();
				}
				else if (modal && modal->objectName() == "workflowParameters")
				{
					respond.stop();
					parameters_confirmed = modal->findChild<QLineEdit*>(cut.id + "/parameters/threshold")->text() == "3";
					modal->findChild<QDialogButtonBox*>()->button(parameters_confirmed ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
				}
			});
		const auto scene_count = m_actor_states.size();
		respond.start();
		ApplyCalculationActions({ drawing_action }, calculated);
		respond.stop();
		if (!source_chosen || !parameters_confirmed || m_actor_states.size() != scene_count + 1 || CurrentSourceItem() != action_root ||
			m_sources.at(action_root).first() != action_input || CurrentActorState()->positions.size() != 1)
			throw InvalidArg("Drawing actions must confirm mapped parameters and reuse the chosen input group.");
		m_collections->setCurrentItem(action_root);
		RemoveSelected();
	}
	catch (const std::exception& error)
	{
		throw std::runtime_error(std::string(stage) + ": " + error.what());
	}
}
} // namespace adapt::ive
