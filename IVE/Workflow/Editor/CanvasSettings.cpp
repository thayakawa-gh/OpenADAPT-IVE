#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QVBoxLayout>
#include <QLabel>
#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <QFormLayout>
#include <QTabWidget>
#include <IVE/Workflow/Editor/PlotFields.h>
#include <QCheckBox>
#include <QSpinBox>

namespace adapt::ive
{
bool WorkflowEditor::EditCanvas(WorkflowNode node)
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
	auto references = new ReferenceValuesEditor(*this, id, nullptr);
	PlotFields fields(dialog, *references);
	QLineEdit* x_min = nullptr;
	QLineEdit* x_max = nullptr;
	QLineEdit* y_min = nullptr;
	QLineEdit* y_max = nullptr;
	// Canvasには式を評価する入力Treeがない。軸範囲からはReference valuesだけを参照できる。
	auto& canvas = node.Get<CanvasSettings>();
	tabs->setTabText(0, "Axes");
	tabs->addTab(references, "Reference values");
	fields.AddText(form, "Title", canvas.title);
	auto check = [&](const QString& label, bool& field)
	{
		auto box = new QCheckBox(label);
		box->setChecked(field);
		connect(box, &QCheckBox::toggled, &dialog, [&field](bool value)
			{
				field = value;
			});
		form->addRow(box);
	};
	auto axis = [&](const QString& name, QString& label, const auto& bounds, bool& log, QLineEdit*& minimum, QLineEdit*& maximum)
	{
		fields.AddText(form, name + " label", label);
		minimum = PlotFields::Limit(bounds, true);
		maximum = PlotFields::Limit(bounds, false);
		minimum->setObjectName("canvas" + name + "Min");
		maximum->setObjectName("canvas" + name + "Max");
		fields.AddNumber(canvas.references, form, name + " minimum", name.toLower() + "Range/0", minimum);
		fields.AddNumber(canvas.references, form, name + " maximum", name.toLower() + "Range/1", maximum);
		check("Logarithmic " + name + " axis", log);
	};
	axis("X", canvas.x_label, canvas.x_range, canvas.x_log, x_min, x_max);
	axis("Y", canvas.y_label, canvas.y_range, canvas.y_log, y_min, y_max);
	check("Show grid", canvas.grid);
	auto legend = new QComboBox;
	legend->addItems(LegendPositions());
	legend->setCurrentText(canvas.legend);
	connect(legend, &QComboBox::currentTextChanged, &dialog, [&canvas](const QString& value)
		{
			canvas.legend = value;
		});
	form->addRow("Legend", legend);
	auto dimension = [&](const QString& name, int& field, int minimum)
	{
		auto box = new QSpinBox;
		box->setObjectName("canvas" + name);
		box->setRange(minimum, 4096);
		box->setSuffix(" px");
		box->setValue(field);
		connect(box, &QSpinBox::valueChanged, &dialog, [&field](int value)
			{
				field = value;
			});
		form->addRow(name, box);
	};
	dimension("Width", canvas.width, 320);
	dimension("Height", canvas.height, 240);

	return ConfirmSettings(dialog, node, [&]
		{
			canvas.x_range = PlotFields::Range(canvas.references, x_min, x_max, "xRange/0", "xRange/1", "Enter both X limits or leave both blank.");
			canvas.y_range = PlotFields::Range(canvas.references, y_min, y_max, "yRange/0", "yRange/1", "Enter both Y limits or leave both blank.");
		},
		references);
}
} // namespace adapt::ive
