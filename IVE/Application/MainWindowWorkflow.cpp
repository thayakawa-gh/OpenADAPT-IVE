#include <IVE/Application/MainWindow.h>
#include <IVE/Plot/PlotView.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/WorkflowDisplay.h>
#include <IVE/Workflow/Editor/WorkflowParameters.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <QJsonDocument>
#include <QTreeWidget>
#include <QInputDialog>

namespace adapt::ive
{
WorkflowEditor& MainWindow::Workflow()
{
	if (!m_workflow)
		m_workflow = new WorkflowEditor(this, [this](const WorkflowResult& result)
			{
				PresentWorkflow(result);
			},
			&m_workflow_cache);
	return *m_workflow;
}
std::shared_ptr<const WorkflowDefinition> MainWindow::SelectedWorkflow() const
{
	if (const auto actor_state = CurrentActorState())
		return actor_state->workflow;
	auto item = m_collections->currentItem();
	if (item && item->data(0, PlotRole).isValid())
		item = item->parent();
	if (item && item->parent())
		return item->data(0, WorkflowDefinitionRole).value<std::shared_ptr<const WorkflowDefinition>>();
	const auto found = m_source_workflows.find(CurrentSourceItem());
	return found == m_source_workflows.end() ? nullptr : found->second;
}
void MainWindow::NewWorkflow()
{
	if (!Workflow().SetDocument({}, QDir{}))
		return;
	m_workflow->show();
	m_workflow->raise();
	m_workflow->activateWindow();
}
void MainWindow::OpenWorkflow()
{
	const auto selected = SelectedWorkflow();
	if (!selected || m_collections->currentItem() == CurrentSourceItem())
		return;
	const auto& definition = *selected;
	if (!Workflow().SetDocument(definition.document, definition.base, true, definition.file_name))
		return;
	m_workflow->show();
	const auto item = m_collections->currentItem();
	m_workflow->FocusNodes(item->data(0, WorkflowRouteRole).toStringList());
	m_workflow->raise();
	m_workflow->activateWindow();
}

QJsonObject MainWindow::RunWorkflow(const WorkflowDocument& document, const QDir& base)
{
	// 編集中の文書を差し替えず、通常の実行と同じ入力キャッシュ、描画確認、Sceneへの登録を使う。
	const auto result = ExecuteWorkflowInteractive(this, document, base, m_workflow_cache);
	if (result.inputs.isEmpty())
		throw InvalidArg("No Reader input reached the Workflow View. Connect a Reader to a Draw or Plot node.");
	// 同名の過去の実行と取り違えず、今回登録したSceneだけを報告する。
	const auto group = PresentWorkflow(result);
	return { { "source_id", ViewId(group->parent()) }, { "source", group->parent()->text(0) },
		{ "scene_id", ViewId(group) }, { "scene", group->text(0) }, { "actors", DescribeActors(group) }, { "plots", DescribePlots(group) } };
}

QTreeWidgetItem* MainWindow::PresentWorkflow(const WorkflowResult& result)
{
	const auto item = m_collections->currentItem();
	const auto selected_run = item && item != CurrentSourceItem() ? item->data(0, WorkflowRunRole).toULongLong() : 0;
	QMap<QString, QString> previous_keys;
	for (const auto& [actor, actor_state] : m_actor_states)
		if (actor->data(0, WorkflowRunRole).toULongLong() == selected_run && actor_state->page < size_t(actor_state->event_keys.size()))
			previous_keys[actor->data(0, SceneNodeRole).toString()] = actor_state->event_keys.at(actor_state->page);
	auto display = PrepareWorkflowDisplay(result, previous_keys, [this](const RenderPlan& plan, size_t page)
		{
			if (!ConfirmDrawing(plan, page))
				throw InvalidArg("Workflow drawing cancelled.");
		});
	return PublishWorkflow(std::move(display));
}

QTreeWidgetItem* MainWindow::PublishWorkflow(WorkflowDisplay display)
{
	// ここでは構築済みActorと来歴を画面へ登録する。データ走査・式評価は準備段階で完了している。
	const auto& result = display.result;
	WorkflowSources inputs;
	for (const auto& origins : result.origins)
		inputs.insert(origins);
	if (result.inputs.isEmpty())
		return nullptr;
	const auto selected = m_collections->currentItem();
	auto definition = std::make_shared<WorkflowDefinition>(*result.workflow);
	definition->inputs = inputs;
	// ノード名は文書内の参照名にすぎない。同じ実体を重複なく集め、順序に依存せず完全一致を調べる。
	auto containers = [](const WorkflowSources& sources)
	{
		QSet<const DataSource*> values;
		for (const auto& source : sources)
			values.insert(source.get());
		return values;
	};
	QTreeWidgetItem* root = nullptr;
	{
		const auto required = containers(result.inputs);
		for (const auto& [item, sources] : m_sources)
			if (!m_anchor_sources.contains(item) && containers(sources) == required)
			{
				root = item;
				break;
			}
	}
	const bool new_source = !root;
	const QSignalBlocker block(m_collections);
	if (new_source)
		root = AddSourceGroup(result.inputs);
	const auto run = m_next_workflow_run++;
	const auto scene_id = m_next_scene_id++;
	auto scene_item = AddSceneItem(root, scene_id);
	const QVariant snapshot = QVariant::fromValue(std::shared_ptr<const WorkflowDefinition>(definition));
	// 読込のみの実行にもSceneを残し、そのWorkflowを選んで再実行できるようにする。
	scene_item->setData(0, WorkflowDefinitionRole, snapshot);
	QList<QTreeWidgetItem*> added;
	auto remove_actor = [&](QTreeWidgetItem* item)
	{
		auto& actor_state = *m_actor_states.at(item);
		if (m_find_actor_state == &actor_state)
			m_find_actor_state = nullptr;
		RemoveRenderedActor(actor_state);
		m_actor_states.erase(item);
		delete item;
	};
	try
	{
		for (auto& p : display.drawings)
		{
			const auto& draw = p.draw;
			auto item = AddPreparedActor(root, std::move(p.plan), std::move(p.rendered), scene_id, p.page);
			added.append(item);
			auto& actor_state = *m_actor_states.at(item);
			actor_state.inputs = result.origins.value(draw.node);
			actor_state.workflow = definition;
			actor_state.page_node = draw.scene;
			actor_state.event_keys = std::move(p.event_keys);
			item->setData(0, WorkflowRouteRole, result.routes.value(draw.node));
			item->setData(0, OutputNodeRole, draw.node);
			item->setData(0, SceneNodeRole, draw.scene);
			item->setData(0, WorkflowRunRole, run);
			item->setText(0, draw.node + " (" + item->text(0) + ")");
		}
	}
	catch (...)
	{
		m_collections->setCurrentItem(nullptr);
		ClearPick();
		for (auto item : added)
			remove_actor(item);
		delete scene_item;
		if (new_source)
		{
			m_sources.erase(root);
			delete root;
			UpdateFileTable();
		}
		m_collections->setCurrentItem(selected);
		SelectCurrent();
		Refresh();
		throw;
	}
	ClearPick();
	for (int i = 0; i < scene_item->childCount(); ++i)
		m_actor_states.at(scene_item->child(i))->workflow = definition;
	auto route = scene_item->data(0, WorkflowRouteRole).toStringList();
	route.append(result.routes.keys());
	route.removeDuplicates();
	scene_item->setData(0, WorkflowRouteRole, route);
	scene_item->setData(0, WorkflowRunRole, run);
	scene_item->setData(0, WorkflowDefinitionRole, snapshot);
	const auto& document = definition->document;
	auto name = document.name.isEmpty() ? definition->file_name : document.name;
	if (name.isEmpty())
		name = document.id;
	// Drawに渡る時点では選択済みなので、条件は実行したFilterから取得する。
	// ツリーの選択やページ切替のたびに設定を書式化し直さない。
	QStringList presets, conditions;
	for (const auto& id : route)
	{
		const auto node = document.nodes.constFind(id);
		if (node == document.nodes.cend())
			continue;
		if (const auto filter = std::get_if<FilterSettings>(&node->settings))
		{
			if (!filter->preset.isEmpty())
				presets.append(filter->preset);
			conditions.append(id + ": " + filter->expression);
			if (!filter->parameters.isEmpty())
				conditions.append(QString::fromUtf8(QJsonDocument(EncodeDefinitions(filter->parameters)).toJson(QJsonDocument::Compact)));
		}
		else if (node->edit_on_rerun && node->Type() != "Reader")
		{
			const auto settings = EncodeWorkflowSettings(node->settings);
			conditions.append(id + ": " + QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact)));
		}
	}
	presets.removeDuplicates();
	scene_item->setData(0, ConditionsRole, conditions);
	scene_item->setText(0, (name.isEmpty() ? "Untitled workflow" : name) + QString(" [run %1]").arg(run) + (presets.isEmpty() ? QString{} : " · " + presets.join(", ")));
	// Sceneの目は配下のDrawだけを対象とし、個々のPlotは専用のアイコンで開く。
	if (!display.plots.empty())
	{
		for (const auto& plot : display.plots)
			AddPlotItem(scene_item, plot, result.routes.value(plot->node));
		if (added.isEmpty())
			scene_item->setData(2, Qt::CheckStateRole, {});
		scene_item->setExpanded(true);
	}
	m_source_workflows[root] = definition;
	root->setData(0, WorkflowRouteRole, route);
	root->setExpanded(true);
	m_collections->setCurrentItem(added.isEmpty() ? scene_item : added.last());
	SelectCurrent();
	if (!display.plots.empty())
	{
		m_plot_view->show();
		m_plot_view->raise();
	}
	UpdateAnchors();
	Refresh();
	return scene_item;
}

