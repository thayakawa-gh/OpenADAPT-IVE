#ifndef ADAPT_IVE_WORKFLOWCANVAS_H
#define ADAPT_IVE_WORKFLOWCANVAS_H
#include <QtNodes/BasicGraphicsScene>
#include <QtNodes/internal/DefaultHorizontalNodeGeometry.hpp>
#include <QGraphicsView>
#include <QPointer>
#include <QMap>
#include <optional>

namespace adapt::ive
{
class WorkflowEditor;

// ポートの描画・接続判定はQtNodesに任せ、設定欄のみポート群の下へ配置する。
class WorkflowNodeGeometry final : public QtNodes::DefaultHorizontalNodeGeometry
{
public:
	using QtNodes::DefaultHorizontalNodeGeometry::DefaultHorizontalNodeGeometry;
	void recomputeSize(QtNodes::NodeId id) const override;
	QPointF widgetPosition(QtNodes::NodeId id) const override;

private:
	qreal SettingsTop(QtNodes::NodeId id) const;
};

// YAMLのノード名とQtNodesの数値IDを対応付ける。入力順と位置の正本はエディタの文書。
class WorkflowGraphModel final : public QtNodes::AbstractGraphModel
{
public:
	explicit WorkflowGraphModel(WorkflowEditor& editor);
	void Reset();
	void FinishWire(bool cancel = false);
	void RefreshForm(const QString& key);
	QtNodes::NodeId Id(const QString& key) const;
	QString ReferenceToolTip(QtNodes::NodeId id, QtNodes::PortType side, const QString& source = {}) const;
	QString Key(QtNodes::NodeId id) const;
	std::unordered_set<QtNodes::NodeId> allNodeIds() const override;
	std::unordered_set<QtNodes::ConnectionId> allConnectionIds(QtNodes::NodeId id) const override;
	std::unordered_set<QtNodes::ConnectionId> connections(QtNodes::NodeId id, QtNodes::PortType type, QtNodes::PortIndex slot) const override;
	bool connectionExists(QtNodes::ConnectionId edge) const override;
	bool connectionPossible(QtNodes::ConnectionId edge) const override;
	void addConnection(QtNodes::ConnectionId edge) override;
	bool deleteConnection(QtNodes::ConnectionId edge) override;
	bool nodeExists(QtNodes::NodeId id) const override;
	QtNodes::NodeFlags nodeFlags(QtNodes::NodeId id) const override;
	QVariant nodeData(QtNodes::NodeId id, QtNodes::NodeRole role) const override;
	bool setNodeData(QtNodes::NodeId id, QtNodes::NodeRole role, QVariant value) override;
	QVariant portData(QtNodes::NodeId id, QtNodes::PortType type, QtNodes::PortIndex slot, QtNodes::PortRole role) const override;
	bool setPortData(QtNodes::NodeId, QtNodes::PortType, QtNodes::PortIndex, const QVariant&, QtNodes::PortRole) override { return false; }
	QtNodes::NodeId newNodeId() override { return m_next++; }
	QtNodes::NodeId addNode(QString type) override;
	bool deleteNode(QtNodes::NodeId id) override;

private:
	friend class WorkflowGraphView;
	bool eventFilter(QObject* object, QEvent* event) override;
	void RestoreFormSize(QtNodes::NodeId id, QSize preferred);
	bool m_starting_wire = false;
	std::optional<QtNodes::ConnectionId> m_detached;
	void ChangeInput(const QString& source, QtNodes::NodeId destination, QtNodes::PortIndex slot, int output = 0, const QString& previous = {});
	WorkflowEditor& m_editor;
	QMap<QString, QtNodes::NodeId> m_ids;
	QMap<QtNodes::NodeId, QString> m_keys;
	QMap<QtNodes::NodeId, QPointer<QWidget>> m_forms;
	QMap<QtNodes::NodeId, QSize> m_sizes;
	QtNodes::NodeId m_next = 0;
};

class WorkflowGraphView final : public QGraphicsView
{
public:
	WorkflowGraphView(QtNodes::BasicGraphicsScene* scene, WorkflowEditor& editor);

protected:
	void contextMenuEvent(QContextMenuEvent* event) override;
	bool viewportEvent(QEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;

private:
	WorkflowEditor& m_editor;
	QPoint m_last;
	Qt::MouseButton m_pan = Qt::NoButton;
};
} // namespace adapt::ive
#endif
