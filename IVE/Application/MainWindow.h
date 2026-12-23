#ifndef ADAPT_IVE_MAINWINDOW_H
#define ADAPT_IVE_MAINWINDOW_H

#include <IVE/Core/RenderPipeline.h>
#include <IVE/Workflow/Workflow.h>
#include <QMainWindow>
#include <QMap>
#include <unordered_map>
class QVTKOpenGLNativeWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QTreeView;
class QTableWidget;
class QLabel;
class QSpinBox;
class QDoubleSpinBox;
class QCheckBox;
class QComboBox;
class QMenu;
class QAction;
class QPlainTextEdit;
class QDialog;
class QLineEdit;
class QTimer;
class QModelIndex;
namespace adapt::renderer
{

class Renderer;
class Silhouette;
class Polygon;
} // namespace adapt::renderer
namespace adapt::ive
{
struct CalculationAction;
struct CalculationObject;
struct CalculationEditorState;
struct CalculationResult;
struct CalculationObjectType;
struct CalculationPreset;

class InteractorStyle;
class RawValueTreeModel;
class VideoRecorder;
class PlotView;
class WorkflowEditor;
struct WorkflowResult;
struct WorkflowDisplay;
class MainWindow : public QMainWindow
{
public:
	explicit MainWindow(QWidget* parent = nullptr);
	~MainWindow() override;
	void OpenFile(const QString& path, bool draw_default = true, QString workflow_id = {});
	void InitializeRendering();
	QJsonObject DescribeView() const;
	QJsonObject InspectView(const QJsonObject& request) const;
	QJsonObject ControlView(const QJsonObject& request);
	QJsonObject RunWorkflow(const WorkflowDocument& document, const QDir& base);
	bool RunSmokeTest();
	bool PrepareClose();

protected:
	void closeEvent(QCloseEvent* event) override;
	void changeEvent(QEvent* event) override;

private:
	// Actorごとに描画計画と選択行を保持し、同じSceneのActorはscene_idで束ねる。
	struct ActorState
	{
		std::unique_ptr<RenderPlan> plan;
		renderer::AbstractPagedActor* paged_actor = nullptr;
		renderer::AbstractActor* actor = nullptr; // Rendererが所有し、ActorStateは参照だけを保持する。
		std::vector<Bpos> positions;
		size_t page = 0;
		QSet<QString> excluded;
		size_t scene_id = 0;
		QStringList event_keys;
		QString page_node; // 同一実行内でページを同期するWorkflowのSceneノード。
		// 描画値以外の設定参照も含め、実行時に使ったReader入力をSceneの寿命で保持する。
		WorkflowSources inputs;
		std::shared_ptr<const WorkflowDefinition> workflow;
	};
	struct Selection
	{
		ActorState* actor_state;
		Bpos position;
	};

	void OpenFiles(bool draw_default = true, QString workflow_id = {});
	void OpenWorkflow();
	void NewWorkflow();
	std::shared_ptr<const WorkflowDefinition> SelectedWorkflow() const;
	WorkflowEditor& Workflow();
	void RerunWorkflow();
	// Workflow Viewの各項目に記録する値。ActorとPlotは共通の出力ノード名を持つ。
	static constexpr int SceneIdRole = Qt::UserRole;
	static constexpr int AnchorActorRole = Qt::UserRole + 1;
	static constexpr int OutputNodeRole = Qt::UserRole + 4;
	static constexpr int SceneNodeRole = Qt::UserRole + 5;
	static constexpr int WorkflowRunRole = Qt::UserRole + 6;
	static constexpr int WorkflowRouteRole = Qt::UserRole + 9;
	static constexpr int WorkflowDefinitionRole = Qt::UserRole + 10;
	static constexpr int ConditionsRole = Qt::UserRole + 11;
	static constexpr int ViewIdRole = Qt::UserRole + 12;
	static constexpr int PlotRole = Qt::UserRole + 13;
	static QString ViewId(const QTreeWidgetItem* item);
	QImage CaptureView() const;
	QTreeWidgetItem* PresentWorkflow(const WorkflowResult& result);
	QTreeWidgetItem* PublishWorkflow(WorkflowDisplay display);
	QJsonArray DescribeActors(QTreeWidgetItem* group) const;
	static QJsonArray DescribePlots(const QTreeWidgetItem* group);
	void TestWorkflowWindow();
	WorkflowEditor* m_workflow = nullptr;
	WorkflowCache m_workflow_cache;
	std::unordered_map<QTreeWidgetItem*, std::shared_ptr<const WorkflowDefinition>> m_source_workflows;
	void SetupUi();
	// 同じ操作は各Viewとメニューで共有する。表示名や翻訳には依存しない。
	struct Actions
	{
		QAction* open = nullptr;
		QAction* save_extracted = nullptr;
		QAction* export_scene = nullptr;
		QAction* new_workflow = nullptr;
		QAction* workflow = nullptr;
		QAction* find = nullptr;
		QAction* previous = nullptr;
		QAction* next = nullptr;
		QAction* focus_actor = nullptr;
		QAction* focus_scene = nullptr;
		QAction* focus = nullptr;
		QAction* projection = nullptr;
		QAction* fit = nullptr;
		QAction* anchor = nullptr;
		QAction* axes = nullptr;
		QAction* lighting = nullptr;
		QAction* recording = nullptr;
		QAction* remove_other = nullptr;
		QMenu* open_menu = nullptr;
		QMenu* export_menu = nullptr;
		QMenu* lighting_menu = nullptr;
		QMenu* axes_menu = nullptr;
		QMenu* windows = nullptr;
	};
	Actions m_actions;

