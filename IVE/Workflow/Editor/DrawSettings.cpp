#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Widgets/ParameterHelp.h>
#include <IVE/Widgets/ActorPropertyControls.h>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QPushButton>

namespace adapt::ive
{
bool WorkflowEditor::EditDraw(const QString& id, DrawSettings settings)
{
	QDialog dialog(this);
	const auto initial_spec = ResolveDrawing(settings);
	auto& spec = settings.mapping;
	const QStringList shapes{ "Sphere", "Cube", "Arrow", "Cylinder", "Plane", "Line", "Tube", "Delaunay", "Label", "Volume" };
	dialog.setWindowTitle(id + " — " + shapes.at(int(spec.shape)));
	auto layout = new QVBoxLayout(&dialog);
	auto tabs = new QTabWidget(&dialog);
	layout->addWidget(tabs);
	auto page = [&](const QString& title)
	{
		auto contents = new QWidget;
		auto form = new QFormLayout(contents);
		form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
		auto scroll = new QScrollArea;
		scroll->setFrameShape(QFrame::NoFrame);
		scroll->setWidgetResizable(true);
		scroll->setWidget(contents);
		tabs->addTab(scroll, title);
		return form;
	};
	// ノードの編集は適用時にだけ確定する。上流が未接続でも描画設定を準備できる。
	std::shared_ptr<DataSource> source;
	try
	{
		source = AnalyzeWorkflow(Document(), m_base, id, &m_cache).sources.value(id);
	}
	catch (const adapt::Exception&)
	{
		// 上流のエラーはSchemaに表示される。
	}
	QStringList fields;
	if (source)
		for (LayerType layer = -1; layer <= source->tree.GetMaxLayer(); ++layer)
			for (const auto& [name, type] : source->schema.GetLayerSpec(layer).fields)
				fields << QString::fromStdString(name);
	auto variables = new ExpressionDefinitionsEditor;
	variables->SetDefinitions(spec.variables);
	variables->setToolTip(ParameterHelp("variables"));
	auto references = new ReferenceValuesEditor(*this, id, variables);
	tabs->addTab(references, "Expression definitions");
	auto draft_document = [&]
	{
		auto node = m_nodes.value(id);
		node.settings = settings;
		references->Apply(node);
		return DraftDocument(id, node);
	};
	// 定数欄にParserを組み込まず、明示的な参照と数値入力を切り替える。
	auto referenced_setting = [&](QWidget* number, const SettingNumber& initial, std::function<double()> direct_value,
								  std::function<void(SettingNumber)> changed)
	{
		auto row = new QHBoxLayout;
		const auto ref = std::get_if<SettingReference>(&initial);
		const auto reference = ref ? ref->name : QString{};
		auto mode = references->Selector(number, reference);
		number->setVisible(reference.isEmpty());
		row->addWidget(mode);
		row->addWidget(number);
		connect(mode, &QComboBox::currentIndexChanged, &dialog, [mode, number, direct_value, changed]
			{
				const auto name = mode->currentData().toString();
				number->setVisible(name.isEmpty());
				changed(name.isEmpty() ? SettingNumber(direct_value()) : SettingNumber(SettingReference{ name }));
			});
		return std::pair{ row, mode };
	};
	auto numeric_setting = [&](QDoubleSpinBox* number, const SettingNumber& initial, std::function<void(SettingNumber)> changed)
	{
		auto [row, mode] = referenced_setting(number, initial, [number]
			{
				return number->value();
			},
			changed);
		connect(number, &QDoubleSpinBox::valueChanged, &dialog, [mode, changed](double value)
			{
				if (mode->currentData().toString().isEmpty())
					changed(value);
			});
		return row;
	};
	auto mapping = page("Data mapping");
	mapping->addRow(new QLabel("Parser expressions evaluated for each drawn element."));
	auto edit = [&](const QString& value, const QString& key)
	{
		auto box = new QLineEdit(value);
		box->setObjectName("Draw/" + key);
		box->setToolTip(ParameterHelp(key));
		if (!fields.isEmpty())
			box->setCompleter(new QCompleter(fields, box));
		return box;
	};
	auto tuple = [&](const QString& title, const QString& key, std::array<std::string, 3> RenderMapping::* member)
	{
		auto row = new QHBoxLayout;
		for (int i = 0; i < 3; ++i)
		{
			auto box = edit(QString::fromStdString((spec.*member)[i]), key + QString::number(i));
			box->setToolTip(ParameterHelp(key));
			row->addWidget(box);
			connect(box, &QLineEdit::textChanged, &dialog, [&, member, i](const QString& text)
				{
					(spec.*member)[i] = text.toStdString();
				});
		}
		mapping->addRow(title, row);
	};
	auto expression = [&](const QString& title, const QString& key, std::string RenderMapping::* member)
	{
		auto box = edit(QString::fromStdString(spec.*member), key);
		mapping->addRow(title, box);
		connect(box, &QLineEdit::textChanged, &dialog, [&, member](const QString& text)
			{
				spec.*member = text.toStdString();
			});
	};
	auto choice = [&](QFormLayout* form, const QString& key, const QString& title, const QStringList& names, int index,
					  std::function<void(int)> changed)
	{
		auto box = new QComboBox;
		box->setObjectName("Draw/" + key);
		box->addItems(names);
		box->setToolTip(ParameterHelp(key));
		box->setCurrentIndex(index);
		form->addRow(title, box);
		connect(box, &QComboBox::currentIndexChanged, &dialog, std::move(changed));
	};
	tuple(spec.shape == Shape::Volume ? "Voxel indices (I / J / K)" : "Position (X / Y / Z)", "position", &RenderMapping::position);

	if (spec.shape == Shape::Tube || spec.shape == Shape::Line)
		tuple("End (X / Y / Z)", "end", &RenderMapping::end);
	if (spec.shape == Shape::Tube)
		expression("Radius", "radius", &RenderMapping::radius);
	if (spec.shape <= Shape::Plane)
	{
		tuple("Scale (X / Y / Z)", "scale", &RenderMapping::scale);
		choice(mapping, "rotationMode", "Rotation mode", { "Direction", "Euler XYZ", "Euler ZXZ", "Rodrigues" }, int(spec.rotation_mode),
			[&](int index)
			{
				spec.rotation_mode = renderer::RotationMode(index);
			});
		tuple("Orientation", "direction", &RenderMapping::direction);
		auto gpu = new QCheckBox;
		gpu->setToolTip(ParameterHelp("gpu"));
		gpu->setChecked(spec.gpu);
		mapping->addRow("GPU instancing", gpu);
		connect(gpu, &QCheckBox::toggled, &dialog, [&](bool enabled)
			{
				spec.gpu = enabled;
			});
	}
	if (spec.shape == Shape::Label)
	{
		expression("Text", "label", &RenderMapping::label);
		expression("Text format", "labelFormat", &RenderMapping::label_format);
		expression("Priority", "priority", &RenderMapping::priority);
	}
	else
	{
		choice(mapping, "colorMode", "Color space", { "RGB", "HSV", "OKLCH" }, int(spec.color_mode),
			[&](int index)
			{
				spec.color_mode = renderer::ColorMode(index);
			});
		tuple("Color components", "color", &RenderMapping::color);
		expression(spec.shape == Shape::Volume ? "Per-voxel opacity" : "Per-object opacity", "alpha", &RenderMapping::alpha);
	}
	if (spec.shape == Shape::Volume)
	{
		auto grid = page("Grid settings");
		grid->addRow(new QLabel("One grid per drawing. Enter numbers or select reference values."));
		for (const auto& entry : { std::pair{ "VolumeDimensions", &DrawSettings::volume_dimensions },
				 std::pair{ "VolumeSpacing", &DrawSettings::volume_spacing }, std::pair{ "VolumeOrigin", &DrawSettings::volume_origin } })
		{
			const auto [key, member] = entry;
			const bool dimensions = member == &DrawSettings::volume_dimensions;
			const bool spacing = member == &DrawSettings::volume_spacing;
			for (int axis = 0; axis < 3; ++axis)
			{
				auto number = new QDoubleSpinBox(&dialog);
				number->setObjectName("Draw/" + QString(key) + QString::number(axis));
				number->setDecimals(dimensions ? 0 : 10);
				number->setRange(dimensions ? 2 : spacing ? 1e-10
														  : -1e15,
					dimensions ? INT_MAX : 1e15);
				number->setValue(dimensions ? initial_spec.volume_dimensions[axis] : spacing ? initial_spec.volume_spacing[axis]
																							 : initial_spec.volume_origin[axis]);
				grid->addRow(QString(key).mid(6) + " " + QString("XYZ").mid(axis, 1),
					numeric_setting(number, (settings.*member)[axis], [&, member, axis](SettingNumber value)
						{
							(settings.*member)[axis] = std::move(value);
						}));
			}
		}
	}
	auto geometry = page(spec.shape == Shape::Label ? "Text and placement" : "Actor");
	tabs->setCurrentIndex(tabs->count() - 1);
	auto appearance = spec.shape == Shape::Label || spec.shape == Shape::Volume ? geometry : page("Surface and lighting");
	if (spec.shape == Shape::Cylinder)
		choice(geometry, "CylinderAxis", "Cylinder axis", { "X", "Y", "Z" }, spec.cylinder_axis, [&](int index)
			{
				spec.cylinder_axis = index;
			});
	const QMap<QString, QStringList> enums{
		{ "Representation", { "Points", "Wireframe", "Surface" } }, { "Justification", { "Left", "Center", "Right" } },
		{ "VerticalJustification", { "Bottom", "Center", "Top" } }, { "Shape", { "None", "Rectangle", "Rounded rectangle" } },
		{ "Style", { "Filled", "Outline" } }, { "IteratorType", { "Full sort", "Queue", "Depth first", "Frustum" } }
	};
	auto properties = settings.properties;
	const auto available = DecodeDrawingProperties(ActorPropertyDefaults(spec.shape));
	const auto common = DecodeDrawingProperties(ActorPropertyDefaults(Shape::Line));
	auto direct_number = [](const SettingNumber& number, double fallback)
	{
		const auto value = std::get_if<double>(&number);
		return value ? *value : fallback;
	};
	for (auto it = available.begin(); it != available.end(); ++it)
	{
		const auto key = it.key();
		const auto value = properties.contains(key) ? properties.value(key) : it.value();
		auto form = common.contains(key) && key != "UniformScale" ? appearance : geometry;
		auto title = QString(key).replace(QRegularExpression("([a-z])([A-Z])"), "\\1 \\2");
		if (enums.contains(key))
		{
			const auto number = std::get_if<SettingNumber>(&value);
			const SettingNumber initial = number ? *number : SettingNumber(0.);
			auto box = new QComboBox;
			box->setObjectName("Draw/" + key);
			box->addItems(enums[key]);
			box->setCurrentIndex(int(direct_number(initial, 0)));
			// 列挙値も数値プロパティなので、固定選択と計算値参照を同じ方法で切り替える。
			auto [row, mode] = referenced_setting(box, initial, [box] { return double(box->currentIndex()); },
				[&, key](SettingNumber value) { properties[key] = std::move(value); });
			form->addRow(title, row);
			connect(box, &QComboBox::currentIndexChanged, &dialog, [&, key, mode](int index)
				{
					if (mode->currentData().toString().isEmpty())
						properties[key] = SettingNumber(double(index));
				});
			continue;
		}
		if (std::holds_alternative<bool>(it.value()))
		{
			auto box = new QCheckBox;
			box->setToolTip(ParameterHelp(key));
			const auto boolean = std::get_if<bool>(&value);
			const auto number = std::get_if<SettingNumber>(&value);
			box->setChecked(boolean ? *boolean : number && direct_number(*number, 0) != 0);
			box->setObjectName("Draw/" + key);
			const SettingNumber initial = number ? *number : SettingNumber(box->isChecked() ? 1. : 0.);
			auto [row, mode] = referenced_setting(box, initial, [box] { return box->isChecked() ? 1. : 0.; },
				[&, key](SettingNumber value)
				{
					if (const auto direct = std::get_if<double>(&value))
						properties[key] = *direct != 0.;
					else
						properties[key] = std::move(value);
				});
			form->addRow(title, row);
			connect(box, &QCheckBox::toggled, &dialog, [&, key, mode](bool enabled)
				{
					if (mode->currentData().toString().isEmpty())
						properties[key] = enabled;
				});
			continue;
		}
		if (const auto fallback = std::get_if<SettingNumber>(&it.value()))
		{
			const auto number = std::get_if<SettingNumber>(&value);
			const auto initial = number ? *number : *fallback;
			auto box = ActorPropertyNumber(&dialog, key, direct_number(initial, direct_number(*fallback, 0)), false);
			box->setObjectName("Draw/" + key);
			form->addRow(title, numeric_setting(box, initial, [&, key](SettingNumber value)
									{
										properties[key] = std::move(value);
									}));
			continue;
		}
		const auto& defaults = std::get<QList<SettingNumber>>(it.value());
		const auto current = std::get_if<QList<SettingNumber>>(&value);
		const auto values = current && current->size() == defaults.size() ? *current : defaults;
		auto row = new QHBoxLayout;
		const auto axes = key.endsWith("Color") ? QStringLiteral("RGB") : QStringLiteral("XYZ");
		for (qsizetype i = 0; i < values.size(); ++i)
		{
			auto box = ActorPropertyNumber(&dialog, key, direct_number(values[i], 0), axes == "RGB");
			box->setObjectName("Draw/" + key + QString::number(i));
			box->setAccessibleName(axes.mid(i, 1));
			row->addLayout(numeric_setting(box, values[i], [&, key, i, values](SettingNumber number)
				{
					if (!properties.contains(key) || !std::holds_alternative<QList<SettingNumber>>(properties[key]))
						properties[key] = values;
					std::get<QList<SettingNumber>>(properties[key])[i] = std::move(number);
				}));
		}
		form->addRow(title + " (" + axes.left(values.size()) + ")", row);
	}
	auto data = page("Order and information");
	auto lines = [&](const QString& title, const QString& key, std::vector<std::string> RenderMapping::* member)
	{
		QStringList values;
		for (const auto& item : spec.*member)
			values << QString::fromStdString(item);
		auto box = new QPlainTextEdit(values.join('\n'));
		box->setToolTip(ParameterHelp(key));
		data->addRow(title, box);
		connect(box, &QPlainTextEdit::textChanged, &dialog, [&, member, box]
			{
				(spec.*member).clear();
				for (const auto& line : box->toPlainText().split('\n', Qt::SkipEmptyParts))
					(spec.*member).push_back(line.toStdString());
			});
	};
	if (spec.shape != Shape::Volume)
		lines("Sort expressions", "sort", &RenderMapping::sort);
	auto descending = new QCheckBox;
	descending->setToolTip("Reverse the order specified by the sort expressions.");
	descending->setChecked(spec.descending);
	if (spec.shape != Shape::Volume)
		data->addRow("Descending order", descending);
	else
	{
		descending->setParent(&dialog);
		descending->hide();
	}
	connect(descending, &QCheckBox::toggled, &dialog, [&](bool on)
		{
			spec.descending = on;
		});
	lines("Information expressions", "information", &RenderMapping::information);
	for (const auto& entry : { std::pair{ "description", &RenderMapping::description }, std::pair{ "informationFormat", &RenderMapping::information_format } })
	{
		const auto [key, member] = entry;
		auto box = edit(spec.*member, key);
		data->addRow(member == &RenderMapping::description ? "Description" : "Information format", box);
		connect(box, &QLineEdit::textChanged, &dialog, [&, member](const QString& text)
			{
				spec.*member = text;
			});
	}
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			Guard([&]
				{
					settings.properties = properties;
					spec.variables = variables->Definitions();
					ValidateWorkflow(draft_document(), false);
					if (source)
					{
						const auto checked = AnalyzeWorkflow(draft_document(), m_base, id, &m_cache);
						RenderPlan validate(source, checked.drawings.value(id));
					}
					dialog.accept();
				});
		});
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	dialog.resize(730, 560);
	if (dialog.exec() != QDialog::Accepted)
		return false;
	m_nodes[id].settings = settings;
	references->Apply(m_nodes[id]);
	ScheduleRebuild(id);
	return true;
}
} // namespace adapt::ive
