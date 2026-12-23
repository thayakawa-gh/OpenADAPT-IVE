#include <IVE/Application/MainWindow.h>
#include <IVE/Core/ApplicationSettings.h>
#include <IVE/Core/Extraction.h>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <Renderer/Actor/Volume.h>
#include <IVE/Application/InteractorStyle.h>
#include <IVE/RawValueView/RawValueTree.h>
#include <Renderer/Core/Renderer.h>
#include <Renderer/Actor/Glyph3D.h>
#include <Renderer/Interactor/Silhouette.h>
#include <span>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <IVE/Widgets/FileDialogs.h>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTreeWidget>
#include <QTreeView>
#include <QAction>
#include <QSettings>
#include <QPlainTextEdit>
#include <QTextDocument>
#include <QShortcut>
#include <QToolTip>
#include <QCursor>
#include <QSpinBox>
#include <QComboBox>
#include <QMessageBox>
#include <QColor>

namespace adapt::ive
{

void MainWindow::SetPage(size_t page, bool scene_scope)
{
	try
	{
		ChangePage(page, scene_scope);
	}
	catch (const adapt::Exception& e)
	{
		SelectCurrent();
		ShowError(e.what());
	}
	catch (const std::exception& e)
	{
		SelectCurrent();
		ShowError(e.what());
	}
}

// GUIはエラーを表示し、外部からの操作では同じ失敗を呼出元へ返す。
void MainWindow::ChangePage(size_t page, bool scene_scope)
{
	auto current = CurrentActorState();
	if (!current || (current->page == page && !scene_scope))
		return;
	if (page >= current->plan->PageCount())
		throw InvalidArg("Page is outside the data source.");
	struct Change
	{
		QTreeWidgetItem* item;
		ActorState* actor_state;
		size_t page;
		RenderResult result;
	};
	std::vector<Change> changes;
	for (const auto& [item, actor_state] : m_actor_states)
	{
		if (actor_state->scene_id != current->scene_id || actor_state->plan->Spec().page_layer < 0)
			continue;
		// 表示上のSceneは実行全体。イベントのページ同期は明示的に接続されたSceneノードの範囲で行う。
		if (actor_state->workflow && actor_state.get() != current &&
			(current->page_node.isEmpty() || actor_state->page_node != current->page_node))
			continue;
		if (actor_state->plan->PageCount() == 0)
			continue;
		auto target = std::min(page, actor_state->plan->PageCount() - 1);
		if (actor_state->page == target)
			continue;
		auto result = actor_state->plan->Build(target, actor_state->excluded);
		CopyProperties(*actor_state->actor, *result.Actor());
		result.Actor()->SetVisibility(actor_state->actor->IsVisible());
		changes.push_back({ item, actor_state.get(), target, std::move(result) });
	}
	if (changes.empty())
		return;
	ClearPick();
	for (auto& change : changes)
	{
		auto actor_state = change.actor_state;
		InstallResult(*actor_state, std::move(change.result));
		actor_state->page = change.page;
		// 準備時に保持した表示項目を使い、描画ごとにSceneの一覧を検索し直さない。
		change.item->setText(1, QString::number(actor_state->plan->Spec().shape == Shape::Volume ? static_cast<renderer::VolumeActor*>(actor_state->actor)->GetSampleCount() : actor_state->positions.size()));
	}
	SelectCurrent();
	if (m_page_focus->isChecked())
		FocusScene();
	Refresh();
}

void MainWindow::ClearPick()
{
	m_selection->setToolTip({});
	for (auto highlight : m_highlights)
		m_renderer->RemoveActor(highlight);
	m_highlights.clear();
	m_actor_highlights.clear();
	m_selected.clear();
	m_raw_pick.reset();
	m_raw_rows.clear();
	m_raw_exhaustive = false;
	m_selection_kind = 0;
	m_picked_actor_state = nullptr;
	if (m_remove_picked)
		m_remove_picked->setEnabled(false);
	if (m_selected_rows)
		m_selected_rows->clear();
	if (m_raw_model)
	{
		auto source = CurrentSourceItem();
		const auto data = CurrentDataSources();
		SetRawSources(data);
		m_selection->setText(data.size() == 1 ? data.front()->name : source ? m_collections->currentItem()->text(0)
																			: "No selection");
	}
}

void MainWindow::UpdateRawSelection()
{
	std::span<const Selection> raw_selected(m_selected);
	// 関連選択で強調する兄弟と、実際にクリックした行を区別する。
	// exhaustive表示でも、展開するのはクリック位置とその祖先だけ。
	if (m_raw_exhaustive && m_raw_pick)
		raw_selected = std::span<const Selection>(&*m_raw_pick, 1);
	m_raw_rows.clear();
	std::vector<std::shared_ptr<const DataSource>> sources;
	auto trace = [&](auto&& self, const SourcePosition& row) -> void
	{
		if (std::ranges::any_of(m_raw_rows, [&](const auto& previous)
				{
					return previous.source == row.source && previous.position == row.position;
				}))
			return;
		m_raw_rows.push_back(row);
		// 元入力だけでなく途中のExtractも、それぞれのTree内の位置で記録する。
		for (const auto& input : row.source->InputRows(row.position))
			self(self, input);
	};
	for (const auto& selected : raw_selected)
	{
		const auto source = selected.actor_state->plan->SharedSource();
		sources.push_back(source);
		trace(trace, { source, selected.position });
	}
	SetRawSources(sources);
}

void MainWindow::SetRawSources(const std::vector<std::shared_ptr<const DataSource>>& sources)
{
	const auto old_index = m_raw_source->currentIndex();
	const auto previous = old_index >= 0 ? m_raw_sources.at(size_t(old_index)) : nullptr;
	m_raw_sources.clear();
	auto collect = [&](auto&& self, const std::shared_ptr<const DataSource>& source) -> void
	{
		if (std::ranges::find(m_raw_sources, source) != m_raw_sources.end())
			return;
		for (const auto& input : source->input_sources)
			self(self, input);
		m_raw_sources.push_back(source);
	};
	for (const auto& source : sources)
		collect(collect, source);
	// 最初は元入力を表示する。同じTree群を閲覧中なら利用者の切替を維持する。
	std::stable_partition(m_raw_sources.begin(), m_raw_sources.end(), [](const auto& source)
		{
			return source->input_sources.empty();
		});
	{
		const QSignalBlocker blocker(m_raw_source);
		m_raw_source->clear();
		for (const auto& source : m_raw_sources)
		{
			m_raw_source->addItem((source->input_sources.empty() ? "Input — " : "Extract — ") + source->name);
			m_raw_source->setItemData(m_raw_source->count() - 1, source->path, Qt::ToolTipRole);
		}
		const auto found = std::ranges::find(m_raw_sources, previous);
		if (found != m_raw_sources.end())
			m_raw_source->setCurrentIndex(int(found - m_raw_sources.begin()));
		m_raw_source->setEnabled(m_raw_sources.size() > 1);
	}
	ShowRawSource();
}

void MainWindow::ShowRawSource()
{
	const auto selected = m_raw_source->currentIndex();
	if (selected < 0)
	{
		m_raw_model->SetSource(nullptr);
		return;
	}
	const auto& source = m_raw_sources.at(size_t(selected));
	m_raw_model->SetSources({ source }, m_raw_exhaustive || m_selected.size() > 1);
	m_raw->collapseAll();
	QModelIndex last;
	for (const auto& row : m_raw_rows)
	{
		if (row.source != source)
			continue;
		auto index = m_raw_model->IndexForPosition(row.source.get(), row.position);
		if (!index.isValid())
			continue;
		last = index;
		// 元Treeでも実際の対応行と祖先だけを展開し、別の行番号を推測しない。
		for (; index.isValid(); index = index.parent())
			m_raw->expand(index);
	}
	if (last.isValid())
	{
		m_raw->setCurrentIndex(last);
		m_raw->scrollTo(last);
	}
}

void MainWindow::SetHighlightStyle(const QColor& color, double width)
{
	// 色と線幅のプレビューでは選択形状を作り直さず、元のActorのプロパティにも触れない。
	for (const auto& [polygon, outline] : m_actor_highlights)
	{
		outline->SetColor(color.redF(), color.greenF(), color.blueF());
		outline->SetLineWidth(width);
	}
}

void MainWindow::UpdateHighlights()
{
	m_picked_actor_state = nullptr;
	QSignalBlocker blocker(m_selected_rows);
	m_selected_rows->clear();
	QSettings settings;
	const auto limit = settings.value("Selection/highlightLimit", 500).toUInt();
	const auto list_limit = settings.value("Selection/listLimit", 1000).toUInt();
	m_selected_rows->setHeaderLabels({ QString("Source (%1 / %2 shown)").arg(std::min<size_t>(m_selected.size(), list_limit)).arg(m_selected.size()), "Branch" });
	std::unordered_map<const renderer::Polygon*, std::vector<vtkIdType>> groups;
	size_t highlight_count = 0;
	for (size_t s = 0; s < m_selected.size(); ++s)
	{
		const auto& selected = m_selected[s];
		auto actor_state = selected.actor_state;
		// 表示上限は選択自体や保存・計算対象を削らない。
		if (s < list_limit)
		{
			auto row = new QTreeWidgetItem(m_selected_rows, { actor_state->plan->Source().name, PositionText(selected.position) });
			row->setData(0, Qt::UserRole, qulonglong(s));
		}
		// 通常の描画順はBpos順。選択のたびに全描画行を線形走査しない。
		const auto it = actor_state->plan->Spec().sort.empty()
			? std::lower_bound(actor_state->positions.begin(), actor_state->positions.end(), selected.position)
			: std::find(actor_state->positions.begin(), actor_state->positions.end(), selected.position);
		if (it == actor_state->positions.end() || *it != selected.position || !actor_state->actor->IsVisible())
			continue;
		const size_t index = size_t(it - actor_state->positions.begin());
		m_picked_actor_state = actor_state;
		m_picked_index = index;
		if (highlight_count >= limit)
			continue;
		if (auto polygon = dynamic_cast<const renderer::Polygon*>(actor_state->actor))
		{
			groups[polygon].push_back(vtkIdType(index));
			++highlight_count;
		}
	}
	// 選択から外れたActorだけを破棄する。残ったActorのmapper/filterは再利用する。
	for (auto it = m_actor_highlights.begin(); it != m_actor_highlights.end();)
	{
		if (!groups.contains(it->first))
		{
			m_renderer->RemoveActor(it->second);
			it = m_actor_highlights.erase(it);
		}
		else
			++it;
	}
	m_highlights.clear();
	for (const auto& [polygon, ids] : groups)
	{
		try
		{
			auto found = m_actor_highlights.find(polygon);
			if (found != m_actor_highlights.end())
			{
				found->second->SetSelection(*polygon, ids);
				m_highlights.push_back(found->second);
				continue;
			}
			auto outline = std::make_unique<renderer::Silhouette>();
			outline->SetSelection(*polygon, ids);
			outline->SetEnableFeatureAngle(false);
			outline->SetBorderEdges(dynamic_cast<const renderer::Plane*>(polygon) != nullptr);
			outline->SetPickable(false);
			m_renderer->AddActor(outline.get());
			m_actor_highlights.emplace(polygon, outline.get());
			m_highlights.push_back(outline.release());
		}
		catch (const adapt::Exception&)
		{
			if (auto found = m_actor_highlights.find(polygon); found != m_actor_highlights.end())
			{
				m_renderer->RemoveActor(found->second);
				m_actor_highlights.erase(found);
			}
		}
		catch (const std::exception&)
		{
			if (auto found = m_actor_highlights.find(polygon); found != m_actor_highlights.end())
			{
				m_renderer->RemoveActor(found->second);
				m_actor_highlights.erase(found);
			}
		}
	}
	if (!m_highlights.empty())
	{
		const auto& style = HighlightSettings[m_selection_kind];
		SetHighlightStyle(QColor(settings.value(style.color_key, style.color).toString()), settings.value(style.width_key, style.width).toInt());
	}
	m_remove_picked->setEnabled(!m_selected.empty());
	if (!m_selected.empty())
	{
		const auto& last = m_raw_exhaustive && m_raw_pick ? *m_raw_pick : m_selected.back();
		UpdateRawSelection();
		m_selection->setText(QString("%1 selected — %2 %3")
				.arg(m_selected.size())
				.arg(last.actor_state->plan->Source().name, PositionText(last.position)));
		try
		{
			const auto information = last.actor_state->plan->Information(last.position);
			if (!information.isEmpty())
			{
				m_selection->setText(m_selection->text() + "\n" + information);
				m_selection->setToolTip(information);
			}
		}
		catch (const adapt::Exception& e)
		{
			statusBar()->showMessage(e.what());
		}
		catch (const std::exception& e)
		{
			statusBar()->showMessage(e.what());
		}
	}
	Refresh();
}

void MainWindow::Pick(const renderer::AbstractActor* actor, vtkIdType id, bool append, int relation_layer)
{
	auto selected = append ? m_selected : std::vector<Selection>{};
	if (!actor || id < 0)
	{
		if (!append)
			SelectCurrent();
		Refresh();
		return;
	}
	m_selection_kind = 0;
	for (const auto& [item, actor_state] : m_actor_states)
	{
		if (actor_state->actor != actor || size_t(id) >= actor_state->positions.size())
			continue;
		m_collections->setCurrentItem(item);
		m_selected = std::move(selected);
		const auto pos = actor_state->positions[size_t(id)];
		QSet<QString> selected_positions;
		for (const auto& entry : m_selected)
			if (entry.actor_state == actor_state.get())
				selected_positions.insert(PositionText(entry.position));
		auto add = [&](const Bpos& p)
		{
			auto key = PositionText(p);
			if (!selected_positions.contains(key))
			{
				selected_positions.insert(std::move(key));
				m_selected.push_back({ actor_state.get(), p });
			}
		};
		if (relation_layer < 0 && append && selected_positions.contains(PositionText(pos)))
		{
			// 通常の複数選択は再クリックで解除する。関連選択は旧版どおり追加のみ。
			std::erase_if(m_selected, [&](const Selection& entry)
				{
					return (entry.actor_state == actor_state.get() || (entry.actor_state->scene_id == actor_state->scene_id && entry.actor_state->plan->SharedSource() == actor_state->plan->SharedSource())) && entry.position == pos;
				});
			if (m_selected.empty())
				ClearPick();
			else
				m_raw_pick = m_selected.back();
			UpdateHighlights();
			return;
		}
		if (relation_layer < 0)
			add(pos);
		else
		{
			Bpos branch(LayerType(std::min<int>(relation_layer, pos.GetLayer())));
			branch.Assign(pos);
			for (const auto& p : actor_state->plan->Rows({}, actor_state->excluded, "1", branch))
				add(p);
		}
		// 同じSceneでも、抽出前後の別コンテナの行番号は対応付けられない。
		if (actor_state->scene_id)
		{
			const auto originals = m_selected;
			for (const auto& [other_item, other] : m_actor_states)
				if (other.get() != actor_state.get() && other->scene_id == actor_state->scene_id &&
					other->plan->SharedSource() == actor_state->plan->SharedSource() &&
					other->plan->Spec().layer == actor_state->plan->Spec().layer)
				{
					QSet<QString> other_positions;
					for (const auto& entry : m_selected)
						if (entry.actor_state == other.get())
							other_positions.insert(PositionText(entry.position));
					for (const auto& s : originals)
						if (s.actor_state == actor_state.get() && !other->excluded.contains(PositionText(s.position)) &&
							!other_positions.contains(PositionText(s.position)))
						{
							other_positions.insert(PositionText(s.position));
							m_selected.push_back({ other.get(), s.position });
						}
				}
		}
		m_raw_exhaustive = relation_layer >= 0;
		m_raw_pick = Selection{ actor_state.get(), pos };
		UpdateHighlights();
		return;
	}
}

void MainWindow::RemovePicked()
{
	RemoveRows(false);
}

void MainWindow::RemoveNonPicked()
{
	RemoveRows(true);
}

void MainWindow::RemoveRows(bool keep_selected)
{
	if (m_selected.empty())
		return;
	try
	{
		std::unordered_map<ActorState*, QSet<QString>> kept;
		for (const auto& s : m_selected)
			kept[s.actor_state].insert(PositionText(s.position));
		const auto original = kept;
		for (const auto& [actor_state, rows] : original)
			if (actor_state->scene_id)
				for (const auto& [item, other] : m_actor_states)
					if (other->scene_id == actor_state->scene_id && other->plan->SharedSource() == actor_state->plan->SharedSource() && other->plan->Spec().layer == actor_state->plan->Spec().layer)
						kept[other.get()].unite(rows);
		QSet<qulonglong> groups;
		for (const auto& [actor_state, rows] : kept)
			groups.insert(actor_state->scene_id);
		if (keep_selected && groups.size() > 1 && !m_test_mode &&
			QMessageBox::question(this, "Remove non-selected elements",
				"Remove non-selected elements from the current pages of all selected scenes?",
				QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
			return;
		// 全Actorの再構築が成功してから差し替える。式のエラーで一部だけ消えることを防ぐ。
		struct Change
		{
			ActorState* actor_state;
			QSet<QString> excluded;
			std::unique_ptr<RenderPlan> plan;
			size_t page;
			RenderResult result;
		};
		std::vector<Change> changes;
		for (const auto& [actor_state, rows] : kept)
		{
			auto excluded = actor_state->excluded;
			if (keep_selected)
			{
				for (const auto& pos : actor_state->positions)
					if (!rows.contains(PositionText(pos)))
						excluded.insert(PositionText(pos));
			}
			else
				excluded.unite(rows);
			auto plan = std::make_unique<RenderPlan>(*actor_state->plan);
			plan->UpdateIndex(excluded);
			const auto page = actor_state->plan->Spec().page_layer >= 0 && actor_state->plan->PageCount() > 0
				? plan->PageIndex(actor_state->plan->PagePosition(actor_state->page))
				: 0;
			auto result = plan->Build(page, excluded);
			CopyProperties(*actor_state->actor, *result.Actor());
			result.Actor()->SetVisibility(actor_state->actor->IsVisible());
			changes.push_back({ actor_state, std::move(excluded), std::move(plan), page, std::move(result) });
		}
		ClearPick();
		for (auto& change : changes)
		{
			auto actor_state = change.actor_state;
			InstallResult(*actor_state, std::move(change.result));
			actor_state->excluded = std::move(change.excluded);
			actor_state->plan = std::move(change.plan);
			actor_state->page = change.page;
			if (m_find_actor_state == actor_state)
				m_find_last.reset();
			for (const auto& [item, s] : m_actor_states)
				if (s.get() == actor_state)
					item->setText(1, QString::number(actor_state->plan->Spec().shape == Shape::Volume ? static_cast<renderer::VolumeActor*>(actor_state->actor)->GetSampleCount() : actor_state->positions.size()));
		}
		SelectCurrent();
		Refresh();
		statusBar()->showMessage("Removed rows remain excluded across pages and exports. Source data is unchanged.");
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

void MainWindow::SaveExtraction(bool selected_only)
{
	auto actor_state = CurrentActorState();
	if (!actor_state)
		return;
	try
	{
		const auto& source = actor_state->plan->Source();
		const auto inputs = ExtractionInputs(source);
		const auto title = selected_only ? "Save selected rows" : "Save extracted data (all pages)";
		size_t input_index = 0;
		ExtractionFormat original_format;
		// 単一入力では多段Extractを経ていても保存元は一意なので、rank選択を挟まない。
		// 自己Joinは同じTreeを参照していても複数経路として扱い、選択を残す。
		if (inputs.size() == 1)
			original_format = OriginalExtractionFormat(*inputs.front().source);
		else
		{
			QDialog dialog(this);
			dialog.setObjectName("extractionDialog");
			dialog.setWindowTitle(title);
			auto form = new QFormLayout(&dialog);
			auto input_box = new QComboBox(&dialog);
			input_box->setObjectName("extractionInput");
			for (const auto& input : inputs)
			{
				input_box->addItem(input.label);
				input_box->setItemData(input_box->count() - 1, input.source->reader_argument, Qt::ToolTipRole);
			}
			form->addRow("Input / rank", input_box);
			auto format_label = new QLabel(&dialog);
			format_label->setObjectName("extractionFormat");
			form->addRow("Format", format_label);
			auto explanation = new QLabel(&dialog);
			explanation->setWordWrap(true);
			form->addRow(explanation);
			auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
			form->addRow(buttons);
			auto update_format = [&]
			{
				original_format = {};
				const auto index = size_t(input_box->currentIndex());
				QString format_error;
				// 保存形式は選択したReaderの出力関数だけで決める。
				// 未実装・読込失敗の場合は保存を無効にし、別のrankへの切替は許す。
				try
				{
					if (index < inputs.size())
						original_format = OriginalExtractionFormat(*inputs[index].source);
				}
				catch (const adapt::Exception& e)
				{
					format_error = QString::fromUtf8(e.what());
				}
				catch (const std::exception& e)
				{
					format_error = QString::fromUtf8(e.what());
				}
				const bool supported = !original_format.filter.isEmpty();
				buttons->button(QDialogButtonBox::Save)->setEnabled(supported);
				format_label->setText(supported ? original_format.filter : "Not available");
				if (!format_error.isEmpty())
					explanation->setText(format_error);
				else if (!supported)
					explanation->setText("This Reader does not provide an original-format writer for the selected input.");
				else
					explanation->setText("Save corresponding rows in the input's original format. "
										 "Selecting a parent row includes all its descendants.");
			};
			update_format();
			connect(input_box, &QComboBox::currentIndexChanged, &dialog, update_format);
			connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
			connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
			if (dialog.exec() != QDialog::Accepted)
				return;
			input_index = size_t(input_box->currentIndex());
		}
		if (original_format.filter.isEmpty())
			throw InvalidArg("This Reader does not provide an original-format writer for the selected input.");
		const auto path = SaveFileDialog(this, title, "extracted." + original_format.suffix, original_format.filter);
		if (path.isEmpty())
			return;
		std::vector<Bpos> rows;
		if (selected_only)
		{
			for (const auto& s : m_selected)
				if (s.actor_state == actor_state)
					rows.push_back(s.position);
		}
		else
			rows = actor_state->plan->Rows({}, actor_state->excluded);
		const auto selected_count = rows.size();
		const auto& input = inputs.at(input_index);
		rows = ExtractionRows(source, input, rows);
		SaveOriginalExtraction(*input.source, path, std::move(rows));
		statusBar()->showMessage(QString("Saved data for %1 drawing rows to %2").arg(selected_count).arg(path));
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

void MainWindow::Find()
{
	auto actor_state = CurrentActorState();
	if (!actor_state)
		return;
	PrepareFind(actor_state);
	m_finder->show();
	m_finder->raise();
	m_find_expression->setFocus();
}

void MainWindow::PrepareFind(ActorState* actor_state)
{
	// MCP検索時にも同じ入力欄を準備する。表示とフォーカスの移動は利用者がFindを開いた時だけ行う。
	if (!m_finder)
	{
		m_finder = new QDialog(this);
		m_finder->setWindowTitle("Find in drawing — all pages");
		auto form = new QFormLayout(m_finder);
		m_find_source = new QComboBox(m_finder);
		m_find_source->setObjectName("findSource");
		form->addRow("Search tree", m_find_source);
		connect(m_find_source, &QComboBox::currentIndexChanged, this, [this]
			{
				m_find_last.reset();
			});
		m_find_expression = new QPlainTextEdit(QSettings().value("Find/expression", "1").toString(), m_finder);
		m_find_expression->setObjectName("findExpression");
		m_find_expression->setToolTip("Enter one condition expression. Ctrl+Enter finds the next match, Ctrl+Shift+Enter the previous one.");
		// 最初は三行分を確保する。固定高にせず、拡大分は数式欄へ割り当てる。
		m_find_expression->setMinimumHeight(m_find_expression->fontMetrics().lineSpacing() * 3 +
			2 * m_find_expression->frameWidth() + int(2 * m_find_expression->document()->documentMargin()));
		m_find_expression->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
		form->addRow("Condition", m_find_expression);
		connect(m_find_expression, &QPlainTextEdit::textChanged, this, [this]
			{
				m_find_last.reset();
			});
		m_find_focus = new QCheckBox("Focus matching row", m_finder);
		auto definitions = new QPushButton("Expression definitions…", m_finder);
		form->addRow(definitions);
		connect(definitions, &QPushButton::clicked, this, [this]
			{
				if (EditExpressionDefinitions(m_finder, m_find_definitions, "Find — Expression definitions"))
					m_find_last.reset();
			});
		m_find_focus->setChecked(true);
		form->addRow(m_find_focus);
		m_find_move_layer = new QSpinBox(m_finder);
		m_find_move_layer->setRange(-1, actor_state->plan->Spec().layer);
		m_find_move_layer->setSpecialValueText("Every matching row");
		m_find_move_layer->setValue(actor_state->plan->Spec().layer);
		form->addRow("Advance at drawing layer", m_find_move_layer);
		auto next = new QPushButton("Find next", m_finder);
		auto previous = new QPushButton("Find previous", m_finder);
		previous->setObjectName("findPrevious");
		auto all = new QPushButton("Find all", m_finder);
		auto clear = new QPushButton("Deselect", m_finder);
		auto searches = new QHBoxLayout();
		searches->addWidget(next);
		searches->addWidget(previous);
		searches->addWidget(all);
		form->addRow(searches);
		auto highlights = new QPushButton("Highlights…", m_finder);
		connect(highlights, &QPushButton::clicked, this, &MainWindow::EditHighlights);
		form->addRow(clear, highlights);
		connect(next, &QPushButton::clicked, this,
			[this]
			{
				FindMatches(FindMode::Next);
			});
		connect(previous, &QPushButton::clicked, this,
			[this]
			{
				FindMatches(FindMode::Previous);
			});
		connect(all, &QPushButton::clicked, this,
			[this]
			{
				FindMatches(FindMode::All);
			});
		connect(clear, &QPushButton::clicked, this,
			[this]
			{
				ClearPick();
				Refresh();
			});
		// Enterは式の改行に使い、Ctrl+EnterにShiftを加えると逆向きに探す。
		auto find_next = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), m_find_expression);
		find_next->setContext(Qt::WidgetShortcut);
		connect(find_next, &QShortcut::activated, next, &QPushButton::click);
		auto find_previous = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Return), m_find_expression);
		find_previous->setContext(Qt::WidgetShortcut);
		connect(find_previous, &QShortcut::activated, previous, &QPushButton::click);
		connect(m_finder, &QDialog::finished, this, [this]
			{
				QSettings().setValue("Find/geometry", m_finder->saveGeometry());
				m_find_last.reset();
				ClearPick();
				Refresh();
			});
		m_finder->resize(600, m_finder->minimumSizeHint().height());
		m_finder->restoreGeometry(QSettings().value("Find/geometry").toByteArray());
	}
	// 同じTreeを別の層で描画し直したときも、移動できる層は現在の描画に合わせる。
	m_find_move_layer->setMaximum(actor_state->plan->Spec().layer);
	// 同じ描画でCtrl+Fを押し直したとき、候補の再登録によるcurrentIndexChangedで検索位置を失わない。
	if (m_find_actor_state == actor_state && !m_find_sources.empty() && m_find_sources.back() == actor_state->plan->SharedSource())
		return;
	m_find_actor_state = actor_state;
	m_find_last.reset();
	const auto previous = m_find_source->currentIndex() >= 0 ? m_find_sources.at(size_t(m_find_source->currentIndex())) : nullptr;
	m_find_sources.clear();
	auto collect = [&](auto&& self, const std::shared_ptr<const DataSource>& source) -> void
	{
		if (std::ranges::find(m_find_sources, source) != m_find_sources.end())
			return;
		for (const auto& input : source->input_sources)
			self(self, input);
		m_find_sources.push_back(source);
	};
	collect(collect, actor_state->plan->SharedSource());
	std::stable_partition(m_find_sources.begin(), m_find_sources.end(), [](const auto& source)
		{
			return source->input_sources.empty();
		});
	m_find_source->clear();
	for (const auto& source : m_find_sources)
		m_find_source->addItem((source->input_sources.empty() ? "Input — " : "Extract — ") + source->name);
	const auto found = std::ranges::find(m_find_sources, previous);
	if (found != m_find_sources.end())
		m_find_source->setCurrentIndex(int(found - m_find_sources.begin()));
}

void MainWindow::SetFindCondition(ActorState* actor_state, const DataSource& source, const QString& expression, int advance_layer, bool focus)
{
	PrepareFind(actor_state);
	// 同名の入力や多段Extractがあるので、検索に使用したTreeそのものを選択する。
	for (size_t index = 0; index < m_find_sources.size(); ++index)
		if (m_find_sources[index].get() == &source)
		{
			m_find_source->setCurrentIndex(int(index));
			break;
		}
	if (m_find_expression->toPlainText() != expression)
	{
		// 編集途中の式もCtrl+Zで取り戻せるように、一回の置換として反映する。
		auto cursor = m_find_expression->textCursor();
		cursor.select(QTextCursor::Document);
		cursor.insertText(expression);
	}
	m_find_move_layer->setValue(advance_layer);
	m_find_focus->setChecked(focus);
}

void MainWindow::FindMatches(FindMode mode)
{
	auto actor_state = CurrentActorState();
	if (!actor_state)
		return;
	// 検索画面を開いたまま別の描画へ移った場合も、その描画の入力群へ切り替える。
	PrepareFind(actor_state);
	try
	{
		// 括弧と論理演算子は利用者の式をそのままParserに渡し、GUI側では合成しない。
		auto expression = m_find_expression->toPlainText().trimmed();
		if (expression.isEmpty())
			expression = "1";
		auto definitions = actor_state->plan->Spec().variables;
		definitions.insert(m_find_definitions);
		expression = QString::fromStdString(ExpandVariables(expression.toStdString(), definitions));
		if (!m_test_mode)
			QSettings().setValue("Find/expression", m_find_expression->toPlainText());
		const auto search_source = m_find_source && m_find_source->currentIndex() >= 0
			? m_find_sources.at(size_t(m_find_source->currentIndex()))
			: actor_state->plan->SharedSource();
		const bool all = mode == FindMode::All;
		const bool backward = mode == FindMode::Previous;
		const auto layer = static_cast<LayerType>(m_find_move_layer->value());
		auto rows = actor_state->plan->FindRows(*search_source, expression.toStdString(), actor_state->excluded, mode, m_find_last, layer);
		if (!all && rows.empty() && m_find_last)
		{
			// 折り返しを断った場合は現在の選択と位置を保ち、そのまま反対方向にも進める。
			QMessageBox message(QMessageBox::Question, "Find",
				backward ? "Searched to the beginning of collection." : "Searched to the end of collection.",
				QMessageBox::Yes | QMessageBox::Cancel, m_finder);
			message.button(QMessageBox::Yes)->setText(backward ? "Continue from end" : "Continue from beginning");
			if (m_test_mode || message.exec() != QMessageBox::Yes)
				return;
			rows = actor_state->plan->FindRows(*search_source, expression.toStdString(), actor_state->excluded, mode);
		}
		SelectMatches(actor_state, *search_source, expression.toStdString(), rows, all, m_find_focus->isChecked());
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

// FindとMCPのどちらからでも、同じ入力を持つActorへの選択の連動とページ同期を行う。
void MainWindow::SelectMatches(ActorState* actor_state, const DataSource& source, const std::string& expression,
	const std::vector<Bpos>& rows, bool all, bool focus)
{
	if (rows.empty())
	{
		m_find_last.reset();
		ClearPick();
		Refresh();
		statusBar()->showMessage("No matching rows.");
		return;
	}
	const auto target = rows.front();
	if (actor_state->plan->Spec().page_layer >= 0)
		ChangePage(actor_state->plan->PageIndex(target), true);
	// 全件検索後は方向に応じて先頭または末尾から探す。単一検索の続きは描画Tree上の位置で保持する。
	if (all)
		m_find_last.reset();
	else
		m_find_last = target;
	ClearPick();
	if (all)
		for (const auto& row : rows)
			m_selected.push_back({ actor_state, row });
	else
		m_selected.push_back({ actor_state, target });
	m_selection_kind = all ? 2 : 1;
	for (const auto& [item, other] : m_actor_states)
		if (other.get() != actor_state && other->scene_id == actor_state->scene_id &&
			other->plan->SharedSource() == actor_state->plan->SharedSource() &&
			other->plan->Spec().layer == actor_state->plan->Spec().layer)
		{
			const auto other_rows = all ? other->plan->FindRows(source, expression, other->excluded)
										: other->plan->Rows({}, other->excluded, "1", target);
			for (const auto& row : other_rows)
				m_selected.push_back({ other.get(), row });
		}
	UpdateHighlights();
	if (focus)
		FocusCurrent();
	statusBar()->showMessage(all ? QString("%1 matches across all pages").arg(rows.size()) : "Found " + PositionText(target));
}
} // namespace adapt::ive
