#ifndef ADAPT_IVE_WORKFLOWEDITOR_H
#define ADAPT_IVE_WORKFLOWEDITOR_H
#include <IVE/Workflow/Workflow.h>
#include <QDialog>

namespace QtNodes
{
class BasicGraphicsScene;
}
class QBoxLayout;
class QGraphicsView;
class QComboBox;
class QListWidget;
class QLabel;
class QPlainTextEdit;
class QTimer;
class QPushButton;
class QLineEdit;
namespace adapt::ive
{
class WorkflowGraphModel;
class WorkflowGraphView;
class ReferenceValuesEditor;
class WorkflowEditor : public QDialog
{
public:
	using Publish = std::function<void(const WorkflowResult&)>;
	WorkflowEditor(QWidget* parent, Publish publish, WorkflowCache* cache = nullptr);
	bool SetDocument(const WorkflowDocument& document, const QDir& base, bool prompt = true, const QString& file_name = {});
	~WorkflowEditor() override;
	void FocusNodes(const QStringList& ids);
	WorkflowDocument Document() const;

private:
	static QPushButton* Button(const QString& text, QBoxLayout* layout, const std::function<void()>& fn);
	static void ShowJoinRanks(QBoxLayout* layout, const WorkflowNode& join);
	QString UniqueName(QString name) const;
	WorkflowDocument DraftDocument(const QString& id, const WorkflowNode& replacement) const;
	friend class WorkflowGraphModel;
	friend class WorkflowGraphView;
	friend class ReferenceValuesEditor;
	void Wire(const QString& source, const QString& destination, int slot, int output = 0);
	void RemoveStringOutput(const QString& id, int output);
	void WireReference(const QString& source, const QString& destination, const QString& previous = {});
	void ValidateWiring(const QString& destination, const WorkflowNode& saved);
	void RefreshCards(const QString& selected);
	QComboBox* ReaderChoice(const QString& key, std::function<void(QString)> changed = {});
	QWidget* MakeControls(const QString& id);
	void Load(const QString& filename, bool just_saved = false);
	void Save();
	bool ConfirmDiscard();
	void done(int result) override;
	void Rebuild(const QString& selected = {});
	void ScheduleRebuild(const QString& selected);
	void Inspect();
	void RefreshSchemas();
	void showEvent(QShowEvent* event) override;
	QTimer* m_schema_timer;
	bool EditDraw(const QString& id, DrawSettings settings);
	bool EditReader(const QString& id, ReaderSettings settings);
	bool EditExtract(const QString& id, ExtractSettings settings);
	bool EditString(const QString& id, StringFormatSettings settings);
	bool EditFilter(WorkflowNode node);
	bool EditJoin(WorkflowNode node);
	bool EditPlot(WorkflowNode node);
	bool EditCanvas(WorkflowNode node);
	bool ConfirmSettings(QDialog& dialog, WorkflowNode& node, const std::function<void()>& read,
		ReferenceValuesEditor* references = nullptr);
	bool Edit(const QString& node_id = {});
	void AddAt(const QString& type, QPointF pos);
	void Remove();
	void Rename();
	void EraseNode(const QString& id);
	void Run(bool write);
	void Guard(const std::function<void()>& action);
	QString Selected() const;
	QMap<QString, WorkflowNode> m_nodes;
	WorkflowCache m_owned_cache;
	WorkflowCache& m_cache;
	WorkflowGraphModel* m_graph;
	QtNodes::BasicGraphicsScene* m_canvas;
	QGraphicsView* m_view;
	QLabel* m_title;
	QPushButton* m_delete_node;
	QPushButton* m_rename_node;
	QLineEdit* m_name;
	QPushButton* m_edit_node;
	QPushButton* m_save_output;
	QPushButton* m_run_workflow;
	QLabel* m_schema_title;
	QComboBox* m_schema_port;
	QPlainTextEdit* m_schema_detail;
	QMap<QString, QString> m_schemas;
	QString m_schema_error;
	QString m_path;
	QString m_file_name;
	WorkflowDocument m_saved;
	std::shared_ptr<const WorkflowDefinition> m_executed;
	QString m_document_id, m_document_name;
	QDir m_base;
	Publish m_publish;
};
} // namespace adapt::ive
#endif
