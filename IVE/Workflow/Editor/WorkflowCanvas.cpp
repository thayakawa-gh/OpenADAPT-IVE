#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <QtNodes/StyleCollection>
#include <QtNodes/NodeData>
#include <QtNodes/internal/NodeGraphicsObject.hpp>
#include <QtNodes/internal/ConnectionGraphicsObject.hpp>
#include <QGraphicsProxyWidget>
#include <QFontMetrics>
#include <QMenu>
#include <QPlainTextEdit>
#include <QMouseEvent>
#include <QScrollBar>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QTimer>
#include <QHelpEvent>
#include <QToolTip>
#include <cmath>

namespace adapt::ive
{
using namespace QtNodes;

qreal WorkflowNodeGeometry::SettingsTop(NodeId id) const
{
	qreal bottom = captionRect(id).height() + 10;
	const auto half_height = QFontMetrics(QFont()).height() / 2.0;
	for (auto side : { PortType::In, PortType::Out })
	{
		const auto count = _graphModel.nodeData<PortCount>(id, side == PortType::In ? NodeRole::InPortCount : NodeRole::OutPortCount);
		if (count)
			bottom = std::max(bottom, portPosition(id, side, count - 1).y() + half_height);
	}
	return bottom + 10;
}
void WorkflowNodeGeometry::recomputeSize(NodeId id) const
{
	DefaultHorizontalNodeGeometry::recomputeSize(id);
	if (auto widget = _graphModel.nodeData<QWidget*>(id, NodeRole::Widget))
	{
		// 標準の文字幅計算を再利用し、横並びで加算された設定欄の幅だけを除く。
		const auto width = std::max({ size(id).width() - widget->width(), widget->width() + 20, static_cast<int>(std::ceil(captionRect(id).width())) + 20 });
		auto height = static_cast<int>(std::ceil(SettingsTop(id))) + widget->height() + 10;
		if (_graphModel.nodeData(id, NodeRole::ProcessingStatus).toInt())
			height += 20;
		_graphModel.setNodeData(id, NodeRole::Size, QSize(width, height));
	}
}
QPointF WorkflowNodeGeometry::widgetPosition(NodeId id) const
{
	if (auto widget = _graphModel.nodeData<QWidget*>(id, NodeRole::Widget))
		return QPointF((size(id).width() - widget->width()) / 2.0, SettingsTop(id));
	return {};
}

WorkflowGraphModel::WorkflowGraphModel(WorkflowEditor& editor)
	: m_editor(editor) {}
NodeId WorkflowGraphModel::Id(const QString& key) const
{
	return m_ids.value(key, InvalidNodeId);
}
QString WorkflowGraphModel::Key(NodeId id) const
{
	return m_keys.value(id);
}
void WorkflowGraphModel::Reset()
{
	m_detached.reset();
	auto previous_ids = std::exchange(m_ids, {});
	m_keys.clear();
	m_sizes.clear();
	m_forms.clear();
	int index = 0;
	for (auto it = m_editor.m_nodes.begin(); it != m_editor.m_nodes.end(); ++it, ++index)
	{
		auto id = previous_ids.contains(it.key()) ? previous_ids.value(it.key()) : newNodeId();
		m_ids[it.key()] = id;
		m_keys[id] = it.key();
		auto holder = new QWidget;
		auto layout = new QVBoxLayout(holder);
		layout->setContentsMargins(0, 0, 0, 0);
		// QtNodes標準のリサイズは埋め込みWidgetを伸縮するため、内容の最小寸法だけを制約する。
		layout->setSizeConstraint(QLayout::SetMinimumSize);
		auto controls = m_editor.MakeControls(it.key());
		const auto preferred = controls->size();
		layout->addWidget(controls);
		holder->ensurePolished();
		layout->activate();
		m_forms[id] = holder;
		RestoreFormSize(id, preferred);
		holder->setProperty("workflowNode", id);
		holder->installEventFilter(this);
	}
	Q_EMIT modelReset();
}
bool WorkflowGraphModel::eventFilter(QObject* object, QEvent* event)
{
	// 非表示で作ったノードやプリセットの切替では、Qtが埋め込み欄のサイズを後から確定する。
	// QtNodesにも確定後の寸法を通知し、枠・ポート・接続線を一緒に配置し直す。
	if ((event->type() == QEvent::Resize || event->type() == QEvent::Show) && !object->property("geometryPending").toBool())
	{
		object->setProperty("geometryPending", true);
		auto id = object->property("workflowNode").toUInt();
		QTimer::singleShot(0, object, [this, id, object]
			{
				object->setProperty("geometryPending", false);
				if (m_forms.value(id).data() == object)
					Q_EMIT nodeUpdated(id);
			});
	}
	return QObject::eventFilter(object, event);
}
void WorkflowGraphModel::RestoreFormSize(NodeId id, QSize preferred)
{
	auto holder = m_forms.value(id);
	const auto saved = m_editor.m_nodes.value(Key(id)).control_size;
	if (saved && saved->width() > 0 && saved->height() > 0)
		preferred = *saved;

	// 行や入力欄が増えた場合は必要な最小寸法まで広げる。ポート・見出しの高さは保存寸法に含めない。
	holder->resize(preferred.expandedTo(holder->minimumSizeHint()).expandedTo(holder->minimumSize()));
}
void WorkflowGraphModel::RefreshForm(const QString& key)
{
	auto id = Id(key);
	auto holder = m_forms.value(id);
	if (!holder)
		return;
	auto layout = holder->layout();
	auto previous = layout->itemAt(0)->widget();
	auto controls = m_editor.MakeControls(key);
	const auto preferred = controls->size();
	layout->addWidget(controls);
	delete previous;
	controls->ensurePolished();
	controls->show();
	layout->activate();
	RestoreFormSize(id, preferred);
	Q_EMIT nodeUpdated(id);
}
std::unordered_set<NodeId> WorkflowGraphModel::allNodeIds() const
{
	return { m_ids.cbegin(), m_ids.cend() };
}
bool WorkflowGraphModel::nodeExists(NodeId id) const
{
	return m_keys.contains(id);
}
NodeFlags WorkflowGraphModel::nodeFlags(NodeId id) const
{
	// ハンドルの描画・ドラッグ・接続線の追従はQtNodesの標準処理に任せる。
	return nodeExists(id) ? NodeFlag::Resizable : NodeFlag::NoFlags;
}
std::unordered_set<ConnectionId> WorkflowGraphModel::allConnectionIds(NodeId id) const
{
	std::unordered_set<ConnectionId> result;
	for (auto it = m_editor.m_nodes.cbegin(); it != m_editor.m_nodes.cend(); ++it)
	{
		auto inputs = it.value().inputs;
		auto dst = Id(it.key());
		for (qsizetype i = 0; i < inputs.size(); ++i)
		{
			auto src = Id(inputs[i]);
			if (id == src || id == dst)
				result.insert({ src, PortIndex(WorkflowInputPort(it.value(), i)), dst, PortIndex(i) });
		}
		for (const auto& source : WorkflowReferenceSources(it.value()))
		{
			const auto src = Id(source);
			if (src != InvalidNodeId && (id == src || id == dst))
				result.insert({ src, PortIndex(WorkflowOutputCount(m_editor.m_nodes.value(source))), dst, PortIndex(WorkflowDataPortCount(it.value())) });
		}
	}
	if (m_detached)
		result.erase(*m_detached);
	return result;
}
std::unordered_set<ConnectionId> WorkflowGraphModel::connections(NodeId id, PortType type, PortIndex slot) const
{
	auto edges = allConnectionIds(id);
	std::erase_if(edges, [&](const auto& edge)
		{
			return type == PortType::In ? edge.inNodeId != id || edge.inPortIndex != slot : edge.outNodeId != id || edge.outPortIndex != slot;
		});
	return edges;
}
bool WorkflowGraphModel::connectionExists(ConnectionId edge) const
{
	return connections(edge.inNodeId, PortType::In, edge.inPortIndex).contains(edge);
}
bool WorkflowGraphModel::connectionPossible(ConnectionId edge) const
{
	if (!nodeExists(edge.outNodeId) || !nodeExists(edge.inNodeId) ||
		edge.outPortIndex >= nodeData(edge.outNodeId, NodeRole::OutPortCount).toUInt() || connectionExists(edge))
		return false;
	auto src = Key(edge.outNodeId), dst = Key(edge.inNodeId);
	auto target = m_editor.m_nodes.value(dst);
	auto type = target.Type();
	const bool setting = edge.inPortIndex == uint(WorkflowDataPortCount(target)) && WorkflowHasReferenceInput(target);
	const auto source_node = m_editor.m_nodes.value(src);
	const bool reference_output = WorkflowHasReferenceOutput(source_node) && edge.outPortIndex == uint(WorkflowOutputCount(source_node));
	if (setting != reference_output)
		return false;
	const auto accepted = setting ? QStringList{ "Tree", "Joined" } : WorkflowInputTypes(type);
	if (!accepted.contains(WorkflowOutputType(m_editor.m_nodes.value(src).Type())) ||
		edge.inPortIndex >= nodeData(edge.inNodeId, NodeRole::InPortCount).toUInt())
		return false;
	QSet<QString> seen;
	auto reaches = [&](auto&& self, const QString& current) -> bool
	{
		if (current == dst)
			return true;
		if (seen.contains(current))
			return false;
		seen.insert(current);
		for (const auto& input : WorkflowDependencies(m_editor.m_nodes.value(current)))
			if (self(self, input))
				return true;
		return false;
	};
	return !reaches(reaches, src);
}
void WorkflowGraphModel::ChangeInput(const QString& source, NodeId destination, PortIndex slot, int output, const QString& previous)
{
	auto key = Key(destination);
	auto before = allConnectionIds(destination);
	const auto target = m_editor.m_nodes.value(key);
	if (WorkflowHasReferenceInput(target) && slot == uint(WorkflowDataPortCount(target)))
		m_editor.WireReference(source, key, previous);
	else
		m_editor.Wire(source, key, int(slot), output);
	if (m_detached && m_detached->inNodeId == destination && m_detached->inPortIndex == slot)
		m_detached.reset();
	auto after = allConnectionIds(destination);
	// Joinの入力を外すと後続のrankが詰まる。旧ポートの線も含めて通知する。
	for (auto edge : before)
		if (!after.contains(edge))
			Q_EMIT connectionDeleted(edge);
	Q_EMIT nodeUpdated(destination);
	for (auto edge : after)
		if (!before.contains(edge))
			Q_EMIT connectionCreated(edge);
}
void WorkflowGraphModel::addConnection(ConnectionId edge)
{
	if (!connectionPossible(edge))
		return;
	bool connected = false;
	m_editor.Guard([&]
		{
			const auto old = m_detached;
			// 別の入力へドラッグした場合は、元の参照を切断してから接続する。
			if (old && old->inNodeId != edge.inNodeId)
				ChangeInput({}, old->inNodeId, old->inPortIndex, 0, Key(old->outNodeId));
			ChangeInput(Key(edge.outNodeId), edge.inNodeId, edge.inPortIndex, int(edge.outPortIndex),
				old && old->inNodeId == edge.inNodeId ? Key(old->outNodeId) : QString{});
			connected = true;
		});
	if (!connected)
		FinishWire(true);
}
bool WorkflowGraphModel::deleteConnection(ConnectionId edge)
{
	if (!connectionExists(edge))
		return false;
	if (m_starting_wire)
	{
		// ドラッグ中は入力枠を予約し、Joinの後続rankがマウスの下へ詰まるのを防ぐ。
		m_detached = edge;
		Q_EMIT connectionDeleted(edge);
	}
	else
		m_editor.Guard([&]
			{
				ChangeInput({}, edge.inNodeId, edge.inPortIndex, 0, Key(edge.outNodeId));
			});
	return m_starting_wire || !connectionExists(edge);
}
void WorkflowGraphModel::FinishWire(bool cancel)
{
	if (!m_detached)
		return;
	auto edge = *m_detached;
	if (cancel)
	{
		m_detached.reset();
		Q_EMIT connectionCreated(edge);
	}
	else
	{
		m_editor.Guard([&]
			{
				ChangeInput({}, edge.inNodeId, edge.inPortIndex, 0, Key(edge.outNodeId));
			});
		// 検証で拒否された場合も、ドラッグ開始時に隠した元の線を復元する。
		if (m_detached)
			FinishWire(true);
	}
}
NodeId WorkflowGraphModel::addNode(QString type)
{
	m_editor.AddAt(type, {});
	return Id(m_editor.Selected());
}
bool WorkflowGraphModel::deleteNode(NodeId id)
{
	if (!nodeExists(id))
		return false;
	m_editor.EraseNode(Key(id));
	m_editor.Rebuild();
	return true;
}
QVariant WorkflowGraphModel::nodeData(NodeId id, NodeRole role) const
{
	auto key = Key(id);
	auto node = m_editor.m_nodes.value(key);
	auto type = node.Type();
	switch (role)
	{
	case NodeRole::Type:
		return type;
	case NodeRole::Caption:
		return key == type ? key : type + "  ·  " + key;
	case NodeRole::CaptionVisible:
		return true;
	case NodeRole::Style:
	{
		static const auto style = StyleCollection::nodeStyle().toJson().toVariantMap();
		return style;
	}
	case NodeRole::Size:
		return m_sizes.value(id);
	case NodeRole::Position:
	{
		return node.position;
	}
	case NodeRole::Widget:
		return QVariant::fromValue(m_forms.value(id).data());
	case NodeRole::InPortCount:
		return uint(WorkflowDataPortCount(node) + WorkflowHasReferenceInput(node));
	case NodeRole::OutPortCount:
		return uint(WorkflowOutputCount(node) + WorkflowHasReferenceOutput(node));
	default:
		return {};
	}
}
bool WorkflowGraphModel::setNodeData(NodeId id, NodeRole role, QVariant value)
{
	if (role == NodeRole::Size)
	{
		m_sizes[id] = value.toSize();
		return true;
	}
	if (role != NodeRole::Position || !nodeExists(id))
		return false;
	auto pos = value.toPointF();
	m_editor.m_nodes[Key(id)].position = pos;
	Q_EMIT nodePositionUpdated(id);
	return true;
}
QVariant WorkflowGraphModel::portData(NodeId id, PortType side, PortIndex slot, PortRole role) const
{
	auto node = m_editor.m_nodes.value(Key(id));
	auto type = node.Type();
	const bool setting = side == PortType::In
		? WorkflowHasReferenceInput(node) && slot == uint(WorkflowDataPortCount(node))
		: WorkflowHasReferenceOutput(node) && slot == uint(WorkflowOutputCount(node));
	auto label = side == PortType::Out ? WorkflowOutputType(type) : WorkflowInputTypes(type).join(" / ");
	if (setting)
		label = "Reference";
	switch (role)
	{
	case PortRole::ConnectionPolicyRole:
		return QVariant::fromValue(side == PortType::In && !setting ? ConnectionPolicy::One : ConnectionPolicy::Many);
	case PortRole::DataType:
		return QVariant::fromValue(NodeDataType{ label, label });
	case PortRole::CaptionVisible:
		return true;
	case PortRole::Caption:
		if (setting)
			return "Reference";
		// 接続先の名前ではなく、接続前後で変わらない受入型を表示する。
		if (side == PortType::In && type == "Join")
			label = QString("r%1  %2").arg(slot).arg(label);
		if (side == PortType::Out && type == "Reader" && !WorkflowOutputName(node, int(slot)).isEmpty())
			label += " · " + WorkflowOutputName(node, int(slot));
		if (type == "StringFormat")
		{
			const auto outputs = node.Get<StringFormatSettings>().outputs;
			const auto name = side == PortType::In ? QString("input%1").arg(slot) : outputs.at(slot).name;
			label += " · " + name;
		}
		return label;
	default:
		return {};
	}
}
QString WorkflowGraphModel::ReferenceToolTip(NodeId id, PortType side, const QString& source) const
{
	QStringList lines;
	const auto describe = [&](const QString& consumer, const WorkflowNode& node, const QString& filter)
	{
		for (const auto& value : node.value_calculations)
		{
			const auto& calculation = value;
			const auto origin = calculation.source;
			if (!filter.isEmpty() && origin != filter)
				continue;
			const auto state = WorkflowReferenceSources(node).contains(origin) ? QString{} : " [disconnected]";
			lines << (consumer + calculation.name + " = " + origin + (calculation.output.isEmpty() ? QString{} : " · " + calculation.output) + ": " + calculation.expression + state).toHtmlEscaped();
		}
	};
	if (side == PortType::In)
		describe({}, m_editor.m_nodes.value(Key(id)), source);
	else
		for (auto it = m_editor.m_nodes.cbegin(); it != m_editor.m_nodes.cend(); ++it)
			if (WorkflowReferenceSources(it.value()).contains(Key(id)))
				describe(it.key() + " / ", it.value(), Key(id));
	return "<b>Reference expressions</b><br/>" + (lines.isEmpty() ? QString("No expressions configured.") : lines.join("<br/>"));
}

WorkflowGraphView::WorkflowGraphView(BasicGraphicsScene* scene, WorkflowEditor& editor)
	: QGraphicsView(scene), m_editor(editor)
{
	setTransformationAnchor(AnchorUnderMouse);
	setRenderHint(QPainter::Antialiasing);
	setViewportUpdateMode(FullViewportUpdate);
	setBackgroundBrush(QColor("#222a34"));
	setMouseTracking(true);
}
bool WorkflowGraphView::viewportEvent(QEvent* event)
{
	if (event->type() == QEvent::ToolTip)
	{
		auto help = static_cast<QHelpEvent*>(event);
		auto item = itemAt(help->pos());
		QString tip;
		if (auto edge = dynamic_cast<ConnectionGraphicsObject*>(item))
		{
			const auto connection = edge->connectionId();
			const auto node = m_editor.m_nodes.value(m_editor.m_graph->Key(connection.inNodeId));
			if (WorkflowHasReferenceInput(node) && connection.inPortIndex == uint(WorkflowDataPortCount(node)))
				tip = m_editor.m_graph->ReferenceToolTip(connection.inNodeId, PortType::In, m_editor.m_graph->Key(connection.outNodeId));
		}
		for (auto parent = item; tip.isEmpty() && parent; parent = parent->parentItem())
			if (auto graphic = dynamic_cast<NodeGraphicsObject*>(parent))
			{
				const auto id = graphic->nodeId();
				const auto node = m_editor.m_nodes.value(m_editor.m_graph->Key(id));
				const auto point = graphic->mapFromScene(mapToScene(help->pos()));
				for (const auto side : { PortType::In, PortType::Out })
				{
					const auto slot = m_editor.m_canvas->nodeGeometry().checkPortHit(id, side, point);
					const bool reference = side == PortType::In
						? WorkflowHasReferenceInput(node) && slot == uint(WorkflowDataPortCount(node))
						: WorkflowHasReferenceOutput(node) && slot == uint(WorkflowOutputCount(node));
					if (reference)
						tip = m_editor.m_graph->ReferenceToolTip(id, side);
				}
				break;
			}
		if (!tip.isEmpty())
		{
			QToolTip::showText(help->globalPos(), tip, viewport());
			event->accept();
			return true;
		}
	}
	return QGraphicsView::viewportEvent(event);
}
void WorkflowGraphView::mousePressEvent(QMouseEvent* e)
{
	if (e->button() == Qt::MiddleButton || (e->button() == Qt::LeftButton && !itemAt(e->position().toPoint())))
	{
		if (e->button() == Qt::LeftButton)
			scene()->clearSelection();
		m_pan = e->button();
		m_last = e->position().toPoint();
		viewport()->setCursor(Qt::ClosedHandCursor);
		e->accept();
		return;
	}
	// QtNodesのポートへの押下は配線の開始になるので、右ボタンはメニュー専用にする。
	if (e->button() == Qt::RightButton)
	{
		e->accept();
		return;
	}
	if (e->button() == Qt::LeftButton)
	{
		// 埋め込みWidgetを押した場合も、そのWidgetのノードをSettingsの対象にする。
		auto item = itemAt(e->position().toPoint());
		if (dynamic_cast<QGraphicsProxyWidget*>(item))
			for (auto parent = item->parentItem(); parent; parent = parent->parentItem())
				if (auto node = dynamic_cast<NodeGraphicsObject*>(parent))
				{
					if (!node->isSelected())
					{
						scene()->clearSelection();
						node->setSelected(true);
					}
					break;
				}
	}
	m_editor.m_graph->m_starting_wire = (e->button() == Qt::LeftButton);
	QGraphicsView::mousePressEvent(e);
	m_editor.m_graph->m_starting_wire = false;
}
void WorkflowGraphView::mouseMoveEvent(QMouseEvent* e)
{
	if (m_pan != Qt::NoButton && e->buttons().testFlag(m_pan))
	{
		auto pos = e->position().toPoint();
		auto delta = pos - m_last;
		m_last = pos;
		horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
		verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
		e->accept();
		return;
	}
	QGraphicsView::mouseMoveEvent(e);
	// 標準のハンドル操作が終えた寸法だけを保存する。自動レイアウトやWidgetの破棄は対象にしない。
	if (auto node = dynamic_cast<NodeGraphicsObject*>(scene()->mouseGrabberItem()); node && node->nodeState().resizing())
	{
		const auto id = node->nodeId();
		const auto holder = m_editor.m_graph->nodeData(id, NodeRole::Widget).value<QWidget*>();
		m_editor.m_nodes[m_editor.m_graph->Key(id)].control_size = holder->size();
	}
}
void WorkflowGraphView::mouseReleaseEvent(QMouseEvent* e)
{
	if (m_pan != Qt::NoButton && e->button() == m_pan)
	{
		m_pan = Qt::NoButton;
		viewport()->unsetCursor();
		e->accept();
		return;
	}
	if (e->button() == Qt::RightButton)
	{
		e->accept();
		return;
	}
	QGraphicsView::mouseReleaseEvent(e);
	if (e->button() == Qt::LeftButton)
		m_editor.m_graph->FinishWire();
}
void WorkflowGraphView::wheelEvent(QWheelEvent* e)
{
	// Schemaの本文上ではホイールでフィールドをたどり、キャンバス上では拡大縮小する。
	if (auto proxy = dynamic_cast<QGraphicsProxyWidget*>(itemAt(e->position().toPoint())))
	{
		auto schema = proxy->widget()->findChild<QPlainTextEdit*>("nodeSchema");
		if (schema)
		{
			auto local = proxy->mapFromScene(mapToScene(e->position().toPoint())).toPoint();
			if (schema->rect().contains(schema->mapFrom(proxy->widget(), local)))
			{
				QGraphicsView::wheelEvent(e);
				return;
			}
		}
	}
	auto delta = e->angleDelta().y();
	if (!delta)
	{
		QGraphicsView::wheelEvent(e);
		return;
	}
	auto zoom = transform().m11();
	auto target = std::clamp(zoom * std::pow(1.18, delta / 120.), .15, 3.);
	scale(target / zoom, target / zoom);
	e->accept();
}
void WorkflowGraphView::contextMenuEvent(QContextMenuEvent* e)
{
	auto item = itemAt(e->pos());
	auto pos = mapToScene(e->pos());
	QMenu menu;
	if (!item)
	{
		for (const auto& type : WorkflowTypes())
			menu.addAction(type);
		if (auto act = menu.exec(e->globalPos()))
			m_editor.AddAt(act->text(), pos);
		return;
	}
	if (dynamic_cast<QGraphicsProxyWidget*>(item))
	{
		QGraphicsView::contextMenuEvent(e);
		return;
	}
	if (auto edge = dynamic_cast<ConnectionGraphicsObject*>(item))
	{
		auto cid = edge->connectionId();
		auto disconnect = menu.addAction("Disconnect");
		if (menu.exec(e->globalPos()) == disconnect)
			m_editor.m_graph->deleteConnection(cid);
		return;
	}
	auto node = dynamic_cast<NodeGraphicsObject*>(item);
	if (!node)
		return;
	scene()->clearSelection();
	node->setSelected(true);
	auto id = node->nodeId();
	auto slot = m_editor.m_canvas->nodeGeometry().checkPortHit(id, PortType::In, node->mapFromScene(pos));
	auto edges = m_editor.m_graph->connections(id, PortType::In, slot);
	QMap<QAction*, ConnectionId> disconnects;
	for (const auto& edge : edges)
		disconnects[menu.addAction("Disconnect from " + m_editor.m_graph->Key(edge.outNodeId))] = edge;
	auto settings = menu.addAction("Node settings…");
	settings->setEnabled(m_editor.m_nodes.value(m_editor.m_graph->Key(id)).Type() != "Scene");
	auto remove = menu.addAction("Delete node");
	auto act = menu.exec(e->globalPos());
	if (!act)
		return;
	if (disconnects.contains(act))
		m_editor.m_graph->deleteConnection(disconnects.value(act));
	else if (act == remove)
		m_editor.Remove();
	else if (act == settings)
		m_editor.Guard([&]
			{
				m_editor.Edit();
			});
}
void WorkflowGraphView::keyPressEvent(QKeyEvent* e)
{
	if (e->key() == Qt::Key_Escape && dynamic_cast<ConnectionGraphicsObject*>(scene()->mouseGrabberItem()))
	{
		m_editor.m_canvas->resetDraftConnection();
		m_editor.m_graph->FinishWire(true);
		e->accept();
		return;
	}
	if (e->key() == Qt::Key_Delete && !dynamic_cast<QGraphicsProxyWidget*>(scene()->focusItem()))
	{
		auto selected = scene()->selectedItems();
		if (selected.size() == 1)
		{
			if (auto edge = dynamic_cast<ConnectionGraphicsObject*>(selected.first()))
				m_editor.m_graph->deleteConnection(edge->connectionId());
			else
				m_editor.Remove();
			e->accept();
			return;
		}
	}
	QGraphicsView::keyPressEvent(e);
}
} // namespace adapt::ive
