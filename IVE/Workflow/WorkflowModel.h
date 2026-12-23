#ifndef ADAPT_IVE_WORKFLOW_WORKFLOWMODEL_H
#define ADAPT_IVE_WORKFLOW_WORKFLOWMODEL_H

#include <IVE/Core/RenderPipeline.h>
#include <IVE/Plot/Plot.h>
#include <QPointF>
#include <QSize>
#include <optional>
#include <variant>

namespace adapt::ive
{
struct FilePathSettings
{
	QString path, file_filter = "All files (*)";
	bool operator==(const FilePathSettings&) const = default;
};
struct FolderPathSettings
{
	QString path;
	bool operator==(const FolderPathSettings&) const = default;
};
struct StringOutput
{
	QString name, format;
	bool operator==(const StringOutput&) const = default;
};
struct StringFormatSettings
{
	ScalarParameters parameters{ { "event", qint64(1) } };
	QList<StringOutput> outputs{ { "path", "{input0}/{event:06}" } };
	bool operator==(const StringFormatSettings&) const = default;
};
struct ReaderSettings
{
	QString library;
	// DLLの出力名をポート順に保持する。空文字1個だけの場合は従来の単一Tree出力。
	QStringList outputs{ QString{} };
	bool operator==(const ReaderSettings&) const = default;
};
struct JoinRule
{
	int left_layer = 0;
	QString left_key = "id";
	int right_layer = 0;
	QString right_key = "id";
	bool operator==(const JoinRule&) const = default;
};
struct JoinSettings
{
	QList<JoinRule> rules{ JoinRule{} };
	bool operator==(const JoinSettings&) const = default;
};
struct FilterPreset
{
	QString name, expression;
	ExpressionDefinitions parameters;
	bool operator==(const FilterPreset&) const = default;
};
struct FilterSettings
{
	QString expression = "1";
	ExpressionDefinitions parameters;
	QList<FilterPreset> presets;
	QString preset;
	bool operator==(const FilterSettings&) const = default;
};
struct ExtractColumn
{
	QString name, expression;
	bool operator==(const ExtractColumn&) const = default;
};
struct ExtractSettings
{
	QList<ExtractColumn> columns{ { "x", "x" } };
	std::optional<int> granularity;
	ExpressionDefinitions variables;
	bool all_fields = false;
	bool operator==(const ExtractSettings&) const = default;
};

// 数値の参照は式そのものとは区別する。評価前の表示に実行結果を捏造しない。
struct SettingReference
{
	QString name;
	bool operator==(const SettingReference&) const = default;
};
using SettingNumber = std::variant<double, SettingReference>;
using DrawingProperty = std::variant<bool, SettingNumber, QList<SettingNumber>>;
using DrawingProperties = QMap<QString, DrawingProperty>;
struct DrawSettings
{
	RenderMapping mapping;
	QString event_field;
	std::array<SettingNumber, 3> volume_dimensions{ 2., 2., 2. };
	std::array<SettingNumber, 3> volume_spacing{ 1., 1., 1. };
	std::array<SettingNumber, 3> volume_origin{ 0., 0., 0. };
	DrawingProperties properties;
	bool operator==(const DrawSettings&) const = default;
};
struct SceneSettings
{
	bool operator==(const SceneSettings&) const = default;
};
struct SaveSettings
{
	QString path = "result.json";
	bool operator==(const SaveSettings&) const = default;
};
using WorkflowSettings = std::variant<FilePathSettings, FolderPathSettings, StringFormatSettings, ReaderSettings,
	JoinSettings, FilterSettings, ExtractSettings, DrawSettings, PlotSettings, CanvasSettings, SceneSettings, SaveSettings>;

struct SettingCalculation
{
	QString name, source, expression = "0";
	QString output; // 空なら先頭出力。名前付き出力はポート順の変更に依存させない。
	bool operator==(const SettingCalculation&) const = default;
};
struct WorkflowNode
{
	QString id;
	WorkflowSettings settings;
	QStringList inputs;
	QList<int> input_ports;
	QStringList reference_inputs;
	QList<SettingCalculation> value_calculations;
	QPointF position;
	std::optional<QSize> control_size;
	bool edit_on_open = false, edit_on_rerun = false;

	QString Type() const;
	template <class Settings>
	Settings& Get() { return std::get<Settings>(settings); }
	template <class Settings>
	const Settings& Get() const { return std::get<Settings>(settings); }
	bool operator==(const WorkflowNode&) const = default;
};
struct WorkflowDocument
{
	QString id, name;
	QMap<QString, WorkflowNode> nodes;
	bool operator==(const WorkflowDocument&) const = default;
};
enum class WorkflowOperation
{
	OpenFile,
	Rerun
};
using SettingValues = QMap<QString, std::optional<ScalarValue>>;

WorkflowSettings WorkflowDefaults(const QString& type);
// 描画器へ渡す時にだけ参照を解決する。表示用には参照先の未評価を許す。
RenderSpec ResolveDrawing(const DrawSettings& settings, const SettingValues& values = {}, bool display = true);
DrawSettings DrawingSettings(const RenderSpec& spec);
void SetReaderOutputs(WorkflowDocument& document, const QString& id, const QStringList& outputs);
QString* WorkflowPath(WorkflowSettings& settings);
} // namespace adapt::ive
#endif
