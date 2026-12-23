#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <QtNodes/internal/NodeGraphicsObject.hpp>
#include <QGraphicsView>
#include <QTimer>

namespace adapt::ive
{
QString WorkflowEditor::UniqueName(QString name) const
{
	if (name.isEmpty())
		name = "Data";
	QString id = name;
	for (int i = 2; m_nodes.contains(id); ++i)
		id = name + " " + QString::number(i);
	return id;
}
void WorkflowEditor::FocusNodes(const QStringList& ids)
{
	m_canvas->clearSelection();
	QRectF bounds;
	bool found = false;
	for (const auto& id : ids)
		if (auto item = m_canvas->nodeGraphicsObject(m_graph->Id(id)))
		{
			item->setSelected(true);
			bounds = found ? bounds.united(item->sceneBoundingRect()) : item->sceneBoundingRect();
			found = true;
		}
	if (found)
	{
		m_view->resetTransform();
		// Referenceポートやプリセットの入力欄で縦に長くなる場合も、単独選択したカードの下端を見切らせない。
		const auto region = bounds.adjusted(-30, -30, 30, 30);
		const auto viewport = m_view->viewport()->size();
		if (ids.size() > 1 || region.width() > viewport.width() || region.height() > viewport.height())
			m_view->fitInView(region, Qt::KeepAspectRatio);
		else
			m_view->centerOn(bounds.center());
	}
}
} // namespace adapt::ive
