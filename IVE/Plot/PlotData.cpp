#include <IVE/Plot/Plot.h>
#include <IVE/Core/RenderPipeline.h>
#include <OpenADAPT/Parser.h>
#include <OpenADAPT/Utility/Math.h>
#include <cmath>
#include <limits>

namespace adapt::ive
{
QStringList PlotStyles()
{
	return { "Points", "Lines", "LinesPoints", "Impulses", "Boxes", "Steps", "FSteps", "HiSteps", "Histogram", "Histogram2D", "Heatmap", "Vectors", "FilledCurves", "Labels" };
}

QStringList PlotArrowHeads()
{
	return { "Head", "Heads", "NoHead" };
}

QStringList PlotArrowFills()
{
	return { "Filled", "Empty", "NoFilled" };
}

QStringList PlotLabelPositions()
{
	return { "Center", "Left", "Right" };
}

QStringList PlotBinErrors()
{
	return { "None", "Normal68", "Normal95", "Poisson68", "Poisson95" };
}

QStringList PlotPalettes()
{
	return { "Default", "Gray", "BlueWhiteRed", "Heat", "Cubehelix" };
}

std::shared_ptr<const PlotSeries> BuildPlotSeries(const QString& node, std::shared_ptr<const DataSource> source,
	const PlotSettings& settings, bool preview)
{
	const auto& tree = source->tree;
	if (settings.layer < 0 || settings.layer > tree.GetMaxLayer())
		throw InvalidArg("Plot layer is outside the input Tree.");
	const auto layer = LayerType(settings.layer);
	auto coordinate = [&](const QString& text)
	{
		auto expression = Parse(tree, ExpandVariables(text.toStdString(), settings.variables));
		if (expression.GetLayer() > layer || (!DFieldInfo::IsInt(expression.GetType()) && !DFieldInfo::IsFlt(expression.GetType())))
			throw InvalidArg("Plot requires numeric expressions at or above the plot layer: " + text.toStdString());
		return eval::cast<FieldType::F64>(expression);
	};
	// 親の値や定数を指定した場合も位置列で走査層を固定する。座標と元位置を同じExtractで評価する。
	std::vector<std::tuple<std::string, eval::RttiFuncNode<DTree>>> columns;
	columns.emplace_back("x", coordinate(settings.x));
	if (!settings.IsHistogram())
		columns.emplace_back("y", coordinate(settings.y));
	if (settings.IsHeatmap())
		columns.emplace_back("z", coordinate(settings.z));
	if (settings.IsVectors())
	{
		columns.emplace_back("deltaX", coordinate(settings.delta_x));
		columns.emplace_back("deltaY", coordinate(settings.delta_y));
	}
	if (settings.IsFilledCurves() && !settings.closed)
		columns.emplace_back("yBelow", coordinate(settings.y_below));

	// ラベルは座標と同じ層で評価する。整数の識別子は倍精度に変換して下位桁を失わないようにする。
	auto label_type = FieldType::Str;
	if (settings.IsLabels())
	{
		auto expression = Parse(tree, ExpandVariables(settings.label.toStdString(), settings.variables));
		label_type = expression.GetType();
		if (expression.GetLayer() > layer)
			throw InvalidArg("Plot Label refers to a deeper layer than the plot.");
		if (label_type == FieldType::Str)
			columns.emplace_back("label", std::move(expression));
		else if (DFieldInfo::IsInt(label_type))
			columns.emplace_back("label", eval::cast<FieldType::I64>(expression));
		else if (DFieldInfo::IsFlt(label_type))
			columns.emplace_back("label", eval::cast<FieldType::F64>(expression));
		else
			throw InvalidArg("Plot Label requires a string or numeric expression.");
	}
	if (!settings.x_error.isEmpty())
		columns.emplace_back("dx", coordinate(settings.x_error));
	if (!settings.y_error.isEmpty())
		columns.emplace_back("dy", coordinate(settings.y_error));
	// 色とサイズも位置列と同じExtractで評価する。親階層の式や定数も各点に対応付ける。
	if (!settings.variable_color.isEmpty())
		columns.emplace_back("color", coordinate(settings.variable_color));
	if (!settings.variable_size.isEmpty())
		columns.emplace_back("size", coordinate(settings.variable_size));
	if (preview)
		return {};
	columns.emplace_back("position", eval::ConvertToRttiFuncNode(tree.bpos(layer)));
	const auto extracted = tree | Extract(columns);
	const auto px = extracted.GetPlaceholder("x");
	const auto py = settings.IsHistogram() ? std::nullopt : std::optional{ extracted.GetPlaceholder("y") };
	const auto pz = settings.IsHeatmap() ? std::optional{ extracted.GetPlaceholder("z") } : std::nullopt;
	const auto delta_x = settings.IsVectors() ? std::optional{ extracted.GetPlaceholder("deltaX") } : std::nullopt;
	const auto delta_y = settings.IsVectors() ? std::optional{ extracted.GetPlaceholder("deltaY") } : std::nullopt;
	const auto below = settings.IsFilledCurves() && !settings.closed ? std::optional{ extracted.GetPlaceholder("yBelow") } : std::nullopt;
	const auto label = settings.IsLabels() ? std::optional{ extracted.GetPlaceholder("label") } : std::nullopt;
	const auto dx = settings.x_error.isEmpty() ? std::nullopt : std::optional{ extracted.GetPlaceholder("dx") };
	const auto dy = settings.y_error.isEmpty() ? std::nullopt : std::optional{ extracted.GetPlaceholder("dy") };
	const auto color = settings.variable_color.isEmpty() ? std::nullopt : std::optional{ extracted.GetPlaceholder("color") };
	const auto size = settings.variable_size.isEmpty() ? std::nullopt : std::optional{ extracted.GetPlaceholder("size") };
	const auto pos = extracted.GetPlaceholder("position");
	auto series = std::make_shared<PlotSeries>();
	series->node = node;
	series->source = std::move(source);
	series->settings = settings;
	double low = std::numeric_limits<double>::infinity(), high = -low;
	double y_low = low, y_high = high;
	auto outside = [](double value, const auto& range)
	{
		return !std::isfinite(value) || (range && (value < range->first || value >= range->second));
	};
	for (const auto& row : extracted.GetRange(layer))
	{
		const double a = row[px].f64();
		// ビン番号への整数変換に非有限値や範囲外の値を渡さない。採用した行の位置だけを保持する。
		const double b = py ? row[*py].f64() : 0.;
		if (settings.HasBins() && outside(a, settings.bin_range))
			continue;
		if (settings.IsHistogram2D())
		{
			// 一方の範囲外の点は、他方の自動範囲にも含めない。
			if (outside(b, settings.y_bin_range))
				continue;
			y_low = std::min(y_low, b);
			y_high = std::max(y_high, b);
		}
		if (pz)
		{
			const auto value = row[*pz].f64();
			if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(value))
				continue;
			series->z.push_back(value);
		}
		// 折れ線では欠測行も残して線が欠測区間を跨がないようにする。
		if (py)
			series->y.push_back(b);
		if (std::isfinite(a) && (!py || std::isfinite(series->y.back())))
		{
			low = std::min(low, a);
			high = std::max(high, a);
		}
		// 色の値には負数も許す。誤差と点サイズは倍率・大きさなので負数を受け付けない。
		auto append = [&](const auto& field, std::vector<double>& values, const char* name, bool nonnegative)
		{
			if (!field)
				return;
			const auto value = row[*field].f64();
			if (!std::isfinite(value) || (nonnegative && value < 0.))
				throw InvalidArg(std::string("Plot ") + name + (nonnegative ? " must be finite and nonnegative." : " must be finite."));
			values.push_back(value);
		};
		append(delta_x, series->delta_x, "DeltaX", false);
		append(delta_y, series->delta_y, "DeltaY", false);
		append(below, series->y_below, "YBelow", false);
		if (label)
		{
			QString text;
			if (label_type == FieldType::Str)
				text = QString::fromStdString(row[*label].str());
			else if (DFieldInfo::IsInt(label_type))
				text = QString::number(qint64(row[*label].i64()));
			else
				text = QString::number(row[*label].f64(), 'g', 15);
			// 1行1点のデータとコピー用のタブ区切り表を壊す制御文字を除外する。
			if (text.contains('\n') || text.contains('\r') || text.contains('\t') || text.contains(QChar::Null))
				throw InvalidArg("Plot Label must not contain line breaks, tabs or nulls.");
			series->labels.push_back(std::move(text));
		}
		append(dx, series->x_error, "XError", true);
		append(dy, series->y_error, "YError", true);
		append(color, series->colors, "VariableColor", false);
		append(size, series->sizes, "VariableSize", true);
		series->x.push_back(a);
		series->positions.push_back(row[pos].bps());
	}
	if (!std::isfinite(low))
		throw InvalidArg("Plot has no finite data in the requested range.");
	if (settings.HasBins())
	{
		// 自動範囲は最大値も最終ビンに入れ、定数列でも正の幅を持たせる。
		auto axis = [](const auto& range, int count, double first, double last, double& minimum, double& maximum)
		{
			const double margin = first == last ? std::max(0.5, std::abs(first) * .01) : (last - first) / (2. * count);
			minimum = range ? range->first : first - margin;
			maximum = range ? range->second : last + margin;
			const auto width = (maximum - minimum) / count;
			if (!std::isfinite(width) || width <= 0. || minimum + width == minimum || maximum <= last)
				throw InvalidArg("Specify a wider histogram range with a finite bin width.");
			return width;
		};
		const auto nx = size_t(settings.bin_count);
		const auto ny = settings.IsHistogram2D() ? size_t(settings.y_bin_count) : 1;
		const double width = axis(settings.bin_range, settings.bin_count, low, high, series->bin_min, series->bin_max);
		const double height = settings.IsHistogram2D()
			? axis(settings.y_bin_range, settings.y_bin_count, y_low, y_high, series->y_bin_min, series->y_bin_max)
			: 1.;
		// PlotHistogramとPlotBinscatterは度数を返さない。数値表にも同じ半開区間の判定を使う。
		series->counts.resize(nx * ny);
		for (size_t i = 0; i < series->x.size(); ++i)
		{
			const auto ix = size_t((series->x[i] - series->bin_min) / width);
			const auto iy = settings.IsHistogram2D() ? size_t((series->y[i] - series->y_bin_min) / height) : 0;
			if (ix < nx && iy < ny)
				++series->counts[iy * nx + ix];
		}
	}
	return series;
}

