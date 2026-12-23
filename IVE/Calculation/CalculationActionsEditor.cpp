#include <IVE/Calculation/CalculationActionsEditor.h>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <QComboBox>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QTableWidget>
#include <QVBoxLayout>

namespace adapt::ive
{
QString CalculationWorkflowKey(const WorkflowDocument& document)
{
	return document.id.isEmpty() ? document.name : document.id;
}

CalculationActionsEditor::CalculationActionsEditor(const std::vector<WorkflowDocument>& workflows, std::function<CalculationResult()> calculate, QWidget* parent)
	: QWidget(parent), m_workflows(workflows), m_calculate(std::move(calculate))
{
	auto layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	auto help = new QLabel("Actions use the same calculation results and run in order.\nText formatting uses {0}, {1}, …; anchor and drawing expressions use ${VAR0}, ${VAR1}, ….\nDrawing actions select an existing input group and open its condition settings for confirmation.");
	help->setWordWrap(true);
	layout->addWidget(help);
	m_table = new QTableWidget(0, 3);
	m_table->setObjectName("calculationActions");
	m_table->setHorizontalHeaderLabels({ "Action", "Name / workflow", "Result rows" });
	m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_table->setSelectionMode(QAbstractItemView::SingleSelection);
	layout->addWidget(m_table);
	auto buttons = new QHBoxLayout;
	layout->addLayout(buttons);
	for (const auto& title : { "Add text…", "Add anchor…", "Add drawing…", "Edit…", "Remove", "Up", "Down" })
	{
		auto button = new QPushButton(title);
		button->setAutoDefault(false);
		buttons->addWidget(button);
		connect(button, &QPushButton::clicked, this, [this, title = QString(title)]
			{
				int row = m_table->currentRow();
				if (title.startsWith("Add"))
				{
					CalculationAction action;
					action.kind = title.contains("text") ? CalculationAction::Kind::Text : title.contains("anchor") ? CalculationAction::Kind::Anchor : CalculationAction::Kind::Drawing;
					if (action.kind == CalculationAction::Kind::Text)
						action.name = "Text output";
					action.anchor.position = { "${VAR0}", "${VAR1}", "${VAR2}" };
					action.anchor.color = { "1", "0", "0" };
					action.each_result = action.kind != CalculationAction::Kind::Drawing;
					m_actions.push_back(action);
					row = int(m_actions.size()) - 1;
					Refresh();
					if (!Edit(row))
					{
						m_actions.pop_back();
						Refresh();
					}
				}
				else if (row >= 0)
				{
					if (title == "Edit…")
						Edit(row);
					else if (title == "Remove")
						m_actions.erase(m_actions.begin() + row);
					else
					{
						const int other = row + (title == "Up" ? -1 : 1);
						if (other >= 0 && other < int(m_actions.size()))
						{
							std::swap(m_actions[row], m_actions[other]);
							row = other;
						}
					}
					Refresh();
				}
				m_table->selectRow(row);
			});
	}
	connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int)
		{
			Edit(row);
		});
}

void CalculationActionsEditor::SetActions(std::vector<CalculationAction> actions)
{
	m_actions = std::move(actions);
	Refresh();
}

void CalculationActionsEditor::Refresh()
{
	m_table->setRowCount(int(m_actions.size()));
	for (int row = 0; row < int(m_actions.size()); ++row)
	{
		const auto& action = m_actions[row];
		const bool anchor = action.kind == CalculationAction::Kind::Anchor;
		const bool text = action.kind == CalculationAction::Kind::Text;
		m_table->setItem(row, 0, new QTableWidgetItem(text ? "Text formatting" : anchor ? "Anchor" : "Drawing"));
		m_table->setItem(row, 1, new QTableWidgetItem(text || anchor ? action.name : action.workflow + " / " + action.drawing + " / " + action.filter));
		m_table->setItem(row, 2, new QTableWidgetItem(action.each_result ? (text ? "All results" : "Each result") : "First result"));
	}
}

