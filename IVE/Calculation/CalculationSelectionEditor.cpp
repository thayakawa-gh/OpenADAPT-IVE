#include <IVE/Calculation/CalculationSelectionEditor.h>
#include <QCheckBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace adapt::ive
{
CalculationSelectionEditor::CalculationSelectionEditor(QWidget* parent) : QWidget(parent)
{
	auto layout = new QVBoxLayout(this);
	auto help = new QLabel("Only presets matching these object types and counts appear in the drawing context menu.\nWorkflow uses its ID, or its name if no ID is set. Each row represents one data object, in calculation order.\nAnchors are counted separately and retain their selection order. Empty conditions mean manual editing only.");
	help->setWordWrap(true);
	layout->addWidget(help);
	m_types = new QTableWidget(0, 2);
	m_types->setObjectName("calculationSelectionTypes");
	m_types->setHorizontalHeaderLabels({ "Workflow ID / name", "Draw node ID" });
	m_types->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
	m_types->setSelectionBehavior(QAbstractItemView::SelectRows);
	layout->addWidget(m_types);
	auto buttons = new QHBoxLayout;
	layout->addLayout(buttons);
	for (const auto& title : { "Add object", "Remove object", "Up", "Down" })
	{
		auto button = new QPushButton(title);
		button->setAutoDefault(false);
		buttons->addWidget(button);
		connect(button, &QPushButton::clicked, this, [this, title = QString(title)]
			{
				const int row = m_types->currentRow();
				if (title == "Add object")
				{
					const int next = m_types->rowCount();
					m_types->insertRow(next);
					for (int column = 0; column < 2; ++column)
						m_types->setItem(next, column, new QTableWidgetItem);
					m_types->setCurrentCell(next, 0);
				}
				else if (row >= 0 && title == "Remove object")
					m_types->removeRow(row);
				else if (row >= 0)
				{
					const int next = row + (title == "Up" ? -1 : 1);
					if (next < 0 || next >= m_types->rowCount())
						return;
					for (int column = 0; column < 2; ++column)
					{
						auto item = m_types->takeItem(row, column);
						m_types->setItem(row, column, m_types->takeItem(next, column));
						m_types->setItem(next, column, item);
					}
					m_types->selectRow(next);
				}
			});
	}
	auto form = new QFormLayout;
	layout->addLayout(form);
	m_anchors = new QSpinBox;
	m_anchors->setObjectName("calculationAnchorCount");
	m_anchors->setRange(0, 1000000);
	form->addRow("Number of anchors", m_anchors);
	m_any_order = new QCheckBox("Ignore data-object selection order (AnyOrder)");
	m_any_order->setObjectName("calculationAnyOrder");
	m_any_order->setToolTip("Match types and counts, then arrange inputs in the table's order. Same-type objects retain their selection order.");
	form->addRow(m_any_order);
	m_repeated = new QCheckBox("Any number of one type (Each / Consecutive objects)");
	m_repeated->setObjectName("calculationRepeatType");
	m_repeated->setToolTip("Enter one data type in the table. Consecutive objects requires at least two data selections. Anchors accompany every calculation.");
	form->addRow(m_repeated);
}

CalculationSelectionRule CalculationSelectionEditor::Rule() const
{
	CalculationSelectionRule rule;
	rule.anchors = m_anchors->value();
	rule.any_order = m_any_order->isChecked();
	rule.repeated_type = m_repeated->isChecked();
	for (int row = 0; row < m_types->rowCount(); ++row)
		rule.objects.push_back({ m_types->item(row, 0)->text().trimmed(), m_types->item(row, 1)->text().trimmed() });
	// 保存と外部読込で同じ検証を使う。
	return DecodeCalculationSelection(EncodeCalculationSelection(rule));
}

void CalculationSelectionEditor::SetRule(const CalculationSelectionRule& rule)
{
	m_types->setRowCount(int(rule.objects.size()));
	for (int row = 0; row < m_types->rowCount(); ++row)
	{
		m_types->setItem(row, 0, new QTableWidgetItem(rule.objects[row].workflow));
		m_types->setItem(row, 1, new QTableWidgetItem(rule.objects[row].drawing));
	}
	m_anchors->setValue(rule.anchors);
	m_any_order->setChecked(rule.any_order);
	m_repeated->setChecked(rule.repeated_type);
}

void CalculationSelectionEditor::UseSelection(const std::vector<CalculationObjectType>& types)
{
	CalculationSelectionRule rule;
	rule.any_order = m_any_order->isChecked();
	for (const auto& type : types)
	{
		if (type.anchor)
			++rule.anchors;
		else
			rule.objects.push_back(type);
	}
	SetRule(rule);
}
} // namespace adapt::ive
