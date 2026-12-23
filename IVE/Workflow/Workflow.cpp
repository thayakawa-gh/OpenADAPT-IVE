#include <IVE/Workflow/Workflow.h>
#include <IVE/Core/ResourcePaths.h>
#include <IVE/Core/FileReaders.h>
#include <OpenADAPT/Parser.h>
#include <QSet>
#include <QFile>
#include <QLibrary>
#include <QCoreApplication>
#include <QRegularExpression>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <sstream>
#include <cmath>
#include <limits>

namespace adapt::ive
{
namespace
{
[[noreturn]] void Fail(const QString& message)
{
	throw InvalidArg(message.toStdString());
}

// Extractで実体化するまで、入力TreeとJoin規則、Filterの条件をまとめて受け渡す。
struct WorkflowStream
{
	std::vector<std::shared_ptr<DataSource>> sources;
	QList<JoinRule> join_rules;
	QString condition;
	ExpressionDefinitions parameters;
};

LayerType CheckedJoinLayer(int layer, const char* name, const DTree& tree)
{
	if (layer < 0 || layer > tree.GetMaxLayer())
		Fail(QString("Invalid %1 for Join").arg(name));
	return LayerType(layer);
}

template <RankType Rank, class Joined>
void BindJoinKey(Joined& joined, const WorkflowStream& stream, bool preview)
{
	auto rule = stream.join_rules[Rank - 1];
	const auto& right = stream.sources[Rank]->tree;
	auto lhs = joined.template GetPlaceholder<Rank - 1>(rule.left_key.toStdString());
	auto rhs = right.GetPlaceholder(rule.right_key.toStdString());
	if (lhs.GetInternalLayer() != rule.left_layer || rhs.GetLayer() != rule.right_layer ||
		lhs.GetType() != rhs.GetType())
		Fail("Join key layers or types differ from the configured layers or types.");
	if (preview)
		return;
	auto bind = [&](const auto& key)
	{
		using Index = decltype(right | Hash(key));
		auto hash = right.GetSize(rhs.GetLayer()) ? right | Hash(key) : Index{};
		if (hash.size() != right.GetSize(rhs.GetLayer()))
			Fail(QString("Duplicate Join key in rank %1: %2").arg(Rank).arg(rule.right_key));
		joined.template SetKeyJoint<Rank>(std::move(hash), lhs);
	};
	switch (rhs.GetType())
	{
	case FieldType::I08:
		bind(rhs.i08());
		break;
	case FieldType::I16:
		bind(rhs.i16());
		break;
	case FieldType::I32:
		bind(rhs.i32());
		break;
	case FieldType::I64:
		bind(rhs.i64());
		break;
	case FieldType::Str:
		bind(rhs.str());
		break;
	default:
		Fail("Join keys must be integers or strings.");
	}
}

template <class Visit, size_t... Indices>
void VisitJoinedInputs(const WorkflowStream& stream, bool preview, Visit& visit, std::index_sequence<Indices...>)
{
	auto link = [&](size_t i)
	{
		const auto& right = stream.sources[i + 1]->tree;
		auto rule = stream.join_rules[i];
		auto left_layer = CheckedJoinLayer(rule.left_layer, "leftLayer", stream.sources[i]->tree);
		if (i && left_layer < stream.join_rules[i - 1].right_layer)
			Fail("The next joint must be at or below the preceding joint.");
		return std::tuple<LayerType, LayerType, const DTree&>{ left_layer, CheckedJoinLayer(rule.right_layer, "rightLayer", right), right };
	};
	auto args = std::tuple_cat(std::tie(std::as_const(stream.sources[0]->tree)), link(Indices)...);
	auto joined = std::apply([](const auto&... values)
		{
			return Join(values...);
		},
		args);
	(BindJoinKey<RankType(Indices + 1)>(joined, stream, preview), ...);
	visit(std::as_const(joined));
}

// GUI上のrank数を、インストールされたパーサに対応するJoined型へ割り当てる。
template <size_t Count = 2, class Visit>
void VisitStream(const WorkflowStream& stream, bool preview, Visit&& visit)
{
	if (stream.sources.size() == 1)
		visit(std::as_const(stream.sources.front()->tree));
	else if (stream.sources.size() == Count)
		VisitJoinedInputs(stream, preview, visit, std::make_index_sequence<Count - 1>{});
	else if constexpr (Count < IVE_JOIN_INPUTS)
		VisitStream<Count + 1>(stream, preview, visit);
	else
		Fail("No prebuilt parser for this input count.");
}

// OpenADAPTの設定は共有値なので、抽出終了時（例外を含む）に必ず復元する。
class ExtractGranularity
{
public:
	explicit ExtractGranularity(int granularity)
		: m_previous(GetGranularity())
	{
		if (granularity > 0)
			SetGranularity(granularity);
	}
	~ExtractGranularity() { SetGranularity(m_previous); }
	ExtractGranularity(const ExtractGranularity&) = delete;
	ExtractGranularity& operator=(const ExtractGranularity&) = delete;

private:
	int m_previous;
};

template <class Container>
std::shared_ptr<DataSource> ExtractColumns(const Container& container, const WorkflowStream& stream, QList<ExtractColumn> columns,
	bool preview, int granularity, const ExpressionDefinitions& variables, bool all_fields)
{
	using Node = eval::RttiFuncNode<Container>;
	// 全列保持も通常のExtractへ渡し、入力の内部位置フィールドを次の出力列へ漏らさない。
	if (all_fields)
	{
		if constexpr (!container_simplex<Container>)
			Fail("AllFields requires a Tree input. Name the output columns for Joined data.");
		else
		{
			QList<ExtractColumn> retained;
			for (LayerType layer = -1; layer <= container.GetMaxLayer(); ++layer)
				for (const auto& [name, type] : stream.sources.front()->schema.GetLayerSpec(layer).fields)
					// 明示列は同名の入力列を置き換える。式の評価対象は置換前の入力Tree。
					if (std::ranges::none_of(columns, [&](const auto& column)
							{
								return column.name == QString::fromStdString(name);
							}))
						retained.append({ QString::fromStdString(name), QString::fromStdString(name) });
			retained.append(columns);
			columns = std::move(retained);
		}
	}
	std::vector<std::vector<std::pair<std::string, FieldType>>> fields(1);
	std::vector<std::tuple<std::string, Node>> expressions;
	QSet<QString> names;
	for (const auto& column : columns)
	{
		const auto& item = column;
		auto name = item.name;
		if (name.isEmpty() || name == "$children" || names.contains(name))
			Fail("Extract needs a unique nonempty name for every column.");
		names.insert(name);
		auto expr = Parse(container, ExpandVariables(item.expression.toStdString(), variables));
		auto level = size_t(expr.GetLayer() + 1);
		if (level > size_t(container.GetMaxLayer() + 1))
			Fail("Extract expression is outside the visible hierarchy.");
		if (level >= fields.size())
		{
			fields.resize(level + 1);
		}
		fields[level].emplace_back(name.toStdString(), expr.GetType());
		expressions.emplace_back(name.toStdString(), std::move(expr));
	}
	if (fields.size() < 2)
		Fail("Extract needs a column at layer 0 or deeper.");
	auto result = std::make_shared<DataSource>();
	result->tree.SetTopLayer(fields.front());
	for (size_t i = 1; i < fields.size(); ++i)
		result->tree.AddLayer(fields[i]);
	result->tree.VerifyStructure();
	result->SetNativeSchema();
	const auto depth = LayerType(fields.size() - 2);
	auto predicate = Parse(container, ExpandVariables(stream.condition.isEmpty() ? "1" : stream.condition.toStdString(), stream.parameters));
	if (predicate.GetLayer() > depth)
		Fail("Filter refers to a deeper layer than the extracted rows.");
	if (!DFieldInfo::IsInt(predicate.GetType()) && !DFieldInfo::IsFlt(predicate.GetType()))
		Fail("Filter requires a numeric condition.");
	if (preview)
		return result;

	// 元位置も同じExtractで取得する。別走査でFilterやJoinを再評価せず、並列実行の順序も一致させる。
	result->input_sources.assign(stream.sources.begin(), stream.sources.end());
	result->joined_input = !container_simplex<Container>;
	for (LayerType layer = 0; layer <= depth; ++layer)
	{
		auto name = "__ive_origin_" + std::to_string(layer);
		while (names.contains(QString::fromStdString(name)))
			name += "_";
		result->input_positions.push_back(name);
		if constexpr (container_simplex<Container>)
			expressions.emplace_back(name, eval::ConvertToRttiFuncNode(container.bpos(layer)));
		else
			expressions.emplace_back(name, eval::ConvertToRttiFuncNode(container.jbpos(layer)));
	}
	// フィルター、階層の保持、並列評価はOpenADAPTのExtractへ委ねる。
	const ExtractGranularity scoped_granularity(granularity);
	result->tree = container | Filter(predicate != 0) | Extract(expressions);
	return result;
}

QString Hierarchy(const DataSource& source)
{
	QStringList layers;
	for (LayerType layer = -1; layer <= source.tree.GetMaxLayer(); ++layer)
	{
		QStringList fields;
		for (const auto& [name, type] : source.schema.GetLayerSpec(layer).fields)
			fields << QString::fromStdString(std::format("    {}  ({})", name, DFieldInfo::GetTagTypeString(type)));
		layers << QString("Layer %1").arg(layer) + (fields.isEmpty() ? QString("  (empty)") : "\n" + fields.join('\n'));
	}
	return layers.join("\n\n");
}

} // namespace

QList<FileWorkflow> FileWorkflows(const QDir& directory)
{
	// 入力数やReaderの種類を仮定せず、フォルダ内のWorkflowをそのまま選択肢にする。
	const auto folders = directory.path() == "." ? ResourceDirectories(ResourceKind::Workflow) : QStringList{ directory.absolutePath() };
	QList<FileWorkflow> workflows;
	QMap<QString, QString> ids;
	for (const auto& folder : folders)
	{
		for (const auto& entry : QDir(folder).entryInfoList({ "*.yaml", "*.yml" }, QDir::Files, QDir::Name))
		{
			QFile file(entry.absoluteFilePath());
			if (!file.open(QIODevice::ReadOnly))
				Fail(file.errorString());
			auto document = ReadWorkflow(file.readAll());
			ValidateWorkflow(document, true);
			FileWorkflow workflow{ document.id.isEmpty() ? entry.completeBaseName() : document.id,
				document.name.isEmpty() ? entry.completeBaseName() : document.name, entry.absoluteDir(), document };
			if (workflow.name.isEmpty() || workflow.id.isEmpty())
				Fail("Invalid file workflow: " + entry.fileName());
			if (ids.contains(workflow.id))
				Fail("Duplicate Workflow ID " + workflow.id + ":\n" + ids[workflow.id] + "\n" + entry.absoluteFilePath());
			ids.insert(workflow.id, entry.absoluteFilePath());
			workflows.append(workflow);
		}
	}
	return workflows;
}
QStringList WorkflowReferenceSources(const WorkflowNode& node)
{
	return node.reference_inputs;
}
bool WorkflowHasReferenceInput(const WorkflowNode& node)
{
	const auto type = node.Type();
	// 参照で入力の階層構造を変更しない。Joinの規則やReaderの出力定義には公開しない。
	return type == "Draw" || type == "Filter" || type == "Extract" || type == "Plot" || type == "Canvas" || type == "StringFormat";
}
bool WorkflowHasReferenceOutput(const WorkflowNode& node)
{
	const auto type = WorkflowOutputType(node.Type());
	return type == "Tree" || type == "Joined";
}
QStringList WorkflowDependencies(const WorkflowNode& node)
{
	auto ids = node.inputs;
	for (const auto& source : WorkflowReferenceSources(node))
		if (!ids.contains(source))
			ids.append(source);
	return ids;
}
int WorkflowDataPortCount(const WorkflowNode& node)
{
	const auto type = node.Type();
	if (type == "Join" || type == "Scene" || type == "Canvas" || type == "StringFormat")
		return int(std::min<qsizetype>(node.inputs.size() + 1, WorkflowMaxInputs(type)));
	return int(!WorkflowInputTypes(type).isEmpty());
}
QSet<QString> WorkflowInputNodes(const WorkflowDocument& document)
{
	QSet<QString> fixed;
	auto collect = [&](auto&& self, const QString& id) -> void
	{
		if (fixed.contains(id) || !document.nodes.contains(id))
			return;
		fixed.insert(id);
		for (const auto& input : WorkflowDependencies(document.nodes[id]))
			self(self, input);
	};
	// 通常接続だけでなく設定参照も辿る。同じ値をReaderと処理条件で共有している場合も固定する。
	for (const auto& node : document.nodes)
		if (node.Type() == "Reader")
			collect(collect, node.id);
	return fixed;
}

QStringList WorkflowTypes()
{
	return { "FilePath", "FolderPath", "StringFormat", "Reader", "Join", "Filter", "Extract", "Draw", "Plot", "Canvas", "Scene", "Save" };
}

QStringList WorkflowPlotOutputs(const WorkflowDocument& document)
{
	// Canvasに渡したPlotは単独のタブを作らない。複数のCanvasから同じ系列を利用できる。
	QSet<QString> connected;
	for (const auto& node : document.nodes)
		if (node.Type() == "Canvas")
			for (const auto& input : node.inputs)
				connected.insert(input);
	QStringList outputs;
	for (const auto& node : document.nodes)
		if (node.Type() == "Canvas" || (node.Type() == "Plot" && !connected.contains(node.id)))
			outputs.append(node.id);
	return outputs;
}

QString WorkflowOutputType(const QString& type)
{
	if (type == "FilePath" || type == "FolderPath" || type == "StringFormat")
		return "String";
	if (type == "Reader" || type == "Extract")
		return "Tree";
	if (type == "Join")
		return "Joined";
	if (type == "Filter")
		return "Range";
	if (type == "Draw")
		return "Actor";
	if (type == "Plot")
		return "Series";
	return {};
}

int WorkflowMaxInputs(const QString& type)
{
	if (type == "Scene" || type == "Canvas" || type == "StringFormat")
		return INT_MAX;
	if (type == "Join")
		return IVE_JOIN_INPUTS;
	return type == "FilePath" || type == "FolderPath" ? 0 : 1;
}
QStringList WorkflowInputTypes(const QString& type)
{
	if (type == "FilePath" || type == "FolderPath")
		return {};
	if (type == "Reader" || type == "StringFormat")
		return { "String" };
	if (type == "Scene")
		return { "Actor" };
	if (type == "Canvas")
		return { "Series" };
	if (type == "Extract")
		return { "Tree", "Joined", "Range" };
	if (type == "Filter")
		return { "Tree", "Joined", "Range" };
	if (type == "Draw")
		return { "Tree" };
	return { "Tree" };
}

// 通常の式にだけ参照値を加える。参照元の式同士は互いの結果に依存しない。
ExpressionDefinitions* WorkflowDefinitions(WorkflowSettings& settings)
{
	if (auto filter = std::get_if<FilterSettings>(&settings))
		return &filter->parameters;
	if (auto extract = std::get_if<ExtractSettings>(&settings))
		return &extract->variables;
	if (auto drawing = std::get_if<DrawSettings>(&settings))
		return &drawing->mapping.variables;
	if (auto plot = std::get_if<PlotSettings>(&settings))
		return &plot->variables;
	return nullptr;
}

namespace
{
void ValidateCanvas(const QString& id, const CanvasSettings& canvas)
{
	if (!LegendPositions().contains(canvas.legend))
		Fail(id + ": Unknown Legend. Choose " + LegendPositions().join(", ") + ".");
	if (canvas.width < 320 || canvas.width > 4096 || canvas.height < 240 || canvas.height > 4096)
		Fail(id + ": Canvas width must be 320–4096 and height 240–4096 pixels.");
	auto check = [&](const QString& key, const auto& range, bool log)
	{
		if (!range)
			return;
		const auto [low, high] = *range;
		const bool first = !canvas.references.contains(key + "/0");
		const bool last = !canvas.references.contains(key + "/1");
		if (first && last && (!(low < high) || !std::isfinite(high - low)))
			Fail(id + ": " + key + " requires increasing finite limits.");
		if (log && ((first && low <= 0.) || (last && high <= 0.)))
			Fail(id + ": logarithmic axes require positive limits.");
	};
	check("xRange", canvas.x_range, canvas.x_log);
	check("yRange", canvas.y_range, canvas.y_log);
}

void ValidatePlot(const QString& id, const PlotSettings& plot)
{
	if (!PlotStyles().contains(plot.style))
		Fail(id + ": Unknown Plot Style. Choose " + PlotStyles().join(", ") + ".");
	if (plot.layer < 0 || plot.layer > 126 || plot.x.trimmed().isEmpty() || (!plot.IsHistogram() && plot.y.trimmed().isEmpty()))
		Fail(id + ": Plot requires a layer (0–126), X and, except for Histogram, Y.");
	if (plot.IsVectors() && (plot.delta_x.trimmed().isEmpty() || plot.delta_y.trimmed().isEmpty()))
		Fail(id + ": Vectors requires DeltaX and DeltaY displacement expressions.");
	if (!PlotArrowHeads().contains(plot.arrow_head) || !PlotArrowFills().contains(plot.arrow_fill))
		Fail(id + ": Invalid ArrowHead or ArrowFill.");
	if (plot.IsFilledCurves() && !plot.closed && plot.y_below.trimmed().isEmpty())
		Fail(id + ": FilledCurves requires YBelow or Closed.");
	if (!(plot.fill_opacity >= 0. && plot.fill_opacity <= 1.))
		Fail(id + ": FillOpacity must be between 0 and 1.");
	if (plot.IsLabels() && plot.label.trimmed().isEmpty())
		Fail(id + ": Labels requires a Label expression.");
	if (!PlotLabelPositions().contains(plot.label_position) || !(plot.label_size >= 1. && plot.label_size <= 200.) ||
		!(std::abs(plot.label_rotate) <= 360.) || !(std::abs(plot.label_offset_x) <= 1000.) || !(std::abs(plot.label_offset_y) <= 1000.))
		Fail(id + ": Check LabelPosition, LabelSize (1–200), LabelRotate (±360) and label offsets (±1000).");
	if (plot.IsHeatmap() && plot.z.trimmed().isEmpty())
		Fail(id + ": Heatmap requires a numeric Z expression.");
	if (plot.IsMap() && plot.bin_error != "None")
		Fail(id + ": BinError is only available for one-dimensional histograms.");
	if (!plot.SupportsErrors() && (!plot.x_error.isEmpty() || !plot.y_error.isEmpty()))
		Fail(id + ": XError and YError require Points, Lines or LinesPoints.");
	// Gnuplotが余分な列を無視する組合せは実行前に知らせる。誤差棒では可変サイズを指定できない。
	if (!plot.variable_color.isEmpty() && !plot.SupportsVariableColor())
		Fail(id + ": VariableColor requires Points, Lines, LinesPoints, Impulses, Boxes, Vectors or Labels.");
	if (!plot.variable_size.isEmpty() && !plot.SupportsVariableSize())
		Fail(id + ": VariableSize requires Points or LinesPoints, a nonzero PointType and no error bars.");
	if (!PlotPalettes().contains(plot.palette))
		Fail(id + ": Unknown Palette. Choose " + PlotPalettes().join(", ") + ".");
	if (plot.color_range && !plot.references.contains("colorRange/0") && !plot.references.contains("colorRange/1"))
	{
		const auto [low, high] = *plot.color_range;
		if (!(low < high) || !std::isfinite(high - low))
			Fail(id + ": ColorRange must be a finite increasing pair.");
	}
	if (plot.bin_count < 1 || plot.bin_count > 1000000 || !PlotBinErrors().contains(plot.bin_error))
		Fail(id + ": Invalid BinCount (1–1000000) or BinError.");
	// Gnuplotの画像は隣り合う中心から幅を求めるので、両方向に2ビン以上が必要。
	if (plot.y_bin_count < 1 || plot.y_bin_count > 1000000)
		Fail(id + ": Invalid YBinCount (1–1000000).");
	if (plot.IsHistogram2D())
	{
		const bool x_fixed = !plot.references.contains("binCount");
		const bool y_fixed = !plot.references.contains("yBinCount");
		if ((x_fixed && plot.bin_count < 2) || (y_fixed && plot.y_bin_count < 2) ||
			(x_fixed && y_fixed && plot.bin_count > 1000000 / plot.y_bin_count))
			Fail(id + ": Histogram2D needs at least 2 bins per axis and at most 1000000 cells.");
	}
	auto check_bins = [&](const auto& range, int count, const QString& low, const QString& high)
	{
		if (range && !plot.references.contains(low) && !plot.references.contains(high))
		{
			const double span = range->second - range->first;
			if (!std::isfinite(span) || !(span / count > 0.))
				Fail(id + ": Histogram requires " + low + " < " + high + " and a finite positive bin width.");
		}
	};
	check_bins(plot.bin_range, plot.bin_count, "binMin", "binMax");
	check_bins(plot.y_bin_range, plot.y_bin_count, "yBinMin", "yBinMax");
	// 色はそのままGnuplotに渡すため、任意のコマンド断片を受け付けない。
	if (!plot.color.isEmpty() && (plot.color.size() != 7 || !plot.color.startsWith('#') || plot.color.mid(1).contains(QRegularExpression("[^0-9a-fA-F]"))))
		Fail(id + ": Plot Color must be #RRGGBB.");
	if (plot.point_type < 0 || plot.point_type > 15 || !(plot.point_size >= .01 && plot.point_size <= 100.) ||
		!(plot.line_width >= .01 && plot.line_width <= 100.))
		Fail(id + ": PointType must be 0–15 and PointSize and LineWidth must be 0.01–100.");
}

// Plotの数値欄とCanvasの軸範囲は、同じValueRefの規則で実行時に解決する。
double ResolveNumber(const QMap<QString, QString>& references, const ScalarParameters& parameters, const QString& key, double direct)
{
	if (!references.contains(key))
		return direct;
	const auto value = parameters.value(references.value(key));
	if (const auto integer = std::get_if<qint64>(&value))
		return double(*integer);
	return std::get<double>(value);
}

void ResolvePlot(const QString& id, PlotSettings& plot, const ScalarParameters& parameters)
{
	// 型や範囲は参照先の評価後に確定する。整数欄で小数を暗黙に切り捨てない。
	auto resolve = [&](const QString& key, double direct)
	{
		return ResolveNumber(plot.references, parameters, key, direct);
	};
	auto bins = [&](const QString& key, int direct)
	{
		const auto count = resolve(key, direct);
		if (count < 1 || count > 1000000 || std::floor(count) != count)
			Fail(key + " must be an integer between 1 and 1000000.");
		return int(count);
	};
	plot.bin_count = bins("binCount", plot.bin_count);
	plot.y_bin_count = bins("yBinCount", plot.y_bin_count);
	plot.point_size = resolve("pointSize", plot.point_size);
	plot.line_width = resolve("lineWidth", plot.line_width);
	plot.fill_opacity = resolve("fillOpacity", plot.fill_opacity);
	plot.label_size = resolve("labelSize", plot.label_size);
	plot.label_rotate = resolve("labelRotate", plot.label_rotate);
	plot.label_offset_x = resolve("labelOffsetX", plot.label_offset_x);
	plot.label_offset_y = resolve("labelOffsetY", plot.label_offset_y);
	if (plot.bin_range)
	{
		plot.bin_range->first = resolve("binMin", plot.bin_range->first);
		plot.bin_range->second = resolve("binMax", plot.bin_range->second);
	}
	if (plot.y_bin_range)
	{
		plot.y_bin_range->first = resolve("yBinMin", plot.y_bin_range->first);
		plot.y_bin_range->second = resolve("yBinMax", plot.y_bin_range->second);
	}
	if (plot.color_range)
	{
		plot.color_range->first = resolve("colorRange/0", plot.color_range->first);
		plot.color_range->second = resolve("colorRange/1", plot.color_range->second);
	}
	plot.references.clear();
	ValidatePlot(id, plot);
}
} // namespace

void ValidateWorkflow(const WorkflowDocument& document, bool complete)
{
	const auto& nodes = document.nodes;
	for (auto it = nodes.begin(); it != nodes.end(); ++it)
		if (it.key().isEmpty() || it.key() != it.value().id)
			Fail("Invalid workflow node ID.");
	// 名前付き出力の識別子がノードや他の出力と衝突する文書は受理しない。
	QSet<QString> output_keys;
	for (const auto& node : nodes)
		output_keys.insert(node.id);
	for (const auto& node : nodes)
	{
		if (const auto reader = std::get_if<ReaderSettings>(&node.settings))
		{
			if (reader->outputs.isEmpty())
				Fail(node.id + ": invalid Reader outputs.");
			QSet<QString> names;
			for (const auto& name : reader->outputs)
			{
				if (names.contains(name) || (reader->outputs.size() > 1 && name.isEmpty()))
					Fail(node.id + ": Reader output names must be unique and nonempty.");
				names.insert(name);
			}
			for (int port = 1; port < reader->outputs.size(); ++port)
			{
				const auto key = WorkflowOutputKey(node, port);
				if (output_keys.contains(key))
					Fail("Reader output conflicts with another node or output: " + key);
				output_keys.insert(key);
			}
		}
	}
	QSet<QString> visiting, done;
	auto check = [&](auto&& self, const QString& id) -> void
	{
		if (visiting.contains(id))
			Fail("Workflow cycle at " + id);
		if (done.contains(id))
			return;
		visiting.insert(id);
		auto node = nodes[id];
		auto type = node.Type();
		auto inputs = node.inputs;
		int min = type == "FilePath" || type == "FolderPath" || type == "StringFormat" ? 0 : type == "Join" ? 2
																															   : 1;
		int max = WorkflowMaxInputs(type);
		if (inputs.size() > max || (complete && inputs.size() < min))
			Fail(id + ": invalid number of inputs.");
		if (!node.input_ports.isEmpty() && node.input_ports.size() != inputs.size())
			Fail(id + ": InputPorts must match Inputs.");
		for (qsizetype i = 0; i < inputs.size(); ++i)
		{
			const auto& input = inputs[i];
			if (!nodes.contains(input))
				Fail(id + ": missing input " + input);
			const auto port = WorkflowInputPort(node, i);
			if (port < 0 || port >= WorkflowOutputCount(nodes[input]))
				Fail(id + ": invalid output port on " + input);
			auto src = nodes[input].Type();
			if (type == "Draw" && src == "Filter")
				Fail(id + ": add an explicit Extract node between Filter and Draw in the workflow.");
			if (!WorkflowInputTypes(type).contains(WorkflowOutputType(src)))
				Fail(id + ": incompatible " + src + " input for " + type);
			self(self, input);
		}
		const auto reference_sources = WorkflowReferenceSources(node);
		QSet<QString> connected_sources;
		for (const auto& source : reference_sources)
		{
			if (!WorkflowHasReferenceInput(node) || !nodes.contains(source) || !WorkflowHasReferenceOutput(nodes[source]) || connected_sources.contains(source))
				Fail(id + ": invalid reference connection from " + source);
			connected_sources.insert(source);
			self(self, source);
		}
		if (!node.value_calculations.isEmpty() && !WorkflowHasReferenceInput(node))
			Fail(id + ": this node does not accept reference values.");
		const auto definitions = WorkflowDefinitions(node.settings);
		const auto format = std::get_if<StringFormatSettings>(&node.settings);
		SettingValues names;
		for (const auto& value : node.value_calculations)
		{
			const auto& calculation = value;
			const auto name = calculation.name;
			const auto source = calculation.source;
			if (name.isEmpty() || names.contains(name) || calculation.expression.trimmed().isEmpty())
				Fail(id + ": reference values require unique names and nonempty expressions.");
			if ((definitions && definitions->contains(name)) ||
				(format && (format->parameters.contains(name) || QRegularExpression("^input[0-9]+$").match(name).hasMatch())))
				Fail(id + ": reference name conflicts with a definition or parameter: " + name);
			names[name] = ScalarValue(qint64(0));
			if (complete && nodes.contains(source))
				WorkflowOutputIndex(nodes[source], calculation.output);
			if (complete && !connected_sources.contains(source))
				Fail(id + ": connect the reference source for " + name + " (" + source + ").");
		}
		if (const auto drawing = std::get_if<DrawSettings>(&node.settings))
			ResolveDrawing(*drawing, names, false);
		if (const auto canvas = std::get_if<CanvasSettings>(&node.settings))
		{
			if (QSet<QString>(inputs.begin(), inputs.end()).size() != inputs.size())
				Fail(id + ": connect each Plot only once to a Canvas.");
			for (const auto& reference : canvas->references)
				if (!names.contains(reference))
					Fail(id + ": unknown Canvas reference: " + reference);
			ValidateCanvas(id, *canvas);
		}
		if (const auto plot = std::get_if<PlotSettings>(&node.settings))
		{
			for (const auto& reference : plot->references)
				if (!names.contains(reference))
					Fail(id + ": unknown Plot reference: " + reference);
			ValidatePlot(id, *plot);
		}
		if (const auto extract = std::get_if<ExtractSettings>(&node.settings); extract && extract->granularity && *extract->granularity < 1)
			Fail(id + ": Granularity must be a positive integer.");
		visiting.remove(id);
		done.insert(id);
	};
	for (const auto& id : nodes.keys())
		check(check, id);
}

namespace
{
enum class EvaluationMode
{
	Analyze,
	Execute,
	References
};
struct WorkflowEvaluation
{
	WorkflowResult result;
	WorkflowAnalysis analysis;
};
// 依存順の探索とノードの規則だけを共有し、確認結果を実行結果として公開しない。
WorkflowEvaluation EvaluateWorkflow(const WorkflowDocument& document, const QDir& base, EvaluationMode mode, const QString& target,
	WorkflowCache* cache, std::function<bool()> cancelled, const WorkflowSources* fixed_inputs = nullptr)
{
	const bool preview = mode == EvaluationMode::Analyze;
	ValidateWorkflow(document, target.isEmpty() && !preview);
	// 呼出元がキャッシュを持たない場合も、一回の実行内では同じ読込を共有する。
	WorkflowCache local_cache;
	if (!cache)
		cache = &local_cache;
	const auto& nodes = document.nodes;
	WorkflowEvaluation evaluation;
	auto& result = evaluation.result;
	auto& analysis = evaluation.analysis;
	QMap<QString, WorkflowStream> streams;
	QSet<QString> evaluated;
	QSet<QString> unresolved_strings;
	auto input_key = [&](const WorkflowNode& node, qsizetype input)
	{
		return WorkflowOutputKey(nodes[node.inputs[input]], WorkflowInputPort(node, input));
	};
	QMap<QString, WorkflowDrawing> drawings;
	QMap<QString, std::shared_ptr<const PlotSeries>> plot_series;
	QMap<QString, CanvasSettings> figures;
	QMap<QString, QString> descriptions;
	const auto readers = fixed_inputs ? std::vector<FileReader>{} : DiscoverFileReaders();
	auto evaluate_node = [&](auto&& self, const QString& id) -> void
	{
		if (cancelled && cancelled())
			Fail("Workflow cancelled.");
		if (evaluated.contains(id))
			return;
		auto node = nodes.value(id);
		auto type = node.Type();
		auto& settings = node.settings;
		auto inputs = node.inputs;
		try
		{
			const bool references_only = mode == EvaluationMode::References && id == target;
			const auto dependencies = references_only ? WorkflowReferenceSources(node) : WorkflowDependencies(node);
			for (const auto& dependency : dependencies)
				self(self, dependency);
			// Extract等の中間コンテナで来歴を切らず、参照入力も含めて出発点を引き継ぐ。
			WorkflowSources origins;
			QStringList route;
			for (const auto& dependency : dependencies)
			{
				origins.insert(result.origins.value(dependency));
				for (const auto& step : result.routes.value(dependency))
					if (!route.contains(step))
						route.append(step);
			}
			route.append(id);
			// 同時に読み込んだ他のポートも再実行用には保持するが、Sourceには接続した入力を数える。
			for (qsizetype i = 0; !references_only && i < inputs.size(); ++i)
				if (nodes[inputs[i]].Type() == "Reader")
				{
					const auto key = input_key(node, i);
					result.inputs[key] = origins.value(key);
				}
			SettingValues values;
			ScalarParameters parameters;
			auto definitions = WorkflowDefinitions(settings);
			const auto reference_sources = WorkflowReferenceSources(node);
			for (const auto& item : node.value_calculations)
			{
				const auto& calculation = item;
				const auto name = calculation.name;
				const auto source = calculation.source;
				if (!reference_sources.contains(source))
					Fail("Connect the reference source for " + name + " (" + source + ").");
				const auto reference_key = WorkflowOutputKey(nodes[source], WorkflowOutputIndex(nodes[source], calculation.output));
				if (nodes[source].Type() == "Reader")
					result.inputs[reference_key] = origins.value(reference_key);
				VisitStream(streams[reference_key], preview, [&](const auto& container)
					{
						// 参照先のコンテナだけをParserに渡す。従来のDraw同様、ローカル定義は展開できる。
						const auto text = definitions ? ExpandVariables(calculation.expression.toStdString(), *definitions)
													  : calculation.expression.toStdString();
						auto expression = Parse(container, text);
						if (expression.GetLayer() != -1)
							Fail(name + ": setting expressions must be evaluable with the container alone (layer -1).");
						if (!DFieldInfo::IsInt(expression.GetType()) && !DFieldInfo::IsFlt(expression.GetType()))
							Fail(name + ": a numeric setting value is required.");
						if (preview)
						{
							// Schema検査でのみ同じ数値型の式を展開する。結果表に仮の値を出さない。
							parameters[name] = DFieldInfo::IsInt(expression.GetType()) ? ScalarValue(qint64(1)) : ScalarValue(1.);
							values[name] = std::nullopt;
							return;
						}
						expression.Init(container);
						if (DFieldInfo::IsInt(expression.GetType()))
							values[name] = qint64(eval::cast<FieldType::I64>(expression)(container).i64());
						else
						{
							const double value = eval::cast<FieldType::F64>(expression)(container).f64();
							if (!std::isfinite(value))
								Fail(name + ": setting value must be finite.");
							values[name] = value;
						}
						parameters[name] = *values[name];
					});
			}
			result.setting_values[id] = values;
			if (references_only)
				return;
			// nodeは今回の実行用の複製。元の定義を上書きせず、再実行のたびに参照元を評価する。
			if (definitions)
				for (auto it = parameters.cbegin(); it != parameters.cend(); ++it)
					definitions->insert(it.key(), it.value());

			WorkflowStream stream;
			if (!inputs.empty())
			{
				stream = streams.value(input_key(node, 0));
			}
			if (type == "Reader")
			{
				const auto& reader_settings = std::get<ReaderSettings>(settings);
				ReaderOutputs outputs;
				if (fixed_inputs)
				{
					// 条件再実行でも全出力を保持する。同じ入力の一部だけを読み直さない。
					for (int port = 0; port < reader_settings.outputs.size(); ++port)
					{
						auto data = fixed_inputs->value(WorkflowOutputKey(node, port));
						if (!data)
							Fail("The selected result has no retained input for Reader " + id + ". Run the workflow from the editor.");
						outputs.push_back({ reader_settings.outputs[port], data });
					}
				}
				else
				{
					const auto reader = ResolveFileReader(readers, reader_settings.library, base);
					if (preview)
						outputs = DescribeReaderOutputs(reader);
					if (outputs.empty())
					{
						if (preview && !inputs.isEmpty() && unresolved_strings.contains(inputs.first()))
							Fail("Reader input depends on unevaluated references. Run the workflow to load this input.");
						const auto path = inputs.isEmpty() ? QString{} : result.strings.value(inputs.front()).value(WorkflowInputPort(node, 0));
						if (path.isEmpty())
							Fail("Choose an input file for this reader.");
						outputs = cache->readers.ReadAll(reader, path, cancelled);
					}
				}
				if (outputs.size() != size_t(reader_settings.outputs.size()))
					Fail("Reader outputs changed. Use Detect outputs in the Reader node.");
				for (int port = 0; port < reader_settings.outputs.size(); ++port)
				{
					const auto name = reader_settings.outputs[port];
					const auto found = std::ranges::find(outputs, name, &ReaderOutput::name);
					if (found == outputs.end())
						Fail("Reader output was not returned: " + name + ". Use Detect outputs in the Reader node.");
					const auto key = WorkflowOutputKey(node, port);
					streams[key] = { { found->source }, {}, {}, {} };
					descriptions[key] = Hierarchy(*found->source);
					origins[key] = found->source;
					if (preview)
						analysis.sources[key] = found->source;
				}
				stream = streams[id];
			}
			else if (type == "FilePath" || type == "FolderPath")
			{
				const auto path = type == "FilePath" ? std::get<FilePathSettings>(settings).path : std::get<FolderPathSettings>(settings).path;
				if (path.isEmpty() && !preview)
					Fail(type == "FilePath" ? "Choose an input file." : "Choose a folder.");
				const auto resolved = path.isEmpty() ? QString{} : QDir::cleanPath(base.absoluteFilePath(path));
				result.strings[id] = QStringList{ resolved };
				descriptions[id] = resolved.isEmpty() ? "No path selected." : resolved;
			}
			else if (type == "StringFormat")
			{
				// 未評価の参照値から架空のファイル名を生成してReaderに渡さない。
				if (preview && (!parameters.isEmpty() || std::ranges::any_of(inputs, [&](const auto& input) { return unresolved_strings.contains(input); })))
				{
					unresolved_strings.insert(id);
					descriptions[id] = "Output depends on unevaluated reference values.";
					evaluated.insert(id);
					return;
				}
				parameters.insert(std::get<StringFormatSettings>(settings).parameters);
				for (qsizetype i = 0; i < inputs.size(); ++i)
				{
					const auto name = QString("input%1").arg(i);
					if (parameters.contains(name))
						Fail("Parameter name is reserved for a connected input: " + name);
					parameters[name] = result.strings.value(inputs[i]).value(WorkflowInputPort(node, i));
				}
				QStringList values, details;
				QSet<QString> names;
				for (const auto& value : std::get<StringFormatSettings>(settings).outputs)
				{
					const auto& output = value;
					const auto name = output.name;
					if (name.isEmpty() || names.contains(name))
						Fail("Each string output needs a unique name and a template.");
					names.insert(name);
					const auto text = FormatWorkflowString(output.format, parameters);
					values << text;
					details << name + ": " + text;
				}
				if (values.isEmpty())
					Fail("Add at least one string output.");
				result.strings[id] = values;
				descriptions[id] = details.join('\n');
			}
			else if (type == "Join")
			{
				if (inputs.size() < 2)
					Fail("Connect at least two ranks.");
				stream.sources.clear();
				stream.join_rules = std::get<JoinSettings>(settings).rules;
				if (stream.join_rules.size() + 1 != inputs.size())
					Fail("Define one joint rule for each additional rank.");
				for (qsizetype rank = 0; rank < inputs.size(); ++rank)
					stream.sources.push_back(streams[input_key(node, rank)].sources.at(0));
				VisitStream(stream, true, [&](const auto& joined)
					{
						descriptions[id] = QString("Visible layers: -1 .. %1\n").arg(joined.GetMaxLayer());
					});
				int offset = 0;
				for (qsizetype rank = 0; rank < inputs.size(); ++rank)
				{
					const auto& tree = stream.sources[rank]->tree;
					auto low = rank == inputs.size() - 1 ? tree.GetMaxLayer() : stream.join_rules[rank].left_layer;
					auto high = rank == 0 ? -1 : stream.join_rules[rank - 1].right_layer;
					if (rank)
						offset += stream.join_rules[rank - 1].left_layer - high;
					descriptions[id] += QString("r%1 — %2\n").arg(rank).arg(inputs[rank]);
					for (LayerType layer = -1; layer <= tree.GetMaxLayer(); ++layer)
					{
						QStringList names;
						for (const auto& ph : tree.GetPlaceholdersIn(layer))
							if (!stream.sources[rank]->IsInternalField(tree.GetFieldName(ph)))
								names << QString::fromStdString(std::format("r{}:{} ({})", rank, tree.GetFieldName(ph),
									DFieldInfo::GetTagTypeString(ph.GetType())));
						auto visibility = layer > low ? QString("hidden") : layer < high ? QString("ancestor of joint")
																						 : QString::number(offset + layer);
						descriptions[id] += QString("  Layer %1 → %2\n    %3\n").arg(layer).arg(visibility).arg(names.join("\n    "));
					}
				}
			}
			else if (inputs.isEmpty())
				Fail("Connect an input first.");
			else if (type == "Filter")
			{
				const auto& filter = std::get<FilterSettings>(settings);
				// 連続する選択も元のTree上で評価する。途中で行番号を振り直さない。
				const auto previous = ExpandVariables(stream.condition.isEmpty() ? "1" : stream.condition.toStdString(), stream.parameters);
				const auto condition = ExpandVariables(filter.expression.toStdString(), filter.parameters);
				stream.condition = QString::fromStdString("(" + previous + ") != 0 && (" + condition + ") != 0");
				stream.parameters.clear();
				VisitStream(stream, true, [&](const auto& c)
					{
						Parse(c, ExpandVariables(stream.condition.toStdString(), stream.parameters));
					});
				descriptions[id] = descriptions[input_key(node, 0)];
			}
			else if (type == "Extract")
			{
				const auto& extract = std::get<ExtractSettings>(settings);
				const auto granularity = extract.granularity.value_or(0);
				std::shared_ptr<DataSource> data;
				VisitStream(stream, preview, [&](const auto& c)
					{
						data = ExtractColumns(c, stream, extract.columns, preview, granularity, extract.variables, extract.all_fields);
					});
				data->name = id;
				stream = { { data }, {}, {}, {} };
				descriptions[id] = Hierarchy(*data);
			}
			else if (type == "Plot")
			{
				// Drawと同じく実体化したTreeを受け取る。構造確認では式の検査だけを行う。
				auto& plot = std::get<PlotSettings>(settings);
				if (!preview && !plot.references.isEmpty())
					ResolvePlot(id, plot, parameters);
				auto series = BuildPlotSeries(id, stream.sources.at(0), plot, preview);
				if (!preview)
					plot_series.insert(id, std::move(series));
				descriptions[id] = Hierarchy(*stream.sources.at(0));
			}
			else if (type == "Canvas")
			{
				if (!preview)
				{
					auto& canvas = std::get<CanvasSettings>(settings);
					auto resolve = [&](const QString& key, auto& range)
					{
						if (!range)
							return;
						range->first = ResolveNumber(canvas.references, parameters, key + "/0", range->first);
						range->second = ResolveNumber(canvas.references, parameters, key + "/1", range->second);
					};
					resolve("xRange", canvas.x_range);
					resolve("yRange", canvas.y_range);
					canvas.references.clear();
					ValidateCanvas(id, canvas);
				}
				descriptions[id] = inputs.join("\n");
				// 出力の構成は全系列を評価した後で確定する。
				figures.insert(id, std::get<CanvasSettings>(settings));
			}
			else if (type == "Draw")
			{
				if (stream.sources.size() != 1)
					Fail("Extract named fields from Joined data before drawing.");
				auto data = stream.sources.at(0);
				const auto& drawing = std::get<DrawSettings>(settings);
				auto spec = ResolveDrawing(drawing, values, preview);
				if (!spec.filter.empty() && spec.filter != "1")
					Fail("Draw requires a materialized Tree. Apply selection with Filter followed by Extract.");
				drawings[id] = { id, {}, data, spec, drawing.event_field };
				descriptions[id] = Hierarchy(*data);
			}
			else if (type == "Scene")
			{
				for (const auto& input : inputs)
				{
					auto draw = drawings.value(input);
					draw.scene = id;
					result.drawings.push_back(std::move(draw));
				}
			}
			else if (type == "Save")
			{
				auto filename = std::get<SaveSettings>(settings).path;
				if (filename.isEmpty())
					Fail("Choose an output file.");
				auto path = QDir::cleanPath(base.absoluteFilePath(filename));
				if (result.exports.contains(path))
					Fail("Duplicate output path: " + path);
				result.exports[path] = stream.sources.at(0);
			}
			result.origins[id] = std::move(origins);
			result.routes[id] = std::move(route);
			if (preview && stream.sources.size() == 1)
				analysis.sources[id] = stream.sources.front();
			streams[id] = std::move(stream);
			evaluated.insert(id);
		}
		catch (const adapt::Exception& e)
		{
			Fail(id + ": " + e.what());
		}
		catch (const std::exception& e)
		{
			Fail(id + ": " + e.what());
		}
	};
	if (preview && target.isEmpty())
	{
		// 完成していない枝のエラーはそのカード内に表示し、他の枝のSchemaは取得する。
		for (const auto& id : nodes.keys())
		{
			auto type = WorkflowOutputType(nodes[id].Type());
			if (type.isEmpty() || type == "Actor")
				continue;
			try
			{
				evaluate_node(evaluate_node, id);
			}
			catch (const adapt::Exception& e)
			{
				descriptions[id] = QString::fromUtf8(e.what());
			}
		}
		analysis.schemas = std::move(descriptions);
	}
	else if (!target.isEmpty())
	{
		if (!nodes.contains(target))
			Fail("Unknown workflow node.");
		evaluate_node(evaluate_node, target);
		analysis.preview = descriptions.value(target);
		if (drawings.contains(target))
			result.drawings.push_back(drawings[target]);
		if (mode != EvaluationMode::References && (nodes[target].Type() == "Reader" || nodes[target].Type() == "Extract"))
			for (int port = 0; port < WorkflowOutputCount(nodes[target]); ++port)
			{
				const auto key = WorkflowOutputKey(nodes[target], port);
				result.sources[key] = streams[key].sources.at(0);
				if (nodes[target].Type() == "Reader")
					result.inputs[key] = result.sources[key];
			}
	}
	else
	{
		for (const auto& id : nodes.keys())
		{
			auto type = nodes[id].Type();
			if (type == "Scene" || type == "Draw" || type == "Plot" || type == "Canvas" || type == "Save")
				evaluate_node(evaluate_node, id);
			else if ((type == "Reader" || WorkflowOutputType(type) == "String") && std::ranges::none_of(nodes, [&](const auto& n)
																					   {
																						   return WorkflowDependencies(n).contains(id);
																					   }))
			{
				evaluate_node(evaluate_node, id);
				if (type == "Reader")
					for (int port = 0; port < WorkflowOutputCount(nodes[id]); ++port)
					{
						const auto key = WorkflowOutputKey(nodes[id], port);
						result.sources[key] = streams[key].sources.at(0);
						result.inputs[key] = result.sources[key];
					}
			}
		}
		for (const auto& draw : drawings)
			if (std::ranges::none_of(result.drawings, [&](const auto& member)
					{
						return member.node == draw.node;
					}))
				result.drawings.push_back(draw);
	}
	if (mode == EvaluationMode::Execute)
	{
		const auto outputs = target.isEmpty() ? WorkflowPlotOutputs(document) : QStringList{ target };
		for (const auto& id : outputs)
		{
			if (figures.contains(id))
			{
				PlotFigure figure{ id, figures.value(id) };
				for (const auto& input : nodes[id].inputs)
					figure.series.push_back(plot_series.value(input));
				result.plots.push_back(std::move(figure));
			}
			else if (plot_series.contains(id))
				result.plots.push_back({ id, std::nullopt, { plot_series.value(id) } });
		}
	}
	if (preview)
	{
		analysis.strings = std::move(result.strings);
		analysis.setting_values = std::move(result.setting_values);
		for (const auto& draw : drawings)
			analysis.drawings[draw.node] = draw.spec;
	}
	return evaluation;
}
} // namespace

SettingValues EvaluateReferences(const WorkflowDocument& document, const QDir& base, const QString& target, WorkflowCache* cache)
{
	if (target.isEmpty())
		Fail("Select a node to evaluate references.");
	return EvaluateWorkflow(document, base, EvaluationMode::References, target, cache, {}).result.setting_values.value(target);
}

WorkflowAnalysis AnalyzeWorkflow(const WorkflowDocument& document, const QDir& base, const QString& target, WorkflowCache* cache)
{
	return EvaluateWorkflow(document, base, EvaluationMode::Analyze, target, cache, {}).analysis;
}
WorkflowResult ExecuteWorkflow(const WorkflowDocument& document, const QDir& base, const QString& target,
	WorkflowCache* cache, std::function<bool()> cancelled, const WorkflowSources* fixed_inputs)
{
	auto result = EvaluateWorkflow(document, base, EvaluationMode::Execute, target, cache, std::move(cancelled), fixed_inputs).result;
	result.workflow = std::make_shared<WorkflowDefinition>(WorkflowDefinition{ document, base });
	return result;
}
} // namespace adapt::ive
