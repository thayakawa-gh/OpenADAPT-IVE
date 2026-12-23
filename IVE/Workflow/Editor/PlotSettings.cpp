#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QVBoxLayout>
#include <QLabel>
#include <QDoubleSpinBox>
#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <QFormLayout>
#include <QTabWidget>
#include <IVE/Workflow/Editor/PlotFields.h>
#include <QCheckBox>
#include <QSpinBox>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <IVE/Widgets/ParameterHelp.h>

namespace adapt::ive
{
bool WorkflowEditor::EditPlot(WorkflowNode node)
{
	const auto id = node.id;
	QDialog dialog(isVisible() ? this : parentWidget());
	dialog.setWindowTitle(id + " — " + node.Type());
	auto layout = new QVBoxLayout(&dialog);
	auto tabs = new QTabWidget;
	layout->addWidget(tabs);
	auto data = new QWidget;
	auto form = new QFormLayout(data);
	tabs->addTab(data, "Data");
	auto parameters = new ExpressionDefinitionsEditor;
	auto references = new ReferenceValuesEditor(*this, id, parameters);
	PlotFields fields(dialog, *references);
	QLineEdit* bin_min = nullptr;
	QLineEdit* bin_max = nullptr;
	QLineEdit* y_bin_min = nullptr;
	QLineEdit* y_bin_max = nullptr;
	QLineEdit* color_min = nullptr;
	QLineEdit* color_max = nullptr;
	// OKで確定するまでは複製した設定だけを変更する。軸名が空なら座標式をそのまま表示する。
	auto& plot = node.Get<PlotSettings>();

	auto appearance = new QWidget;
	auto options = new QFormLayout(appearance);
	tabs->addTab(appearance, "Appearance");
	auto mapping = new QWidget;
	auto scales = new QFormLayout(mapping);
	tabs->addTab(mapping, "Color && size");
	auto style = new QComboBox;
	style->setObjectName("plotStyle");
	style->addItems(PlotStyles());
	style->setCurrentText(plot.style);
	form->addRow("Style", style);
	auto layer = new QSpinBox;
	layer->setRange(0, 126);
	layer->setValue(plot.layer);
	connect(layer, &QSpinBox::valueChanged, &dialog, [&plot](int value)
		{
			plot.layer = value;
		});
	form->addRow("Plot layer", layer);
	fields.AddText(form, "X expression", plot.x);
	auto y = fields.AddText(form, "Y expression", plot.y);
	auto z = fields.AddText(form, "Z expression", plot.z, "One value per grid cell");
	z->setObjectName("plotZ");
	z->setToolTip("Use evenly spaced X and Y cell centers. Each coordinate pair must occur only once.");
	auto delta_x = fields.AddText(form, "ΔX expression", plot.delta_x, "End X minus X");
	auto delta_y = fields.AddText(form, "ΔY expression", plot.delta_y, "End Y minus Y");
	delta_x->setObjectName("plotDeltaX");
	delta_y->setObjectName("plotDeltaY");
	auto closed = new QCheckBox("Close polygon in input order");
	closed->setObjectName("plotClosed");
	closed->setChecked(plot.closed);
	form->addRow(closed);
	auto below = fields.AddText(form, "Y below", plot.y_below, "Second curve or a constant");
	below->setObjectName("plotYBelow");
	auto label = fields.AddText(form, "Label expression", plot.label, "String or numeric expression");
	label->setObjectName("plotLabel");
	auto dx = fields.AddText(form, "X error", plot.x_error, "Optional ± magnitude");
	auto dy = fields.AddText(form, "Y error", plot.y_error, "Optional ± magnitude");
	// 2次元でも各軸を独立に自動設定できる。Xの設定名は1次元と共通にする。
	auto bin_axis = [&](const QString& axis, int& count, const auto& bounds, QLineEdit*& minimum, QLineEdit*& maximum)
	{
		const auto prefix = axis == "X" ? QString("bin") : QString("yBin");
		const auto name = axis == "X" ? QString("plotBin") : QString("plotYBin");
		auto bins = new QSpinBox;
		bins->setObjectName(name + "Count");
		bins->setRange(1, 1000000);
		bins->setValue(count);
		connect(bins, &QSpinBox::valueChanged, &dialog, [&count](int value)
			{
				count = value;
			});
		fields.AddNumber(plot.references, form, axis + " bins", prefix + "Count", bins);
		minimum = PlotFields::Limit(bounds, true);
		maximum = PlotFields::Limit(bounds, false);
		minimum->setObjectName(name + "Min");
		maximum->setObjectName(name + "Max");
		fields.AddNumber(plot.references, form, axis + " minimum (inclusive)", prefix + "Min", minimum);
		fields.AddNumber(plot.references, form, axis + " maximum (exclusive)", prefix + "Max", maximum);
		return bins;
	};
	const int first_bin_row = form->rowCount();
	auto bins = bin_axis("X", plot.bin_count, plot.bin_range, bin_min, bin_max);
	auto y_bins = bin_axis("Y", plot.y_bin_count, plot.y_bin_range, y_bin_min, y_bin_max);
	auto error = new QComboBox;
	error->addItems(PlotBinErrors());
	error->setCurrentText(plot.bin_error);
	form->addRow("Bin error", error);

	fields.AddText(options, "Title", plot.title);
	fields.AddText(options, "X label", plot.x_label, "Use X expression");
	auto y_label = fields.AddText(options, "Y label", plot.y_label);
	auto fixed_color = fields.AddText(options, "Color", plot.color, "Default or #RRGGBB");
	auto point = new QSpinBox;
	point->setObjectName("plotPointType");
	point->setRange(0, 15);
	point->setValue(plot.point_type);
	connect(point, &QSpinBox::valueChanged, &dialog, [&plot](int value)
		{
			plot.point_type = value;
		});
	options->addRow("Point type", point);
	// 番号を変更する前にも形状を確認できるように、ラベルと入力欄の両方に一覧を表示する。
	point->setToolTip(ParameterHelp("pointType"));
	options->labelForField(point)->setToolTip(point->toolTip());
	auto size = [&](double& field, double minimum = .01, double maximum = 100.)
	{
		auto spin = new QDoubleSpinBox;
		spin->setRange(minimum, maximum);
		spin->setSingleStep(.1);
		spin->setValue(field);
		connect(spin, &QDoubleSpinBox::valueChanged, &dialog, [&field](double value)
			{
				field = value;
			});
		return spin;
	};
	auto point_size = size(plot.point_size);
	auto line_width = size(plot.line_width);
	point_size->setObjectName("plotPointSize");
	line_width->setObjectName("plotLineWidth");
	auto size_mode = fields.AddNumber(plot.references, options, "Point size", "pointSize", point_size);
	auto width_mode = fields.AddNumber(plot.references, options, "Line width", "lineWidth", line_width);

	// 方向や配置はOpenADAPTの列挙値に対応した候補から選ぶ。
	auto choice = [&](const QString& name, const QString& key, const QStringList& choices, QString& field)
	{
		auto box = new QComboBox;
		box->setObjectName(key);
		box->addItems(choices);
		box->setCurrentText(field);
		connect(box, &QComboBox::currentTextChanged, &dialog, [&field](const QString& value)
			{
				field = value;
			});
		options->addRow(name, box);
		return box;
	};
	auto head = choice("Arrow head", "plotArrowHead", PlotArrowHeads(), plot.arrow_head);
	auto fill = choice("Arrow fill", "plotArrowFill", PlotArrowFills(), plot.arrow_fill);
	auto position = choice("Label position", "plotLabelPosition", PlotLabelPositions(), plot.label_position);

	// 非表示の設定も編集中は保持し、直接値と参照のどちらを表示するかを再表示時に復元する。
	auto appearance_number = [&](const QString& name, const QString& key, double& field, double low, double high)
	{
		const int row = options->rowCount();
		auto spin = size(field, low, high);
		spin->setObjectName("plot/" + key);
		fields.AddNumber(plot.references, options, name, key, spin);
		return [row, spin, options, key, &plot](bool visible)
		{
			options->setRowVisible(row, visible);
			spin->setVisible(visible && !plot.references.contains(key));
		};
	};
	auto opacity = appearance_number("Fill opacity", "fillOpacity", plot.fill_opacity, 0., 1.);
	auto font_size = appearance_number("Font size (pt)", "labelSize", plot.label_size, 1., 200.);
	auto rotate = appearance_number("Rotation (°)", "labelRotate", plot.label_rotate, -360., 360.);
	auto offset_x = appearance_number("X offset (characters)", "labelOffsetX", plot.label_offset_x, -1000., 1000.);
	auto offset_y = appearance_number("Y offset (characters)", "labelOffsetY", plot.label_offset_y, -1000., 1000.);

	// 座標と同じ行で評価する数値式。空欄に戻せばAppearanceの固定値を再利用できる。
	auto variable_color = fields.AddText(scales, "Variable color", plot.variable_color, "Numeric expression or blank for fixed color");
	variable_color->setObjectName("plotVariableColor");
	auto palette = new QComboBox;
	palette->setObjectName("plotPalette");
	palette->addItems(PlotPalettes());
	palette->setCurrentText(plot.palette);
	connect(palette, &QComboBox::currentTextChanged, &dialog, [&plot](const QString& value)
		{
			plot.palette = value;
		});
	scales->addRow("Palette", palette);
	color_min = PlotFields::Limit(plot.color_range, true);
	color_max = PlotFields::Limit(plot.color_range, false);
	color_min->setObjectName("plotColorMin");
	color_max->setObjectName("plotColorMax");
	auto color_low_mode = fields.AddNumber(plot.references, scales, "Color minimum", "colorRange/0", color_min);
	auto color_high_mode = fields.AddNumber(plot.references, scales, "Color maximum", "colorRange/1", color_max);
	auto color_box = new QCheckBox("Show color scale");
	color_box->setObjectName("plotColorBox");
	color_box->setChecked(plot.color_box);
	connect(color_box, &QCheckBox::toggled, &dialog, [&plot](bool checked)
		{
			plot.color_box = checked;
		});
	scales->addRow("Color box", color_box);
	auto color_label = fields.AddText(scales, "Color label", plot.color_label, "Use variable color expression");
	color_label->setObjectName("plotColorLabel");
	auto variable_size = fields.AddText(scales, "Variable size", plot.variable_size, "Nonnegative expression or blank for fixed size");
	variable_size->setObjectName("plotVariableSize");
	auto hint = new QLabel("Variable color is available for Points, Lines, LinesPoints, Impulses, Boxes, Vectors and Labels. "
						   "Variable size requires Points or LinesPoints with point type 1–15 and no error bars.");
	hint->setWordWrap(true);
	scales->addRow(hint);

	// 集計の誤差と行ごとの誤差は別の入力。描画に反映される項目だけを編集可能にする。
	auto update = [=, &plot]
	{
		plot.style = style->currentText();
		plot.bin_error = error->currentText();
		const bool histogram = plot.IsHistogram();
		form->setRowVisible(y, !histogram);
		form->setRowVisible(z, plot.IsHeatmap());
		plot.closed = closed->isChecked();
		form->setRowVisible(delta_x, plot.IsVectors());
		form->setRowVisible(delta_y, plot.IsVectors());
		form->setRowVisible(closed, plot.IsFilledCurves());
		form->setRowVisible(below, plot.IsFilledCurves() && !plot.closed);
		form->setRowVisible(label, plot.IsLabels());
		options->setRowVisible(head, plot.IsVectors());
		options->setRowVisible(fill, plot.IsVectors());
		fill->setEnabled(head->currentText() != "NoHead");
		options->setRowVisible(position, plot.IsLabels());
		opacity(plot.IsFilledCurves());
		font_size(plot.IsLabels());
		rotate(plot.IsLabels());
		offset_x(plot.IsLabels());
		offset_y(plot.IsLabels());
		form->setRowVisible(dx, plot.SupportsErrors());
		form->setRowVisible(dy, plot.SupportsErrors());
		// 可変の行を再表示したときも、参照側と直接値側を同時に表示しない。
		auto show_bins = [&](int first, bool visible, const QString& prefix, QSpinBox* count, QLineEdit* minimum, QLineEdit* maximum)
		{
			for (int row = first; row < first + 3; ++row)
				form->setRowVisible(row, visible);
			count->setVisible(visible && !plot.references.contains(prefix + "Count"));
			minimum->setVisible(visible && !plot.references.contains(prefix + "Min"));
			maximum->setVisible(visible && !plot.references.contains(prefix + "Max"));
		};
		show_bins(first_bin_row, plot.HasBins(), "bin", bins, bin_min, bin_max);
		show_bins(first_bin_row + 3, plot.IsHistogram2D(), "yBin", y_bins, y_bin_min, y_bin_max);
		form->setRowVisible(error, histogram);
		y_label->setPlaceholderText(histogram ? "Count" : "Use Y expression");
		const bool errors = !dx->text().isEmpty() || !dy->text().isEmpty();
		const bool points = histogram ? plot.bin_error != "None" : plot.SupportsErrors() && (plot.style != "Lines" || errors);
		point->setEnabled(points);
		point_size->setEnabled(points && !(plot.SupportsVariableSize() && !plot.variable_size.isEmpty()));
		line_width->setEnabled(!plot.IsMap() && !plot.IsLabels() && !plot.IsFilledCurves() && (plot.style != "Points" || errors));
		size_mode->setEnabled(point_size->isEnabled());
		width_mode->setEnabled(line_width->isEnabled());
		variable_color->setEnabled(plot.SupportsVariableColor());
		variable_size->setEnabled(plot.SupportsVariableSize());
		const bool mapped = plot.IsMap() || (plot.SupportsVariableColor() && !plot.variable_color.isEmpty());
		hint->setVisible(!plot.IsMap());
		scales->setRowVisible(variable_color, !plot.IsMap());
		scales->setRowVisible(variable_size, !plot.IsMap());
		fixed_color->setEnabled(!mapped);
		palette->setEnabled(mapped);
		color_min->setEnabled(mapped);
		color_max->setEnabled(mapped);
		color_low_mode->setEnabled(mapped);
		color_high_mode->setEnabled(mapped);
		color_box->setEnabled(mapped);
		color_label->setEnabled(mapped && plot.color_box);
	};
	connect(closed, &QCheckBox::toggled, &dialog, update);
	connect(head, &QComboBox::currentTextChanged, &dialog, update);
	connect(variable_color, &QLineEdit::textChanged, &dialog, update);
	connect(variable_size, &QLineEdit::textChanged, &dialog, update);
	connect(color_box, &QCheckBox::toggled, &dialog, update);
	connect(point, &QSpinBox::valueChanged, &dialog, update);
	connect(style, &QComboBox::currentTextChanged, &dialog, update);
	connect(error, &QComboBox::currentTextChanged, &dialog, update);
	connect(dx, &QLineEdit::textChanged, &dialog, update);
	connect(dy, &QLineEdit::textChanged, &dialog, update);
	update();
	tabs->addTab(references, "Expression definitions");
	parameters->SetDefinitions(plot.variables);

	return ConfirmSettings(dialog, node, [&]
		{
			if (plot.HasBins() || plot.references.contains("binMin") || plot.references.contains("binMax"))
				plot.bin_range = PlotFields::Range(plot.references, bin_min, bin_max, "binMin", "binMax", "Enter both histogram limits or leave both blank.");
			if (plot.IsHistogram2D() || plot.references.contains("yBinMin") || plot.references.contains("yBinMax"))
				plot.y_bin_range = PlotFields::Range(plot.references, y_bin_min, y_bin_max, "yBinMin", "yBinMax", "Enter both Y histogram limits or leave both blank.");
			if (plot.IsMap())
				plot.bin_error = "None";
			if (!plot.SupportsVariableColor())
				plot.variable_color.clear();
			if (!plot.SupportsVariableSize())
				plot.variable_size.clear();
			if (plot.IsMap() || !plot.variable_color.isEmpty() || plot.references.contains("colorRange/0") || plot.references.contains("colorRange/1"))
				plot.color_range = PlotFields::Range(plot.references, color_min, color_max, "colorRange/0", "colorRange/1", "Enter both color limits or leave both blank.");
			if (!plot.SupportsErrors())
			{
				plot.x_error.clear();
				plot.y_error.clear();
			}
			// ValueRefだけを保存する欄の直接値はYAML読込時の既定値に揃える。
			if (plot.references.contains("binCount"))
				plot.bin_count = PlotSettings{}.bin_count;
			if (plot.references.contains("yBinCount"))
				plot.y_bin_count = PlotSettings{}.y_bin_count;
			if (plot.references.contains("pointSize"))
				plot.point_size = PlotSettings{}.point_size;
			if (plot.references.contains("lineWidth"))
				plot.line_width = PlotSettings{}.line_width;
			const PlotSettings defaults;
			auto reset_reference = [&](const QString& key, double PlotSettings::* member)
			{
				if (plot.references.contains(key))
					plot.*member = defaults.*member;
			};
			reset_reference("fillOpacity", &PlotSettings::fill_opacity);
			reset_reference("labelSize", &PlotSettings::label_size);
			reset_reference("labelRotate", &PlotSettings::label_rotate);
			reset_reference("labelOffsetX", &PlotSettings::label_offset_x);
			reset_reference("labelOffsetY", &PlotSettings::label_offset_y);
			plot.variables = parameters->Definitions();
		},
		references);
}
} // namespace adapt::ive
