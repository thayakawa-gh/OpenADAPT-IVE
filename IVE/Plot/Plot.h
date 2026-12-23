#ifndef ADAPT_IVE_PLOT_PLOT_H
#define ADAPT_IVE_PLOT_PLOT_H

#include <IVE/Core/DataSource.h>
#include <IVE/Core/ExpressionDefinitions.h>
#include <QImage>
#include <QRectF>
#include <QVariant>
#include <optional>

namespace adapt::ive
{
// Plot単独でも表示できる。Canvasに接続したときはTitleを系列の凡例に使う。
struct PlotSettings
{
	QString style = "Points";
	int layer = 0;
	QString x = "x", y = "y", z = "z";
	QString x_error, y_error;
	// Vectorsでは終点ではなく、始点からの符号付き変位を指定する。
	QString delta_x = "dx", delta_y = "dy";
	QString arrow_head = "Head", arrow_fill = "Filled";
	// 曲線間の帯はYBelowを下側の式に使う。閉じた領域では入力順に頂点を結ぶ。
	QString y_below = "0";
	bool closed = false;
	double fill_opacity = .5;
	QString label = "label", label_position = "Center";
	double label_size = 12., label_rotate = 0., label_offset_x = 0., label_offset_y = 0.;
	// 2次元でもXは従来のビン設定を使い、Yは独立に範囲を決める。
	int bin_count = 30, y_bin_count = 30;
	std::optional<std::pair<double, double>> bin_range, y_bin_range;
	QString bin_error = "None";
	QString color;
	// 行ごとの数値式。空欄では従来の固定色・固定サイズを使う。
	QString variable_color, variable_size;
	QString palette = "Default";
	std::optional<std::pair<double, double>> color_range;
	bool color_box = true;
	QString color_label;
	int point_type = 7;
	double point_size = 1., line_width = 1.;
	QString title, x_label, y_label;
	ExpressionDefinitions variables;
	// 数値欄ごとのValueRef。実行時に複製した設定へ解決し、保存用の定義は残す。
	QMap<QString, QString> references;
	bool IsVectors() const { return style == "Vectors"; }
	bool IsFilledCurves() const { return style == "FilledCurves"; }
	bool IsLabels() const { return style == "Labels"; }
	bool IsHistogram() const { return style == "Histogram"; }
	bool IsHistogram2D() const { return style == "Histogram2D"; }
	bool IsHeatmap() const { return style == "Heatmap"; }
	bool IsMap() const { return IsHistogram2D() || IsHeatmap(); }
	bool HasBins() const { return IsHistogram() || IsHistogram2D(); }
	bool SupportsErrors() const { return style == "Points" || style == "Lines" || style == "LinesPoints"; }
	bool SupportsVariableColor() const { return SupportsErrors() || IsVectors() || IsLabels() || style == "Impulses" || style == "Boxes"; }
	bool SupportsVariableSize() const { return (style == "Points" || style == "LinesPoints") && x_error.isEmpty() && y_error.isEmpty() && point_type != 0; }
	bool operator==(const PlotSettings&) const = default;
};

QStringList PlotStyles();
QStringList PlotArrowHeads();
QStringList PlotArrowFills();
QStringList PlotLabelPositions();
QStringList PlotBinErrors();
QStringList PlotPalettes();

// Canvas内では全系列が同じ座標系を使う。軸範囲を省略すると全系列から自動決定する。
struct CanvasSettings
{
	QString title, x_label, y_label;
	std::optional<std::pair<double, double>> x_range, y_range;
	QMap<QString, QString> references;
	bool x_log = false, y_log = false, grid = true;
	QString legend = "TopRight";
	int width = 1200, height = 900;
	bool operator==(const CanvasSettings&) const = default;
};
QStringList LegendPositions();

struct PlotSeries
{
	QString node;
	PlotSettings settings;
	std::shared_ptr<const DataSource> source;
	// ヒストグラムではビン集計前のXと位置を持つ。通常のPlotでは誤差列も同じ添字で元の行を指す。
	std::vector<double> x, y, z, x_error, y_error;
	std::vector<double> delta_x, delta_y, y_below;
	std::vector<QString> labels;
	std::vector<double> colors, sizes;
	double bin_min = 0., bin_max = 0., y_bin_min = 0., y_bin_max = 0.;
	// 表をページごとに取得するたびに全データを再集計しない。2次元ではXを先に進める。
	std::vector<qint64> counts;
	std::vector<Bpos> positions;
};

// 一つのPlotを複数のCanvasで共有しても、入力Treeと位置列は複製しない。
struct PlotFigure
{
	QString node;
	std::optional<CanvasSettings> canvas;
	std::vector<std::shared_ptr<const PlotSeries>> series;
};

struct PlotResult : PlotFigure
{
	QImage image;
	// 描画領域は画像左上が原点。軸の範囲は画像の余白を含めず、Yは下から上に増加する。
	QRectF pixels;
	double x_min = 0., x_max = 0., y_min = 0., y_max = 0.;
};
// 各出力行と表示中のタブで同じ結果を共有する。個別削除時に他のグラフの画像や位置列を複製しない。
using PlotOutput = std::shared_ptr<const PlotResult>;
using PlotResults = std::vector<PlotOutput>;

std::shared_ptr<const PlotSeries> BuildPlotSeries(const QString& node, std::shared_ptr<const DataSource> source,
	const PlotSettings& settings, bool preview);
PlotResult RenderPlot(const PlotFigure& figure);

// GUIとMCPは同じ列と行を読む。ヒストグラムは描画に使ったビンごとの値を返す。
class PlotTable
{
public:
	explicit PlotTable(const PlotSeries& series);
	const QStringList& Columns() const { return m_columns; }
	size_t RowCount() const;
	QVariantList Row(size_t index) const;

private:
	const PlotSeries& m_series;
	QStringList m_columns;
};
} // namespace adapt::ive

#endif
