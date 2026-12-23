#include <IVE/Application/MainWindow.h>
#include <IVE/Widgets/ParameterHelp.h>
#include <IVE/Widgets/PropertySpinBox.h>
#include <Renderer/Core/Renderer.h>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QSignalBlocker>
#include <QDoubleSpinBox>

namespace adapt::ive
{

void MainWindow::PutAnchor()
{
	QDialog dialog(this);
	dialog.setObjectName("putAnchorDialog");
	dialog.setWindowTitle("Put anchor");
	auto form = new QFormLayout(&dialog);
	auto name = new QLineEdit("NoName", &dialog);
	auto shape = new QComboBox(&dialog);
	shape->addItems({ "Sphere", "Cube", "Arrow", "Cylinder" });
	form->addRow("Name", name);
	form->addRow("Shape", shape);
	auto components = [&](const QString& title, const QString& key, int count, double initial)
	{
		auto row = new QWidget(&dialog);
		auto layout = new QHBoxLayout(row);
		layout->setContentsMargins(0, 0, 0, 0);
		std::vector<QDoubleSpinBox*> values;
		for (int i = 0; i < count; ++i)
		{
			auto spin = new PropertySpinBox(row);
			spin->setRange(-1e15, 1e15);
			spin->setDecimals(9);
			spin->setValue(initial);
			spin->setObjectName(key + QString::number(i));
			spin->setToolTip(key == "anchorPosition" ? "Anchor X/Y/Z in the same world coordinate units as your data."
					: key == "anchorOrientation"	 ? ParameterHelp("direction")
					: key == "anchorScale"			 ? "Scale factor along each axis; Isotropic uses the X value for all axes."
													 : "Color components in the selected RGB/HSV space (0–1); the fourth component is opacity (0 transparent, 1 opaque).");
			spin->setKeyboardTracking(false);
			layout->addWidget(spin);
			values.push_back(spin);
		}
		form->addRow(title, row);
		return values;
	};
	auto position = components("Position X / Y / Z", "anchorPosition", 3, 0);
	auto focal = new QPushButton("Current focal point", &dialog);
	form->addRow(focal);
	auto set_focal = [this, position]
	{
		const auto point = m_renderer->GetFocalPoint();
		for (int i = 0; i < 3; ++i)
			position[i]->setValue(point[i]);
	};
	connect(focal, &QPushButton::clicked, &dialog, set_focal);
	set_focal();
	auto rotation_mode = new QComboBox(&dialog);
	rotation_mode->addItems({ "Direction", "Euler XYZ", "Euler ZXZ", "Rodrigues" });
	rotation_mode->setObjectName("anchorRotationMode");
	rotation_mode->setToolTip(ParameterHelp("rotationMode"));
	form->addRow("Orientation", rotation_mode);
	auto orientation = components("Direction / rotation", "anchorOrientation", 3, 0);
	orientation[1]->setValue(1);
	auto scale_mode = new QComboBox(&dialog);
	scale_mode->addItems({ "Isotropic", "Each axis" });
	scale_mode->setObjectName("anchorScaleMode");
	scale_mode->setToolTip("Isotropic uses one scale factor for all axes. Each axis enables independent X, Y and Z factors.");
	form->addRow("Scale factors", scale_mode);
	auto scale = components("Scale X / Y / Z", "anchorScale", 3, 1);
	for (auto value : scale)
		value->setMinimum(1e-9);
	auto color_mode = new QComboBox(&dialog);
	color_mode->addItems({ "HSV", "RGB" });
	color_mode->setObjectName("anchorColorMode");
	form->addRow("Color mode", color_mode);
	auto channels = new QComboBox(&dialog);
	channels->addItems({ "1: Hue (HSV)", "3: Color", "4: Color + alpha" });
	channels->setCurrentIndex(1);
	channels->setObjectName("anchorChannels");
	channels->setToolTip("Choose hue only, three color components, or three color components plus opacity.");
	form->addRow("Channels", channels);
	auto color = components("Color / alpha", "anchorColor", 4, 1);
	for (auto value : color)
	{
		value->setRange(0, 1);
		value->setSingleStep(.01);
	}
	auto update = [scale_mode, scale, color_mode, channels, color]
	{
		for (int i = 1; i < 3; ++i)
			scale[i]->setEnabled(scale_mode->currentIndex() == 1);
		if (color_mode->currentIndex() == 1 && channels->currentIndex() == 0)
			channels->setCurrentIndex(1);
		for (int i = 1; i < 4; ++i)
			color[i]->setEnabled(i < 3 ? channels->currentIndex() != 0 : channels->currentIndex() == 2);
	};
	connect(scale_mode, &QComboBox::currentIndexChanged, &dialog, update);
	connect(color_mode, &QComboBox::currentIndexChanged, &dialog, update);
	connect(channels, &QComboBox::currentIndexChanged, &dialog, update);
	update();
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	buttons->button(QDialogButtonBox::Ok)->setText("Put");
	form->addRow(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	if (dialog.exec() != QDialog::Accepted)
		return;
	try
	{
		// 整数位置でも小数位置でも同じ型の1行を作り、描画式から直接参照する。
		auto source = std::make_shared<DataSource>();
		source->name = name->text();
		source->tree.SetTopLayer({});
		source->tree.AddLayer({ { "rows_x", FieldType::F64 }, { "rows_y", FieldType::F64 }, { "rows_z", FieldType::F64 } });
		source->tree.VerifyStructure();
		source->tree.Push(position[0]->value(), position[1]->value(), position[2]->value());
		auto spec = RenderSpec{};
		// この画面自身が生成したアンカーの座標。入力ファイルのフィールドは推測しない。
		spec.position = { "rows_x", "rows_y", "rows_z" };
		spec.shape = static_cast<Shape>(shape->currentIndex());
		spec.rotation_mode = static_cast<renderer::RotationMode>(rotation_mode->currentIndex());
		spec.color_mode = color_mode->currentIndex() == 0 ? renderer::ColorMode::HSV : renderer::ColorMode::RGB;
		for (int i = 0; i < 3; ++i)
		{
			spec.direction[i] = QString::number(orientation[i]->value(), 'g', 17).toStdString();
			spec.scale[i] = QString::number(scale[scale_mode->currentIndex() == 0 ? 0 : i]->value(), 'g', 17).toStdString();
			spec.color[i] = QString::number(channels->currentIndex() == 0 && i > 0 ? 1 : color[i]->value(), 'g', 17).toStdString();
		}
		// alphaを指定した場合だけ属性に反映し、不透明なアンカーの描画経路を維持する。
		if (channels->currentIndex() == 2)
			spec.alpha = QString::number(color[3]->value(), 'g', 17).toStdString();
		auto plan = std::make_unique<RenderPlan>(source, spec);
		AddActor(AddSource(source, true), std::move(plan));
		UpdateAnchors();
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

void MainWindow::UpdateAnchors()
{
	UpdateFileTable();
	if (!m_anchors)
		return;
	QSignalBlocker blocker(m_anchors);
	// 表示チェックの変更中にも呼ばれる。通知元の行を破棄せず、存在するActorの行は再利用する。
	QMap<QTreeWidgetItem*, QTreeWidgetItem*> rows;
	for (int row = m_anchors->topLevelItemCount() - 1; row >= 0; --row)
	{
		auto item = m_anchors->topLevelItem(row);
		auto actor_item = reinterpret_cast<QTreeWidgetItem*>(item->data(0, AnchorActorRole).value<quintptr>());
		if (!m_actor_states.contains(actor_item) || !m_anchor_sources.contains(SourceItem(actor_item)))
			delete m_anchors->takeTopLevelItem(row);
		else
			rows.insert(actor_item, item);
	}
	const QStringList shapes{ "Sphere", "Cube", "Arrow", "Cylinder", "Plane", "Line", "Tube", "Delaunay", "Label", "Volume" };
	for (const auto& [actor_item, actor_state] : m_actor_states)
	{
		auto source = SourceItem(actor_item);
		if (!m_anchor_sources.contains(source))
			continue;
		const auto center = actor_state->actor->GetCenterOfActor();
		auto item = rows.value(actor_item);
		if (!item)
			item = new QTreeWidgetItem(m_anchors);
		item->setText(0, source->text(0));
		item->setText(1, shapes[static_cast<int>(actor_state->plan->Spec().shape)]);
		item->setText(2, QString("%1, %2, %3").arg(center[0], 0, 'g', 8).arg(center[1], 0, 'g', 8).arg(center[2], 0, 'g', 8));
		item->setData(0, Qt::UserRole, QVariant::fromValue(reinterpret_cast<quintptr>(source)));
		item->setData(0, AnchorActorRole, QVariant::fromValue(reinterpret_cast<quintptr>(actor_item)));
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setCheckState(3, actor_state->actor->IsVisible() ? Qt::Checked : Qt::Unchecked);
		item->setToolTip(2, item->text(2));
	}
}
} // namespace adapt::ive
