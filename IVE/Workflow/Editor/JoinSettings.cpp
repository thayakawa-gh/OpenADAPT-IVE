#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QVBoxLayout>
#include <QLabel>
#include <QTableWidget>
#include <QSpinBox>
#include <QHeaderView>

namespace adapt::ive
{
bool WorkflowEditor::EditJoin(WorkflowNode node)
{
	const auto id = node.id;
	QDialog dialog(isVisible() ? this : parentWidget());
	dialog.setWindowTitle(id + " — " + node.Type());
	auto layout = new QVBoxLayout(&dialog);
	ShowJoinRanks(layout, node);
	// Joinの規則数は接続数から決まる。行の追加・削除は接続操作に揃える。
	auto rules = new QTableWidget(0, 4);
	rules->setObjectName("joinRules");
	rules->setHorizontalHeaderLabels({ "Left layer", "Left key", "Right layer", "Right key" });
	rules->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
	for (const auto& rule : node.Get<JoinSettings>().rules)
	{
		const int row = rules->rowCount();
		rules->insertRow(row);
		for (int column : { 0, 2 })
		{
			auto layer = new QSpinBox;
			layer->setRange(0, 126);
			layer->setValue(column == 0 ? rule.left_layer : rule.right_layer);
			rules->setCellWidget(row, column, layer);
		}
		rules->setItem(row, 1, new QTableWidgetItem(rule.left_key));
		rules->setItem(row, 3, new QTableWidgetItem(rule.right_key));
		rules->setVerticalHeaderItem(row, new QTableWidgetItem(QString("r%1 → r%2").arg(row).arg(row + 1)));
	}
	layout->addWidget(rules);

	return ConfirmSettings(dialog, node, [&]
		{
			auto& values = node.Get<JoinSettings>().rules;
			values.clear();
			for (int row = 0; row < rules->rowCount(); ++row)
				values.append({ qobject_cast<QSpinBox*>(rules->cellWidget(row, 0))->value(), rules->item(row, 1)->text(),
					qobject_cast<QSpinBox*>(rules->cellWidget(row, 2))->value(), rules->item(row, 3)->text() });
		});
}
} // namespace adapt::ive
