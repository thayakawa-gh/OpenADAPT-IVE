#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QTabWidget>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QVBoxLayout>

namespace adapt::ive
{
bool WorkflowEditor::EditString(const QString& id, StringFormatSettings settings)
{
	QDialog dialog(this);
	dialog.setWindowTitle(id + " — StringFormat");
	dialog.setObjectName("stringSettings");
	auto outer = new QVBoxLayout(&dialog);
	auto tabs = new QTabWidget;
	outer->addWidget(tabs);
	auto data = new QWidget;
	tabs->addTab(data, "Outputs");
	auto layout = new QVBoxLayout(data);
	auto parameters = new ExpressionDefinitionsEditor(&dialog, true);
	parameters->setObjectName("stringParameters");
	ExpressionDefinitions definitions;
	for (auto it = settings.parameters.begin(); it != settings.parameters.end(); ++it)
		definitions[it.key()] = it.value();
	parameters->SetDefinitions(definitions);
	auto references = new ReferenceValuesEditor(*this, id, parameters);
	tabs->addTab(references, "Parameters");
	layout->addWidget(new QLabel("Output templates · {name}, {event:06}, {input0}"));
	auto outputs = new QTableWidget(0, 2);
	outputs->setObjectName("stringOutputs");
	outputs->setHorizontalHeaderLabels({ "Output name", "Template" });
	outputs->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	auto append = [&](const StringOutput& output, int original)
	{
		const auto row = outputs->rowCount();
		outputs->insertRow(row);
		auto name = new QTableWidgetItem(output.name);
		// 表示名の変更と出力削除を区別し、既存の接続を行の対応で維持する。
		name->setData(Qt::UserRole, original);
		outputs->setItem(row, 0, name);
		outputs->setItem(row, 1, new QTableWidgetItem(output.format));
	};
	for (qsizetype i = 0; i < settings.outputs.size(); ++i)
		append(settings.outputs[i], int(i));
	layout->addWidget(outputs, 1);
	auto actions = new QHBoxLayout;
	layout->addLayout(actions);
	auto add = new QPushButton("Add output"), remove = new QPushButton("Remove output");
	actions->addWidget(add);
	actions->addWidget(remove);
	actions->addStretch();
	connect(add, &QPushButton::clicked, &dialog, [&]
		{
			append({}, -1);
		});
	connect(remove, &QPushButton::clicked, &dialog, [&]
		{
			outputs->removeRow(outputs->currentRow());
		});
	auto candidate = Document();
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	outer->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			Guard([&]
				{
					auto value = settings;
					value.parameters.clear();
					const auto definitions = parameters->Definitions();
					for (auto it = definitions.begin(); it != definitions.end(); ++it)
					{
						if (QRegularExpression("^input[0-9]+$").match(it.key()).hasMatch())
							throw InvalidArg("inputN is reserved for connected inputs.");
						value.parameters[it.key()] = std::get<ScalarValue>(it.value());
					}
					value.outputs.clear();
					QMap<int, int> ports;
					for (int row = 0; row < outputs->rowCount(); ++row)
					{
						value.outputs.append({ outputs->item(row, 0)->text(), outputs->item(row, 1)->text() });
						const int original = outputs->item(row, 0)->data(Qt::UserRole).toInt();
						if (original >= 0)
							ports[original] = row;
					}
					candidate = Document();
					candidate.nodes[id].settings = value;
					references->Apply(candidate.nodes[id]);
					for (auto& node : candidate.nodes)
					{
						QStringList inputs;
						QList<int> input_ports;
						for (qsizetype i = 0; i < node.inputs.size(); ++i)
						{
							const auto port = WorkflowInputPort(node, i);
							if (node.inputs[i] == id && !ports.contains(port))
								continue;
							inputs.append(node.inputs[i]);
							input_ports.append(node.inputs[i] == id ? ports[port] : port);
						}
						node.inputs = inputs;
						node.input_ports = input_ports;
					}
					ValidateWorkflow(candidate, false);
					dialog.accept();
				});
		});
	dialog.resize(700, 570);
	if (dialog.exec() != QDialog::Accepted)
		return false;
	m_nodes = std::move(candidate.nodes);
	ScheduleRebuild(id);
	return true;
}
} // namespace adapt::ive