	void SetupFileMenu();
	void SetupWorkflowMenu();
	void SetupActorMenu();
	void SetupStageMenu();
	void SetupCameraMenu();
	void SetupToolsAndHelp();
	void SetupToolBar();
	void SetupSelectionViews();
	void SetupWorkflowView();
	void SetupFileView();
	void SetupRawValueView();
	void SetupPropertyView();
	void SetupMouseBindings();
	void SetupDefaultLayout();
	void AddDock(const QString& title, const char* name, QWidget* widget, Qt::DockWidgetArea area);
	void StoreActorProperties();
	void ResetLayout();
	void UpdateActionIcons();
	void ShowRawValue(const QModelIndex& index);
	void SetupCameraDock();
	QTreeWidgetItem* AddSource(std::shared_ptr<DataSource> source, bool anchor = false);
	QTreeWidgetItem* AddSourceGroup(const QMap<QString, std::shared_ptr<DataSource>>& sources);
	QTreeWidgetItem* AddSceneItem(QTreeWidgetItem* source, size_t scene_id);
	std::vector<std::shared_ptr<const DataSource>> CurrentDataSources() const;
	void UpdateAnchors();
	void UpdateFileTable();
	void GroupActorsByScene();
	void UpdateCollectionItems();
	void AddPlotItem(QTreeWidgetItem* group, const PlotOutput& plot, const QStringList& route);
	void UpdatePlotView();
	QTreeWidgetItem* SourceItem(QTreeWidgetItem* item) const;
	void FocusActor();
	void FocusScene();
	QTreeWidgetItem* AddActor(QTreeWidgetItem* source, std::unique_ptr<RenderPlan> plan, size_t scene_id = 0, size_t page = 0);
	bool ConfirmDrawing(const RenderPlan& plan, size_t page);
	QTreeWidgetItem* AddPreparedActor(QTreeWidgetItem* source, std::unique_ptr<RenderPlan> plan,
		RenderResult result, size_t scene_id, size_t page);
	void InstallResult(ActorState& actor_state, RenderResult result, bool reset_camera = true);
	void RemoveRenderedActor(ActorState& actor_state);
	void ReplaceActor(ActorState& actor_state, std::unique_ptr<RenderPlan> plan, size_t page);
	void SetPage(size_t page, bool scene_scope = false);
	void ChangePage(size_t page, bool scene_scope);
	void RemoveSelected();
	void ExportScene();
	void SelectCurrent();
	void UpdateVisibility();
	void Pick(const renderer::AbstractActor* actor, vtkIdType id, bool append = false, int relation_layer = -1);
	void ClearPick();
	void RemovePicked();
	void RemoveNonPicked();
	void RemoveRows(bool keep_selected);
	void UpdateHighlights();
	void SetHighlightStyle(const QColor& color, double width);
	void EditHighlights();
	void UpdateRawSelection();
	void SetRawSources(const std::vector<std::shared_ptr<const DataSource>>& sources);
	void ShowRawSource();
	void SaveExtraction(bool selected_only);
	void ConfigureShortcuts();
	void SettingsFile(bool save);
	void EditSettings();
	void ReloadSettings();
	void ApplyEnvironment();
	void ConfigureMouse();
	void ApplyMouseBindings(const QJsonObject& bindings);
	void UpdateDrawingProperties();
	void UpdateMixedProperties();
	void ApplyDrawingProperty(const QString& key, const QJsonValue& value, bool geometry = false, int component = -1);
	void CameraProperties();
	void Appearance();
	void Recording();
	void Calculate(QString preset_id = {}, bool execute = false);
	CalculationObject CalculationInput(const Selection& selection, bool anchor, const std::shared_ptr<const DataSource>& extract) const;
	QJsonObject EvaluateCalculation(const QJsonObject& request, CalculationEditorState& state, CalculationResult& result) const;
	void ApplyCalculationActions(const std::vector<CalculationAction>& actions, const CalculationResult& result);
	void AddCalculationPresets(QMenu* menu);
	void AddMatchingCalculationPresets(QMenu* menu);
	void PopulateDrawingContextMenu(QMenu* menu);
	std::vector<CalculationObjectType> SelectedCalculationTypes() const;
	std::optional<std::vector<size_t>> CalculationPresetOrder(const CalculationPreset& preset) const;
	void FindMatches(FindMode mode);
	void PrepareFind(ActorState* actor_state);
	void SetFindCondition(ActorState* actor_state, const DataSource& source, const QString& expression, int advance_layer, bool focus);
	void SelectMatches(ActorState* actor_state, const DataSource& source, const std::string& expression, const std::vector<Bpos>& rows, bool all, bool focus);
	void Find();
	void FocusCurrent();
	void PutAnchor();
	void UpdateRecent();
	void ShowError(const char* message);
	QTreeWidgetItem* CurrentSourceItem() const;
	ActorState* CurrentActorState() const;
	void Refresh();