bool CalculationActionsEditor::Edit(int row)
{
	if (row < 0)
		return false;
	auto action = m_actions[row];
	QDialog dialog(this);
	dialog.setObjectName("calculationActionSettings");
	dialog.setWindowTitle(action.kind == CalculationAction::Kind::Text ? "Text formatting" : action.kind == CalculationAction::Kind::Anchor ? "Calculated anchor" : "Drawing from calculation");
	QVBoxLayout layout(&dialog);
	QScrollArea scroll;
	scroll.setWidgetResizable(true);
	scroll.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
	QWidget content;
	QVBoxLayout body(&content);
	scroll.setWidget(&content);
	layout.addWidget(&scroll);
	QFormLayout form;
	body.addLayout(&form);
	QComboBox scope;
	scope.addItems({ "First result", action.kind == CalculationAction::Kind::Text ? "All results" : "Each result" });
	scope.setObjectName("actionResultRows");
	scope.setCurrentIndex(action.each_result ? 1 : 0);
	form.addRow("Result rows", &scope);
	std::function<void()> read;
	if (action.kind == CalculationAction::Kind::Text)
	{
		auto name = new QLineEdit(action.name);
		name->setObjectName("actionTextName");
		form.addRow("Name", name);
		auto help = new QLabel("Output = Before + formatted rows joined by Row separator + After.\nAll text is literal. Use actual line breaks; braces are interpreted only in Row format.");
		help->setWordWrap(true);
		form.addRow(help);
		auto field = [&](const char* label, const char* key, const QString& value)
		{
			auto edit = new QPlainTextEdit(value);
			edit->setObjectName(key);
			edit->setMaximumHeight(58);
			form.addRow(label, edit);
			return edit;
		};
		auto format = field("Row format", "calculationFormat", action.text.format);
		format->setPlaceholderText("{{\"x\": {0:.4f}, \"y\": {1:.4f}}}");
		auto separator = field("Between result rows", "calculationRowSeparator", action.text.delimiter);
		auto prefix = field("Before all rows", "calculationPrefix", action.text.prefix);
		auto suffix = field("After all rows", "calculationSuffix", action.text.suffix);
		auto value_separator = field("Between values (no format)", "calculationValueSeparator", action.text.value_separator);
		value_separator->setToolTip("Used only when Row format is empty. The initial value is a tab; any literal string is accepted.");
		connect(format, &QPlainTextEdit::textChanged, &dialog, [=]
			{
				value_separator->setEnabled(format->toPlainText().isEmpty());
			});
		value_separator->setEnabled(format->toPlainText().isEmpty());
		auto console = new QCheckBox("Console"), clipboard = new QCheckBox("Clipboard"), stdout_box = new QCheckBox("Standard output");
		console->setObjectName("actionTextConsole");
		clipboard->setObjectName("actionTextClipboard");
		stdout_box->setObjectName("actionTextStdout");
		console->setChecked(action.to_console);
		clipboard->setChecked(action.to_clipboard);
		stdout_box->setChecked(action.to_stdout);
		auto destinations = new QHBoxLayout;
		for (auto box : { console, clipboard, stdout_box })
			destinations->addWidget(box);
		form.addRow("Output to", destinations);
		read = [&, name, format, separator, prefix, suffix, value_separator, console, clipboard, stdout_box]
		{
			if (!console->isChecked() && !clipboard->isChecked() && !stdout_box->isChecked())
				throw InvalidArg("Choose at least one text output destination.");
			action.name = name->text();
			action.text = { format->toPlainText(), separator->toPlainText(), value_separator->toPlainText(), prefix->toPlainText(), suffix->toPlainText() };
			action.to_console = console->isChecked();
			action.to_clipboard = clipboard->isChecked();
			action.to_stdout = stdout_box->isChecked();
		};
		auto preview_button = new QPushButton("Preview output");
		preview_button->setAutoDefault(false);
		auto preview = new QPlainTextEdit;
		preview->setObjectName("calculationOutputPreview");
		preview->setReadOnly(true);
		body.addWidget(preview_button);
		body.addWidget(preview, 1);
		connect(preview_button, &QPushButton::clicked, &dialog, [&, preview]
			{
				try
				{
					// プレビューは保存・出力せず、現在の計算条件からこのactionの文字列だけを作る。
					read();
					preview->setPlainText(FormatCalculationResult(m_calculate(), action.text, scope.currentIndex() == 1));
				}
				catch (const adapt::Exception& error)
				{
					QMessageBox::warning(&dialog, "Output preview", error.what());
				}
				catch (const std::exception& error)
				{
					QMessageBox::warning(&dialog, "Output preview", error.what());
				}
			});
	}
	else if (action.kind == CalculationAction::Kind::Anchor)
	{
		auto name = new QLineEdit(action.name);
		name->setObjectName("actionAnchorName");
		form.addRow("Name", name);
		auto shape = new QComboBox;
		shape->setObjectName("actionAnchorShape");
		shape->addItems({ "Sphere", "Cube", "Arrow", "Cylinder" });
		shape->setCurrentIndex(int(action.anchor.shape));
		form.addRow("Shape", shape);
		auto rotation = new QComboBox;
		rotation->addItems({ "Direction", "Euler XYZ", "Euler ZXZ", "Rodrigues" });
		rotation->setCurrentIndex(int(action.anchor.rotation_mode));
		form.addRow("Orientation mode", rotation);
		std::vector<std::function<void()>> reads;
		auto components = [&](const QString& label, const QString& key, auto& values)
		{
			std::vector<QLineEdit*> edits;
			auto container = new QWidget;
			auto fields = new QHBoxLayout(container);
			fields->setContentsMargins(0, 0, 0, 0);
			for (auto& value : values)
			{
				auto edit = new QLineEdit(QString::fromStdString(value));
				edit->setObjectName(key + QString::number(edits.size()));
				edits.push_back(edit);
				fields->addWidget(edit);
				reads.emplace_back([edit, &value]
					{
						value = edit->text().toStdString();
					});
			}
			form.addRow(label, container);
			return edits;
		};
		components("Position X / Y / Z", "actionPosition", action.anchor.position);
		components("Orientation X / Y / Z", "actionOrientation", action.anchor.direction);
		auto scale_mode = new QComboBox;
		scale_mode->addItems({ "Isotropic", "Each axis" });
		scale_mode->setCurrentIndex(action.anchor.scale[0] == action.anchor.scale[1] && action.anchor.scale[0] == action.anchor.scale[2] ? 0 : 1);
		form.addRow("Scale mode", scale_mode);
		const auto scales = components("Scale X / Y / Z", "actionScale", action.anchor.scale);
		// 色空間・成分数・成分値・不透明度を連続して配置する。
		auto color = new QComboBox;
		color->setObjectName("actionColorMode");
		color->addItems({ "RGB", "HSV", "OKLCH" });
		color->setCurrentIndex(int(action.anchor.color_mode));
		form.addRow("Color mode", color);
		auto channels = new QComboBox;
		channels->setObjectName("actionColorChannels");
		channels->addItems({ "Hue only (HSV)", "Three color components", "Color and opacity" });
		channels->setCurrentIndex(action.anchor.alpha.empty() || action.anchor.alpha == "1" ? 1 : 2);
		form.addRow("Color channels", channels);
		const auto colors = components("Color components", "actionColor", action.anchor.color);
		auto alpha = new QLineEdit(QString::fromStdString(action.anchor.alpha));
		form.addRow("Opacity (0–1)", alpha);
		auto hint = new QLabel("Each component accepts a constant or an expression using ${VARn}.\nIsotropic scale uses X for every axis. Hue-only uses HSV with saturation and value set to 1.");
		hint->setWordWrap(true);
		body.addWidget(hint);
		auto update = [=]
		{
			for (int i = 1; i < 3; ++i)
			{
				scales[i]->setEnabled(scale_mode->currentIndex() == 1);
				colors[i]->setEnabled(channels->currentIndex() != 0);
			}
			if (channels->currentIndex() == 0)
				color->setCurrentIndex(int(renderer::ColorMode::HSV));
			alpha->setEnabled(channels->currentIndex() == 2);
		};
		connect(scale_mode, &QComboBox::currentIndexChanged, &dialog, update);
		connect(channels, &QComboBox::currentIndexChanged, &dialog, update);
		update();
		auto definitions = new ExpressionDefinitionsEditor;
		definitions->SetDefinitions(action.anchor.variables);
		body.addWidget(definitions);
		read = [&, name, shape, rotation, color, alpha, reads, definitions, scale_mode, channels]
		{
			action.name = name->text();
			action.anchor.shape = Shape(shape->currentIndex());
			action.anchor.rotation_mode = renderer::RotationMode(rotation->currentIndex());
			action.anchor.color_mode = renderer::ColorMode(color->currentIndex());
			action.anchor.alpha = alpha->text().toStdString();
			action.anchor.variables = definitions->Definitions();
			for (const auto& read_value : reads)
				read_value();
			if (scale_mode->currentIndex() == 0)
				action.anchor.scale.fill(action.anchor.scale[0]);
			if (channels->currentIndex() == 0)
			{
				action.anchor.color_mode = renderer::ColorMode::HSV;
				action.anchor.color[1] = action.anchor.color[2] = "1";
			}
			if (channels->currentIndex() != 2)
				action.anchor.alpha = "1";
		};
	}
	else
	{
		auto workflow = new QComboBox, drawing = new QComboBox, filter = new QComboBox, preset = new QComboBox;
		workflow->setObjectName("actionWorkflow");
		drawing->setObjectName("actionDrawing");
		filter->setObjectName("actionFilter");
		for (const auto& document : m_workflows)
			workflow->addItem(document.name.isEmpty() ? (document.id.isEmpty() ? "Unnamed workflow" : document.id) : document.name, CalculationWorkflowKey(document));
		form.addRow("Target workflow", workflow);
		form.addRow("Draw node", drawing);
		form.addRow("Filter node", filter);
		form.addRow("Condition preset", preset);
		auto parameters = new ExpressionDefinitionsEditor;
		parameters->setObjectName("actionParameters");
		parameters->SetDefinitions(action.parameters);
		body.addWidget(new QLabel("Filter parameter bindings — e.g. PointX = ${VAR1}"));
		body.addWidget(parameters);
		auto defaults = new QPushButton("Use selected filter parameters");
		defaults->setAutoDefault(false);
		body.addWidget(defaults);
		auto use_defaults = [=, this]
		{
			if (workflow->currentIndex() < 0 || filter->currentIndex() < 0)
				return;
			const auto& settings = m_workflows[workflow->currentIndex()].nodes[filter->currentText()].Get<FilterSettings>();
			auto values = settings.parameters;
			for (const auto& choice : settings.presets)
				if (choice.name == preset->currentData().toString())
					values = choice.parameters;
			parameters->SetDefinitions(values);
		};
		// 初回は名前と既定値を表示する。以降の入力内容は選択変更だけでは捨てない。
		connect(defaults, &QPushButton::clicked, &dialog, use_defaults);
		auto refresh_filters = [=, this]
		{
			filter->clear();
			if (workflow->currentIndex() < 0)
				return;
			const auto& document = m_workflows[workflow->currentIndex()];
			const auto fixed = WorkflowInputNodes(document);
			QSet<QString> route;
			auto visit = [&](auto&& self, const QString& id) -> void
			{
				if (route.contains(id))
					return;
				route.insert(id);
				for (const auto& dependency : WorkflowDependencies(document.nodes[id]))
					self(self, dependency);
			};
			visit(visit, drawing->currentText());
			for (const auto& id : route)
				if (document.nodes[id].Type() == "Filter" && !fixed.contains(id))
					filter->addItem(id);
		};
		connect(drawing, &QComboBox::currentIndexChanged, &dialog, refresh_filters);
		auto refresh_drawings = [=, this]
		{
			drawing->clear();
			if (workflow->currentIndex() >= 0)
				for (const auto& node : m_workflows[workflow->currentIndex()].nodes)
					if (node.Type() == "Draw")
						drawing->addItem(node.id);
		};
		connect(workflow, &QComboBox::currentIndexChanged, &dialog, refresh_drawings);
		connect(filter, &QComboBox::currentIndexChanged, &dialog, [=, this]
			{
				preset->clear();
				preset->addItem("Current settings", QString{});
				if (workflow->currentIndex() >= 0 && filter->currentIndex() >= 0)
					for (const auto& choice : m_workflows[workflow->currentIndex()].nodes[filter->currentText()].Get<FilterSettings>().presets)
						preset->addItem(choice.name, choice.name);
			});
		workflow->setCurrentIndex(std::max(0, workflow->findData(action.workflow)));
		refresh_drawings();
		drawing->setCurrentText(action.drawing);
		filter->setCurrentText(action.filter);
		preset->setCurrentIndex(std::max(0, preset->findData(action.preset)));
		if (action.parameters.isEmpty())
			use_defaults();
		read = [&, workflow, drawing, filter, preset, parameters]
		{
			if (workflow->currentIndex() < 0 || drawing->currentIndex() < 0 || filter->currentIndex() < 0)
				throw InvalidArg("Choose a loaded workflow, Draw and editable Filter node.");
			action.workflow = workflow->currentData().toString();
			action.drawing = drawing->currentText();
			action.filter = filter->currentText();
			action.preset = preset->currentData().toString();
			action.parameters = parameters->Definitions();
		};
	}
	QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout.addWidget(&buttons);
	connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			try
			{
				read();
				action.each_result = scope.currentIndex() == 1;
				m_actions[row] = action;
				dialog.accept();
			}
			catch (const adapt::Exception& error)
			{
				QMessageBox::warning(&dialog, "Calculation action", error.what());
			}
			catch (const std::exception& error)
			{
				QMessageBox::warning(&dialog, "Calculation action", error.what());
			}
		});
	dialog.resize(640, 600);
	const bool accepted = dialog.exec() == QDialog::Accepted;
	Refresh();
	return accepted;
}
} // namespace adapt::ive
