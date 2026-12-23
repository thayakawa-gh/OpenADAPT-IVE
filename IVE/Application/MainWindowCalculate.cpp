#include <IVE/Application/MainWindow.h>
#include <IVE/Commands/CalculationApi.h>
#include <IVE/Calculation/CalculationActionsEditor.h>
#include <IVE/Calculation/Calculation.h>
#include <IVE/Calculation/CalculationSelection.h>
#include <IVE/Workflow/Editor/WorkflowParameters.h>
#include <QInputDialog>
#include <QApplication>
#include <QClipboard>
#include <QPlainTextEdit>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTreeWidget>
#include <QMenu>
#include <QSettings>
#include <iostream>
#include <IVE/Calculation/CalculationDialog.h>
#include <QStatusBar>

namespace adapt::ive
{
namespace
{
// 計算結果も通常のTreeにする。出力書式で丸めた文字列から値を復元してはいけない。
std::shared_ptr<DataSource> ResultSource(const CalculationResult& result, size_t count, const QString& name)
{
	auto source = std::make_shared<DataSource>();
	source->name = name;
	std::vector<std::pair<std::string, FieldType>> fields;
	for (size_t column = 0; column < result.typed_values.front().size(); ++column)
	{
		const bool text = std::holds_alternative<QString>(result.typed_values.front()[column]);
		FieldType type = text ? FieldType::Str : FieldType::I64;
		for (size_t row = 0; row < count; ++row)
		{
			const auto& value = result.typed_values[row][column];
			if (std::holds_alternative<QString>(value) != text)
				throw MismatchType("A calculation result column cannot mix text and numbers when creating drawings.");
			if (std::holds_alternative<double>(value))
				type = FieldType::F64;
		}
		fields.emplace_back("rows_v" + std::to_string(column), type);
	}
	// 結果をファイル形式へ直列化せず、型付きのフィールドとして直接格納する。
	source->tree.SetTopLayer({});
	source->tree.AddLayer(fields);
	source->tree.VerifyStructure();
	source->tree.Resize(BindexType(count));
	const auto& placeholders = source->tree.GetPlaceholdersIn(0);
	for (size_t row = 0; row < count; ++row)
		for (size_t column = 0; column < fields.size(); ++column)
			std::visit([&](const auto& value)
				{
					auto field = source->tree[BindexType(row)][placeholders[column]];
					if constexpr (std::same_as<std::decay_t<decltype(value)>, QString>)
						field.str() = value.toStdString();
					else if (fields[column].second == FieldType::F64)
						field.f64() = double(value);
					else
						field.i64() = int64_t(value);
				},
				result.typed_values[row][column]);
	source->SetNativeSchema();
	return source;
}

ExpressionDefinitions ResultDefinitions(size_t count)
{
	ExpressionDefinitions definitions;
	for (size_t i = 0; i < count; ++i)
		definitions[QString("VAR%1").arg(i)] = ScalarValue(QString("rows_v%1").arg(i));
	return definitions;
}
} // namespace

std::vector<std::shared_ptr<const DataSource>> CalculationExtracts(const std::shared_ptr<const DataSource>& source)
{
	// 前回の入力選択もこの順序で復元する。共通のExtractを複数の経路から辿っても一度だけ並べる。
	std::vector<std::shared_ptr<const DataSource>> extracts;
	auto collect = [&](auto&& self, const std::shared_ptr<const DataSource>& data) -> void
	{
		if (data->input_sources.empty() || std::ranges::find(extracts, data) != extracts.end())
			return;
		for (const auto& input : data->input_sources)
			self(self, input);
		extracts.push_back(data);
	};
	collect(collect, source);
	return extracts;
}

// 選択した描画の座標と元入力rankの対応は、ダイアログとMCPで共通にする。
CalculationObject MainWindow::CalculationInput(const Selection& selection, bool anchor_input, const std::shared_ptr<const DataSource>& extract) const
{
	CalculationObject object;
	const auto& plan = *selection.actor_state->plan;
	if (anchor_input)
	{
		// Anchorの描画式をその行で評価し、Objectの元入力rankへAnchorのTreeを混入させない。
		CalculationSettings properties;
		for (const auto& fields : { plan.Spec().position, plan.Spec().direction, plan.Spec().scale, plan.Spec().color })
			for (const auto& field : fields)
				properties.expressions.append(QString::fromStdString(field));
		properties.expressions.append(QString::fromStdString(plan.Spec().alpha.empty() ? "1" : plan.Spec().alpha));
		const auto values = CalculateRows({ { { plan.SharedSource(), selection.position }, plan.Spec().variables } }, properties).typed_values.front();
		auto number = [&](size_t column)
		{
			return std::visit([](const auto& value) -> double
				{
					if constexpr (std::same_as<std::decay_t<decltype(value)>, QString>)
						throw InvalidArg("Anchor properties must be numeric.");
					else
						return double(value);
				},
				values[column]);
		};
		CalculationAnchor anchor;
		for (size_t i = 0; i < 3; ++i)
		{
			anchor.position[i] = number(i);
			anchor.orientation[i] = number(i + 3);
			anchor.scale[i] = number(i + 6);
			anchor.color[i] = number(i + 9);
		}
		anchor.color[3] = number(12);
		// 描画の平行移動なども含め、クリックしたAnchorの現在のワールド座標を渡す。
		const auto found = std::ranges::find(selection.actor_state->positions, selection.position);
		if (found != selection.actor_state->positions.end())
		{
			const auto center = selection.actor_state->actor->GetCenter(size_t(found - selection.actor_state->positions.begin()));
			std::copy(center.begin(), center.end(), anchor.position.begin());
		}
		object.anchor = anchor;
	}
	else
	{
		object.variables = plan.Spec().variables;
		if (!extract)
			object.inputs = CalculationInputs(plan.SharedSource(), selection.position);
		else
		{
			for (const auto& position : plan.Source().PositionsIn(*extract, selection.position))
				object.inputs.push_back({ extract, position });
		}
	}
	return object;
}

std::vector<CalculationObjectType> MainWindow::SelectedCalculationTypes() const
{
	std::vector<CalculationObjectType> types;
	for (const auto& selected : m_selected)
	{
		CalculationObjectType type;
		for (const auto& [item, actor_state] : m_actor_states)
			if (actor_state.get() == selected.actor_state)
			{
				type.anchor = m_anchor_sources.contains(SourceItem(item));
				if (!type.anchor && actor_state->workflow)
				{
					type.workflow = CalculationWorkflowKey(actor_state->workflow->document);
					type.drawing = item->data(0, OutputNodeRole).toString();
				}
				break;
			}
		types.push_back(std::move(type));
	}
	return types;
}

std::optional<std::vector<size_t>> MainWindow::CalculationPresetOrder(const CalculationPreset& preset) const
{
	return MatchCalculationPreset(preset, SelectedCalculationTypes());
}

void MainWindow::AddMatchingCalculationPresets(QMenu* menu)
{
	try
	{
		// メニューを開くたびにディスクを読む。配置したファイルをImport操作なしで反映する。
		for (const auto& file : FileCalculations())
		{
			const auto& preset = file.preset;
			if (!CalculationPresetOrder(preset))
				continue;
			auto action = menu->addAction(preset.name);
			action->setObjectName("calculationPreset");
			action->setToolTip(file.path);
			connect(action, &QAction::triggered, this, [this, id = preset.id]
				{
					Calculate(id, true);
				});
		}
	}
	catch (const adapt::Exception& error)
	{
		// 無効なファイルやID重複を、候補がない場合と区別して表示する。
		auto action = menu->addAction("Calculation files: " + QString::fromUtf8(error.what()));
		action->setEnabled(false);
	}
}

void MainWindow::PopulateDrawingContextMenu(QMenu* menu)
{
	auto focus = menu->addAction("Focus");
	focus->setObjectName("focusSelection");
	focus->setEnabled(m_selected.size() == 1);
	connect(focus, &QAction::triggered, this, &MainWindow::FocusCurrent);
	connect(menu->addAction("Calculate / output…"), &QAction::triggered, this, [this]
		{
			Calculate();
		});
	AddMatchingCalculationPresets(menu);
	menu->addSeparator();
	menu->addAction(m_remove_picked);
	auto save = menu->addAction("Save selected data…");
	save->setEnabled(!m_selected.empty());
	connect(save, &QAction::triggered, this, [this]
		{
			SaveExtraction(true);
		});
}

void MainWindow::ApplyCalculationActions(const std::vector<CalculationAction>& actions, const CalculationResult& result)
{
	// 再計算はしない。出力前に全書式を検証し、途中の書式エラーで先行actionだけ実行されるのを防ぐ。
	std::vector<QString> text_outputs(actions.size());
	for (size_t index = 0; index < actions.size(); ++index)
		if (actions[index].kind == CalculationAction::Kind::Text)
			text_outputs[index] = FormatCalculationResult(result, actions[index].text, actions[index].each_result);
	for (size_t index = 0; index < actions.size(); ++index)
	{
		const auto& action = actions[index];
		if (action.kind == CalculationAction::Kind::Text)
		{
			const auto& text = text_outputs[index];
			if (action.to_console)
			{
				m_console->appendPlainText(text);
				m_console->parentWidget()->show();
			}
			if (action.to_clipboard)
				QApplication::clipboard()->setText(text);
			if (action.to_stdout)
				std::cout << text.toStdString() << std::flush;
			continue;
		}
		if (result.typed_values.empty())
			continue;
		const auto count = action.each_result ? result.typed_values.size() : size_t(1);
		auto source = ResultSource(result, count, action.name);
		const auto variables = ResultDefinitions(result.typed_values.front().size());
		if (action.kind == CalculationAction::Kind::Anchor)
		{
			auto spec = action.anchor;
			spec.variables.insert(variables);
			// 各行の位置・姿勢・スケール・色を一つのActorへ渡す。アンカーを行ごとに増殖させない。
			auto plan = std::make_unique<RenderPlan>(source, spec);
			AddActor(AddSource(source, true), std::move(plan));
			continue;
		}
		// 旧From指定は入力設定を指定し、実際のSourceは利用者が選んでいた。
		// 現在はWorkflowを指定し、そのWorkflowで生成した既存の入力グループから選ぶ。
		std::vector<std::pair<QTreeWidgetItem*, std::shared_ptr<const WorkflowDefinition>>> targets;
		QStringList labels;
		for (const auto& [item, actor_state] : m_actor_states)
		{
			if (!actor_state->workflow || CalculationWorkflowKey(actor_state->workflow->document) != action.workflow ||
				!actor_state->workflow->document.nodes.contains(action.drawing))
				continue;
			auto root = SourceItem(item);
			if (std::ranges::any_of(targets, [&](const auto& target)
					{
						return target.first == root && target.second->document == actor_state->workflow->document &&
							target.second->inputs == actor_state->workflow->inputs;
					}))
				continue;
			targets.emplace_back(root, actor_state->workflow);
			labels.append(QString("%1: %2 / %3").arg(targets.size()).arg(root->text(0), item->parent()->text(0)));
		}
		if (targets.empty())
			throw InvalidArg("Open the target workflow's data before running this drawing action.");
		bool accepted = false;
		const auto choice = QInputDialog::getItem(this, "Drawing from calculation", "Target input group", labels, 0, false, &accepted);
		if (!accepted)
			continue;
		const auto& [root, definition] = targets.at(size_t(labels.indexOf(choice)));
		const auto& fixed_inputs = definition->inputs;
		for (size_t row = 0; row < count; ++row)
		{
			auto document = definition->document;
			if (!document.nodes.contains(action.filter) || document.nodes[action.filter].Type() != "Filter" ||
				WorkflowInputNodes(document).contains(action.filter))
				throw InvalidArg("The drawing action requires a Filter that does not change Reader inputs.");
			auto& filter = document.nodes[action.filter].Get<FilterSettings>();
			if (!action.preset.isEmpty())
			{
				const auto preset = std::ranges::find(filter.presets, action.preset, &FilterPreset::name);
				if (preset == filter.presets.end())
					throw InvalidArg("The drawing action's condition preset no longer exists.");
				filter.expression = preset->expression;
				filter.parameters = preset->parameters;
				filter.preset = preset->name;
			}
			CalculationSettings bindings;
			bindings.definitions = variables;
			bindings.definitions.insert(action.parameters);
			QStringList names;
			for (auto it = action.parameters.begin(); it != action.parameters.end(); ++it)
				if (std::holds_alternative<ScalarValue>(it.value()))
				{
					names.append(it.key());
					bindings.expressions.append("${" + it.key() + "}");
				}
			if (!names.isEmpty())
			{
				const auto values = CalculateRows({ { { source, Bpos{ BindexType(row) } }, {} } }, bindings).typed_values.front();
				for (qsizetype i = 0; i < names.size(); ++i)
				{
					// 文字列の結果はフィールド名ではなく文字列リテラルとして条件へ渡す。
					if (const auto text = std::get_if<QString>(&values[i]))
					{
						const auto literal = QJsonDocument(QJsonArray{ *text }).toJson(QJsonDocument::Compact);
						filter.parameters[names[i]] = ScalarValue(QString::fromUtf8(literal.mid(1, literal.size() - 2)));
					}
					else
						filter.parameters[names[i]] = values[i];
				}
			}
			// 計算で埋めた条件を確認してから通常のWorkflow経路を実行する。
			// 入力固定と並列Extractを守り、RenderPlanへFilterを直接渡さない。
			QSet<QString> route;
			auto visit = [&](auto&& self, const QString& id) -> void
			{
				if (route.contains(id))
					return;
				route.insert(id);
				for (const auto& dependency : WorkflowDependencies(document.nodes[id]))
					self(self, dependency);
			};
			visit(visit, action.drawing);
			if (!route.contains(action.filter))
				throw InvalidArg("The chosen Filter does not feed the chosen Draw node.");
			for (auto& node : document.nodes)
				node.edit_on_rerun = node.id == action.filter || node.id == action.drawing;
			if (!EditWorkflowParameters(this, document, definition->base, WorkflowOperation::Rerun, route))
				continue;
			auto execution = document;
			for (const auto& id : execution.nodes.keys())
				if (!route.contains(id))
					execution.nodes.remove(id);
			auto output = ExecuteWorkflowInteractive(this, execution, definition->base, m_workflow_cache, &fixed_inputs);
			// 確認画面の公開指定は一時的なもの。元のWorkflowの編集可否を変更しない。
			for (auto& node : document.nodes)
				node.edit_on_rerun = definition->document.nodes[node.id].edit_on_rerun;
			output.workflow = std::make_shared<WorkflowDefinition>(WorkflowDefinition{ document, definition->base, {}, definition->file_name });
			PresentWorkflow(output);
		}
	}
}

void MainWindow::AddCalculationPresets(QMenu* menu)
{
	auto presets = menu->addMenu("Calculation presets");
	connect(presets, &QMenu::aboutToShow, this, [this, presets]
		{
			presets->clear();
			AddMatchingCalculationPresets(presets);
			presets->addSeparator();
			connect(presets->addAction("Create / edit presets…"), &QAction::triggered, this, [this]
				{
					Calculate();
				});
		});
}

void MainWindow::Calculate(QString preset_id, bool execute)
{
	try
	{
		// 操作中に並べ替えても、画面上の選択順や元のWorkflowは変更しない。
		CalculationDialogInput input;
		const auto selections = m_selected;
		input.types = SelectedCalculationTypes();
		input.choices.resize(selections.size());
		if (selections.size() == 1)
			input.variables = selections.front().actor_state->plan->Spec().variables;
		for (size_t index = 0; index < selections.size(); ++index)
		{
			const auto& selection = selections[index];
			auto& choice = input.choices[index];
			choice.anchor = input.types[index].anchor;
			for (const auto& [item, actor_state] : m_actor_states)
				if (actor_state.get() == selection.actor_state)
				{
					choice.name = SourceItem(item)->text(0) + " / " + item->text(0) + " — " + PositionText(selection.position);
					break;
				}
			choice.extracts = CalculationExtracts(selection.actor_state->plan->SharedSource());
		}
		input.object = [this, &selections](size_t index, bool anchor, const auto& extract)
		{
			const auto& selection = selections[index];
			return CalculationInput(selection, anchor, extract);
		};
		for (const auto& [item, actor_state] : m_actor_states)
			if (actor_state->workflow && std::ranges::none_of(input.workflows, [&](const auto& document)
											 {
												 return document == actor_state->workflow->document;
											 }))
				input.workflows.push_back(actor_state->workflow->document);

		const auto output = RunCalculationDialog(this, std::move(input), preset_id, execute);
		if (!output)
			return;
		if (selections.empty())
		{
			statusBar()->showMessage("Select one or more rows to evaluate the calculation.");
			return;
		}
		ApplyCalculationActions(output->state.preset.actions, output->result);
		// キャンセルや失敗では前回の成功した実行内容を置き換えない。
		SaveLastCalculation(output->state);
		statusBar()->showMessage("Calculation completed.");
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
} // namespace adapt::ive
