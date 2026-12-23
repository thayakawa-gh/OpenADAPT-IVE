#include <IVE/Application/MainWindow.h>
#include <IVE/Core/ApplicationSettings.h>
#include <IVE/Core/Yaml.h>
#include <Renderer/Core/Renderer.h>
#include <QAction>
#include <QApplication>
#include <QColor>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QScopedValueRollback>
#include <QStatusBar>
#include <QSpinBox>
#include <QVBoxLayout>
#include <vtkRenderer.h>
#include <IVE/Application/InteractorStyle.h>
#include <IVE/Widgets/FileDialogs.h>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTableWidget>
#include <QTreeWidget>

namespace adapt::ive
{
void MainWindow::ApplyEnvironment()
{
	QSettings settings;
	const auto defaults = DefaultSettings();
	auto get = [&](const QString& key)
	{
		return settings.value(key, defaults.value(key));
	};
	const auto colors = get("View/background").toStringList();
	const QColor first(colors.value(0, "#000000")), second(colors.value(1, "#000000"));
	m_renderer->SetBackground(first.redF(), first.greenF(), first.blueF());
	m_renderer->SetBackground2(second.redF(), second.greenF(), second.blueF());
	m_renderer->GetRenderer()->SetGradientBackground(get("View/gradient").toBool());
	m_renderer->EnableDepthPeeling(get("View/depthPeeling").toBool());
	m_renderer->SetMaxPeels(get("View/maxPeels").toInt());
	m_renderer->SetOcclusionRatio(get("View/occlusionRatio").toDouble());
	m_renderer->SetFlyMode(get("Axes/flyMode").toInt());
	m_renderer->SetGridLineLocation(get("Axes/gridLineLocation").toInt());
	const bool parallel = get("View/parallelProjection").toBool();
	m_renderer->SetParallelProjection(parallel);
	for (auto action : findChildren<QAction*>())
	{
		if (action == m_actions.projection)
		{
			QSignalBlocker blocker(action);
			action->setChecked(parallel);
		}
		const auto key = "Shortcuts/" + action->text();
		if (action->property("defaultShortcut").isValid())
			action->setShortcut(QKeySequence(settings.value(key, action->property("defaultShortcut")).toString()));
	}
	using ColorSetter = void (renderer::Renderer::*)(double, double, double);
	using FlagSetter = void (renderer::Renderer::*)(bool);
	const std::array<ColorSetter, 3> lines{ &renderer::Renderer::SetXColor, &renderer::Renderer::SetYColor, &renderer::Renderer::SetZColor };
	const std::array<ColorSetter, 3> texts{ &renderer::Renderer::SetXTextColor, &renderer::Renderer::SetYTextColor, &renderer::Renderer::SetZTextColor };
	const std::array<FlagSetter, 3> grids{ &renderer::Renderer::SetDrawXGridlines, &renderer::Renderer::SetDrawYGridlines, &renderer::Renderer::SetDrawZGridlines };
	const std::array<FlagSetter, 3> inner{ &renderer::Renderer::SetDrawXInnerGridlines, &renderer::Renderer::SetDrawYInnerGridlines, &renderer::Renderer::SetDrawZInnerGridlines };
	for (int axis = 0; axis < 3; ++axis)
	{
		const auto prefix = QString("Axes/%1/").arg(QString("XYZ")[axis]);
		const QColor line(get(prefix + "lineColor").toString()), text(get(prefix + "textColor").toString());
		(m_renderer.get()->*lines[axis])(line.redF(), line.greenF(), line.blueF());
		(m_renderer.get()->*texts[axis])(text.redF(), text.greenF(), text.blueF());
		(m_renderer.get()->*grids[axis])(get(prefix + "grid").toBool());
		(m_renderer.get()->*inner[axis])(get(prefix + "innerGrid").toBool());
	}
	const auto bindings = settings.value("Mouse/bindings").toByteArray();
	if (!bindings.isEmpty())
		ApplyMouseBindings(ReadYaml(bindings));
	m_opacity->setSingleStep(get("Properties/opacityStep").toDouble());
	m_line_width->setSingleStep(get("Properties/lineWidthStep").toDouble());
	if (auto limit = findChild<QSpinBox*>("selectedRowsLimit"))
	{
		QSignalBlocker blocker(limit);
		limit->setValue(get("Selection/listLimit").toInt());
	}
	{
		QScopedValueRollback updating(m_updating, true);
		UpdateDrawingProperties();
		UpdateMixedProperties();
	}
	UpdateHighlights();
	UpdateRecent();
	Refresh();
}

void MainWindow::EditHighlights()
{
	QDialog dialog(m_finder && m_finder->isVisible() ? m_finder : this->window());
	dialog.setWindowTitle("Highlights");
	QGridLayout layout(&dialog);
	layout.addWidget(new QLabel("Color", &dialog), 0, 1);
	layout.addWidget(new QLabel("Line width", &dialog), 0, 2);
	const QStringList labels{ "Selection", "Find next / previous", "Find all" };
	QSettings settings;
	std::array<QColor, HighlightSettings.size()> colors;
	std::array<QSpinBox*, HighlightSettings.size()> widths{};
	std::array<QPushButton*, HighlightSettings.size()> buttons{};

	// 色は背景テーマに依らず小さな色見本とRGBの16進表記で示す。
	auto show_color = [&](int index, const QColor& color)
	{
		colors[index] = color;
		QPixmap swatch(24, 16);
		swatch.fill(color);
		buttons[index]->setIcon(QIcon(swatch));
		buttons[index]->setText(color.name());
	};
	auto preview = [&]
	{
		SetHighlightStyle(colors[m_selection_kind], widths[m_selection_kind]->value());
		Refresh();
	};
	for (int i = 0; i < int(HighlightSettings.size()); ++i)
	{
		const auto& style = HighlightSettings[i];
		layout.addWidget(new QLabel(labels[i], &dialog), i + 1, 0);
		buttons[i] = new QPushButton(&dialog);
		show_color(i, QColor(settings.value(style.color_key, style.color).toString()));
		layout.addWidget(buttons[i], i + 1, 1);
		widths[i] = new QSpinBox(&dialog);
		widths[i]->setObjectName(style.width_key);
		widths[i]->setRange(1, 20);
		widths[i]->setSuffix(" px");
		widths[i]->setValue(settings.value(style.width_key, style.width).toInt());
		layout.addWidget(widths[i], i + 1, 2);
		connect(widths[i], &QSpinBox::valueChanged, &dialog, preview);
		connect(buttons[i], &QPushButton::clicked, &dialog, [&, i]
			{
				const auto color = QColorDialog::getColor(colors[i], &dialog, labels[i]);
				if (color.isValid())
				{
					show_color(i, color);
					preview();
				}
			});
	}

	// 既存の色は自動で変更しない。旧設定から新しい配色に戻す場合も、OKまでは描画だけを更新する。
	QDialogButtonBox actions(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, &dialog);
	layout.addWidget(&actions, 4, 0, 1, 3);
	connect(&actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(&actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(actions.button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog, [&]
		{
			for (size_t i = 0; i < HighlightSettings.size(); ++i)
			{
				QSignalBlocker block(widths[i]);
				show_color(int(i), QColor(HighlightSettings[i].color));
				widths[i]->setValue(HighlightSettings[i].width);
			}
			preview();
		});
	if (dialog.exec() == QDialog::Accepted)
	{
		for (size_t i = 0; i < HighlightSettings.size(); ++i)
		{
			settings.setValue(HighlightSettings[i].color_key, colors[i].name());
			settings.setValue(HighlightSettings[i].width_key, widths[i]->value());
		}
	}
	const auto& style = HighlightSettings[m_selection_kind];
	SetHighlightStyle(QColor(settings.value(style.color_key, style.color).toString()), settings.value(style.width_key, style.width).toInt());
	Refresh();
}

void MainWindow::EditSettings()
{
	QSettings settings;
	settings.sync();
	QSettings::SettingsMap values;
	for (const auto& key : settings.allKeys())
		values[key] = settings.value(key);
	QDialog dialog(this);
	dialog.setWindowTitle("Application settings (YAML)");
	dialog.resize(850, 650);
	QVBoxLayout layout(&dialog);
	QLabel location("File: " + settings.fileName() + "\nChanges apply on Save. Scale factor requires a restart.\n"
													 "External edits: use Reload settings from YAML. Comments are not retained when saving.",
		&dialog);
	location.setTextInteractionFlags(Qt::TextSelectableByMouse);
	location.setWordWrap(true);
	layout.addWidget(&location);
	const auto initial = EncodeSettings(values);
	QPlainTextEdit editor(QString::fromUtf8(initial), &dialog);
	layout.addWidget(&editor);
	QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
	layout.addWidget(&buttons);
	connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			try
			{
				const auto updated = DecodeSettings(editor.toPlainText().toUtf8());
				if (updated.contains("Mouse/bindings"))
					ApplyMouseBindings(ReadYaml(updated.value("Mouse/bindings").toByteArray()));
				// 表示時のYAMLとの差分だけを保存し、編集中に他のIVEが変更した履歴や設定を保つ。
				const auto original = DecodeSettings(initial);
				settings.sync();
				for (auto it = original.begin(); it != original.end(); ++it)
					if (!updated.contains(it.key()))
						settings.remove(it.key());
				for (auto it = updated.begin(); it != updated.end(); ++it)
					if (!original.contains(it.key()) || original.value(it.key()) != *it)
						settings.setValue(it.key(), *it);
				const auto defaults = DefaultSettings();
				for (auto it = defaults.begin(); it != defaults.end(); ++it)
					if (!settings.contains(it.key()))
						settings.setValue(it.key(), *it);
				settings.sync();
				if (settings.status() != QSettings::NoError)
					throw std::runtime_error("Cannot save application settings.");
				ApplyEnvironment();
				dialog.accept();
			}
			catch (const adapt::Exception& e)
			{
				QMessageBox::warning(&dialog, "Settings", e.what());
			}
			catch (const std::exception& e)
			{
				QMessageBox::warning(&dialog, "Settings", e.what());
			}
		});
	dialog.exec();
}

void MainWindow::ReloadSettings()
{
	try
	{
		QFile file(QSettings().fileName());
		if (!file.open(QIODevice::ReadOnly))
			throw std::runtime_error(file.errorString().toStdString());
		// キャッシュへ取り込む前に検証し、壊れた外部編集を画面に部分適用しない。
		const auto values = DecodeSettings(file.readAll());
		if (values.contains("Mouse/bindings"))
			ApplyMouseBindings(ReadYaml(values.value("Mouse/bindings").toByteArray()));
		QSettings settings;
		settings.sync();
		if (settings.status() != QSettings::NoError)
			throw std::runtime_error("Cannot reload application settings.");
		ApplyEnvironment();
		statusBar()->showMessage("Reloaded " + settings.fileName());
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

void MainWindow::Appearance()
{
	QDialog dialog(this);
	dialog.setWindowTitle("Background / axes / transparency");
	QFormLayout form(&dialog);
	auto colors = QSettings().value("View/background", QStringList{ "#000000", "#000000" }).toStringList();
	if (colors.size() != 2)
		colors = { "#000000", "#000000" };
	for (int i = 0; i < 2; ++i)
	{
		auto button = new QPushButton(colors[i], &dialog);
		form.addRow(i == 0 ? "Background" : "Gradient", button);
		connect(button, &QPushButton::clicked, this,
			[&, button, i]
			{
				auto c = QColorDialog::getColor(QColor(colors[i]), &dialog);
				if (c.isValid())
				{
					colors[i] = c.name();
					button->setText(c.name());
				}
			});
	}
	QCheckBox gradient("Gradient background", &dialog);
	gradient.setChecked(QSettings().value("View/gradient", false).toBool());
	gradient.setToolTip("Blend the Background and Gradient colors across the viewport.");
	form.addRow(&gradient);
	QCheckBox peeling("Depth peeling", &dialog);
	peeling.setChecked(QSettings().value("View/depthPeeling", true).toBool());
	peeling.setToolTip("Resolve overlapping transparent surfaces by rendering successive depth layers.");
	form.addRow(&peeling);
	QComboBox fly(&dialog), grid_location(&dialog);
	fly.addItems({ "Outer edges", "Closest triad", "Furthest triad", "Static triad", "Static edges" });
	fly.setCurrentIndex(QSettings().value("Axes/flyMode", 3).toInt());
	grid_location.addItems({ "All", "Closest", "Furthest" });
	grid_location.setCurrentIndex(QSettings().value("Axes/gridLineLocation", 2).toInt());
	form.addRow("Axes placement", &fly);
	fly.setToolTip("Choose which edges of the scene bounds carry axes. Closest/furthest follows the camera; static keeps fixed axes.");
	grid_location.setToolTip("Choose the bounding-box faces on which grid lines are drawn, relative to the camera.");
	form.addRow("Grid placement", &grid_location);
	std::array<QCheckBox*, 3> grids{}, inner{};
	std::array<QString, 3> line_colors{}, text_colors{};
	for (int axis = 0; axis < 3; ++axis)
	{
		const auto prefix = QString("Axes/%1/").arg(QString("XYZ")[axis]);
		auto panel = new QWidget(&dialog);
		auto row = new QHBoxLayout(panel);
		row->setContentsMargins(0, 0, 0, 0);
		grids[axis] = new QCheckBox("Grid", panel);
		inner[axis] = new QCheckBox("Inner grid", panel);
		grids[axis]->setToolTip("Show grid lines on the bounding-box faces for this axis.");
		inner[axis]->setToolTip("Show interior grid lines for this axis.");
		grids[axis]->setChecked(QSettings().value(prefix + "grid", false).toBool());
		inner[axis]->setChecked(QSettings().value(prefix + "innerGrid", false).toBool());
		row->addWidget(grids[axis]);
		row->addWidget(inner[axis]);
		line_colors[axis] = QSettings().value(prefix + "lineColor", "#ffffff").toString();
		text_colors[axis] = QSettings().value(prefix + "textColor", "#ffffff").toString();
		for (auto [label, color] : { std::pair{ "Line", &line_colors[axis] }, std::pair{ "Text", &text_colors[axis] } })
		{
			auto button = new QPushButton(QString(label) + ' ' + *color, panel);
			row->addWidget(button);
			connect(button, &QPushButton::clicked, &dialog, [&, button, color, label]
				{
					const auto chosen = QColorDialog::getColor(QColor(*color), &dialog);
					if (chosen.isValid())
					{
						*color = chosen.name();
						button->setText(QString(label) + ' ' + *color);
					}
				});
		}
		form.addRow(QString("%1 axis").arg(QString("XYZ")[axis]), panel);
	}
	QSpinBox peels(&dialog);
	peels.setRange(1, 1000);
	peels.setToolTip("Maximum number of transparent depth layers to render. Higher values can improve accuracy at a higher rendering cost.");
	peels.setValue(QSettings().value("View/maxPeels", 100).toInt());
	form.addRow("Maximum peels", &peels);
	QDoubleSpinBox ratio(&dialog);
	ratio.setRange(0, 1);
	ratio.setToolTip("Stop depth peeling when the remaining pixel fraction falls below this value. Smaller values favor accuracy over speed.");
	ratio.setSingleStep(.01);
	ratio.setValue(QSettings().value("View/occlusionRatio", .1).toDouble());
	form.addRow("Occlusion ratio", &ratio);
	QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	form.addRow(&buttons);
	connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	if (dialog.exec() != QDialog::Accepted)
		return;
	QSettings settings;
	settings.setValue("View/background", colors);
	settings.setValue("View/gradient", gradient.isChecked());
	settings.setValue("View/depthPeeling", peeling.isChecked());
	settings.setValue("View/maxPeels", peels.value());
	settings.setValue("View/occlusionRatio", ratio.value());
	settings.setValue("Axes/flyMode", fly.currentIndex());
	settings.setValue("Axes/gridLineLocation", grid_location.currentIndex());
	for (int axis = 0; axis < 3; ++axis)
	{
		const auto prefix = QString("Axes/%1/").arg(QString("XYZ")[axis]);
		settings.setValue(prefix + "grid", grids[axis]->isChecked());
		settings.setValue(prefix + "innerGrid", inner[axis]->isChecked());
		settings.setValue(prefix + "lineColor", line_colors[axis]);
		settings.setValue(prefix + "textColor", text_colors[axis]);
	}
	ApplyEnvironment();
}

void MainWindow::ConfigureShortcuts()
{
	QDialog dialog(this);
	dialog.setWindowTitle("Keyboard shortcuts");
	dialog.resize(680, 600);
	QVBoxLayout layout(&dialog);
	QTableWidget table(&dialog);
	table.setColumnCount(2);
	table.setHorizontalHeaderLabels({ "Action", "Shortcut" });
	layout.addWidget(&table);
	std::vector<QAction*> actions;
	auto visit = [&](auto&& self, QMenu* menu) -> void
	{
		for (auto action : menu->actions())
		{
			if (action->menu())
				self(self, action->menu());
			else if (!action->isSeparator() && !action->text().isEmpty())
				actions.push_back(action);
		}
	};
	for (auto action : menuBar()->actions())
		if (action->menu())
			visit(visit, action->menu());
	table.setRowCount(int(actions.size()));
	for (size_t i = 0; i < actions.size(); ++i)
	{
		auto name = new QTableWidgetItem(actions[i]->text());
		name->setFlags(name->flags() & ~Qt::ItemIsEditable);
		table.setItem(int(i), 0, name);
		table.setItem(int(i), 1, new QTableWidgetItem(actions[i]->shortcut().toString(QKeySequence::PortableText)));
	}
	table.horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	table.horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	layout.addWidget(&buttons);
	connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(&buttons, &QDialogButtonBox::accepted, &dialog,
		[&]
		{
			QSet<QString> used;
			for (int i = 0; i < table.rowCount(); ++i)
			{
				auto text = table.item(i, 1)->text();
				auto key =
					QKeySequence::fromString(text, QKeySequence::PortableText).toString(QKeySequence::PortableText);
				if ((!text.isEmpty() && key.isEmpty()) || (!key.isEmpty() && used.contains(key)))
				{
					ShowError("Invalid or duplicate keyboard shortcut.");
					return;
				}
				if (!key.isEmpty())
					used.insert(key);
			}
			for (size_t i = 0; i < actions.size(); ++i)
			{
				auto key = QKeySequence::fromString(table.item(int(i), 1)->text(), QKeySequence::PortableText);
				actions[i]->setShortcut(key);
				QSettings().setValue("Shortcuts/" + actions[i]->text(), key.toString(QKeySequence::PortableText));
			}
			dialog.accept();
		});
	dialog.exec();
}

void MainWindow::ApplyMouseBindings(const QJsonObject& bindings)
{
	const QStringList functions{ "Pick", "MulPick", "RelPick", "MulRelPick", "Rel0Pick", "Rel1Pick", "Rel2Pick", "MulRel0Pick",
		"MulRel1Pick", "MulRel2Pick", "ContextMenu", "Rotate", "Pan", "Spin",
		"Dolly", "DollyIn", "DollyOut", "None" };
	const QRegularExpression button(
		R"(^(?:(?:Ctrl|Alt|Shift)\+)*(?:LeftButton|RightButton|MiddleButton|WheelForward|WheelBackward)(?:\+Move)?$)");
	for (auto it = bindings.begin(); it != bindings.end(); ++it)
	{
		if (!button.match(it.key()).hasMatch() || !functions.contains(it.value().toString()))
			throw InvalidArg("Invalid mouse button or function.");
		const bool move = it.key().endsWith("+Move"),
				   drag = QStringList{ "Rotate", "Pan", "Spin", "Dolly" }.contains(it.value().toString());
		if (it.value() != "None" && move != drag)
			throw InvalidArg("Rotate/Pan/Spin/Dolly require a +Move binding; picking requires a click binding.");
	}
	m_style->SetDefaultMouseButton();
	auto effective = ReadYaml(DefaultSettings().value("Mouse/bindings").toByteArray());
	for (auto it = bindings.begin(); it != bindings.end(); ++it)
		effective[it.key()] = *it;
	for (auto it = effective.begin(); it != effective.end(); ++it)
	{
		auto function = it.value().toString();
		const auto key = it.key().toStdString();
		if (function.endsWith("Pick"))
		{
			const bool append = function.startsWith("Mul");
			if (append)
				function.remove(0, 3);
			const int layer = function == "RelPick" ? -2 : function.startsWith("Rel") ? function.mid(3, 1).toInt()
																					  : -1;
			m_style->SetMouseButton(key,
				[this, append, layer]
				{
					try
					{
						auto [actor, id] = m_style->PickObject();
						int selected_layer = layer;
						if (selected_layer == -2)
						{
							if (!actor || id < 0)
								return;
							int maximum = -1;
							for (const auto& [item, actor_state] : m_actor_states)
								if (actor_state->actor == actor)
									maximum = actor_state->plan->Spec().layer;
							if (maximum < 0)
								return;
							bool ok = false;
							selected_layer = QInputDialog::getInt(this, "Relation pick", "Select layer", 0, 0, maximum, 1, &ok);
							if (!ok)
								return;
						}
						Pick(actor, id, append, selected_layer);
					}
					catch (const adapt::Exception& e)
					{
						ShowError(e.what());
					}
					catch (const std::exception& e)
					{
						ShowError(e.what());
					}
				});
		}
		else if (function == "ContextMenu")
			m_style->SetMouseButton(
				key,
				[this]
				{
					QMenu menu(this);
					PopulateDrawingContextMenu(&menu);
					menu.exec(QCursor::pos());
				});
		else
			m_style->SetMouseButton(key, function.toStdString());
	}
}

void MainWindow::ConfigureMouse()
{
	QDialog dialog(this);
	dialog.setWindowTitle("Mouse bindings");
	dialog.resize(650, 520);
	QVBoxLayout layout(&dialog);
	QLabel help(
		"YAML maps buttons to actions. Use Ctrl+, Shift+, Alt+ modifiers and +Move for dragging.\nActions: Pick, MulPick, RelPick, MulRelPick, Rel0Pick/Rel1Pick/Rel2Pick, MulRel0Pick/MulRel1Pick/MulRel2Pick,\nContextMenu, Rotate, Pan, Spin, Dolly, DollyIn, DollyOut, None.",
		&dialog);
	layout.addWidget(&help);
	auto saved = QSettings().value("Mouse/bindings").toByteArray();
	if (saved.isEmpty())
		saved = WriteYaml(QJsonObject{ { "LeftButton", "Pick" },
			{ "Ctrl+LeftButton", "MulPick" },
			{ "Shift+LeftButton", "Rel0Pick" },
			{ "Alt+LeftButton", "Rel1Pick" },
			{ "Shift+Alt+LeftButton", "Rel2Pick" },
			{ "RightButton", "ContextMenu" },
			{ "LeftButton+Move", "Rotate" },
			{ "Shift+LeftButton+Move", "Pan" },
			{ "Ctrl+LeftButton+Move", "Spin" },
			{ "RightButton+Move", "Dolly" },
			{ "WheelForward", "DollyIn" },
			{ "WheelBackward", "DollyOut" } });
	try
	{
		saved = WriteYaml(ReadYaml(saved));
	}
	catch (const std::exception& e)
	{
		ShowError(e.what());
		return;
	}
	QPlainTextEdit editor(QString::fromUtf8(saved), &dialog);
	layout.addWidget(&editor);
	QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	layout.addWidget(&buttons);
	connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(&buttons, &QDialogButtonBox::accepted, &dialog,
		[&]
		{
			try
			{
				const auto bindings = ReadYaml(editor.toPlainText().toUtf8());
				ApplyMouseBindings(bindings);
				QSettings().setValue("Mouse/bindings", WriteYaml(bindings));
				dialog.accept();
			}
			catch (const adapt::Exception& e)
			{
				ShowError(e.what());
			}
			catch (const std::exception& e)
			{
				ShowError(e.what());
			}
		});
	dialog.exec();
}

void MainWindow::SettingsFile(bool save)
{
	auto path = save ? SaveFileDialog(this, "Export settings", "settings.ive.yaml", "YAML (*.yaml *.yml)")
					 : OpenFileDialog(this, "Import settings", {}, "YAML (*.yaml *.yml);;Legacy JSON (*.json)");
	if (path.isEmpty())
		return;
	try
	{
		QSettings settings;
		if (save)
		{
			QSettings::SettingsMap values;
			for (const auto& key : settings.allKeys())
				values[key] = settings.value(key);
			const auto bytes = EncodeSettings(values);
			QSaveFile file(path);
			if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
				throw InvalidArg(file.errorString().toStdString());
		}
		else
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly))
				throw InvalidArg(file.errorString().toStdString());
			const auto values = DecodeSettings(file.readAll());
			if (values.contains("Mouse/bindings"))
				ApplyMouseBindings(ReadYaml(values.value("Mouse/bindings").toByteArray()));
			for (auto it = values.begin(); it != values.end(); ++it)
				settings.setValue(it.key(), *it);
			settings.sync();
			ApplyEnvironment();
			statusBar()->showMessage("Settings imported. Scale factor requires a restart.");
		}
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
