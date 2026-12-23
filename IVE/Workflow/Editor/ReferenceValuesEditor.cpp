#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <QComboBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

namespace adapt::ive
{
ReferenceValuesEditor::ReferenceValuesEditor(WorkflowEditor& editor, const QString& id, ExpressionDefinitionsEditor* definitions)
	: QSplitter(Qt::Vertical), m_editor(editor), m_id(id), m_sources(WorkflowReferenceSources(editor.m_nodes.value(id)))
{
	setChildrenCollapsible(false);
	auto upper = new QWidget;
	auto layout = new QVBoxLayout(upper);
	layout->addWidget(new QLabel("Reference values"));
	layout->addWidget(new QLabel("Each expression uses only its source container (layer -1)."));
	m_table = new QTableWidget(0, 4);
	m_table->setObjectName("settingCalculations");
	m_table->setHorizontalHeaderLabels({ "Name", "Source container", "Expression", "Evaluated value" });
	m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
	m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_table->setSelectionMode(QAbstractItemView::SingleSelection);
	layout->addWidget(m_table, 1);
	for (const auto& value : editor.m_nodes.value(id).value_calculations)
		Append(value);
	connect(m_table, &QTableWidget::cellChanged, this, [this](int, int column)
		{
			if (column != 3)
				Invalidate();
		});

	auto buttons = new QHBoxLayout;
	auto add = new QPushButton("Add reference");
	auto remove = new QPushButton("Remove reference");
	auto evaluate = new QPushButton("Evaluate references");
	buttons->addWidget(add);
	buttons->addWidget(remove);
	buttons->addStretch();
	buttons->addWidget(evaluate);
	layout->addLayout(buttons);
	addWidget(upper);
	if (definitions)
	{
		const bool format = editor.m_nodes.value(id).Type() == "StringFormat";
		auto lower = new QWidget;
		auto local_layout = new QVBoxLayout(lower);
		local_layout->addWidget(new QLabel(format ? "Parameters · Use {name} in output templates" : "Expression definitions · Use ${name} for reference values and local variables"));
		local_layout->addWidget(definitions, 1);
		addWidget(lower);
		setSizes({ 230, 230 });

		// ローカル定義を展開していた参照式の評価結果も、編集後は古い値を残さない。
		auto table = definitions->findChild<QTableWidget*>("definitionsTable");
		connect(table, &QTableWidget::cellChanged, this, &ReferenceValuesEditor::Invalidate);
		connect(table->model(), &QAbstractItemModel::rowsRemoved, this, &ReferenceValuesEditor::Invalidate);
	}
	for (auto button : { add, remove, evaluate })
		button->setAutoDefault(false);

	connect(add, &QPushButton::clicked, this, [this]
		{
			Append({ "value" + QString::number(m_table->rowCount() + 1), {}, "0" });
			m_table->setCurrentCell(m_table->rowCount() - 1, 0);
		});
	connect(remove, &QPushButton::clicked, this, [this]
		{
			m_table->removeRow(m_table->currentRow());
		});
	connect(evaluate, &QPushButton::clicked, this, [this, definitions]
		{
			m_editor.Guard([&]
				{
					Invalidate();
					auto node = m_editor.m_nodes.value(m_id);
					Apply(node);
					// 参照式に使うローカル定義も編集中のものを使う。OKまでは元の文書を変更しない。
					const auto local = definitions ? definitions->Definitions() : ExpressionDefinitions{};
					// 保存済みの数値欄が変更前の名前を参照していても、新しい参照式を試せるようにする。
					if (node.Type() == "Draw" || node.Type() == "Plot" || node.Type() == "Canvas")
						node.settings = WorkflowDefaults(node.Type());
					if (auto variables = WorkflowDefinitions(node.settings))
						*variables = local;
					else if (auto strings = std::get_if<StringFormatSettings>(&node.settings))
					{
						strings->parameters.clear();
						for (auto it = local.cbegin(); it != local.cend(); ++it)
							strings->parameters[it.key()] = std::get<ScalarValue>(it.value());
					}
					const auto document = m_editor.DraftDocument(m_id, node);
					const auto values = EvaluateReferences(document, m_editor.m_base, m_id, &m_editor.m_cache);
					for (int row = 0; row < m_table->rowCount(); ++row)
						m_table->item(row, 3)->setText(ScalarText(values.value(node.value_calculations[row].name).value()));
				});
		});
}

void ReferenceValuesEditor::Invalidate()
{
	for (int row = 0; row < m_table->rowCount(); ++row)
		if (auto item = m_table->item(row, 3))
			item->setText("Not evaluated");
}

void ReferenceValuesEditor::Append(const SettingCalculation& value)
{
	// 従来のDrawと同様、未接続の参照元を選んだ場合だけ接続を追加する。
	const int row = m_table->rowCount();
	m_table->insertRow(row);
	m_table->setItem(row, 0, new QTableWidgetItem(value.name));
	auto sources = new QComboBox(m_table);
	sources->addItem("Not connected", "");
	for (auto it = m_editor.m_nodes.cbegin(); it != m_editor.m_nodes.cend(); ++it)
	{
		const auto type = WorkflowOutputType(it.value().Type());
		if (it.key() != m_id && (type == "Tree" || type == "Joined"))
			for (int port = 0; port < WorkflowOutputCount(it.value()); ++port)
			{
				const auto name = WorkflowOutputName(it.value(), port);
				const auto label = it.key() + (name.isEmpty() ? QString{} : " · " + name);
				sources->addItem(m_sources.contains(it.key()) ? label : label + " (connect)", it.key());
				sources->setItemData(sources->count() - 1, name, Qt::UserRole + 1);
			}
	}
	int selected = sources->findData(value.source);
	if (!value.output.isEmpty())
	{
		selected = -1;
		for (int index = 0; index < sources->count(); ++index)
			if (sources->itemData(index).toString() == value.source && sources->itemData(index, Qt::UserRole + 1).toString() == value.output)
				selected = index;
	}
	if (selected < 0 && !value.source.isEmpty())
	{
		sources->addItem("Missing: " + value.source + " · " + value.output, value.source);
		selected = sources->count() - 1;
		sources->setItemData(selected, value.output, Qt::UserRole + 1);
	}
	sources->setCurrentIndex(std::max(0, selected));
	m_table->setCellWidget(row, 1, sources);
	m_table->setItem(row, 2, new QTableWidgetItem(value.expression));
	auto result = new QTableWidgetItem("Not evaluated");
	result->setFlags(result->flags() & ~Qt::ItemIsEditable);
	m_table->setItem(row, 3, result);
	connect(sources, &QComboBox::currentIndexChanged, this, [this, sources]
		{
			const auto source = sources->currentData().toString();
			if (!source.isEmpty() && !m_sources.contains(source))
				m_sources.append(source);
			Invalidate();
		});
}

void ReferenceValuesEditor::Apply(WorkflowNode& node) const
{
	node.reference_inputs = m_sources;
	node.value_calculations.clear();
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		const auto source = qobject_cast<QComboBox*>(m_table->cellWidget(row, 1));
		node.value_calculations.append({ m_table->item(row, 0)->text().trimmed(), source->currentData().toString(),
			m_table->item(row, 2)->text(), source->currentData(Qt::UserRole + 1).toString() });
	}
}

