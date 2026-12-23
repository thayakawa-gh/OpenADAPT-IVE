#include <IVE/Plot/Plot.h>
#include <OpenADAPT/Plot.h>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <span>

namespace adapt::ive
{
namespace
{
// Gnuplotに渡す文字列は一行の引用符内に限定する。式をコマンドとして解釈させない。
std::string Literal(QString text)
{
	if (text.contains('\n') || text.contains('\r') || text.contains(QChar::Null) || text.contains(QChar(96)))
		throw InvalidArg("Plot labels and paths cannot contain line breaks, nulls or backticks.");
	return text.replace("'", "''").toStdString();
}

// OpenADAPTの設定はプロセス全体で共有されるので、描画中だけ実行ファイルの絶対パスを指定する。
struct GnuplotPath
{
	std::string previous = GetGnuplotPath();
	GnuplotPath()
	{
		const auto configured = QSettings().value("Plot/gnuplot").toString().trimmed();
		auto path = configured.isEmpty() ? qEnvironmentVariable("ADAPT_GNUPLOT_PATH") : configured;
		if (path.isEmpty())
		{
			path = QStandardPaths::findExecutable("gnuplot");
			if (path.isEmpty())
				path = QString::fromStdString(previous);
		}
		const auto executable = QStandardPaths::findExecutable(path);
		if (executable.isEmpty())
			throw InvalidArg("Gnuplot not found. Set Plot > Gnuplot in Application settings (YAML) to the executable path.");
		// popenがシェルを経由する。パスを単一の引数に限定し、追加のコマンドや変数展開を許さない。
#ifdef _WIN32
		if (!executable.endsWith(".exe", Qt::CaseInsensitive) || executable.contains('%') || executable.contains('!'))
			throw InvalidArg("Choose a Gnuplot executable without % or ! in the path.");
		SetGnuplotPath(("\"" + executable + "\"").toLocal8Bit().toStdString());
#else
		auto quoted = executable;
		SetGnuplotPath(("'" + quoted.replace("'", "'\\''") + "'").toStdString());
#endif
	}
	~GnuplotPath() { SetGnuplotPath(previous); }
};

void SetPlotPalette(Canvas2D& canvas, const PlotSettings& settings)
{
	// DefaultはOpenADAPTの初期配色。設定文字列をコマンドとして渡さず、既知のパレットだけを選ぶ。
	if (settings.palette == "Gray")
		canvas.Command("set palette gray");
	else if (settings.palette == "BlueWhiteRed")
		canvas.SetPaletteDefined({ { 0., "#2166ac" }, { .5, "#f7f7f7" }, { 1., "#b2182b" } });
	else if (settings.palette == "Heat")
		canvas.SetPaletteDefined({ { 0., "#140b34" }, { .35, "#922568" }, { .7, "#f46732" }, { 1., "#fff3a0" } });
	else if (settings.palette == "Cubehelix")
		// Gnuplot標準の配色（start 0.5 cycles -1.5 saturation 1）を引数なしで選択する。
		canvas.Command("set palette cubehelix");
	if (settings.color_range)
		canvas.SetRange("cb", settings.color_range->first, settings.color_range->second);
	if (settings.color_box)
	{
		const auto label = settings.IsHistogram2D() ? QString("Count") : settings.IsHeatmap() ? settings.z
																							  : settings.variable_color;
		canvas.SetLabel("cb", Literal(settings.color_label.isEmpty() ? label : settings.color_label));
	}
	else
		canvas.Command("unset colorbox");
}

// PlotHeatmapは各セルの中心を等間隔に並べて描く。入力行の並びに依存せず、
// 不等間隔のデータを暗黙に引き伸ばさないよう、描画前に軸ごとに格子を確認する。
std::vector<double> GridAxis(std::vector<double> values)
{
	std::ranges::sort(values);
	values.erase(std::unique(values.begin(), values.end()), values.end());
	if (values.size() < 2)
		throw InvalidArg("Heatmap needs at least two distinct coordinates on each axis.");
	const double step = (values.back() - values.front()) / (values.size() - 1);
	if (!std::isfinite(step) || step <= 0.)
		throw InvalidArg("Heatmap requires a finite grid spacing.");
	for (size_t i = 1; i < values.size(); ++i)
		if (std::abs((values[i] - values[i - 1]) - step) > step * 1e-6)
			throw InvalidArg("Heatmap requires evenly spaced X and Y coordinates. Use Histogram2D to count scattered points.");
	return values;
}

template <class Buffer>
void DrawHeatmap(Buffer& buffer, const PlotSeries& series, const std::string& title)
{
	const auto x = GridAxis(series.x);
	const auto y = GridAxis(series.y);
	// 散布図用の列を誤って渡しても、行数の二乗に比例する領域を確保しない。
	if (x.size() > 1000000 / y.size())
		throw InvalidArg("Heatmap supports up to 1000000 cells. Check X and Y or use Histogram2D.");
	std::vector<std::vector<double>> cells(x.size(), std::vector<double>(y.size(), std::numeric_limits<double>::quiet_NaN()));
	for (size_t i = 0; i < series.x.size(); ++i)
	{
		const auto ix = std::ranges::lower_bound(x, series.x[i]) - x.begin();
		const auto iy = std::ranges::lower_bound(y, series.y[i]) - y.begin();
		// 欠けたセルと値が0のセルを区別し、重複座標の集計方法は決め打ちしない。
		if (!std::isnan(cells[ix][iy]))
			throw InvalidArg("Heatmap has duplicate X,Y coordinates. Provide one Z per cell or use Histogram2D.");
		cells[ix][iy] = series.z[i];
	}
	buffer = buffer.PlotHeatmap(cells, x, y, plot::title = std::string_view(title));
}

template <class Buffer>
void DrawAnnotations(Buffer& buffer, const PlotSeries& series, const std::string& title, const std::string& color)
{
	const auto& settings = series.settings;
	const auto x = std::span<const double>(series.x);
	const auto y = std::span<const double>(series.y);
	const auto colors = std::span<const double>(series.colors);
	if (settings.IsVectors())
	{
		// 始点と変位をそのまま渡す。矢印の有無と塗り方は実行時に選択できる。
		const auto head = settings.arrow_head == "Heads" ? ArrowHead::heads : settings.arrow_head == "NoHead" ? ArrowHead::nohead
																											  : ArrowHead::head;
		const auto fill = settings.arrow_fill == "Empty" ? ArrowFill::empty : settings.arrow_fill == "NoFilled" ? ArrowFill::nofilled
																												: ArrowFill::filled;
		auto draw = [&](auto... options)
		{
			buffer = buffer.PlotVectors(x, y, std::span<const double>(series.delta_x), std::span<const double>(series.delta_y),
				plot::title = std::string_view(title), plot::arrowhead = head, plot::arrowfill = head == ArrowHead::nohead ? ArrowFill::none : fill,
				plot::linewidth = settings.line_width, plot::color_rgb = std::string_view(color), options...);
		};
		if (colors.empty())
			draw();
		else
			draw(plot::variable_color = colors);
		return;
	}

	// 空白を含む文字列も1列に収める。引用符は転送時だけ付与し、表には元の文字列を返す。
	std::vector<std::string> labels;
	labels.reserve(series.labels.size());
	for (const auto& value : series.labels)
	{
		std::ostringstream text;
		text << std::quoted(value.toStdString());
		labels.push_back(std::move(text).str());
	}
	const auto position = settings.label_position == "Left" ? LabelPos::left : settings.label_position == "Right" ? LabelPos::right
																												  : LabelPos::center;
	const auto font = std::format(",{}", settings.label_size);
	auto draw = [&](auto... options)
	{
		buffer = buffer.PlotLabels(x, y, std::span<const std::string>(labels), plot::title = std::string_view(title),
			plot::labelpos = position, plot::labeloffset = std::pair{ settings.label_offset_x, settings.label_offset_y },
			plot::labelrotate = settings.label_rotate, plot::labelfont = std::string_view(font),
			plot::color_rgb = std::string_view(color), options...);
	};
	if (colors.empty())
		draw();
	else
		draw(plot::variable_color = colors);
}

template <class Buffer>
void DrawSeries(Buffer& buffer, const PlotSeries& series, const std::string& title, bool standalone)
{
	// データ列の有無だけでKeywordArgsの型を分ける。色・線幅・点種の組合せは実行時の値で渡す。
	const auto& settings = series.settings;
	const auto color = series.colors.empty() ? settings.color.toStdString() : std::string{};
	const auto x = std::span<const double>(series.x);
	if (settings.IsVectors() || settings.IsLabels())
	{
		DrawAnnotations(buffer, series, title, color);
		return;
	}
	if (settings.IsFilledCurves())
	{
		// YBelowを定数式にすれば基準線までの塗りつぶしにもなる。輪郭線は別系列として重ねられる。
		const auto y = std::span<const double>(series.y);
		if (settings.closed)
			buffer = buffer.PlotFilledCurves(x, y, plot::closed, plot::title = std::string_view(title), plot::color = std::string_view(color),
				plot::filltransparent, plot::fillsolid = settings.fill_opacity, plot::noborder);
		else
			// 現行のOpenADAPTは3列指定でもbaselineが空文字ならx1を補う。
			// 空白を指定して基準軸の補完を止め、Gnuplotに第3列を境界として渡す。
			buffer = buffer.PlotFilledCurves(x, y, std::span<const double>(series.y_below), plot::title = std::string_view(title),
				plot::baseline = " ", plot::color = std::string_view(color), plot::filltransparent, plot::fillsolid = settings.fill_opacity, plot::noborder);
		return;
	}
	if (settings.IsHistogram2D())
	{
		// 表と同じ範囲で選別した点を渡し、度数をOpenADAPTの色軸に対応させる。
		// 既定では0以下が欠測扱いになる。空ビンも度数0としてパレットで描く。
		buffer = buffer.PlotBinscatter(x, series.bin_min, series.bin_max, size_t(settings.bin_count),
			std::span<const double>(series.y), series.y_bin_min, series.y_bin_max, size_t(settings.y_bin_count),
			plot::bs_lower = std::numeric_limits<double>::lowest(), plot::title = std::string_view(title));
		return;
	}
	if (settings.IsHeatmap())
	{
		DrawHeatmap(buffer, series, title);
		return;
	}
	if (settings.IsHistogram())
	{
		// 度数と信頼区間の計算はOpenADAPTのPlotHistogramに揃える。
		static const QMap<QString, BinError> errors{ { "None", BinError::none }, { "Normal68", BinError::normal68 },
			{ "Normal95", BinError::normal95 }, { "Poisson68", BinError::poisson68 }, { "Poisson95", BinError::poisson95 } };
		const auto error = errors.value(settings.bin_error);
		// histepsは隣り合う中心から境界を決めるため、1ビンの場合だけ境界を渡す。
		// 重ね描きでstackを使うと別系列まで累積されるので、Canvasでは各ビンの上辺を独立に描く。
		if (error == BinError::none && settings.bin_count == 1)
		{
			if (standalone)
				buffer = buffer.PlotHistogram(x, series.bin_min, series.bin_max, 1, plot::stack, plot::color = std::string_view(color));
			else
				buffer = buffer.PlotPoints(std::array{ series.bin_min, series.bin_max },
					std::array{ double(x.size()), double(x.size()) }, plot::style = Style::lines, plot::title = std::string_view(title),
					plot::color_rgb = std::string_view(color), plot::linewidth = settings.line_width);
			return;
		}
		buffer = buffer.PlotHistogram(x, series.bin_min, series.bin_max, size_t(settings.bin_count), plot::binerror = error,
			plot::title = std::string_view(title), plot::color_rgb = std::string_view(color), plot::linewidth = settings.line_width,
			plot::pointtype = (error == BinError::none ? -1 : settings.point_type),
			plot::pointsize = (error == BinError::none ? -1. : settings.point_size));
		return;
	}

	static const QMap<QString, Style> styles{ { "Points", Style::points }, { "Lines", Style::lines }, { "LinesPoints", Style::linespoints },
		{ "Impulses", Style::impulses }, { "Boxes", Style::boxes }, { "Steps", Style::steps }, { "FSteps", Style::fsteps }, { "HiSteps", Style::histeps } };
	const auto style = styles.value(settings.style);
	const auto dx = std::span<const double>(series.x_error);
	const auto dy = std::span<const double>(series.y_error);
	const auto colors = std::span<const double>(series.colors);
	const auto sizes = std::span<const double>(series.sizes);
	const bool errors = !dx.empty() || !dy.empty();
	const bool points = style == Style::points || style == Style::linespoints || errors;
	auto draw = [&](auto... columns)
	{
		// 固定値を指定するとOpenADAPTがそちらを優先するため、可変サイズ時は未指定値を渡す。
		buffer = buffer.PlotPoints(x, std::span<const double>(series.y), plot::style = style, plot::title = std::string_view(title), plot::color_rgb = std::string_view(color),
			plot::linewidth = (style == Style::points && !errors ? -1. : settings.line_width),
			plot::pointtype = (points ? settings.point_type : -1), plot::pointsize = (points && sizes.empty() ? settings.point_size : -1.), columns...);
	};
	// 可変サイズと誤差列は排他。色だけはどちらとも組み合わせられる。
	auto draw_with_color = [&](auto... options)
	{
		if (!sizes.empty())
			draw(options..., plot::variable_size = sizes);
		else if (!dx.empty() && !dy.empty())
			draw(options..., plot::xerrorbar = dx, plot::yerrorbar = dy);
		else if (!dx.empty())
			draw(options..., plot::xerrorbar = dx);
		else if (!dy.empty())
			draw(options..., plot::yerrorbar = dy);
		else
			draw(options...);
	};
	if (colors.empty())
		draw_with_color();
	else
		draw_with_color(plot::variable_color = colors);
}
} // namespace

QStringList LegendPositions()
{
	return { "None", "TopLeft", "TopRight", "BottomLeft", "BottomRight", "OutsideRight" };
}

PlotResult RenderPlot(const PlotFigure& figure)
{
	if (figure.series.empty())
		throw InvalidArg("Canvas requires at least one Plot.");
	const auto& first = figure.series.front()->settings;
	const auto axes = figure.canvas.value_or(CanvasSettings{});
	const auto title = Literal(figure.canvas ? axes.title : first.title);
	const auto x_label = Literal(figure.canvas ? axes.x_label : first.x_label.isEmpty() ? first.x
																						: first.x_label);
	const auto y_label = Literal(figure.canvas ? axes.y_label : first.y_label.isEmpty() ? (first.IsHistogram() ? "Count" : first.y)
																						: first.y_label);
	// Gnuplotの色軸は座標系に一つだけ。同じ値が異なる色を意味する指定を後勝ちにしない。
	const PlotSettings* palette = nullptr;
	std::optional<std::pair<double, double>> bins;
	bool counts_only = true;
	std::vector<std::string> labels;
	for (const auto& item : figure.series)
	{
		const auto& settings = item->settings;
		labels.push_back(figure.canvas ? Literal(settings.title.isEmpty() ? item->node : settings.title) : "notitle");
		if (settings.IsMap() || !item->colors.empty())
		{
			if (palette && (palette->palette != settings.palette || palette->color_range != settings.color_range || palette->color_box != settings.color_box || palette->color_label != settings.color_label))
				throw InvalidArg("Plots on one Canvas must share Palette, ColorRange, ColorBox and ColorLabel.");
			palette = &settings;
		}
		if (settings.HasBins())
		{
			if (!bins)
				bins = std::pair{ item->bin_min, item->bin_max };
			bins->first = std::min(bins->first, item->bin_min);
			bins->second = std::max(bins->second, item->bin_max);
		}
		if (!settings.IsHistogram() || settings.bin_error != "None")
			counts_only = false;
	}
	QTemporaryDir directory;
	if (!directory.isValid())
		throw InvalidArg("Cannot create a temporary directory for Plot.");
	const auto image = directory.filePath("plot.png");
	const auto bounds = directory.filePath("axes.txt");
	{
		// 数値は標準のdatablockで転送する。Canvasを閉じてGnuplotの書き込みが完了してから画像を読む。
		GnuplotPath path;
		Canvas2D canvas(Literal(image), axes.width, axes.height);
		canvas.Command("set encoding utf8");
		canvas.Command("set termoption noenhanced");
		if (!figure.canvas || axes.legend == "None")
			canvas.Command("unset key");
		else if (axes.legend == "TopLeft")
			canvas.SetKeyTopLeft();
		else if (axes.legend == "BottomLeft")
			canvas.SetKeyBottomLeft();
		else if (axes.legend == "BottomRight")
			canvas.SetKeyBottomRight();
		else
			canvas.SetKeyTopRight(axes.legend == "OutsideRight");
		if (!axes.grid)
			canvas.Command("unset grid");
		if (axes.x_log)
			canvas.SetLog("x");
		if (axes.y_log)
			canvas.SetLog("y");
		// 余白は自動範囲だけに付ける。ヒストグラムの端を含めつつ、他系列の点は切り落とさない。
		canvas.Command(std::format("set offsets graph {}, graph {}, graph {}, graph {}",
			axes.x_range ? 0. : .04, axes.x_range ? 0. : .04, axes.y_range ? 0. : .04, axes.y_range ? 0. : .04));
		if (axes.x_range)
			canvas.SetRange("x", axes.x_range->first, axes.x_range->second);
		else if (bins && (!axes.x_log || bins->first > 0.))
			canvas.Command(std::format("set xrange [* < {} : {} < *]", bins->first, bins->second));
		if (axes.y_range)
			canvas.SetRange("y", axes.y_range->first, axes.y_range->second);
		else if (counts_only && !axes.y_log)
			canvas.SetRangeMin("y", 0.);
		if (!title.empty())
			canvas.SetTitle(title);
		canvas.SetLabel("x", x_label);
		canvas.SetLabel("y", y_label);
		if (palette)
			SetPlotPalette(canvas, *palette);

		// OpenADAPTのバッファに接続順で追加し、全系列を一つのplotコマンドで描画する。
		auto buffer = canvas.GetBuffer();
		for (size_t i = 0; i < figure.series.size(); ++i)
			DrawSeries(buffer, *figure.series[i], labels[i], !figure.canvas);
		buffer.Flush();

		// 自動目盛り・ラベルの余白を含めてGnuplot自身が決定した描画範囲を取得する。
		canvas.Command("set print '" + Literal(bounds) + "'");
		canvas.Command("print GPVAL_X_MIN, GPVAL_X_MAX, GPVAL_Y_MIN, GPVAL_Y_MAX");
		canvas.Command("print GPVAL_TERM_XMIN, GPVAL_TERM_XMAX, GPVAL_TERM_YMIN, GPVAL_TERM_YMAX");
		canvas.Command("print GPVAL_TERM_XSIZE, GPVAL_TERM_YSIZE, GPVAL_TERM_SCALE");
		canvas.Command("unset print");
	}

	PlotResult result{ figure };
	QFile file(bounds);
	if (!result.image.load(image, "PNG") || !file.open(QIODevice::ReadOnly))
		throw InvalidArg("Gnuplot did not produce a PNG and axis information. Check the executable and pngcairo support.");
	QTextStream stream(&file);
	double left, right, bottom, top, width, height, scale;
	stream >> result.x_min >> result.x_max >> result.y_min >> result.y_max;
	stream >> left >> right >> bottom >> top >> width >> height >> scale;
	if (stream.status() != QTextStream::Ok || !(width > 0 && height > 0 && scale > 0 && right > left && top > bottom && result.x_max > result.x_min && result.y_max > result.y_min))
		throw InvalidArg("Invalid Gnuplot axis information.");
	// Gnuplotは左下原点で、端末座標の単位は出力形式によって異なる。
	const double dx = result.image.width() * scale / width;
	const double dy = result.image.height() * scale / height;
	result.pixels = QRectF(left * dx, result.image.height() - top * dy, (right - left) * dx, (top - bottom) * dy);
	return result;
}
} // namespace adapt::ive
