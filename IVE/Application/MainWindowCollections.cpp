#include <IVE/Application/MainWindow.h>
#include <IVE/Plot/PlotView.h>
#include <IVE/Application/InteractorStyle.h>
#include <Renderer/Core/Renderer.h>
#include <QSignalBlocker>
#include <QToolButton>
#include <QTreeWidget>
#include <QTableWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>

namespace adapt::ive
{

QString MainWindow::ViewId(const QTreeWidgetItem* item)
{
	// 表示名の変更やツリーの並べ替えで参照先を変えない。項目を削除したときにIDも失効する。
	return item->data(0, ViewIdRole).toString();
}

QJsonArray MainWindow::DescribeActors(QTreeWidgetItem* group) const
{
	QJsonArray actors;
	for (int i = 0; i < group->childCount(); ++i)
	{
		const auto item = group->child(i);
		if (!m_actor_states.contains(item))
			continue;
		const auto& actor_state = *m_actor_states.at(item);
		// 行を再走査せず、画面と同じ0始まりのページ番号とそのページの行数を返す。
		const auto count = actor_state.plan->PageCount();
		const auto& spec = actor_state.plan->Spec();
		QJsonObject actor{ { "actor_id", ViewId(item) }, { "data_id", actor_state.plan->Source().data_id },
			{ "node", item->data(0, OutputNodeRole).toString() }, { "shape", int(spec.shape) },
			{ "layer", int(spec.layer) }, { "page_layer", int(spec.page_layer) },
			{ "name", item->text(0) }, { "current", item == m_collections->currentItem() },
			{ "checked", item->checkState(2) == Qt::Checked }, { "visible", actor_state.actor->IsVisible() }, { "page_count", qint64(count) } };
		if (actor_state.page < count)
		{
			actor["page"] = qint64(actor_state.page);
			actor["page_rows"] = qint64(actor_state.plan->PageRowCount(actor_state.page));
		}
		actors.append(actor);
	}
	return actors;
}

QJsonArray MainWindow::DescribePlots(const QTreeWidgetItem* group)
{
	// Plotだけの実行も識別できるようにする。画像や全点の転送は一覧取得には含めない。
	QJsonArray plots;
	for (int i = 0; i < group->childCount(); ++i)
		if (const auto result = group->child(i)->data(0, PlotRole).value<PlotOutput>())
		{
			QJsonArray entries;
			for (const auto& series : result->series)
				entries.append(QJsonObject{ { "node", series->node }, { "style", series->settings.style },
					{ "layer", series->settings.layer }, { "rows", qint64(series->positions.size()) } });
			if (result->canvas)
				plots.append(QJsonObject{ { "node", result->node }, { "style", "Canvas" }, { "series", entries } });
			else
				plots.append(entries.first());
		}
	return plots;
}

QJsonObject MainWindow::DescribeView() const
{
	// Workflow Viewの表示順に辿る。Sourceを共有する複数の実行と、描画のない実行も区別する。
	const auto current = m_collections->currentItem();
	QJsonArray sources, anchors;
	for (int i = 0; i < m_collections->topLevelItemCount(); ++i)
	{
		auto source = m_collections->topLevelItem(i);
		if (m_anchor_sources.contains(source))
		{
			// Anchor ViewはWorkflowのSourceとは分け、描画行の取得や選択には共通のActor IDを使う。
			for (int j = 0; j < source->childCount(); ++j)
				for (const auto& actor : DescribeActors(source->child(j)))
					anchors.append(actor);
			continue;
		}
		QJsonArray scenes;
		for (int j = 0; j < source->childCount(); ++j)
		{
			auto group = source->child(j);
			scenes.append(QJsonObject{ { "scene_id", ViewId(group) }, { "name", group->text(0) },
				{ "checked", group->checkState(2) == Qt::Checked }, { "current", group == current },
				{ "actors", DescribeActors(group) }, { "plots", DescribePlots(group) } });
		}
		QJsonArray inputs;
		QSet<QString> seen;
		for (const auto& input : m_sources.at(source))
			if (!seen.contains(input->data_id))
			{
				seen.insert(input->data_id);
				inputs.append(QJsonObject{ { "data_id", input->data_id }, { "name", input->name }, { "output", input->reader_output } });
			}
		sources.append(QJsonObject{ { "source_id", ViewId(source) }, { "name", source->text(0) },
			{ "checked", source->checkState(2) == Qt::Checked }, { "current", source == current }, { "inputs", inputs }, { "scenes", scenes } });
	}
	return { { "sources", sources }, { "anchors", anchors }, { "selection_count", qint64(m_selected.size()) } };
}

void MainWindow::UpdateFileTable()
{
	if (!m_files)
		return;
	struct Input
	{
		const DataSource* source;
		QStringList nodes;
	};
	std::vector<Input> inputs;
	// 同じDataSourceを複数Sceneが共有しても一行だけ表示する。
	// パス文字列が同じでもReaderや読込時点が違う実体は区別する。
	for (const auto& [item, sources] : m_sources)
		for (auto it = sources.begin(); it != sources.end(); ++it)
		{
			const auto source = it.value().get();
			if (source->path.isEmpty() || !source->input_sources.empty())
				continue;
			auto found = std::ranges::find(inputs, source, &Input::source);
			if (found == inputs.end())
			{
				inputs.push_back({ source, {} });
				found = std::prev(inputs.end());
			}
			if (!it.key().isEmpty() && !found->nodes.contains(it.key()))
				found->nodes.append(it.key());
			// 同じSourceでも、Reader名はSceneが実行した文書ごとに異なる。
			for (int i = 0; i < item->childCount(); ++i)
			{
				const auto definition = item->child(i)->data(0, WorkflowDefinitionRole).value<std::shared_ptr<const WorkflowDefinition>>();
				if (definition)
					for (auto input = definition->inputs.cbegin(); input != definition->inputs.cend(); ++input)
						if (input.value().get() == source && !found->nodes.contains(input.key()))
							found->nodes.append(input.key());
			}
		}
	const auto selected = m_files->currentRow() >= 0 ? m_files->item(m_files->currentRow(), 0)->data(Qt::UserRole) : QVariant{};
	const QSignalBlocker blocker(m_files);
	m_files->setSortingEnabled(false);
	m_files->setCurrentCell(-1, -1);
	m_files->setRowCount(int(inputs.size()));
	for (int row = 0; row < int(inputs.size()); ++row)
	{
		const auto& input = inputs[row];
		const auto& source = *input.source;
		const QStringList values{ source.name, source.path, input.nodes.join(", ") };
		for (int column = 0; column < values.size(); ++column)
		{
			auto cell = new QTableWidgetItem(values[column]);
			cell->setToolTip(values[column]);
			m_files->setItem(row, column, cell);
		}
		m_files->item(row, 0)->setData(Qt::UserRole, QVariant::fromValue(reinterpret_cast<quintptr>(input.source)));
		auto count = new QTableWidgetItem;
		count->setData(Qt::DisplayRole, qulonglong(source.tree.GetMaxLayer() >= 0 ? source.tree.GetSize() : 0));
		m_files->setItem(row, 3, count);
	}
	m_files->setSortingEnabled(true);
	for (int row = 0; row < m_files->rowCount(); ++row)
		if (m_files->item(row, 0)->data(Qt::UserRole) == selected)
			m_files->selectRow(row);
}

QTreeWidgetItem* MainWindow::SourceItem(QTreeWidgetItem* item) const
{
	while (item && item->parent())
		item = item->parent();
	return item;
}

void MainWindow::AddPlotItem(QTreeWidgetItem* group, const PlotOutput& plot, const QStringList& route)
{
	// 3D Actorと同じ深さに置く。位置列や画像はこの行とPlot Viewが共有し、3D描画の管理には登録しない。
	QString description;
	qsizetype rows = 0;
	for (const auto& entry : plot->series)
	{
		const auto& series = *entry;
		rows += series.positions.size();
		if (!description.isEmpty())
			description += "\n\n";
		description += QString("Plot: %1\n%2 (layer %3)\nX: %4").arg(series.node, series.settings.style).arg(series.settings.layer).arg(series.settings.x);
		// 自動で決めたビン範囲も、実行後にWorkflow Viewで確認できるようにする。
		if (series.settings.IsHistogram())
			description += QString("\nBins: %1 [%2, %3)\nBin error: %4").arg(series.settings.bin_count).arg(series.bin_min, 0, 'g', 15).arg(series.bin_max, 0, 'g', 15).arg(series.settings.bin_error);
		else
			description += "\nY: " + series.settings.y;
		if (series.settings.IsHistogram2D())
			description += QString("\nX bins: %1 [%2, %3)\nY bins: %4 [%5, %6)")
							   .arg(series.settings.bin_count)
							   .arg(series.bin_min, 0, 'g', 15)
							   .arg(series.bin_max, 0, 'g', 15)
							   .arg(series.settings.y_bin_count)
							   .arg(series.y_bin_min, 0, 'g', 15)
							   .arg(series.y_bin_max, 0, 'g', 15);
		if (series.settings.IsVectors())
			description += "\nΔX: " + series.settings.delta_x + "\nΔY: " + series.settings.delta_y;
		if (series.settings.IsFilledCurves())
			description += series.settings.closed ? "\nClosed polygon" : "\nY below: " + series.settings.y_below;
		if (series.settings.IsLabels())
			description += "\nLabel: " + series.settings.label;
		if (series.settings.IsHeatmap())
			description += "\nZ: " + series.settings.z;
	}
	auto item = new QTreeWidgetItem(group, { plot->node, QString::number(rows) });
	item->setData(0, PlotRole, QVariant::fromValue(plot));
	item->setData(0, OutputNodeRole, plot->node);
	item->setData(0, WorkflowRunRole, group->data(0, WorkflowRunRole));
	item->setData(0, WorkflowRouteRole, route);
	item->setToolTip(0, description);

	// 目と同じ欄からこの出力のタブを開く。閉じたパネルも再実行せずに復元できる。
	auto open = new QToolButton;
	open->setObjectName("showPlot");
	open->setAutoRaise(true);
	open->setIcon(QIcon(palette().color(QPalette::Window).lightness() < 128 ? ":/icons-dark/show_plot.svg" : ":/icons/show_plot.svg"));
	open->setIconSize(QSize(16, 16));
	open->setAccessibleName("Show plot " + plot->node);
	open->setToolTip("Show plot " + plot->node);
	m_collections->setItemWidget(item, 2, open);
	connect(open, &QToolButton::clicked, this, [this, item]
		{
			m_collections->setCurrentItem(item);
			m_plot_view->show();
			m_plot_view->raise();
		});
}

void MainWindow::UpdatePlotView()
{
	// 同じSceneの全Plotをツリー順に並べる。Drawが混在するので子の番号を直接タブ番号には使わない。
	const auto current = m_collections->currentItem();
	auto group = current;
	if (current && (m_actor_states.contains(current) || current->data(0, PlotRole).isValid()))
		group = current->parent();
	PlotResults plots;
	int index = -1;
	if (group && !m_sources.contains(group))
		for (int i = 0; i < group->childCount(); ++i)
		{
			const auto item = group->child(i);
			if (auto plot = item->data(0, PlotRole).value<PlotOutput>())
			{
				if (item == current)
					index = int(plots.size());
				plots.push_back(std::move(plot));
			}
		}
	m_plot_view->SetPlots(std::move(plots), index);
}

void MainWindow::UpdateCollectionItems()
{
	QSignalBlocker blocker(m_collections);
	for (const auto& [source, data] : m_sources)
		for (int i = 0; i < source->childCount(); ++i)
		{
			auto group = source->child(i);
			QStringList summaries, actors;
			for (int j = 0; j < group->childCount(); ++j)
			{
				auto item = group->child(j);
				const auto found = m_actor_states.find(item);
				if (found == m_actor_states.end())
					continue;
				const auto& plan = *found->second->plan;
				const auto& spec = plan.Spec();
				QString summary;
				if (!found->second->workflow || (!spec.filter.empty() && spec.filter != "1"))
					summary = "Filter: " + QString::fromStdString(spec.filter) + '\n';
				const auto definitions = EncodeDefinitions(spec.variables);
				for (auto it = definitions.begin(); it != definitions.end(); ++it)
				{
					const auto value = QJsonDocument(QJsonArray{ it.value() }).toJson(QJsonDocument::Compact);
					summary += it.key() + ": " + QString::fromUtf8(value.mid(1, value.size() - 2)) + '\n';
				}
				// 旧SceneのNumOfEntriesと同じく、0層から描画層までの抽出結果を示す。
				// 件数はRenderPlanが保持し、Tooltip表示やページ移動で全データを走査しない。
				summary += "NumOfEntries: [ ";
				for (const auto count : plan.EntryCounts())
					summary += QString::number(count) + ' ';
				summary += ']';
				if (spec.page_layer >= 0)
					summary += QString("\nPages: %1 (layer %2)").arg(plan.PageCount()).arg(spec.page_layer);
				const auto actor = "Actor: " + item->text(0) + '\n' + summary;
				item->setToolTip(0, "<qt><pre>" + actor.toHtmlEscaped() + "</pre></qt>");
				summaries.push_back(summary);
				actors.push_back(actor);
			}
			const bool shared = std::all_of(summaries.begin(), summaries.end(),
				[&](const QString& summary)
				{
					return summary == summaries.front();
				});
			// Actorごとに条件が異なるSceneでは、重複する抽出結果を合算しない。
			const auto route = group->data(0, WorkflowRouteRole).toStringList();
			const auto conditions = group->data(0, ConditionsRole).toStringList();
			const auto tooltip = "Scene: " + group->text(0) + '\n' +
				(conditions.isEmpty() ? QString{} : conditions.join('\n') + '\n') +
				(route.isEmpty() ? QString{} : "Workflow nodes: " + route.join(", ") + '\n') +
				(shared ? summaries.value(0) : actors.join("\n\n"));
			group->setToolTip(0, "<qt><pre>" + tooltip.toHtmlEscaped() + "</pre></qt>");
		}
}

QTreeWidgetItem* MainWindow::AddSceneItem(QTreeWidgetItem* source, size_t scene_id)
{
	auto item = new QTreeWidgetItem(source, { QString("Scene %1").arg(scene_id) });
	item->setData(0, ViewIdRole, QUuid::createUuid().toString(QUuid::WithoutBraces));
	item->setFlags(item->flags() | Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
	item->setData(0, SceneIdRole, qulonglong(scene_id));
	item->setCheckState(2, Qt::Checked);
	return item;
}

void MainWindow::GroupActorsByScene()
{
	QSignalBlocker blocker(m_collections);
	auto current = m_collections->currentItem();
	for (const auto& [source, data] : m_sources)
	{
		std::unordered_map<size_t, QTreeWidgetItem*> groups;
		for (int i = 0; i < source->childCount(); ++i)
		{
			auto child = source->child(i);
			if (!m_actor_states.contains(child))
				groups.emplace(child->data(0, SceneIdRole).toULongLong(), child);
		}
		for (const auto& [item, actor_state] : m_actor_states)
		{
			if (SourceItem(item) != source)
				continue;
			if (!actor_state->scene_id)
				actor_state->scene_id = m_next_scene_id++;
			auto& group = groups[actor_state->scene_id];
			if (!group)
				group = AddSceneItem(source, actor_state->scene_id);
			if (item->parent() != group)
			{
				item->parent()->takeChild(item->parent()->indexOfChild(item));
				group->addChild(item);
			}
		}
		for (const auto& [id, group] : groups)
			if (group->childCount() == 0 && !group->data(0, WorkflowDefinitionRole).isValid())
			{
				if (current == group)
					current = source;
				delete group;
			}
	}
	m_collections->setCurrentItem(current);
	for (const auto& [item, actor_state] : m_actor_states)
	{
		bool visible = true;
		for (auto ancestor = item; ancestor; ancestor = ancestor->parent())
			visible &= ancestor->checkState(2) == Qt::Checked;
		actor_state->actor->SetVisibility(visible);
	}
}

void MainWindow::FocusActor()
{
	if (auto actor_state = CurrentActorState(); actor_state && !actor_state->positions.empty())
	{
		const auto point = actor_state->actor->GetCenterOfActor();
		m_style->Focus(point[0], point[1], point[2]);
		Refresh();
	}
}

void MainWindow::FocusScene()
{
	auto current = CurrentActorState();
	if (!current)
		return;
	std::array<double, 3> low{ 1e300, 1e300, 1e300 }, high{ -1e300, -1e300, -1e300 };
	bool any = false;
	for (const auto& [item, actor_state] : m_actor_states)
		if (actor_state->scene_id == current->scene_id && !actor_state->positions.empty())
		{
			const std::array<std::pair<double, double>, 3> bounds{
				actor_state->actor->GetXrange(), actor_state->actor->GetYrange(), actor_state->actor->GetZrange()
			};
			for (int axis = 0; axis < 3; ++axis)
			{
				low[axis] = std::min(low[axis], bounds[axis].first);
				high[axis] = std::max(high[axis], bounds[axis].second);
			}
			any = true;
		}
	if (any)
	{
		m_style->Focus((low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2);
		Refresh();
	}
}

} // namespace adapt::ive
