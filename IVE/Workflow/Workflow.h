#ifndef ADAPT_IVE_WORKFLOW_H
#define ADAPT_IVE_WORKFLOW_H

#include <IVE/Workflow/WorkflowModel.h>
#include <IVE/Core/FileReaders.h>
#include <QDir>
#include <QJsonArray>
#include <QMap>
#include <QSet>

namespace adapt::ive
{

// 入力コンテナの実体と、そこから結果へ至る依存経路を分けて保持する。
using WorkflowSources = QMap<QString, std::shared_ptr<DataSource>>;

struct WorkflowDrawing
{
	QString node;
	QString scene;
	std::shared_ptr<DataSource> source;
	RenderSpec spec;
	QString event_field;
};

struct WorkflowDefinition
{
	WorkflowDocument document;
	QDir base;
	// 表示した実行におけるReader出力名の対応。別のWorkflowは同じ入力に別名を付けられる。
	WorkflowSources inputs;
	// NameのないYAMLはファイル名で表示する。保存・編集する文書へ表示名を書き戻さない。
	QString file_name;
};
struct WorkflowResult
{
	// 実行した定義を結果と一緒に保持する。Editorの編集中文書とは独立した寿命を持つ。
	std::shared_ptr<const WorkflowDefinition> workflow;
	std::vector<WorkflowDrawing> drawings;
	std::vector<PlotFigure> plots;
	QMap<QString, std::shared_ptr<DataSource>> exports;
	QMap<QString, std::shared_ptr<DataSource>> sources;
	QMap<QString, QStringList> strings;
	QMap<QString, SettingValues> setting_values;
	QMap<QString, WorkflowSources> origins;
	// 実際に参照したReader出力。再実行に必要な全ポートの対応はoriginsに残す。
	WorkflowSources inputs;
	QMap<QString, QStringList> routes;
};

// 構造確認の結果は実行結果と区別し、描画・保存へ渡せない型にする。
struct WorkflowAnalysis
{
	QString preview;
	QMap<QString, QString> schemas;
	WorkflowSources sources;
	QMap<QString, QStringList> strings;
	QMap<QString, SettingValues> setting_values;
	QMap<QString, RenderSpec> drawings;
};

struct FileWorkflow
{
	QString id, name;
	QDir base;
	WorkflowDocument document;
};
QList<FileWorkflow> FileWorkflows(const QDir& directory = QDir());

struct WorkflowCache
{
	FileReaderCache readers;
};

// 通常のデータ入力と設定値の参照は、同じ依存グラフで検証する。
QStringList WorkflowDependencies(const WorkflowNode& node);
// Reader自身と、その入力・設定に影響する全依存ノードは条件再実行では固定する。
QSet<QString> WorkflowInputNodes(const WorkflowDocument& document);
QStringList WorkflowReferenceSources(const WorkflowNode& node);
bool WorkflowHasReferenceInput(const WorkflowNode& node);
ExpressionDefinitions* WorkflowDefinitions(WorkflowSettings& settings);
bool WorkflowHasReferenceOutput(const WorkflowNode& node);
int WorkflowDataPortCount(const WorkflowNode& node);
QStringList WorkflowTypes();
QStringList WorkflowPlotOutputs(const WorkflowDocument& document);
QString WorkflowOutputType(const QString& node_type);
int WorkflowMaxInputs(const QString& type);
QStringList WorkflowInputTypes(const QString& node_type);
int WorkflowOutputCount(const WorkflowNode& node);
QString WorkflowOutputName(const WorkflowNode& node, int port);
QString WorkflowOutputKey(const WorkflowNode& node, int port);
int WorkflowOutputIndex(const WorkflowNode& node, const QString& name);
int WorkflowInputPort(const WorkflowNode& node, qsizetype input);
QString FormatWorkflowString(const QString& pattern, const ScalarParameters& parameters);
void ValidateWorkflow(const WorkflowDocument& document, bool complete);
// 複数文書の実行で同じキャッシュを渡すと、読込済み入力を共有する。省略時は一実行内だけ共有する。
WorkflowAnalysis AnalyzeWorkflow(const WorkflowDocument& document, const QDir& base,
	const QString& target = {}, WorkflowCache* cache = nullptr);
// 設定画面で参照値だけを確認する。編集中のノードの通常入力や出力は実行しない。
SettingValues EvaluateReferences(const WorkflowDocument& document, const QDir& base, const QString& target, WorkflowCache* cache = nullptr);
WorkflowResult ExecuteWorkflow(const WorkflowDocument& document, const QDir& base,
	const QString& target = {}, WorkflowCache* cache = nullptr,
	std::function<bool()> cancelled = {}, const WorkflowSources* fixed_inputs = nullptr);


} // namespace adapt::ive
#endif