	bool m_raw_exhaustive = false;
	QByteArray m_default_layout;
	std::unique_ptr<renderer::Renderer> m_renderer;
	InteractorStyle* m_style = nullptr;
	QVTKOpenGLNativeWidget* m_view = nullptr;
	PlotView* m_plot_view = nullptr;
	QTreeWidget* m_collections = nullptr;
	QTreeView* m_raw = nullptr;
	RawValueTreeModel* m_raw_model = nullptr;
	QComboBox* m_raw_source = nullptr;
	std::vector<std::shared_ptr<const DataSource>> m_raw_sources;
	std::vector<SourcePosition> m_raw_rows;
	QLabel *m_selection = nullptr, *m_page_count = nullptr;
	QSpinBox* m_page = nullptr;
	QDoubleSpinBox *m_opacity = nullptr, *m_line_width = nullptr;
	QCheckBox* m_lighting = nullptr;
	QComboBox* m_representation = nullptr;
	QWidget* m_property_details = nullptr;
	QCheckBox* m_property_group = nullptr;
	QMenu* m_recent = nullptr;
	QAction *m_rerun_workflow = nullptr, *m_remove = nullptr, *m_remove_picked = nullptr;
	std::unordered_map<QTreeWidgetItem*, QMap<QString, std::shared_ptr<DataSource>>> m_sources;
	std::unordered_map<QTreeWidgetItem*, std::unique_ptr<ActorState>> m_actor_states;
	ActorState* m_picked_actor_state = nullptr;
	size_t m_picked_index = 0;
	std::vector<Selection> m_selected;
	std::optional<Selection> m_raw_pick;
	std::vector<renderer::AbstractActor*> m_highlights;
	// 元Actorごとに輪郭パイプラインを共有し、選択変更時も再利用する。
	std::unordered_map<const renderer::Polygon*, renderer::Silhouette*> m_actor_highlights;
	QTreeWidget* m_selected_rows = nullptr;
	QTreeWidget* m_anchors = nullptr;
	QTableWidget* m_files = nullptr;
	QSet<QTreeWidgetItem*> m_anchor_sources;
	QPlainTextEdit* m_console = nullptr;
	QDialog* m_finder = nullptr;
	QPlainTextEdit* m_find_expression = nullptr;
	QComboBox* m_find_source = nullptr;
	std::vector<std::shared_ptr<const DataSource>> m_find_sources;
	int m_selection_kind = 0;
	ActorState* m_find_actor_state = nullptr;
	std::optional<Bpos> m_find_last;
	ExpressionDefinitions m_find_definitions;
	QCheckBox* m_find_focus = nullptr;
	QSpinBox* m_find_move_layer = nullptr;
	QAction* m_page_focus = nullptr;
	bool m_recording = false;
	std::unique_ptr<VideoRecorder> m_recorder;
	QTimer* m_record_timer = nullptr;
	size_t m_next_scene_id = 1;
	qulonglong m_next_workflow_run = 1;
	bool m_updating = false;
	bool m_test_mode = false;
};
} // namespace adapt::ive

#endif