void MainWindow::RerunWorkflow()
{
	auto item = m_collections->currentItem();
	auto root = CurrentSourceItem();
	// Sourceに複数の実行がある場合は、条件の初期値に使うSceneを選ぶ。
	if (root && item == root && root->childCount() > 1)
	{
		QStringList labels;
		for (int i = 0; i < root->childCount(); ++i)
			labels.append(QString("%1. %2").arg(i + 1).arg(root->child(i)->text(0)));
		bool accepted = false;
		auto choice = QInputDialog::getItem(this, "Rerun with conditions", "Scene", labels, 0, false, &accepted);
		if (!accepted)
			return;
		item = root->child(labels.indexOf(choice));
		m_collections->setCurrentItem(item);
	}
	if (root && item == root && root->childCount() == 1)
		item = root->child(0);
	const bool output = m_actor_states.contains(item) || (item && item->data(0, PlotRole).isValid());
	const auto node = item ? item->data(0, OutputNodeRole).toString() : QString{};
	const auto scene_node = item ? item->data(0, SceneNodeRole).toString() : QString{};
	const auto definition = item && item != root && !output ? item->data(0, WorkflowDefinitionRole).value<std::shared_ptr<const WorkflowDefinition>>() : SelectedWorkflow();
	if (!definition || !root)
		return;
	try
	{
		auto document = definition->document;
		// 選択した出力の依存だけを編集・実行する。Editorの作業中文書には触れない。
		const auto route = item->data(0, WorkflowRouteRole).toStringList();
		const QSet<QString> scope(route.begin(), route.end());
		if (!EditWorkflowParameters(this, document, definition->base, WorkflowOperation::Rerun, scope))
			return;
		auto execution = document;
		if (!scope.isEmpty())
			for (const auto& id : execution.nodes.keys())
				if (!scope.contains(id))
					execution.nodes.remove(id);
		WorkflowCache cache;
		// キャッシュではなく、この比較グループが保持する入力を固定して再実行する。
		const auto& fixed_inputs = definition->inputs;
		auto result = ExecuteWorkflowInteractive(this, execution, definition->base, cache, &fixed_inputs);
		result.workflow = std::make_shared<WorkflowDefinition>(WorkflowDefinition{ document, definition->base, {}, definition->file_name });
		PresentWorkflow(result);
	}
	catch (const adapt::Exception& error)
	{
		// 式の評価失敗や実行中のキャンセルでも、現在の選択と描画を残す。
		ShowError(error.what());
		return;
	}
	catch (const std::exception& error)
	{
		ShowError(error.what());
		return;
	}
	// 新しい実行の中で元と同じ粒度の項目を選ぶ。経路の一部だけならSource自体も変わり得る。
	auto current = m_collections->currentItem();
	auto group = m_actor_states.contains(current) ? current->parent() : current;
	if (!output)
		m_collections->setCurrentItem(group);
	else
		for (int i = 0; i < group->childCount(); ++i)
		{
			auto child = group->child(i);
			if (child->data(0, OutputNodeRole).toString() == node && child->data(0, SceneNodeRole).toString() == scene_node)
			{
				m_collections->setCurrentItem(child);
				break;
			}
		}
}
} // namespace adapt::ive
