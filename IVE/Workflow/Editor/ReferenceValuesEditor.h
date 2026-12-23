#ifndef ADAPT_IVE_WORKFLOW_REFERENCEVALUESEDITOR_H
#define ADAPT_IVE_WORKFLOW_REFERENCEVALUESEDITOR_H

#include <IVE/Workflow/WorkflowModel.h>
#include <QSplitter>

class QComboBox;
class QTableWidget;

namespace adapt::ive
{
class WorkflowEditor;
class ExpressionDefinitionsEditor;

// 上段は参照先のコンテナで評価する式、下段はこのノードのローカル定義。
class ReferenceValuesEditor : public QSplitter
{
public:
	ReferenceValuesEditor(WorkflowEditor& editor, const QString& id, ExpressionDefinitionsEditor* definitions);
	void Apply(WorkflowNode& node) const;
	QComboBox* Selector(QWidget* number, const QString& reference);

private:
	void Append(const SettingCalculation& value);
	void Invalidate();
	WorkflowEditor& m_editor;
	QString m_id;
	QStringList m_sources;
	QTableWidget* m_table;
};
} // namespace adapt::ive
#endif