QComboBox* ReferenceValuesEditor::Selector(QWidget* number, const QString& reference)
{
	// 参照名を削除・変更しても、設定を勝手に直接値に戻さず未解決の名前を表示する。
	auto mode = new QComboBox;
	mode->setObjectName(number->objectName() + "/source");
	auto refill = [this, mode]
	{
		const auto selected = mode->currentData().toString();
		QSignalBlocker block(mode);
		mode->clear();
		mode->addItem("Direct value", "");
		for (int row = 0; row < m_table->rowCount(); ++row)
		{
			const auto item = m_table->item(row, 0);
			if (!item)
				continue;
			const auto name = item->text().trimmed();
			if (!name.isEmpty())
				mode->addItem("Reference: " + name, name);
		}
		if (!selected.isEmpty() && mode->findData(selected) < 0)
			mode->addItem("Missing: " + selected, selected);
		mode->setCurrentIndex(std::max(0, mode->findData(selected)));
	};
	refill();
	if (!reference.isEmpty() && mode->findData(reference) < 0)
		mode->addItem("Missing: " + reference, reference);
	mode->setCurrentIndex(std::max(0, mode->findData(reference)));
	connect(m_table, &QTableWidget::cellChanged, mode, [refill](int, int column)
		{
			if (column != 3)
				refill();
		});
	connect(m_table->model(), &QAbstractItemModel::rowsRemoved, mode, [refill]
		{
			refill();
		});
	return mode;
}
} // namespace adapt::ive
