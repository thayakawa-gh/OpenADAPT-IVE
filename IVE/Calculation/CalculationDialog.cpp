#include <IVE/Calculation/CalculationDialog.h>
#include <IVE/Calculation/CalculationActionsEditor.h>
#include <IVE/Calculation/CalculationSelectionEditor.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <IVE/Widgets/FileDialogs.h>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QUuid>
#include <QVBoxLayout>

namespace adapt::ive
{
namespace
{
// ダイアログの寿命に合わせてファイル一覧とボタンを保持する。
// 保存・読込時に限り、編集中のタブとの間でプリセットを受け渡す。
class PresetBar : public QWidget
{
public:
	PresetBar(QDialog& dialog, std::function<CalculationPreset()> snapshot,
		std::function<void(const CalculationPreset&)> restore)
		: QWidget(&dialog), m_files(FileCalculations())
	{
		auto layout = new QHBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		m_presets.setObjectName("calculationPresets");
		layout->addWidget(&m_presets, 1);
		auto save_preset = new QPushButton("Save as…", this);
		auto import_presets = new QPushButton("Import…", this);
		for (auto button : { save_preset, &m_remove, import_presets, &m_export })
			layout->addWidget(button);
		Refresh();
		connect(&m_presets, &QComboBox::currentIndexChanged, this, [this, &dialog, restore](int index)
			{
				try
				{
					UpdateButtons(index);
					if (index > 0)
						restore(m_files[size_t(index - 1)].preset);
				}
				catch (const adapt::Exception& error)
				{
					QMessageBox::warning(&dialog, "Calculation preset", error.what());
				}
				catch (const std::exception& error)
				{
					QMessageBox::warning(&dialog, "Calculation preset", error.what());
				}
			});
		connect(save_preset, &QPushButton::clicked, this, [this, &dialog, snapshot]
			{
				// 名前入力や保存に進む前に検証する。adapt::Exceptionはstd::exceptionとは別系統。
				CalculationPreset value;
				try
				{
					value = snapshot();
				}
				catch (const adapt::Exception& error)
				{
					QMessageBox::warning(&dialog, "Calculation preset", error.what());
					return;
				}
				catch (const std::exception& error)
				{
					QMessageBox::warning(&dialog, "Calculation preset", error.what());
					return;
				}
				bool accepted = false;
				const auto name = QInputDialog::getText(&dialog, "Save calculation preset", "Name", QLineEdit::Normal,
					m_presets.currentIndex() > 0 ? m_presets.currentText() : QString(), &accepted)
									  .trimmed();
				if (!accepted || name.isEmpty())
					return;
				try
				{
					m_files = FileCalculations();
					const FileCalculation* existing = nullptr;
					for (const auto& file : m_files)
						if (file.preset.name == name)
						{
							if (existing)
								throw InvalidArg("Several presets have this name. Choose a unique name for Save as.");
							existing = &file;
						}
					if (existing && existing->bundled)
						throw InvalidArg("Bundled presets are read-only. Choose a different name to save a user copy.");
					value.name = name;
					value.id = existing ? existing->preset.id : QUuid::createUuid().toString(QUuid::WithoutBraces);
					WriteCalculationPreset(value, existing ? existing->path : UserCalculationPath(value.id, value.name));
					m_files = FileCalculations();
					Refresh();
					m_presets.setCurrentIndex(m_presets.findData(value.id));
				}
				catch (const adapt::Exception& error)
				{
					QMessageBox::warning(&dialog, "Save calculation preset", error.what());
				}
			});
		connect(&m_remove, &QPushButton::clicked, this, [this, &dialog]
			{
				if (m_presets.currentIndex() <= 0)
					return;
				const auto file = m_files[size_t(m_presets.currentIndex() - 1)];
				if (file.bundled || QMessageBox::question(&dialog, "Delete preset", "Delete " + file.path + "?") != QMessageBox::Yes)
					return;
				try
				{
					if (!QFile::remove(file.path))
						throw InvalidArg(("Cannot delete " + file.path).toStdString());
					m_files = FileCalculations();
					Refresh();
				}
				catch (const adapt::Exception& error)
				{
					QMessageBox::warning(&dialog, "Delete preset", error.what());
				}
			});
		connect(&m_export, &QPushButton::clicked, this, [this, &dialog]
			{
				if (m_presets.currentIndex() <= 0)
					return;
				const auto& preset = m_files[size_t(m_presets.currentIndex() - 1)].preset;
				const auto path = SaveFileDialog(&dialog, "Export calculation preset",
					QFileInfo(UserCalculationPath(preset.id, preset.name)).fileName(), "YAML (*.yaml *.yml)");
				if (path.isEmpty())
					return;
				try
				{
					WriteCalculationPreset(preset, path);
				}
				catch (const adapt::Exception& error)
				{
					QMessageBox::warning(&dialog, "Export", error.what());
				}
			});
		connect(import_presets, &QPushButton::clicked, this, [this, &dialog]
			{
				const auto path = OpenFileDialog(&dialog, "Import calculation presets", {}, "YAML (*.yaml *.yml);;JSON (*.json)");
				if (path.isEmpty())
					return;
				try
				{
					QFile file(path);
					if (!file.open(QIODevice::ReadOnly))
						throw InvalidArg(file.errorString().toStdString());
					const auto root = ReadYaml(file.readAll());
					const auto entries = root.contains("calculations") ? root["calculations"].toArray() : QJsonArray{ root };
					std::vector<FileCalculation> imported;
					m_files = FileCalculations();
					QSet<QString> ids;
					for (const auto& entry : entries)
					{
						auto preset = DecodeCalculationPreset(entry.toObject());
						if (preset.id.isEmpty())
							preset.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
						if (ids.contains(preset.id))
							throw InvalidArg(("Duplicate imported calculation ID: " + preset.id).toStdString());
						ids.insert(preset.id);
						auto destination = UserCalculationPath(preset.id, preset.name);
						for (const auto& existing : m_files)
							if (existing.preset.id == preset.id)
							{
								if (existing.bundled)
									throw InvalidArg(("Calculation ID conflicts with bundled file: " + existing.path).toStdString());
								destination = existing.path;
							}
						imported.push_back({ std::move(preset), destination });
					}
					// 全件を検証してから、ユーザー配置先の各ファイルを更新する。
					for (const auto& imported_file : imported)
						WriteCalculationPreset(imported_file.preset, imported_file.path);
					m_files = FileCalculations();
					Refresh();
				}
				catch (const adapt::Exception& error)
				{
					QMessageBox::warning(&dialog, "Import", error.what());
				}
				catch (const std::exception& error)
				{
					QMessageBox::warning(&dialog, "Import", error.what());
				}
			});
	}
	QComboBox& Presets() { return m_presets; }