PlotTable::PlotTable(const PlotSeries& series)
	: m_series(series)
{
	if (series.settings.IsHistogram2D())
	{
		m_columns = { "x_min", "x_max", "y_min", "y_max", "x", "y", "count" };
		return;
	}
	if (series.settings.IsHistogram())
	{
		m_columns = { "bin_min", "bin_max", "x", "count" };
		if (series.settings.bin_error != "None")
			m_columns << "y_low" << "y_high";
		return;
	}

	m_columns = { "x", "y" };
	if (series.settings.IsHeatmap())
		m_columns << "z";
	if (series.settings.IsVectors())
		m_columns << "delta_x" << "delta_y";
	if (!series.y_below.empty())
		m_columns << "y_below";
	if (!series.labels.empty())
		m_columns << "label";
	if (!series.x_error.empty())
		m_columns << "x_error";
	if (!series.y_error.empty())
		m_columns << "y_error";
	if (!series.colors.empty())
		m_columns << "color";
	if (!series.sizes.empty())
		m_columns << "size";
	m_columns << "bpos";
}

size_t PlotTable::RowCount() const
{
	return m_series.counts.empty() ? m_series.x.size() : m_series.counts.size();
}

QVariantList PlotTable::Row(size_t index) const
{
	const auto& s = m_series;
	if (s.settings.IsHistogram2D())
	{
		// 空ビンを含めてXの小さい順に一段ずつ並べる。
		const auto ix = index % s.settings.bin_count;
		const auto iy = index / s.settings.bin_count;
		const double dx = (s.bin_max - s.bin_min) / s.settings.bin_count;
		const double dy = (s.y_bin_max - s.y_bin_min) / s.settings.y_bin_count;
		return { s.bin_min + ix * dx, s.bin_min + (ix + 1) * dx, s.y_bin_min + iy * dy, s.y_bin_min + (iy + 1) * dy,
			s.bin_min + (ix + .5) * dx, s.y_bin_min + (iy + .5) * dy, s.counts.at(index) };
	}
	if (s.settings.IsHistogram())
	{
		const double width = (s.bin_max - s.bin_min) / s.settings.bin_count;
		const double left = s.bin_min + index * width;
		const auto count = s.counts.at(index);
		QVariantList row{ left, s.bin_min + (index + 1) * width, left + width * .5, count };
		// 誤差は対称・非対称ともに描画された区間の下端と上端で返す。
		const auto& error = s.settings.bin_error;
		if (error == "Poisson68" || error == "Poisson95")
		{
			const auto [low, high] = error == "Poisson68" ? GetPoissonCI68(count) : GetPoissonCI95(count);
			row << low << high;
		}
		else if (error != "None")
		{
			const double delta = std::sqrt(double(count)) * (error == "Normal95" ? 1.96 : 1.);
			row << count - delta << count + delta;
		}
		return row;
	}

	QVariantList row{ s.x.at(index), s.y.at(index) };
	if (!s.labels.empty())
		row << s.labels.at(index);
	for (const auto* values : { &s.z, &s.delta_x, &s.delta_y, &s.y_below, &s.x_error, &s.y_error, &s.colors, &s.sizes })
		if (!values->empty())
			row << values->at(index);

	// 欠損値などを除外した後の表の行番号と入力Tree上の位置は一致しない。
	QVariantList path;
	const auto& pos = s.positions.at(index);
	for (int layer = 0; layer <= pos.GetLayer(); ++layer)
		path << qint64(pos[layer]);
	row << QVariant::fromValue(path);
	return row;
}
} // namespace adapt::ive
