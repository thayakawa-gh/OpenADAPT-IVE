#ifndef ADAPT_IVE_WORKFLOW_WORKFLOWLABELS_H
#define ADAPT_IVE_WORKFLOW_WORKFLOWLABELS_H

#include <QFormLayout>
#include <QLabel>

namespace adapt::ive
{
inline void SetWorkflowLabelWidths(QFormLayout* form)
{
	// プリセットごとの名前の長さやパラメータの有無で、入力欄の開始位置を変えない。
	// 表示だけを省略し、実際の名前とラベルから入力欄への対応は保持する。
	constexpr int label_width = 140;
	for (int row = 0; row < form->rowCount(); ++row)
	{
		const auto item = form->itemAt(row, QFormLayout::LabelRole);
		auto label = item ? qobject_cast<QLabel*>(item->widget()) : nullptr;
		if (!label)
			continue;
		const auto text = label->text();
		label->setTextFormat(Qt::PlainText);
		label->setFixedWidth(label_width);
		label->setToolTip(text);
		label->setAccessibleName(text);
		label->setText(label->fontMetrics().elidedText(text, Qt::ElideRight, label_width));
	}
}
} // namespace adapt::ive
#endif
