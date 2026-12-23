#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace adapt::ive
{
bool WorkflowEditor::EditReader(const QString& id, ReaderSettings settings)
{
	QDialog dialog(isVisible() ? this : parentWidget());
	dialog.setWindowTitle(id + " — Reader");
	dialog.setObjectName("readerSettings");
	auto layout = new QVBoxLayout(&dialog);
	auto form = new QFormLayout;
	layout->addLayout(form);
	auto library = ReaderChoice(settings.library);
	form->addRow("Library", library);
	layout->addWidget(new QLabel("Output names (one per line, in port order).\nLeave empty for a legacy single-output reader."));
	auto names = new QPlainTextEdit(settings.outputs.join('\n'));
	names->setObjectName("readerOutputs");
	layout->addWidget(names);
	auto detect = new QPushButton("Detect outputs");
	detect->setObjectName("detectReaderOutputs");
	detect->setToolTip("Use the DLL's schema description when available. Otherwise read the connected input once to obtain output names.");
	layout->addWidget(detect);
	connect(detect, &QPushButton::clicked, &dialog, [&]
		{
			Guard([&]
				{
					const auto reader = ResolveFileReader(DiscoverFileReaders(), library->currentData().toString(), m_base);
					auto outputs = DescribeReaderOutputs(reader);
					if (outputs.empty())
					{
						const auto node = m_nodes.value(id);
						if (node.inputs.isEmpty())
							throw InvalidArg("Connect an input before detecting this reader's outputs.");
						// Detect outputsは明示的な読込操作。StringFormatの参照値も実際に評価して入力を確定する。
						const auto upstream = ExecuteWorkflow(Document(), m_base, node.inputs.front(), &m_cache);
						const auto input = upstream.strings.value(node.inputs.front()).value(WorkflowInputPort(node, 0));
						if (input.isEmpty())
							throw InvalidArg("Choose an input before detecting this reader's outputs.");
						outputs = m_cache.readers.ReadAll(reader, input);
					}
					QStringList detected;
					for (const auto& output : outputs)
						detected.append(output.name);
					names->setPlainText(detected.join('\n'));
				});
		});

	// OKまで文書を変更しない。出力順を変えても名前が同じ接続先を保持する。
	auto candidate = Document();
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			Guard([&]
				{
					auto value = settings;
					value.library = library->currentData().toString();
					const auto text = names->toPlainText().trimmed();
					const auto outputs = text.isEmpty() ? QStringList{ QString{} } : text.split('\n');
					candidate = Document();
					candidate.nodes[id].settings = value;
					SetReaderOutputs(candidate, id, outputs);
					ValidateWorkflow(candidate, false);
					dialog.accept();
				});
		});
	dialog.resize(600, 430);
	if (dialog.exec() != QDialog::Accepted)
		return false;
	m_nodes = candidate.nodes;
	Rebuild(id);
	return true;
}
} // namespace adapt::ive
