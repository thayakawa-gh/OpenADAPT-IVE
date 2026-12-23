#include <QCheckBox>
#include <QDoubleSpinBox>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <IVE/Workflow/WorkflowLabels.h>
#include <IVE/Widgets/ParameterHelp.h>
#include <IVE/Core/FileReaders.h>
#include <QComboBox>
#include <QListWidget>
#include <QApplication>
#include <QFileInfo>
#include <IVE/Widgets/FileDialogs.h>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QInputDialog>
#include <QRegularExpression>
#include <QPushButton>
#include <QSpinBox>
#include <QPlainTextEdit>
#include <QTimer>
#include <QMenu>
#include <QPointer>
#include <QMouseEvent>
#include <QGraphicsProxyWidget>
#include <QGraphicsView>
#include <algorithm>
#include <limits>

namespace adapt::ive
{
namespace
{
// キャンバスに埋め込むとポップアップも子プロキシになり、他のカードとの重なりや
// 拡大率に左右される。選択肢はビュー上の座標に独立したメニューとして表示する。
class NodeMenu : public QMenu
{
public:
	using QMenu::QMenu;

protected:
	void showEvent(QShowEvent* event) override
	{
		QMenu::showEvent(event);
		setAttribute(Qt::WA_NoMouseReplay);
		qApp->installEventFilter(this);
	}
	void hideEvent(QHideEvent* event) override
	{
		qApp->removeEventFilter(this);
		QMenu::hideEvent(event);
	}
	bool eventFilter(QObject* target, QEvent* event) override
	{
		// プロキシ側にマウスが届いた場合も、メニューの外側でのクリックを一度で閉じる。
		if (isVisible() && event->type() == QEvent::MouseButtonPress &&
			!frameGeometry().contains(static_cast<QMouseEvent*>(event)->globalPosition().toPoint()))
		{
			close();
			return true;
		}
		return QMenu::eventFilter(target, event);
	}
};
class NodeComboBox : public QComboBox
{
public:
	void showPopup() override
	{
		auto proxy = graphicsProxyWidget();
		auto holder = parentWidget();
		while (!proxy && holder)
		{
			proxy = holder->graphicsProxyWidget();
			holder = holder->parentWidget();
		}
		if (!proxy || !proxy->scene() || proxy->scene()->views().isEmpty())
		{
			QComboBox::showPopup();
			return;
		}
		auto view = proxy->scene()->views().first();
		auto anchor = mapTo(proxy->widget(), QPoint(0, height()));
		if (m_menu)
			return;
		auto menu = new NodeMenu(view);
		m_menu = menu;
		connect(menu, &QMenu::aboutToHide, this, [this]
			{
				m_menu.clear();
				QComboBox::hidePopup();
			});
		menu->setAttribute(Qt::WA_DeleteOnClose);
		for (int index = 0; index < count(); ++index)
		{
			auto action = menu->addAction(itemText(index));
			action->setToolTip(itemData(index, Qt::ToolTipRole).toString());
			if (currentIndex() == index)
				menu->setActiveAction(action);
			connect(action, &QAction::triggered, this, [this, index]
				{
					setCurrentIndex(index);
					Q_EMIT activated(index);
				});
		}
		menu->popup(view->viewport()->mapToGlobal(view->mapFromScene(proxy->mapToScene(anchor))));
	}
	void hidePopup() override
	{
		if (m_menu)
			m_menu->close();
		else
			QComboBox::hidePopup();
	}

private:
	QPointer<QMenu> m_menu;
};
QLineEdit* Text(const QString& value, const std::function<void(QString)>& change)
{
	auto box = new QLineEdit(value);
	box->setMinimumWidth(25);
	QObject::connect(box, &QLineEdit::textEdited, box, change);
	return box;
}
QPushButton* Action(QBoxLayout* layout, const QString& title, const std::function<void()>& fn)
{
	auto button = new QPushButton(title);
	button->setAutoDefault(false);
	layout->addWidget(button);
	QObject::connect(button, &QPushButton::clicked, button, fn);
	return button;
}
QSpinBox* Integer(int value, int minimum, const std::function<void(int)>& change)
{
	auto spin = new QSpinBox;
	spin->setRange(minimum, 126);
	spin->setValue(value);
	QObject::connect(spin, &QSpinBox::valueChanged, spin, change);
	return spin;
}
} // namespace
QComboBox* WorkflowEditor::ReaderChoice(const QString& key, std::function<void(QString)> changed)
{
	auto combo = new NodeComboBox;
	combo->setToolTip(ParameterHelp("reader"));
	for (const auto& reader : DiscoverFileReaders())
	{
		// 絶対パス・拡張子なしの指定も、同じDLLの選択肢にまとめる。
		const QFileInfo file(reader.library);
		const bool selected = key == reader.id || key == file.completeBaseName() ||
			QFileInfo(m_base.absoluteFilePath(key)) == file;
		combo->addItem(file.fileName(), selected ? key : reader.id);
		combo->setItemData(combo->count() - 1, reader.library, Qt::ToolTipRole);
	}
	if (!key.isEmpty() && combo->findData(key) < 0)
		combo->addItem(QFileInfo(key).fileName(), key);
	combo->addItem("Choose library…");
	combo->setCurrentIndex(combo->findData(key));
	connect(combo, &QComboBox::activated, combo, [this, combo, changed, previous = key](int index) mutable
		{
			QString selected = combo->itemData(index).toString();
			if (selected.isEmpty())
			{
				auto dialog = QApplication::activeModalWidget();
				auto path = OpenFileDialog(dialog ? dialog : this, "Reader library", m_base.path(), "Reader libraries (*.dll *.so *.so.* *.dylib);;All files (*)");
				if (path.isEmpty())
				{
					combo->setCurrentIndex(combo->findData(previous));
					return;
				}
				selected = m_base.relativeFilePath(path);
				for (const auto& reader : DiscoverFileReaders())
					if (QFileInfo(reader.library) == QFileInfo(path))
					{
						selected = reader.id;
						break;
					}
				if (combo->findData(selected) < 0)
				{
					combo->insertItem(combo->count() - 1, QFileInfo(path).fileName(), selected);
					combo->setItemData(combo->findData(selected), path, Qt::ToolTipRole);
				}
				combo->setCurrentIndex(combo->findData(selected));
			}
			if (changed)
				changed(selected);
			previous = selected;
		});
	return combo;
}
QWidget* WorkflowEditor::MakeControls(const QString& id)
{
	auto controls = new QWidget;
	controls->setMinimumWidth(272);
	// ネイティブの複合コントロールに矢印の描画とヒット判定を任せる。
	controls->setStyleSheet("QLabel { color: #e4edf2; }");
	auto layout = new QVBoxLayout(controls);
	layout->setContentsMargins(3, 3, 3, 3);
	layout->setSpacing(4);
	auto form = new QFormLayout;
	form->setContentsMargins(0, 0, 0, 0);
	form->setSpacing(4);
	layout->addLayout(form);
	const auto node = m_nodes[id];
	const auto type = node.Type();
	if (type != "Scene")
		for (const auto& entry : { std::tuple{ "editOnOpen", "Edit on OpenFile", &WorkflowNode::edit_on_open },
				 std::tuple{ "editOnRerun", "Edit on condition rerun", &WorkflowNode::edit_on_rerun } })
		{
			const auto [key, label, member] = entry;
			auto check = new QCheckBox(label);
			check->setObjectName(id + "/" + key);
			check->setChecked(node.*member);
			if (member == &WorkflowNode::edit_on_rerun && WorkflowInputNodes(Document()).contains(id))
			{
				check->setEnabled(false);
				check->setToolTip("This node affects Reader input and is fixed during condition reruns. Edit it here and use Run workflow to create a new run.");
			}
			layout->addWidget(check);
			connect(check, &QCheckBox::toggled, this, [this, id, member](bool checked)
				{
					m_nodes[id].*member = checked;
				});
		}
	const int initial_width = type == "Filter" || type == "Extract" || type == "Join" || type == "Draw" || type == "Plot" ? 420
		: type == "StringFormat"																		? 360
																										: 272;
	// コールバックはノードIDから現在のモデルを取得する。文書差替えで参照を残さない。
	auto changed = [this]
	{
		m_schema_timer->start();
	};
	auto field = [&](const QString& label, const QString& key, auto member)
	{
		auto edit = Text(member(m_nodes[id]), [this, id, member, changed](QString value)
			{
				member(m_nodes[id]) = value;
				changed();
			});
		edit->setObjectName(id + "/" + key);
		edit->setToolTip(ParameterHelp(key));
		form->addRow(label, edit);
		return edit;
	};
	if (type == "FilePath" || type == "FolderPath")
	{
		auto path = field(type == "FilePath" ? "File" : "Folder", "path", [](WorkflowNode& node) -> QString&
			{
				return *WorkflowPath(node.settings);
			});
		path->setToolTip("Output the selected path as a String. Relative paths are resolved from the workflow YAML folder. Selecting a path does not load its contents.");
		if (type == "FilePath")
			field("File dialog filter", "fileFilter", [](WorkflowNode& node) -> QString&
				{
					return node.Get<FilePathSettings>().file_filter;
				});
		Action(layout, "Browse…", [this, path, type, id, changed]
			{
				const auto file = type == "FilePath" ? OpenFileDialog(this, "Input file", m_base.path(), m_nodes[id].Get<FilePathSettings>().file_filter)
													 : OpenDirectoryDialog(this, "Input folder", m_base.path());
				if (!file.isEmpty())
				{
					path->setText(m_base.relativeFilePath(file));
					*WorkflowPath(m_nodes[id].settings) = path->text();
					changed();
				}
			});
	}
	else if (type == "StringFormat")
	{
		auto help = new QLabel("{event} · {event:06} · {input0}");
		help->setToolTip("Use named parameters and connected Strings (input0, input1, ...). {event:06} pads an integer to six digits. {{ and }} produce literal braces. Each output has its own template.");
		layout->addWidget(help);
		const auto& settings = node.Get<StringFormatSettings>();
		for (auto it = settings.parameters.begin(); it != settings.parameters.end(); ++it)
		{
			const auto key = it.key();
			auto row = new QHBoxLayout;
			auto edit = new QLineEdit(ScalarText(it.value()));
			edit->setMinimumWidth(25);
			connect(edit, &QLineEdit::editingFinished, this, [this, id, key, changed, edit]
				{
					// カード上の値変更でも詳細設定で選んだ型を保持する。
					Guard([&]
						{
							auto& parameter = m_nodes[id].Get<StringFormatSettings>().parameters[key];
							auto parsed = ParseScalarText(edit->text(), parameter);
							if (parsed.index() != parameter.index())
								throw InvalidArg("Enter a value matching the parameter type.");
							parameter = std::move(parsed);
							changed();
						});
				});
			edit->setObjectName(id + "/parameter/" + key);
			edit->setToolTip("Shared value used by {" + key + "} in every output template.");
			row->addWidget(edit);
			Action(row, "−", [this, id, key]
				{
					m_nodes[id].Get<StringFormatSettings>().parameters.remove(key);
					RefreshCards(id);
				});
			form->addRow(key, row);
		}
		Action(layout, "Add parameter", [this, id]
			{
				Guard([&]
					{
						const auto name = QInputDialog::getText(this, "String parameter", "Name").trimmed();
						if (name.isEmpty())
							return;
						auto& values = m_nodes[id].Get<StringFormatSettings>().parameters;
						if (!QRegularExpression("^[A-Za-z_][A-Za-z0-9_]*$").match(name).hasMatch() ||
							QRegularExpression("^input[0-9]+$").match(name).hasMatch() || values.contains(name))
							throw InvalidArg("Use a unique parameter name (letters, digits, underscore). inputN is reserved for connections.");
						values[name] = QString{};
						RefreshCards(id);
					});
			});
		for (qsizetype i = 0; i < settings.outputs.size(); ++i)
		{
			auto row = new QHBoxLayout;
			for (const auto& entry : { std::pair{ "name", &StringOutput::name }, std::pair{ "format", &StringOutput::format } })
			{
				const auto [key, member] = entry;
				auto edit = Text(settings.outputs[i].*member, [this, id, i, member, changed](QString value)
					{
						m_nodes[id].Get<StringFormatSettings>().outputs[i].*member = value;
						changed();
						if (member == &StringOutput::name)
							Q_EMIT m_graph->nodeUpdated(m_graph->Id(id));
					});
				edit->setObjectName(id + "/output/" + QString::number(i) + "/" + key);
				edit->setPlaceholderText(member == &StringOutput::name ? "Output name" : "Template");
				edit->setToolTip(member == &StringOutput::name ? "Name shown next to this String output port." : help->toolTip());
				row->addWidget(edit, member == &StringOutput::name ? 1 : 3);
			}
			auto remove = Action(row, "−", [this, id, i]
				{
					RemoveStringOutput(id, int(i));
				});
			remove->setObjectName(id + "/removeOutput/" + QString::number(i));
			remove->setToolTip("Remove this output and its connections. Other outputs keep their connections.");
			layout->addLayout(row);
		}
		auto add = Action(layout, "Add output", [this, id]
			{
				auto& outputs = m_nodes[id].Get<StringFormatSettings>().outputs;
				QString name;
				for (int n = 1;; ++n)
				{
					name = "path" + QString::number(n);
					if (std::ranges::none_of(outputs, [&](const auto& output)
							{
								return output.name == name;
							}))
						break;
				}
				outputs.append({ name, "{input0}/{event:06}" });
				ScheduleRebuild(id);
			});
		add->setObjectName(id + "/addOutput");
	}
	else if (type == "Reader")
	{
		const auto& settings = node.Get<ReaderSettings>();
		auto combo = ReaderChoice(settings.library, [this, id, changed](QString library)
			{
				auto& settings = m_nodes[id].Get<ReaderSettings>();
				settings.library = library;
				changed();
			});
		form->addRow("Library", combo);
		form->addRow(new QLabel("Path from String input"));
	}
	else if (type == "Filter")
	{
		const auto& settings = node.Get<FilterSettings>();
		if (!settings.presets.isEmpty())
		{
			auto presets = new QListWidget;
			presets->setObjectName(id + "/preset");
			presets->setToolTip(ParameterHelp("preset"));
			for (const auto& preset : settings.presets)
				presets->addItem(preset.name);
			const auto selected = presets->findItems(settings.preset, Qt::MatchExactly);
			if (!selected.isEmpty())
				presets->setCurrentItem(selected.first());
			presets->setFixedHeight(presets->sizeHintForRow(0) * std::clamp(presets->count(), 3, 6) + 2 * presets->frameWidth());
			form->addRow("Preset", presets);
			connect(presets, &QListWidget::currentRowChanged, presets, [this, id](int index)
				{
					if (index < 0)
						return;
					auto& filter = m_nodes[id].Get<FilterSettings>();
					const auto preset = filter.presets[index];
					filter.expression = preset.expression;
					filter.parameters = preset.parameters;
					filter.preset = preset.name;
					RefreshCards(id);
				});
		}
		field("Condition", "expression", [](WorkflowNode& node) -> QString&
			{
				return node.Get<FilterSettings>().expression;
			});
		for (auto it = settings.parameters.begin(); it != settings.parameters.end(); ++it)
		{
			const auto scalar = std::get_if<ScalarValue>(&it.value());
			if (!scalar || std::holds_alternative<bool>(*scalar))
				continue;
			const auto key = it.key();
			auto edit = Text(ScalarText(*scalar), [this, id, key, changed](QString text)
				{
					bool valid = false;
					const auto number = text.toDouble(&valid);
					m_nodes[id].Get<FilterSettings>().parameters[key] = valid ? ScalarValue(number) : ScalarValue(text);
					changed();
				});
			edit->setObjectName(id + "/parameter/" + key);
			edit->setToolTip(ParameterHelp("parameters"));
			form->addRow(key, edit);
		}
		SetWorkflowLabelWidths(form);
	}
	else if (type == "Join")
	{
		const auto& rules = node.Get<JoinSettings>().rules;
		const auto count = std::max<qsizetype>(1, node.inputs.size() - 1);
		for (qsizetype i = 0; i < count; ++i)
		{
			const auto rule = i < rules.size() ? rules[i] : JoinRule{};
			for (bool right : { false, true })
			{
				auto line = new QHBoxLayout;
				const auto key_member = right ? &JoinRule::right_key : &JoinRule::left_key;
				const auto layer_member = right ? &JoinRule::right_layer : &JoinRule::left_layer;
				auto key_edit = Text(rule.*key_member, [this, id, i, key_member, changed](QString text)
					{
						auto& rules = m_nodes[id].Get<JoinSettings>().rules;
						while (rules.size() <= i)
							rules.append(JoinRule{});
						rules[i].*key_member = text;
						changed();
					});
				key_edit->setToolTip("Key expression evaluated in this input container to match rows. The right-hand keys must be unique at the specified layer.");
				line->addWidget(key_edit);
				auto depth = Integer(rule.*layer_member, 0, [this, id, i, layer_member, changed](int value)
					{
						auto& rules = m_nodes[id].Get<JoinSettings>().rules;
						while (rules.size() <= i)
							rules.append(JoinRule{});
						rules[i].*layer_member = value;
						changed();
					});
				depth->setPrefix("L");
				depth->setToolTip("Layer of this join key inside its original input container, before joining. The rN label identifies the input rank.");
				line->addWidget(depth);
				form->addRow(QString("r%1 key").arg(i + int(right)), line);
			}
		}
	}
	else if (type == "Extract")
	{
		const auto& settings = node.Get<ExtractSettings>();
		auto all_fields = new QCheckBox("Keep all input fields (Tree input)");
		all_fields->setObjectName(id + "/allFields");
		all_fields->setChecked(settings.all_fields);
		all_fields->setToolTip("When unchecked, extract only the listed columns. Explicit columns replace input columns with the same name.");
		form->addRow(all_fields);
		connect(all_fields, &QCheckBox::toggled, this, [this, id, changed](bool checked)
			{
				m_nodes[id].Get<ExtractSettings>().all_fields = checked;
				changed();
			});
		auto granularity = new QSpinBox;
		granularity->setObjectName(id + "/granularity");
		granularity->setRange(0, std::numeric_limits<int>::max());
		granularity->setSpecialValueText("Inherit");
		granularity->setValue(settings.granularity.value_or(0));
		granularity->setToolTip("Number of layer-0 elements assigned to each parallel task. Use 1 when each element has many descendants. Inherit keeps the current OpenADAPT value. The previous value is restored after this Extract finishes.");
		connect(granularity, &QSpinBox::valueChanged, this, [this, id, changed](int value)
			{
				m_nodes[id].Get<ExtractSettings>().granularity = value ? std::optional<int>(value) : std::nullopt;
				changed();
			});
		form->addRow("Granularity", granularity);
		for (qsizetype i = 0; i < settings.columns.size(); ++i)
		{
			auto line = new QHBoxLayout;
			for (const auto member : { &ExtractColumn::name, &ExtractColumn::expression })
			{
				auto edit = Text(settings.columns[i].*member, [this, id, i, member, changed](QString value)
					{
						m_nodes[id].Get<ExtractSettings>().columns[i].*member = value;
						changed();
					});
				edit->setPlaceholderText(member == &ExtractColumn::name ? "Column" : "Expression");
				edit->setToolTip(member == &ExtractColumn::name ? "Field name in the new extracted Tree." : "Expression for the new field. Its layer and type determine the output schema; aggregation expressions can produce fields at ancestor layers.");
				line->addWidget(edit, member == &ExtractColumn::name ? 1 : 2);
			}
			Action(line, "−", [this, id, i]
				{
					m_nodes[id].Get<ExtractSettings>().columns.removeAt(i);
					RefreshCards(id);
				});
			layout->addLayout(line);
		}
		Action(layout, "Add column", [this, id]
			{
				m_nodes[id].Get<ExtractSettings>().columns.append(ExtractColumn{});
				RefreshCards(id);
			});
	}
	else if (type == "Canvas")
		field("Title", "title", [](WorkflowNode& node) -> QString&
			{
				return node.Get<CanvasSettings>().title;
			});
	else if (type == "Plot")
	{
		// 座標とプロット形式はカードから直接変更し、軸ラベルや変数は詳細設定にまとめる。
		const auto& plot = node.Get<PlotSettings>();
		auto style = new NodeComboBox;
		style->setObjectName(id + "/style");
		style->addItems(PlotStyles());
		style->setCurrentText(plot.style);
		form->addRow("Style", style);
		auto layer = Integer(plot.layer, 0, [this, id, changed](int value)
			{
				m_nodes[id].Get<PlotSettings>().layer = value;
				changed();
			});
		layer->setObjectName(id + "/layer");
		layer->setToolTip("One point per row at this layer. Lines follow the input order.");
		form->addRow("Plot layer", layer);
		field("X", "x", [](WorkflowNode& node) -> QString&
			{
				return node.Get<PlotSettings>().x;
			});
		auto y = field("Y", "y", [](WorkflowNode& node) -> QString&
			{
				return node.Get<PlotSettings>().y;
			});
		auto z = field("Z", "z", [](WorkflowNode& node) -> QString&
			{
				return node.Get<PlotSettings>().z;
			});
		// 始点の式とともに編集する列はカードにも表示する。線種や文字の配置は詳細設定にまとめる。
		auto column = [&](const QString& name, const QString& key, QString PlotSettings::* member)
		{
			return field(name, key, [member](WorkflowNode& node) -> QString&
				{
					return node.Get<PlotSettings>().*member;
				});
		};
		auto delta_x = column("ΔX", "deltaX", &PlotSettings::delta_x);
		auto delta_y = column("ΔY", "deltaY", &PlotSettings::delta_y);
		auto below = column("Y below", "yBelow", &PlotSettings::y_below);
		auto label = column("Label", "label", &PlotSettings::label);
		// 参照で決まるビン数は詳細設定で切り替える。
		auto bin_count = [&](const QString& label, const QString& key, int PlotSettings::* member)
		{
			auto bins = new QSpinBox;
			bins->setObjectName(id + "/" + key);
			bins->setRange(1, 1000000);
			bins->setValue(plot.*member);
			if (plot.references.contains(key))
			{
				bins->setRange(0, 0);
				bins->setSpecialValueText(plot.references.value(key));
				bins->setEnabled(false);
			}
			form->addRow(label, bins);
			connect(bins, &QSpinBox::valueChanged, bins, [this, id, member](int value)
				{
					m_nodes[id].Get<PlotSettings>().*member = value;
				});
			return bins;
		};
		auto bins = bin_count("X bins", "binCount", &PlotSettings::bin_count);
		auto y_bins = bin_count("Y bins", "yBinCount", &PlotSettings::y_bin_count);
		auto show_fields = [form, y, z, bins, y_bins, delta_x, delta_y, below, label](const PlotSettings& settings)
		{
			form->setRowVisible(y, !settings.IsHistogram());
			form->setRowVisible(z, settings.IsHeatmap());
			form->setRowVisible(delta_x, settings.IsVectors());
			form->setRowVisible(delta_y, settings.IsVectors());
			form->setRowVisible(below, settings.IsFilledCurves() && !settings.closed);
			form->setRowVisible(label, settings.IsLabels());
			form->setRowVisible(bins, settings.HasBins());
			form->setRowVisible(y_bins, settings.IsHistogram2D());
		};
		show_fields(plot);
		connect(style, &QComboBox::currentTextChanged, style, [this, id, show_fields, changed, plot](const QString& value)
			{
				auto& settings = m_nodes[id].Get<PlotSettings>();
				settings.style = value;
				// 誤差棒や可変色・サイズを扱えない形式に切り替えても、同じカードで元に戻せるようにしておく。
				settings.x_error = settings.SupportsErrors() ? plot.x_error : QString{};
				settings.y_error = settings.SupportsErrors() ? plot.y_error : QString{};
				settings.variable_color = settings.SupportsVariableColor() ? plot.variable_color : QString{};
				settings.variable_size = settings.SupportsVariableSize() ? plot.variable_size : QString{};
				settings.bin_error = settings.IsMap() ? "None" : plot.bin_error;
				show_fields(settings);
				changed();
			});
	}
	else if (type == "Draw")
	{
		const auto& drawing = node.Get<DrawSettings>();
		auto shape = new NodeComboBox;
		shape->addItems({ "Sphere", "Cube", "Arrow", "Cylinder", "Plane", "Line", "Tube", "Delaunay", "Label", "Volume" });
		shape->setCurrentIndex(int(drawing.mapping.shape));
		connect(shape, &QComboBox::activated, shape, [this, id](int index)
			{
				auto& drawing = m_nodes[id].Get<DrawSettings>();
				auto spec = ResolveDrawing(drawing);
				SetRenderShape(spec, Shape(index));
				drawing.mapping = spec;
				drawing.properties = DecodeDrawingProperties(spec.properties);
				RefreshCards(id);
			});
		form->addRow("Shape", shape);
		shape->setToolTip("Geometry generated for each row at the drawing layer. Mapping and Actor settings depend on this choice.");
		auto layer = Integer(drawing.mapping.layer, 0, [this, id, changed](int value)
			{
				m_nodes[id].Get<DrawSettings>().mapping.layer = LayerType(value);
				changed();
			});
		layer->setToolTip(ParameterHelp("layer"));
		form->addRow("Draw layer", layer);
		auto page_layer = Integer(drawing.mapping.page_layer, -1, [this, id, changed](int value)
			{
				m_nodes[id].Get<DrawSettings>().mapping.page_layer = LayerType(value);
				changed();
			});
		page_layer->setObjectName(id + "/pageLayer");
		page_layer->setSpecialValueText("No paging");
		page_layer->setToolTip(ParameterHelp("pageLayer"));
		form->addRow("Page layer", page_layer);
		auto event_key = field("Event ID field", "eventField", [](WorkflowNode& node) -> QString&
			{
				return node.Get<DrawSettings>().event_field;
			});
		event_key->setEnabled(page_layer->value() >= 0);
		connect(page_layer, &QSpinBox::valueChanged, event_key, [event_key](int value)
			{
				event_key->setEnabled(value >= 0);
			});
		for (const auto& entry : { std::pair{ "position", &RenderMapping::position }, std::pair{ "direction", &RenderMapping::direction },
				 std::pair{ "end", &RenderMapping::end }, std::pair{ "color", &RenderMapping::color } })
		{
			const auto [key, member] = entry;
			if (member == &RenderMapping::end && drawing.mapping.shape != Shape::Line && drawing.mapping.shape != Shape::Tube)
				continue;
			if (member == &RenderMapping::direction && drawing.mapping.shape > Shape::Plane)
				continue;
			if (member == &RenderMapping::color && drawing.mapping.shape == Shape::Label)
				continue;
			auto line = new QHBoxLayout;
			for (int i = 0; i < 3; ++i)
			{
				auto edit = Text(QString::fromStdString((drawing.mapping.*member)[i]), [this, id, member, i, changed](QString value)
					{
						(m_nodes[id].Get<DrawSettings>().mapping.*member)[i] = value.toStdString();
						changed();
					});
				edit->setObjectName(id + "/" + key + "/" + QString::number(i));
				edit->setToolTip(ParameterHelp(key));
				line->addWidget(edit);
			}
			form->addRow(member == &RenderMapping::position && drawing.mapping.shape == Shape::Volume ? "Voxel indices" : key, line);
		}
	}
	else if (type == "Save")
		field("Output file", "path", [](WorkflowNode& node) -> QString&
			{
				return node.Get<SaveSettings>().path;
			})
			->setToolTip("Suggested JSON filename for Save output. Running the workflow alone does not write files.");
	// 詳細設定への入口は、全パラメータと行追加操作の後、Schemaの直前に揃える。
	// Sceneには設定画面がないため、動作しないボタンを表示しない。
	if (type != "Scene")
	{
		auto button = Action(layout, type == "Draw" ? "Drawing settings…" : type + " settings…", [this, id]
			{
				Guard([&]
					{
						Edit(id);
					});
			});
		button->setObjectName(id + "/settings");
	}
	layout->addWidget(new QLabel(WorkflowOutputType(type) == "String" ? "Preview" : "Schema"));
	auto schema = new QPlainTextEdit;
	schema->setObjectName("nodeSchema");
	schema->setReadOnly(true);
	// 縦方向に広げた分はSchemaへ割り当て、入力欄や設定ボタンの間隔を保つ。
	schema->setMinimumHeight(schema->fontMetrics().lineSpacing() * 5 + 10);
	layout->addWidget(schema, 1);
	controls->ensurePolished();
	layout->activate();
	controls->resize(initial_width, layout->minimumSize().height());
	return controls;
}
} // namespace adapt::ive