	void SelectLast(const QString& id)
	{
		// 前回の実行内容は保存後に編集された可能性がある。ファイルから再読込しない。
		const QSignalBlocker blocker(&m_presets);
		const int index = std::max(0, m_presets.findData(id));
		m_presets.setCurrentIndex(index);
		UpdateButtons(index);
	}

private:
	void UpdateButtons(int index)
	{
		m_remove.setEnabled(index > 0 && !m_files[size_t(index - 1)].bundled);
		m_export.setEnabled(index > 0);
	}
	void Refresh()
	{
		QSignalBlocker blocker(&m_presets);
		m_presets.clear();
		m_presets.addItem("Custom");
		for (const auto& file : m_files)
		{
			m_presets.addItem(file.preset.name, file.preset.id);
			m_presets.setItemData(m_presets.count() - 1, file.path, Qt::ToolTipRole);
		}
		UpdateButtons(0);
	}

	std::vector<FileCalculation> m_files;
	QComboBox m_presets;
	QPushButton m_remove{ "Delete" }, m_export{ "Export…" };
};
} // namespace

std::optional<CalculationDialogResult> RunCalculationDialog(QWidget* parent, CalculationDialogInput data,
	const QString& preset_id, bool execute)
{
	QDialog dialog(parent);
	auto& choices = data.choices;
	const auto& selected_types = data.types;
	dialog.setWindowTitle("Calculate / output selection");
	dialog.setObjectName("calculationDialog");
	QVBoxLayout layout(&dialog);
	QFormLayout form;
	layout.addLayout(&form);
	QLabel row_count(&dialog);
	form.addRow(&row_count);
	QTabWidget tabs(&dialog);
	layout.addWidget(&tabs);
	QWidget calculation, actions;
	tabs.addTab(&calculation, "Calculation");
	tabs.addTab(&actions, "Actions");
	QVBoxLayout calculation_layout(&calculation);
	QComboBox mode(&dialog);
	mode.addItems({ "Each selected object", "Consecutive objects", "Selected objects together (CrossJoin)" });
	mode.setObjectName("calculationMode");
	QFormLayout evaluation;
	evaluation.addRow("Evaluate", &mode);
	calculation_layout.addLayout(&evaluation);
	QSplitter split;
	calculation_layout.addWidget(&split, 1);
	QWidget expressions_panel;
	QVBoxLayout expressions_layout(&expressions_panel);
	expressions_layout.setContentsMargins(0, 0, 0, 0);
	QTableWidget expression;
	expression.setObjectName("calculationExpressions");
	expression.setColumnCount(1);
	expression.setHorizontalHeaderLabels({ "Expression — one result per row" });
	expression.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
	expression.setSelectionBehavior(QAbstractItemView::SelectRows);
	expression.setSelectionMode(QAbstractItemView::SingleSelection);
	expressions_layout.addWidget(&expression);
	QHBoxLayout expression_buttons;
	QPushButton add_expression("Add expression"), remove_expression("Remove expression");
	expression_buttons.addWidget(&add_expression);
	expression_buttons.addWidget(&remove_expression);
	expression_buttons.addStretch();
	expressions_layout.addLayout(&expression_buttons);
	QLabel expression_help("Expressions become {0}, {1}, … in the output format.\nOne data input: field. Multiple inputs: rN:field (input rank, not object number).\nAnchor properties: @Position0(0), @Orientation0(1), @Scale0(2), @Color0(3). Input ranks and anchor numbers restart for each evaluation.");
	expression_help.setWordWrap(true);
	expressions_layout.addWidget(&expression_help);
	QTreeWidget schema;
	schema.setObjectName("calculationSchema");
	schema.setHeaderLabels({ "Schema / field", "Type" });
	schema.setUniformRowHeights(true);
	split.addWidget(&expressions_panel);
	split.addWidget(&schema);
	split.setStretchFactor(0, 3);
	split.setStretchFactor(1, 2);
	auto number_expressions = [&]
	{
		for (int row = 0; row < expression.rowCount(); ++row)
			expression.setVerticalHeaderItem(row, new QTableWidgetItem(QString("{%1}").arg(row)));
	};
	auto set_expressions = [&](const QString& text)
	{
		const auto lines = text.split('\n', Qt::SkipEmptyParts);
		expression.setRowCount(lines.size());
		for (int row = 0; row < lines.size(); ++row)
			expression.setItem(row, 0, new QTableWidgetItem(lines[row]));
		number_expressions();
	};
	auto expressions = [&]
	{
		QStringList lines;
		for (int row = 0; row < expression.rowCount(); ++row)
			lines.append(expression.item(row, 0) ? expression.item(row, 0)->text().trimmed() : QString{});
		return lines;
	};
	set_expressions("1");
	QObject::connect(&add_expression, &QPushButton::clicked, &dialog, [&]
		{
			const int row = expression.rowCount();
			expression.insertRow(row);
			expression.setItem(row, 0, new QTableWidgetItem("1"));
			number_expressions();
			expression.setCurrentCell(row, 0);
			expression.editItem(expression.item(row, 0));
		});
	QObject::connect(&remove_expression, &QPushButton::clicked, &dialog, [&]
		{
			if (expression.currentRow() >= 0)
				expression.removeRow(expression.currentRow());
			number_expressions();
		});

	// 選択Objectの境界を残し、各Objectの元入力群をrank順に取得する。
	CalculationSelectionEditor selection_editor;
	selection_editor.setObjectName("calculationSelectionEditor");
	tabs.addTab(&selection_editor, "Selection conditions");
	std::vector<size_t> order;
	for (size_t index = 0; index < choices.size(); ++index)
		order.push_back(index);
	if (choices.size() > 1)
		mode.setCurrentIndex(int(CalculationMode::Combined));
	auto capture_selection = [&]
	{
		std::vector<CalculationObjectType> types;
		for (const auto index : order)
			types.push_back(selected_types[index]);
		if (std::ranges::any_of(types, [](const auto& type)
				{
					return !type.anchor && (type.workflow.isEmpty() || type.drawing.isEmpty());
				}))
		{
			selection_editor.SetRule({});
			return;
		}
		selection_editor.UseSelection(types);
	};
	// 名前のないWorkflowを他のWorkflowと誤照合しない。手動計算は条件なしでも利用できる。
	capture_selection();
	QPushButton capture("Use current selection order");
	capture.setAutoDefault(false);
	selection_editor.layout()->addWidget(&capture);
	QObject::connect(&capture, &QPushButton::clicked, &dialog, capture_selection);
	QTableWidget input_table(0, 2);
	input_table.setObjectName("calculationObjects");
	input_table.setHorizontalHeaderLabels({ "Selected object (rank order)", "Calculation data" });
	input_table.horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	input_table.horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	input_table.setSelectionBehavior(QAbstractItemView::SelectRows);
	input_table.setSelectionMode(QAbstractItemView::SingleSelection);
	input_table.setEditTriggers(QAbstractItemView::NoEditTriggers);
	input_table.setMaximumHeight(160);
	calculation_layout.insertWidget(0, &input_table);
	QHBoxLayout input_buttons;
	QPushButton move_up("Move object up"), move_down("Move object down");
	move_up.setAutoDefault(false);
	move_down.setAutoDefault(false);
	input_buttons.addWidget(&move_up);
	input_buttons.addWidget(&move_down);
	input_buttons.addStretch();
	calculation_layout.insertLayout(1, &input_buttons);
	auto calculation_objects = [&]
	{
		std::vector<CalculationObject> objects;
		for (const auto index : order)
		{
			const auto& choice = choices[index];
			const auto extract = choice.context ? choice.extracts.at(size_t(choice.context - 1)) : nullptr;
			objects.push_back(data.object(index, choice.anchor, extract));
		}
		return objects;
	};
	auto show_source = [&]
	{
		schema.clear();
		try
		{
			const auto objects = calculation_objects();
			int rank = 0, anchor = 0, count = 0;
			for (const auto& object : objects)
				count += int(object.inputs.size());
			const bool combined = mode.currentIndex() == int(CalculationMode::Combined);
			for (size_t index = 0; index < objects.size(); ++index)
			{
				if (!combined)
					rank = 0;
				auto object_item = new QTreeWidgetItem(&schema, { QString("Object %1 — %2").arg(index + 1).arg(choices[order[index]].name) });
				for (const auto& input : objects[index].inputs)
				{
					// 単一入力ではParserのrank修飾を使わない。個別・隣接計算では評価ごとにrankが変わる。
					const auto prefix = combined ? (count == 1 ? QString("Input") : QString("r%1").arg(rank++))
												 : QString("Input %1 in this object").arg(rank++);
					auto root = new QTreeWidgetItem(object_item, { QString("%1: %2 — %3").arg(prefix, input.source->name, PositionText(input.position)) });
					root->setToolTip(0, input.source->path);
					for (LayerType layer = -1; layer <= input.source->tree.GetMaxLayer(); ++layer)
					{
						auto item = new QTreeWidgetItem(root, { QString("Local layer %1").arg(layer) });
						for (const auto& [name, type] : input.source->tree.GetFieldInfosIn(layer))
							if (!input.source->IsInternalField(name))
								new QTreeWidgetItem(item, { QString::fromStdString(name), QString::fromStdString(std::string(DFieldInfo::GetTagTypeString(type))) });
					}
				}
				if (objects[index].anchor)
				{
					for (const auto& property : { "Position", "Orientation", "Scale", "Color" })
						new QTreeWidgetItem(object_item, { combined ? QString("@%1%2(index)").arg(property).arg(anchor) : QString::fromLatin1(property) });
					++anchor;
				}
			}
			row_count.setText(QString("%1 selected objects; %2 data inputs; %3 anchors. Up to %4 input ranks per evaluation.")
					.arg(objects.size())
					.arg(count)
					.arg(anchor)
					.arg(CalculationInputLimit()));
			schema.expandAll();
			schema.resizeColumnToContents(0);
		}
		catch (const adapt::Exception& error)
		{
			row_count.setText(QString::fromUtf8(error.what()));
		}
		catch (const std::exception& error)
		{
			row_count.setText(QString::fromUtf8(error.what()));
		}
		row_count.setWordWrap(true);
	};
	auto refresh_inputs = [&]
	{
		input_table.setRowCount(int(order.size()));
		for (size_t row = 0; row < order.size(); ++row)
		{
			const auto index = order[row];
			const auto& choice = choices[index];
			input_table.setItem(int(row), 0, new QTableWidgetItem(choice.name));
			// 同じ行のコンボを更新する。置換で削除待ちの古い入力欄や接続を残さない。
			auto context = qobject_cast<QComboBox*>(input_table.cellWidget(int(row), 1));
			if (!context)
			{
				context = new QComboBox;
				input_table.setCellWidget(int(row), 1, context);
			}
			QObject::disconnect(context, nullptr, &dialog, nullptr);
			const QSignalBlocker blocker(context);
			context->clear();
			context->setObjectName(QString("calculationContext%1").arg(index));
			context->addItem(choice.anchor ? "Anchor properties" : "Original inputs (all ranks)");
			for (const auto& source : choice.extracts)
				context->addItem("Extract — " + source->name);
			context->setCurrentIndex(choice.context);
			context->setEnabled(!choice.anchor);
			QObject::connect(context, &QComboBox::currentIndexChanged, &dialog, [&, index](int selected)
				{
					choices[index].context = selected;
					show_source();
				});
		}
		show_source();
	};
	for (const auto& [button, delta] : { std::pair{ &move_up, -1 }, std::pair{ &move_down, 1 } })
		QObject::connect(button, &QPushButton::clicked, &dialog, [&, delta]
			{
				const int row = input_table.currentRow(), next = row + delta;
				if (row < 0 || next < 0 || next >= int(order.size()))
					return;
				std::swap(order[row], order[next]);
				capture_selection();
				refresh_inputs();
				input_table.selectRow(next);
			});
	QObject::connect(&mode, &QComboBox::currentIndexChanged, &dialog, show_source);
	refresh_inputs();
	auto selection_rule = [&]
	{
		try
		{
			auto rule = selection_editor.Rule();
			if (rule.repeated_type && mode.currentIndex() == int(CalculationMode::Combined))
				throw InvalidArg("Any number of one type requires Each selected object or Consecutive objects.");
			return rule;
		}
		catch (...)
		{
			tabs.setCurrentWidget(&selection_editor);
			throw;
		}
	};
	auto apply_selection_rule = [&]
	{
		const auto rule = selection_rule();
		if (rule.objects.empty())
			return;
		std::vector<CalculationObjectType> types;
		for (auto index : order)
			types.push_back(selected_types[index]);
		const auto matched = MatchCalculationSelection(rule, types);
		if (!matched || (mode.currentIndex() == int(CalculationMode::ConsecutivePairs) && matched->size() - size_t(rule.anchors) < 2))
			throw InvalidArg("Selected object types, counts or order do not match the preset's Selection conditions.");
		std::vector<size_t> arranged;
		for (auto index : *matched)
			arranged.push_back(order[index]);
		if (arranged != order)
		{
			order = std::move(arranged);
			refresh_inputs();
		}
	};

	ExpressionDefinitionsEditor definitions;
	definitions.setObjectName("calculationDefinitions");
	tabs.insertTab(1, &definitions, "Expression definitions");
	if (choices.size() == 1)
		definitions.SetDefinitions(data.variables);

	auto calculation_settings = [&]
	{
		CalculationSettings settings;
		settings.expressions = expressions();
		settings.mode = static_cast<CalculationMode>(mode.currentIndex());
		settings.definitions = definitions.Definitions();
		return settings;
	};
	QVBoxLayout actions_layout(&actions);
	CalculationActionsEditor actions_editor(data.workflows, [&]
		{
			apply_selection_rule();
			return CalculateObjects(calculation_objects(), calculation_settings());
		});
	actions_editor.setObjectName("calculationActionsEditor");
	CalculationAction text_action;
	text_action.kind = CalculationAction::Kind::Text;
	text_action.name = "Text output";
	actions_editor.SetActions({ text_action });
	actions_layout.addWidget(&actions_editor);
	QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	buttons.button(QDialogButtonBox::Ok)->setText("Calculate");
	layout.addWidget(&buttons);
	std::optional<CalculationResult> prepared;
	QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			try
			{
				apply_selection_rule();
				const auto objects = calculation_objects();
				if (objects.empty())
					throw InvalidArg("Select one or more data objects.");
				prepared = CalculateObjects(objects, calculation_settings());
				// 書式エラーもダイアログを閉じる前に報告し、修正するための入力を保持する。
				for (const auto& action : actions_editor.Actions())
					if (action.kind == CalculationAction::Kind::Text)
						FormatCalculationResult(*prepared, action.text, action.each_result);
				dialog.accept();
			}
			catch (const adapt::Exception& error)
			{
				QMessageBox::warning(&dialog, "Calculate", error.what());
			}
			catch (const std::exception& error)
			{
				// 式や書式の誤りでは入力内容を失わず、その場で修正できるようにする。
				QMessageBox::warning(&dialog, "Calculate", error.what());
			}
		});
	QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

	auto snapshot = [&]
	{
		// 保存前に別々に検証し、誤りのあるタブを表示する。
		ExpressionDefinitions values;
		try
		{
			values = definitions.Definitions();
		}
		catch (...)
		{
			tabs.setCurrentWidget(&definitions);
			throw;
		}
		const auto rule = selection_rule();
		CalculationPreset preset;
		preset.settings = { expressions(), CalculationMode(mode.currentIndex()), std::move(values) };
		preset.selection = rule;
		preset.actions = actions_editor.Actions();
		return preset;
	};
	bool preset_restored = false;
	auto restore = [&](const CalculationPreset& value, bool capture_unbound = true)
	{
		preset_restored = false;
		const auto matched = MatchCalculationPreset(value, selected_types);
		if (execute && !matched)
			throw InvalidArg("This preset does not match the selection. Open Calculate to set its Selection conditions.");
		set_expressions(value.settings.expressions.join('\n'));
		mode.setCurrentIndex(int(value.settings.mode));
		const auto& rule = value.selection;
		if (rule.objects.empty() && capture_unbound)
			// 未登録のプリセットを開く際に、直前に取得した選択条件を空に戻さない。
			capture_selection();
		else
			selection_editor.SetRule(rule);
		if (matched)
			order = *matched;
		// 別のPresetへ切り替えたときは、直前のExtract選択を混入させない。
		for (auto& choice : choices)
			choice.context = 0;
		refresh_inputs();
		definitions.SetDefinitions(value.settings.definitions);
		actions_editor.SetActions(value.actions);
		preset_restored = true;
	};
	PresetBar preset_buttons(dialog, snapshot, restore);
	form.insertRow(0, "Preset", &preset_buttons);
	auto& presets = preset_buttons.Presets();
	if (!preset_id.isEmpty())
	{
		const auto index = presets.findData(preset_id);
		if (index <= 0)
			throw InvalidArg("Calculation preset no longer exists.");
		presets.setCurrentIndex(index);
		if (execute && !preset_restored)
			return std::nullopt;
	}
	else
	{
		try
		{
			if (const auto previous = LastCalculation())
			{
				// ファイル保存後に編集して実行した内容も復元する。Presetファイルそのものは変更しない。
				restore(previous->preset, false);
				preset_buttons.SelectLast(previous->preset.id);
				// 同じObject群なら、同種Objectを手動で並べ替えた順序も戻す。
				// 選択自体は変更せず、別のObject群では通常の選択条件による並びを使う。
				std::vector<size_t> arranged;
				for (const auto& input : previous->inputs)
					for (size_t i = 0; i < choices.size(); ++i)
						if (input.object == choices[i].name && input.type == selected_types[i] && std::ranges::find(arranged, i) == arranged.end())
						{
							arranged.push_back(i);
							break;
						}
				if (arranged.size() == order.size() && previous->inputs.size() == order.size())
					order = std::move(arranged);
				for (size_t row = 0; row < order.size() && row < previous->inputs.size(); ++row)
				{
					const auto& input = previous->inputs[row];
					auto& choice = choices[order[row]];
					QStringList extracts;
					for (const auto& source : choice.extracts)
						extracts.append(source->name);
					// 別のWorkflowや構成の変わったExtractへ、古いコンボ番号を適用しない。
					if (input.type == selected_types[order[row]] && input.extracts == extracts)
						choice.context = input.context;
				}
				refresh_inputs();
			}
		}
		catch (const adapt::Exception& error)
		{
			QMessageBox::warning(&dialog, "Last calculation", error.what());
		}
	}
	if (!execute)
	{
		// キャンセルも含め、利用者が調整した大きさを次回の編集へ引き継ぐ。
		// プリセットの直接実行では、表示していないダイアログの寸法を保存しない。
		dialog.resize(QSettings().value("Calculate/dialogSize", QSize(900, 720)).toSize());
		const auto accepted = dialog.exec() == QDialog::Accepted;
		QSettings().setValue("Calculate/dialogSize", dialog.size());
		if (!accepted)
			return std::nullopt;
	}
	if (choices.empty())
		return CalculationDialogResult{};

	apply_selection_rule();
	const auto objects = calculation_objects();
	if (objects.empty())
		throw InvalidArg("Select one or more data objects.");
	auto result = prepared ? std::move(*prepared) : CalculateObjects(objects, calculation_settings());
	CalculationEditorState state;
	state.preset = snapshot();
	state.preset.id = presets.currentData().toString();
	state.preset.name = presets.currentText();
	for (const auto index : order)
	{
		CalculationInputChoice input{ selected_types[index], {}, choices[index].context, choices[index].name };
		for (const auto& source : choices[index].extracts)
			input.extracts.append(source->name);
		state.inputs.push_back(std::move(input));
	}
	return CalculationDialogResult{ std::move(state), std::move(result) };
}
} // namespace adapt::ive
