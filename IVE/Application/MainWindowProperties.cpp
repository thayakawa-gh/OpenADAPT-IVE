#include <IVE/Application/MainWindow.h>
#include <IVE/Widgets/ActorPropertyControls.h>
#include <IVE/Widgets/PropertySpinBox.h>
#include <IVE/Widgets/ParameterHelp.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <Renderer/Actor/Polygon.h>
#include <Renderer/Actor/Volume.h>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QButtonGroup>
#include <QAbstractButton>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace adapt::ive
{
namespace
{
QJsonObject Properties(const renderer::AbstractActor& actor, QJsonObject result)
{
	if (auto volume = dynamic_cast<const renderer::VolumeActor*>(&actor))
	{
		result["Opacity"] = volume->GetOpacity();
		result["Lighting"] = volume->GetLighting();
		return result;
	}
	auto p = dynamic_cast<const renderer::Polygon*>(&actor);
	if (!p)
		return result;
#define GET(name) result[#name] = p->Get##name();
#define COLOR(name)                                     \
	{                                                   \
		auto c = p->Get##name();                        \
		result[#name] = QJsonArray{ c[0], c[1], c[2] }; \
	}
	GET(Opacity)
	GET(Lighting)
	GET(BackFace)
	GET(RenderPointsAsSpheres)
	GET(RenderLinesAsTubes)
	GET(Representation)
	GET(EdgeVisibility)
	GET(PointSize)
	GET(LineWidth)
	GET(Ambient)
	GET(Diffuse)
	GET(Specular)
	GET(SpecularPower)
	COLOR(EdgeColor)
	COLOR(AmbientColor)
	COLOR(DiffuseColor)
	COLOR(SpecularColor)
#undef GET
#undef COLOR
	result["Pickable"] = p->IsPickable();
	result["CellLocator"] = p->CellLocatorIsEnabled();
	return result;
}
} // namespace

void MainWindow::StoreActorProperties()
{
	for (auto& [item, actor_state] : m_actor_states)
		actor_state->plan->SetProperties(Properties(*actor_state->actor, actor_state->plan->Spec().properties));
}

void MainWindow::ApplyDrawingProperty(const QString& key, const QJsonValue& value, bool geometry, int component)
{
	if (m_updating)
		return;
	auto actor_state = CurrentActorState();
	if (!actor_state)
		return;
	try
	{
		// 見た目の変更では抽出・式評価を繰り返さず、変更した項目だけを既存Actorへ反映する。
		auto apply = [&](ActorState& target)
		{
			auto target_value = value;
			if (component >= 0)
			{
				auto components = Properties(*target.actor, target.plan->Spec().properties).value(key).toArray();
				if (components.isEmpty())
					components = value.toArray();
				components[component] = value.toArray()[component];
				target_value = components;
			}
			ApplyProperties(*target.actor, { { key, target_value } });
			auto values = target.plan->Spec().properties;
			values[key] = target_value;
			target.plan->SetProperties(std::move(values));
			if (target.workflow)
				for (const auto& [item, other] : m_actor_states)
					if (other.get() == &target)
					{
						// 見た目の編集は選択した実行の定義へ反映し、開いているEditorには書き込まない。
						auto definition = std::make_shared<WorkflowDefinition>(*target.workflow);
						const auto id = item->data(0, OutputNodeRole).toString();
						if (definition->document.nodes.contains(id))
							definition->document.nodes[id].Get<DrawSettings>().properties[key] = DecodeDrawingProperties({ { key, target_value } }).value(key);
						item->parent()->setData(0, WorkflowDefinitionRole, QVariant::fromValue(std::shared_ptr<const WorkflowDefinition>(definition)));
						auto& latest = m_source_workflows.at(SourceItem(item));
						if (latest == target.workflow)
							latest = definition;
						for (auto& [member, sibling] : m_actor_states)
							if (sibling->scene_id == target.scene_id)
								sibling->workflow = definition;
						break;
					}
			if (key == "CellLocator" && value.toBool())
				if (auto polygon = dynamic_cast<renderer::Polygon*>(target.actor))
					polygon->RebuildCellLocator();
		};
		apply(*actor_state);
		auto polygon = dynamic_cast<renderer::Polygon*>(actor_state->actor);
		if (m_property_group->isChecked() && polygon && Properties(*polygon, {}).contains(key))
			for (const auto& [item, other] : m_actor_states)
				if (other.get() != actor_state && other->scene_id == actor_state->scene_id &&
					dynamic_cast<renderer::Polygon*>(other->actor))
					apply(*other);
		if (geometry && polygon)
		{
			// 形状が変わった場合だけpick用索引と選択輪郭を更新する。GPUの属性配列は作り直さない。
			polygon->RebuildCellLocator();
			if (!m_selected.empty())
				UpdateHighlights();
		}
		Refresh();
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

void MainWindow::UpdateDrawingProperties()
{
	// 編集中は再構築しない。描画の切り替え時だけ欄を作り直し、折り畳み状態を維持する。
	auto layout = qobject_cast<QVBoxLayout*>(m_property_details->layout());
	while (auto item = layout->takeAt(0))
	{
		delete item->widget();
		delete item;
	}
	auto actor_state = CurrentActorState();
	m_property_details->setEnabled(actor_state != nullptr);
	m_property_group->setEnabled(actor_state && m_actor_states.contains(m_collections->currentItem()) && dynamic_cast<renderer::Polygon*>(actor_state->actor));
	if (!actor_state)
	{
		auto hint = new QLabel("Select a drawing to adjust its appearance.", m_property_details);
		hint->setWordWrap(true);
		layout->addWidget(hint);
		return;
	}
	const auto& spec = actor_state->plan->Spec();
	auto values = Properties(*actor_state->actor, spec.properties);
	auto defaults = ActorPropertyDefaults(spec.shape);
	for (auto it = defaults.begin(); it != defaults.end(); ++it)
		if (!values.contains(it.key()) && it.key() != "Visibility")
			values[it.key()] = it.value();
	if (spec.shape == Shape::Label)
	{
		m_opacity->setEnabled(true);
		m_opacity->setValue(values["Opacity"].toDouble(1));
	}
	const QStringList basic{ "Opacity", "Lighting", "Representation", "LineWidth" };
	const QStringList surface{ "BackFace", "EdgeVisibility", "EdgeColor", "PointSize",
		"RenderPointsAsSpheres", "RenderLinesAsTubes" };
	const QStringList lighting{ "Ambient", "AmbientColor", "Diffuse", "DiffuseColor",
		"Specular", "SpecularColor", "SpecularPower" };
	const QStringList picking{ "Pickable", "CellLocator" };
	const QStringList titles{ "Surface and lines", "Lighting and colors",
		spec.shape == Shape::Volume ? "Volume" : spec.shape == Shape::Label ? "Label"
																			: "Geometry",
		"Picking" };
	for (int section = 0; section < titles.size(); ++section)
	{
		auto fields = new QWidget(m_property_details);
		auto form = new QFormLayout(fields);
		form->setContentsMargins(0, 0, 0, 0);
		form->setRowWrapPolicy(QFormLayout::WrapLongRows);
		form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
		for (auto it = values.begin(); it != values.end(); ++it)
		{
			const auto key = it.key();
			if (basic.contains(key))
				continue;
			const int category = surface.contains(key) ? 0 : lighting.contains(key) ? 1
				: picking.contains(key)												? 3
																					: 2;
			if (category != section)
				continue;
			if (m_property_group->isEnabled() && m_property_group->isChecked() && category == 2)
				continue;
			const bool geometry = category == 2 && spec.shape != Shape::Label && spec.shape != Shape::Volume;
			QWidget* editor = nullptr;
			if (it.value().isBool())
			{
				auto checkbox = new QCheckBox(fields);
				checkbox->setChecked(it.value().toBool());
				connect(checkbox, &QCheckBox::checkStateChanged, this,
					[this, key, geometry](Qt::CheckState state)
					{
						if (state != Qt::PartiallyChecked)
							ApplyDrawingProperty(key, state == Qt::Checked, geometry);
					});
				editor = checkbox;
			}
			else if (it.value().isDouble())
			{
				auto spin = ActorPropertyNumber(fields, key, it.value().toDouble(), false);
				connect(spin, &QDoubleSpinBox::valueChanged, this,
					[this, spin, key, geometry](double value)
					{
						spin->setProperty("mixed", false);
						ApplyDrawingProperty(key, value, geometry);
					});
				connect(spin, &QDoubleSpinBox::editingFinished, this, [this, spin, key, geometry]
					{
						if (spin->property("mixed").toBool() && !spin->text().isEmpty())
						{
							spin->setProperty("mixed", false);
							ApplyDrawingProperty(key, spin->value(), geometry);
						}
					});
				editor = spin;
			}
			else if (it.value().isArray())
			{
				editor = new QWidget(fields);
				auto components_layout = new QHBoxLayout(editor);
				components_layout->setContentsMargins(0, 0, 0, 0);
				components_layout->setSpacing(3);
				std::vector<QDoubleSpinBox*> components;
				const bool color = key.endsWith("Color");
				for (const auto& value : it.value().toArray())
				{
					auto spin = ActorPropertyNumber(editor, key, value.toDouble(), color);
					const auto index = components.size();
					spin->setObjectName("drawingProperty_" + key + "_" + QString::number(index));
					const auto component_name = QString(color ? "RGB" : "XYZ").mid(index, 1);
					spin->setToolTip(component_name + ": " + ParameterHelp(key));
					spin->setAccessibleName(component_name);
					spin->setMinimumWidth(spin->fontMetrics().horizontalAdvance("0.00") + 40);
					components.push_back(spin);
					components_layout->addWidget(spin, 1);
				}
				for (int index = 0; index < components.size(); ++index)
				{
					auto spin = components[index];
					auto apply = [this, key, geometry, components, index, spin]
					{
						spin->setProperty("mixed", false);
						QJsonArray value;
						for (auto component : components)
							value.append(component->value());
						ApplyDrawingProperty(key, value, geometry, index);
					};
					connect(spin, &QDoubleSpinBox::valueChanged, this, apply);
					connect(spin, &QDoubleSpinBox::editingFinished, this, [spin, apply]
						{
							if (spin->property("mixed").toBool() && !spin->text().isEmpty())
								apply();
						});
				}
			}
			if (!editor)
				continue;
			editor->setObjectName("drawingProperty_" + key);
			editor->setToolTip(ParameterHelp(key));
			auto label = key;
			label.replace(QRegularExpression("([a-z])([A-Z])"), "\\1 \\2");
			// 成分は横一列に並べ、項目名の下でドックの幅を共有する。
			if (it.value().isArray())
			{
				label += key.endsWith("Color") ? " (R / G / B)" : (it.value().toArray().size() == 2 ? " (X / Y)" : " (X / Y / Z)");
				form->addRow(new QLabel(label, fields));
				form->addRow(editor);
			}
			else
				form->addRow(label, editor);
		}
		if (form->rowCount() == 0)
		{
			delete fields;
			continue;
		}
		auto toggle = new QToolButton(m_property_details);
		toggle->setText(titles[section]);
		toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		toggle->setCheckable(true);
		const auto state_key = ("expanded_" + titles[section]).toUtf8();
		const auto state = m_property_details->property(state_key.constData());
		const bool expanded = state.isValid() ? state.toBool() : section != 3;
		toggle->setChecked(expanded);
		toggle->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
		fields->setVisible(expanded);
		connect(toggle, &QToolButton::toggled, fields,
			[this, fields, toggle, state_key](bool checked)
			{
				fields->setVisible(checked);
				toggle->setArrowType(checked ? Qt::DownArrow : Qt::RightArrow);
				m_property_details->setProperty(state_key.constData(), checked);
			});
		layout->addWidget(toggle);
		layout->addWidget(fields);
	}
}

void MainWindow::UpdateMixedProperties()
{
	auto actor_state = CurrentActorState();
	auto buttons = findChild<QButtonGroup*>("representationButtons");
	for (auto button : buttons->buttons())
		button->setEnabled(m_representation->isEnabled());
	findChild<QSlider*>("opacitySlider")->setEnabled(m_opacity->isEnabled());
	if (!actor_state)
		return;
	const auto values = Properties(*actor_state->actor, actor_state->plan->Spec().properties);
	if (values.contains("Opacity"))
		m_opacity->setValue(values["Opacity"].toDouble());
	if (values.contains("LineWidth"))
		m_line_width->setValue(values["LineWidth"].toDouble());
	m_opacity->setProperty("mixed", false);
	m_line_width->setProperty("mixed", false);
	m_lighting->setTristate(false);
	m_lighting->setChecked(values["Lighting"].toBool());
	if (values.contains("Representation"))
		m_representation->setCurrentIndex(values["Representation"].toInt());
	if (!m_property_group->isChecked())
		return;
	QSet<QString> mixed;
	for (const auto& [item, other] : m_actor_states)
	{
		if (other.get() == actor_state || other->scene_id != actor_state->scene_id || !dynamic_cast<renderer::Polygon*>(other->actor))
			continue;
		const auto other_values = Properties(*other->actor, other->plan->Spec().properties);
		for (auto it = values.begin(); it != values.end(); ++it)
		{
			if (!other_values.contains(it.key()) || other_values[it.key()] == it.value())
				continue;
			if (it.value().isArray())
			{
				const auto first = it.value().toArray(), second = other_values[it.key()].toArray();
				for (int component = 0; component < std::min(first.size(), second.size()); ++component)
					if (first[component] != second[component])
						mixed.insert(it.key() + "_" + QString::number(component));
			}
			else
				mixed.insert(it.key());
		}
	}
	// 混在値は空欄／中間チェックで示す。変更したRGB成分だけを各Actorに反映する。
	for (const auto& key : mixed)
	{
		QWidget* editor = key == "Opacity" ? m_opacity : key == "LineWidth" ? m_line_width
			: key == "Lighting"												? static_cast<QWidget*>(m_lighting)
																			: m_property_details->findChild<QWidget*>("drawingProperty_" + key);
		if (auto spin = qobject_cast<QDoubleSpinBox*>(editor))
		{
			spin->clear();
			spin->setProperty("mixed", true);
			spin->setToolTip("Different values in this scene. Enter a value to apply it to all its actors.");
		}
		else if (auto checkbox = qobject_cast<QCheckBox*>(editor))
		{
			checkbox->setTristate(true);
			checkbox->setCheckState(Qt::PartiallyChecked);
		}
		if (key == "Representation")
			m_representation->setCurrentIndex(-1);
	}
}
} // namespace adapt::ive
