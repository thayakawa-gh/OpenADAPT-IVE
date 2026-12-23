#include <IVE/Application/MainWindow.h>
#include <IVE/Calculation/CalculationPreset.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Core/DataInspection.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <OpenADAPT/Parser.h>
#include <QBuffer>
#include <QImage>
#include <QStatusBar>
#include <QTreeWidget>
#include <algorithm>
#include <limits>

namespace adapt::ive
{
namespace
{
using Position = std::vector<BindexType>;

// ExtractやJoinの入力は複数の経路で共有される。検索では対象Actor、閲覧では画面全体から辿る。
const DataSource* FindData(const DataSource& source, const QString& id, QSet<const DataSource*>& visited)
{
	if (visited.contains(&source))
		return nullptr;
	visited.insert(&source);
	if (source.data_id == id)
		return &source;
	for (const auto& input : source.input_sources)
		if (auto found = FindData(*input, id, visited))
			return found;
	return nullptr;
}

Position Indices(const Bpos& position)
{
	Position path;
	for (LayerType layer = 0; layer <= position.GetLayer(); ++layer)
		path.push_back(position[layer]);
	return path;
}

Position ReadPosition(const QJsonValue& value)
{
	if (!value.isArray())
		throw InvalidArg("Expected a zero-based bpos array.");
	Position path;
	for (const auto& index : value.toArray())
	{
		const auto number = index.toInteger(-1);
		if (number < 0 || number > qint64(std::numeric_limits<BindexType>::max()))
			throw InvalidArg("Each bpos index must be a nonnegative integer.");
		path.push_back(BindexType(number));
	}
	return path;
}

// 一回に全ページを展開しない。offsetは描画順、選択順、同一親内の順のいずれかを呼出側が決める。
template <class Sample>
QJsonObject ReadRange(const QJsonObject& request, qint64 total, Sample sample)
{
	const auto offset = request.contains("offset") ? request.value("offset").toInteger(-1) : 0;
	const auto limit = request.contains("limit") ? request.value("limit").toInteger(-1) : 20;
	if (offset < 0 || offset > total || limit < 1 || limit > 100)
		throw InvalidArg("Specify an offset within the rows and a limit between 1 and 100.");
	QStringList fields;
	for (const auto& field : request.value("fields").toArray())
		fields.append(field.toString());

	QJsonArray rows;
	const auto end = offset + std::min(limit, total - offset);
	for (auto index = offset; index < end; ++index)
		rows.append(sample(size_t(index), fields));
	QJsonObject result{ { "offset", offset }, { "total", total }, { "rows", rows } };
	if (end < total)
		result["next_offset"] = end;
	return result;
}

QJsonObject CaptureImage(const QImage& image)
{
	QBuffer buffer;
	if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
		throw InvalidArg("Cannot capture the rendering area.");
	return { { "width", image.width() }, { "height", image.height() },
		{ "png", QString::fromLatin1(buffer.data().toBase64()) } };
}

QJsonObject InspectPlot(const PlotResult& plot, const QJsonObject& request, bool capture)
{
	// タブ選択や再描画を伴わず、実行時に確定した画像とその系列を参照する。
	QJsonObject result;
	if (capture)
	{
		result = CaptureImage(plot.image);
		result["x_range"] = QJsonArray{ plot.x_min, plot.x_max };
		result["y_range"] = QJsonArray{ plot.y_min, plot.y_max };
		result["x_log"] = plot.canvas && plot.canvas->x_log;
		result["y_log"] = plot.canvas && plot.canvas->y_log;
	}
	else
	{
		const auto id = request.value("series").toString();
		if (id.isEmpty() && plot.series.size() != 1)
			throw InvalidArg("Specify a series node from the Canvas in describe_view.");
		const auto found = std::ranges::find_if(plot.series, [&](const auto& entry)
			{
				return id.isEmpty() || entry->node == id;
			});
		if (found == plot.series.end())
			throw InvalidArg("Unknown series for this plot. Call describe_view again.");
		const auto& series = **found;
		PlotTable table(series);
		result = ReadRange(request, qint64(table.RowCount()), [&](size_t index, const QStringList&)
			{
				QJsonObject row;
				const auto values = table.Row(index);
				for (qsizetype i = 0; i < values.size(); ++i)
					row[table.Columns().at(i)] = QJsonValue::fromVariant(values[i]);
				return row;
			});
		result["columns"] = QJsonArray::fromStringList(table.Columns());
		result["series"] = series.node;
		result["data_id"] = series.source->data_id;
		result["style"] = series.settings.style;
		result["layer"] = series.settings.layer;
	}
	result["scene_id"] = request.value("scene_id");
	result["node"] = plot.node;
	return result;
}

QJsonObject DescribeData(const DataSource& source, bool counts)
{
	// 同じTreeが複数rankで使われる場合も、接続順と重複を保持する。
	QJsonArray inputs;
	for (const auto& input : source.input_sources)
		inputs.append(QJsonObject{ { "data_id", input->data_id }, { "name", input->name } });
	return { { "data_id", source.data_id }, { "name", source.name }, { "path", source.path },
		{ "reader_library", source.reader_library }, { "reader_argument", source.reader_argument },
		{ "reader_output", source.reader_output }, { "inputs", inputs }, { "joined", source.joined_input },
		{ "layers", DataLayers(source, counts, false) } };
}

QJsonObject TraceRow(const DataSource& source, const Position& path)
{
	// 外部から渡された位置は、内部の来歴フィールドを参照する前に各層の子数で検査する。
	const auto first = ReadDataRow(source, path);
	Bpos position(LayerType(int(path.size()) - 1));
	for (LayerType layer = 0; layer <= position.GetLayer(); ++layer)
		position[layer] = path[size_t(layer)];

	// 先頭が指定行。各行のinputsは同じ配列内での添字で、Joinではrank順になる。
	// 共通の入力を何度通っても値は一度だけ返し、同じ入力への複数の経路は残す。
	QJsonArray rows;
	std::vector<std::pair<const DataSource*, Bpos>> visited;
	auto trace = [&](auto&& self, const DataSource& data, const Bpos& pos) -> int
	{
		for (size_t i = 0; i < visited.size(); ++i)
			if (visited[i].first == &data && visited[i].second == pos)
				return int(i);
		if (visited.size() >= 256)
			throw InvalidArg("Too many input rows. Inspect a shorter Extract chain.");
		const auto index = int(visited.size());
		visited.emplace_back(&data, pos);
		auto row = index == 0 ? first : ReadDataRow(data, Indices(pos));
		row["data_id"] = data.data_id;
		row["name"] = data.name;
		rows.append(row);
		QJsonArray inputs;
		for (const auto& input : data.InputRows(pos))
			inputs.append(self(self, *input.source, input.position));
		row["inputs"] = inputs;
		rows[index] = row;
		return index;
	};
	trace(trace, source, position);
	return { { "rows", rows } };
}
} // namespace

QJsonObject MainWindow::InspectView(const QJsonObject& request) const
{
	const auto operation = request.value("operation").toString();
	if (operation == "list_workflows" || operation == "get_saved_workflow")
	{
		QJsonArray workflows;
		for (const auto& file : FileWorkflows())
		{
			QJsonObject item{ { "workflow_id", file.id }, { "name", file.name }, { "base_directory", file.base.absolutePath() } };
			if (operation == "get_saved_workflow" && file.id == request.value("workflow_id").toString())
			{
				item["workflow_yaml"] = QString::fromUtf8(WriteWorkflow(file.document));
				return item;
			}
			workflows.append(item);
		}
		if (operation == "get_saved_workflow")
			throw InvalidArg("Unknown workflow_id. Call list_workflows again.");
		return { { "workflows", workflows } };
	}
	if (operation == "list_calculations" || operation == "get_calculation")
	{
		// GUIがメニューを開くときと同様に、ユーザーが配置したファイルも毎回探索する。
		QJsonArray calculations;
		for (const auto& file : FileCalculations())
		{
			const auto& preset = file.preset;
			QJsonObject item{ { "calculation_id", preset.id }, { "name", preset.name }, { "path", file.path },
				{ "matches_selection", CalculationPresetOrder(preset).has_value() } };
			if (operation == "get_calculation" && preset.id == request.value("calculation_id").toString())
			{
				item["calculation_yaml"] = QString::fromUtf8(WriteYaml(EncodeCalculationPreset(preset)));
				return item;
			}
			calculations.append(item);
		}
		if (operation == "get_calculation")
			throw InvalidArg("Unknown calculation_id. Call list_calculations again.");
		return { { "calculations", calculations } };
	}
	if (operation == "preview_calculation")
	{
		// 評価結果だけを返し、出力actionや前回実行の保存を行わない。
		CalculationEditorState state;
		CalculationResult result;
		return EvaluateCalculation(request, state, result);
	}
	if (operation == "capture_view")
		return CaptureImage(CaptureView());
	if (operation == "get_workflow" || operation == "capture_plot" || operation == "read_plot_data")
	{
		// 現在編集中の文書ではなく、そのSceneの実行時点で保持した定義を取得する。
		for (const auto& [root, sources] : m_sources)
			for (int i = 0; i < root->childCount(); ++i)
			{
				const auto group = root->child(i);
				if (ViewId(group) != request.value("scene_id").toString())
					continue;
				if (operation != "get_workflow")
				{
					for (int k = 0; k < group->childCount(); ++k)
					{
						const auto plot = group->child(k)->data(0, PlotRole).value<PlotOutput>();
						if (plot && plot->node == request.value("node").toString())
							return InspectPlot(*plot, request, operation == "capture_plot");
					}
					throw InvalidArg("Unknown plot node for this Scene. Call describe_view again.");
				}
				const auto definition = group->data(0, WorkflowDefinitionRole).value<std::shared_ptr<const WorkflowDefinition>>();
				if (!definition)
					throw InvalidArg("This Scene has no Workflow definition.");
				return { { "scene_id", ViewId(group) }, { "base_directory", definition->base.absolutePath() },
					{ "workflow_yaml", QString::fromUtf8(WriteWorkflow(definition->document)) } };
			}
		throw InvalidArg("Unknown scene_id. Call describe_view again.");
	}
	if (operation == "read_selection")
	{
		// 別々のActorから選んだ行も、Calculateが参照する選択順のまま返す。
		return ReadRange(request, qint64(m_selected.size()), [&](size_t index, const QStringList&)
			{
				const auto& selected = m_selected[index];
				const auto& source = selected.actor_state->plan->Source();
				auto row = ReadDataRow(source, Indices(selected.position));
				row["data_id"] = source.data_id;
				for (const auto& [item, actor_state] : m_actor_states)
					if (actor_state.get() == selected.actor_state)
					{
						row["actor_id"] = ViewId(item);
						break;
					}
				return row;
			});
	}
	if (operation == "read_actor_rows")
	{
		for (const auto& [item, actor_state] : m_actor_states)
		{
			if (ViewId(item) != request.value("actor_id").toString())
				continue;
			if (actor_state->plan->Spec().shape == Shape::Volume)
				throw InvalidArg("Volume samples have no pick order. Use read_rows with the Actor's data_id.");
			// 描画済みのPick番号とBposの対応を使う。ソートや行の除外を再計算しない。
			const auto& source = actor_state->plan->Source();
			auto result = ReadRange(request, qint64(actor_state->positions.size()), [&](size_t index, const QStringList& fields)
				{
					return ReadDataRow(source, Indices(actor_state->positions[index]), fields);
				});
			result["actor_id"] = ViewId(item);
			result["data_id"] = source.data_id;
			if (actor_state->page < actor_state->plan->PageCount())
				result["page"] = qint64(actor_state->page);
			return result;
		}
		throw InvalidArg("Unknown actor_id. Call describe_view again.");
	}

	// GUIに残るSourceとActorから辿れる入力だけを対象にする。問い合わせのために削除済みTreeを保持しない。
	const auto id = request.value("data_id").toString();
	QSet<const DataSource*> visited;
	const DataSource* found = nullptr;
	for (const auto& [root, sources] : m_sources)
		for (const auto& source : sources)
			if (!found)
				found = FindData(*source, id, visited);
	for (const auto& [item, actor_state] : m_actor_states)
		if (!found)
			found = FindData(actor_state->plan->Source(), id, visited);
	// Drawを経由しないExtract出力も、Plotが残っている間は元の行を追跡できる。
	for (const auto& [root, sources] : m_sources)
		for (int i = 0; !found && i < root->childCount(); ++i)
		{
			auto group = root->child(i);
			for (int k = 0; !found && k < group->childCount(); ++k)
				if (const auto plot = group->child(k)->data(0, PlotRole).value<PlotOutput>())
					for (const auto& series : plot->series)
						if (!found)
							found = FindData(*series->source, id, visited);
		}
	if (!found)
		throw InvalidArg("Unknown data_id. Call describe_view again.");
	if (operation == "describe_data")
		return DescribeData(*found, request.value("include_counts").toBool(true));
	if (operation == "validate_expression")
	{
		// Workflow EditorのExtractのSchemaと同じく、型と評価層はParseの結果から得る。
		// 単一Treeの列式だけを扱い、行の評価や描画、選択状態の変更は行わない。
		const auto expression = request.value("expression").toString().trimmed();
		if (expression.isEmpty())
			throw InvalidArg("Provide a nonempty expression for this Tree.");
		const auto node = Parse(found->tree, expression.toStdString());
		const auto type = node.GetType();
		return { { "valid", true }, { "scope", "schema" }, { "data_id", id },
			{ "type", QString::fromStdString(std::string(DFieldInfo::GetTagTypeString(type))) },
			{ "layer", int(node.GetLayer()) }, { "numeric", DFieldInfo::IsInt(type) || DFieldInfo::IsFlt(type) } };
	}
	if (operation == "trace_row")
		return TraceRow(*found, ReadPosition(request.value("bpos")));
	if (operation == "read_rows")
	{
		auto path = ReadPosition(request.value("parent"));
		const auto parent = ReadDataRow(*found, path);
		auto result = ReadRange(request, parent.value("child_count").toInteger(), [&](size_t index, const QStringList& fields)
			{
				auto child = path;
				child.push_back(BindexType(index));
				return ReadDataRow(*found, child, fields);
			});
		result["data_id"] = id;
		result["parent"] = parent;
		return result;
	}
	throw InvalidArg("Unknown inspection operation.");
}

QJsonObject MainWindow::ControlView(const QJsonObject& request)
{
	const auto operation = request.value("operation").toString();
	if (operation == "run_calculation")
	{
		CalculationEditorState state;
		CalculationResult result;
		auto reply = EvaluateCalculation(request, state, result);
		ApplyCalculationActions(state.preset.actions, result);
		SaveLastCalculation(state);
		statusBar()->showMessage("Calculation completed.");
		reply["view"] = DescribeView();
		return reply;
	}
	if (operation == "clear_selection")
	{
		ClearPick();
		Refresh();
		return DescribeView();
	}
	if (operation == "set_visibility")
	{
		const auto id = request.value("item_id").toString();
		const auto visible = request.value("visible");
		if (id.isEmpty() || !visible.isBool())
			throw InvalidArg("Specify an item_id and a boolean visible flag.");
		for (QTreeWidgetItemIterator it(m_collections); *it; ++it)
			if (ViewId(*it) == id)
			{
				// GUIに目がない行には、MCP側からも3Dの表示切替を追加しない。
				if (!(*it)->data(2, Qt::CheckStateRole).isValid())
					throw InvalidArg("This item has no 3D visibility control.");
				// 親項目が非表示なら子をチェックしても表示されない。GUIと同じく親は変更しない。
				(*it)->setCheckState(2, visible.toBool() ? Qt::Checked : Qt::Unchecked);
				return DescribeView();
			}
		throw InvalidArg("Unknown item_id. Call describe_view again.");
	}
	if (operation == "focus_view" && request.value("scope") == "selection")
	{
		if (!m_picked_actor_state || m_selected.size() != 1)
			throw InvalidArg("Select exactly one visible row to focus.");
		FocusCurrent();
		return DescribeView();
	}

	// 表示名や現在項目への暗黙の切替はしない。削除済みのActorへの要求は何も変更せずに失敗する。
	const auto id = request.value("actor_id").toString();
	const auto found = std::ranges::find_if(m_actor_states, [&](const auto& entry)
		{
			return ViewId(entry.first) == id;
		});
	if (id.isEmpty() || found == m_actor_states.end())
		throw InvalidArg("Unknown actor_id. Call describe_view again.");
	auto item = found->first;
	auto actor_state = found->second.get();
	const auto& plan = *actor_state->plan;
	const auto& spec = plan.Spec();
	if (operation == "set_page")
	{
		const auto page = request.value("page").toInteger(-1);
		if (page < 0 || page > std::numeric_limits<int>::max() || size_t(page) >= plan.PageCount() || spec.page_layer < 0)
			throw InvalidArg("Specify an existing zero-based page of a paged Actor.");
		m_collections->setCurrentItem(item);
		ChangePage(size_t(page), false);
		return DescribeView();
	}
	if (operation == "focus_view")
	{
		const auto scope = request.value("scope").toString();
		if (scope != "actor" && scope != "scene")
			throw InvalidArg("Expected actor, scene or selection scope.");
		if (actor_state->positions.empty() && scope == "actor")
			throw InvalidArg("This Actor has no points on the current page.");
		m_collections->setCurrentItem(item);
		if (scope == "actor")
			FocusActor();
		else
			FocusScene();
		return DescribeView();
	}

	// ページ移動やソートでPick番号は変わるため、外部からは描画Tree上のBposで指定する。
	auto position = [&](const QJsonValue& value)
	{
		const auto path = ReadPosition(value);
		if (path.size() != size_t(spec.layer + 1))
			throw InvalidArg("Expected a bpos at the drawing layer.");
		ReadDataRow(plan.Source(), path);
		Bpos pos(spec.layer);
		for (LayerType layer = 0; layer <= spec.layer; ++layer)
			pos[layer] = path[size_t(layer)];
		return pos;
	};
	if (operation == "pick_row")
	{
		if (!actor_state->actor->IsVisible() || spec.shape == Shape::Volume)
			throw InvalidArg("Pick a visible, non-volume Actor.");
		const auto pos = position(request.value("bpos"));
		const auto row = std::ranges::find(actor_state->positions, pos);
		if (row == actor_state->positions.end())
			throw InvalidArg("Row is not drawn on this page. Call read_actor_rows again.");
		const auto layer = request.value("relation_layer").toInt(-1);
		if (layer < -1 || layer > spec.layer)
			throw InvalidArg("Invalid related selection layer.");
		Pick(actor_state->actor, vtkIdType(row - actor_state->positions.begin()), request.value("append").toBool(), layer);
		return DescribeView();
	}
	if (operation == "find_rows")
	{
		const auto expression = request.value("expression").toString().trimmed();
		const bool all = request.value("all_matches").toBool();
		const bool backward = request.value("backward").toBool();
		if (all && backward)
			throw InvalidArg("Find all cannot use backward search.");
		const auto layer = request.value("advance_layer").toInt(-1);
		if (expression.isEmpty() || layer < -1 || layer > spec.layer || spec.shape == Shape::Volume)
			throw InvalidArg("Specify a condition and valid advance layer for a non-volume Actor.");
		std::optional<Bpos> after;
		if (request.contains("after"))
		{
			if (all)
				throw InvalidArg("Find all cannot use an after position.");
			after = position(request.value("after"));
		}

		// FindのSearch treeで選べる入力だけを辿る。元の行番号と描画側の行番号を混同しない。
		const auto data_id = request.value("data_id").toString(plan.Source().data_id);
		QSet<const DataSource*> visited;
		const auto input = FindData(plan.Source(), data_id, visited);
		if (!input)
			throw InvalidArg("Search data_id must be the Actor's Tree or one of its inputs.");
		// Find固有の定義に同名の変数があっても、引継ぎ後の式が変わらないよう描画側の変数を解決しておく。
		const auto condition = ExpandVariables(expression.toStdString(), spec.variables);
		const auto single = backward ? FindMode::Previous : FindMode::Next;
		const auto mode = all ? FindMode::All : single;
		const auto rows = plan.FindRows(*input, condition, actor_state->excluded, mode, after, LayerType(layer));
		// どちらの方向でも終端では自動的に折り返さず、現在の選択を保持する。
		if (!after || !rows.empty())
		{
			m_collections->setCurrentItem(item);
			const auto focus = request.value("focus").toBool(true);
			SetFindCondition(actor_state, *input, QString::fromStdString(condition), layer, focus);
			SelectMatches(actor_state, *input, condition, rows, all, focus);
		}
		auto reply = DescribeView();
		reply["match_count"] = qint64(rows.size());
		if (!rows.empty())
			reply["first_bpos"] = ReadDataRow(plan.Source(), Indices(rows.front())).value("bpos");
		return reply;
	}
	throw InvalidArg("Unknown view operation.");
}
} // namespace adapt::ive
