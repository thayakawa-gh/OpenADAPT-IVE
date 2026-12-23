#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <QTabWidget>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Widgets/ParameterHelp.h>
#include <QDialogButtonBox>
#include <QCheckBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <limits>

namespace adapt::ive
{
bool WorkflowEditor::EditExtract(const QString& id, ExtractSettings settings)
{
	QDialog dialog(this);
	dialog.setWindowTitle(id + " — Extract");
	dialog.setObjectName("extractSettings");
	auto outer = new QVBoxLayout(&dialog);
	auto tabs = new QTabWidget;
	outer->addWidget(tabs);
	auto data = new QWidget;
	tabs->addTab(data, "Data");
	auto layout = new QVBoxLayout(data);
	auto form = new QFormLayout;
	layout->addLayout(form);
	auto granularity = new QSpinBox;
	granularity->setObjectName("extractGranularity");
	granularity->setRange(0, std::numeric_limits<int>::max());
	granularity->setSpecialValueText("Inherit");
	granularity->setValue(settings.granularity.value_or(0));
	granularity->setToolTip("Layer-0 elements per parallel task. Inherit uses the current OpenADAPT value.");
	form->addRow("Granularity", granularity);
	auto all_fields = new QCheckBox("Keep all input fields (Tree input)");
	all_fields->setObjectName("extractAllFields");
	all_fields->setChecked(settings.all_fields);
	all_fields->setToolTip("Keep input columns. Explicit output columns replace input columns with the same name.");
	form->addRow(all_fields);
	layout->addWidget(new QLabel("Output columns"));
	auto columns = new QTableWidget(0, 2);
	columns->setObjectName("extractColumns");
	columns->setHorizontalHeaderLabels({ "Column", "Expression" });
	columns->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	columns->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	columns->setSelectionBehavior(QAbstractItemView::SelectRows);
	columns->setSelectionMode(QAbstractItemView::SingleSelection);
	auto append = [&](QString name, QString expression)
	{
		const auto row = columns->rowCount();
		columns->insertRow(row);
		columns->setItem(row, 0, new QTableWidgetItem(name));
		columns->setItem(row, 1, new QTableWidgetItem(expression));
	};
	for (const auto& value : settings.columns)
	{
		const auto& column = value;
		append(column.name, column.expression);
	}
	layout->addWidget(columns, 1);
	auto actions = new QHBoxLayout;
	layout->addLayout(actions);
	auto add = new QPushButton("Add column");
	auto remove = new QPushButton("Remove column");
	actions->addWidget(add);
	actions->addWidget(remove);
	actions->addStretch();
	connect(add, &QPushButton::clicked, &dialog, [&]
		{
			append({}, {});
		});
	connect(remove, &QPushButton::clicked, &dialog, [&]
		{
			if (columns->currentRow() >= 0)
				columns->removeRow(columns->currentRow());
		});
	auto variables = new ExpressionDefinitionsEditor;
	variables->SetDefinitions(settings.variables);
	variables->setObjectName("extractDefinitions");
	variables->setToolTip(ParameterHelp("variables"));
	auto references = new ReferenceValuesEditor(*this, id, variables);
	tabs->addTab(references, "Expression definitions");

	// 上流が未完成でも定義を準備できる。評価可能な場合は同じSchema実行経路で検証する。
	bool has_schema = false;
	const auto inputs = m_nodes[id].inputs;
	if (!inputs.isEmpty())
		try
		{
			AnalyzeWorkflow(Document(), m_base, inputs.first(), &m_cache);
			has_schema = true;
		}
		catch (const adapt::Exception&)
		{
		}
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	outer->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			Guard([&]
				{
					auto candidate = settings;
					candidate.all_fields = all_fields->isChecked();
					candidate.variables = variables->Definitions();
					QList<ExtractColumn> fields;
					for (int row = 0; row < columns->rowCount(); ++row)
					{
						const auto expression = columns->item(row, 1)->text();
						fields.append({ columns->item(row, 0)->text(), expression });
					}
					candidate.columns = fields;
					if (granularity->value())
						candidate.granularity = granularity->value();
					else
						candidate.granularity.reset();
					auto node = m_nodes.value(id);
					node.settings = candidate;
					references->Apply(node);
					// 参照値の型が必要な列は下のSchema検査で上流の解析後に展開する。
					if (node.value_calculations.isEmpty())
						for (const auto& column : candidate.columns)
							ExpandVariables(column.expression.toStdString(), candidate.variables);
					auto document = DraftDocument(id, node);
					ValidateWorkflow(document, false);
					if (has_schema)
						AnalyzeWorkflow(document, m_base, id, &m_cache);
					settings = candidate;
					dialog.accept();
				});
		});
	dialog.resize(780, 650);
	if (dialog.exec() != QDialog::Accepted)
		return false;
	m_nodes[id].settings = settings;
	references->Apply(m_nodes[id]);
	ScheduleRebuild(id);
	return true;
}
} // namespace adapt::ive
