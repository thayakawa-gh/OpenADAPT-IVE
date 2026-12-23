#include <Renderer/Actor/Volume.h>
#include <IVE/Core/RenderPipeline.h>
#include <OpenADAPT/Parser.h>
#include <Renderer/Actor/Glyph3D.h>
#include <Renderer/Actor/Line.h>
#include <Renderer/Actor/Delaunay2D.h>
#include <Renderer/Actor/Label2D.h>
#include <variant>
#include <numeric>

namespace adapt::ive
{

namespace
{
// 描画バッファとBposを同じ走査で作り、Pickの行番号と元の階層位置を対応させる。
// 参照時はOpenADAPT本来のTraverserを返し、階層式の評価状態を使い回す。
template <class Range>
class RecordingRange : public Range
{
	using BaseIterator = decltype(std::declval<const Range&>().begin());
	using BaseSentinel = decltype(std::declval<const Range&>().end());
	struct Iterator
	{
		using value_type = std::iter_value_t<BaseIterator>;
		using difference_type = std::ptrdiff_t;
		using iterator_concept = std::input_iterator_tag;
		std::optional<BaseIterator> current;
		std::vector<Bpos>* positions;
		BaseSentinel end;
		const std::vector<Bpos>* excluded;
		const std::vector<Bpos>* ordered;
		size_t index = 0;
		Bpos skipped_position;
		void AssignOrdered()
		{
			// Rowsで条件確認済みの位置へ移動する。Traverserと式の作業領域は全行で再利用する。
			const auto& pos = ordered->at(index);
			if (!current->AssignPartially(pos, pos.GetLayer()))
				throw InvalidArg("Sorted drawing row no longer exists.");
		}
		void Skip()
		{
			if (!current || excluded->empty())
				return;
			while (*current != end)
			{
				current->GetBpos(skipped_position);
				if (!std::binary_search(excluded->begin(), excluded->end(), skipped_position))
					break;
				++*current;
			}
		}
		decltype(auto) operator*() const
		{
			return **current;
		}
		Iterator& operator++()
		{
			if (positions)
			{
				positions->emplace_back();
				current->GetBpos(positions->back());
			}
			if (ordered)
			{
				if (++index >= ordered->size())
					current.reset();
				else
					AssignOrdered();
				return *this;
			}
			++*current;
			Skip();
			return *this;
		}
		void operator++(int)
		{
			++*this;
		}
		friend bool operator==(const Iterator& a, const BaseSentinel& b)
		{
			return !a.current || (a.ordered ? a.index >= a.ordered->size() : *a.current == b);
		}
	};
	std::vector<Bpos>* m_positions;
	bool m_empty;
	const std::vector<Bpos>* m_excluded;
	const std::vector<Bpos>* m_ordered;

public:
	RecordingRange(Range range, std::vector<Bpos>& positions, bool empty, const std::vector<Bpos>& excluded,
		const std::vector<Bpos>* ordered, bool record_positions = true)
		: Range(std::move(range)), m_positions(record_positions ? &positions : nullptr), m_empty(empty), m_excluded(&excluded), m_ordered(ordered)
	{
	}
	Iterator begin() const
	{
		if (m_positions)
			m_positions->clear();
		if (m_empty || (m_ordered && m_ordered->empty()))
			return { std::nullopt, m_positions, Range::end(), m_excluded, m_ordered };
		try
		{
			Iterator it{ Range::begin(), m_positions, Range::end(), m_excluded, m_ordered };
			if (m_ordered)
				it.AssignOrdered();
			else
				it.Skip();
			return it;
		}
		catch (const NoElements&)
		{
			return { std::nullopt, m_positions, Range::end(), m_excluded, m_ordered };
		}
	}
};
} // namespace

RenderPlan::RenderPlan(std::shared_ptr<const DataSource> source, RenderSpec spec)
	: m_source(std::move(source)), m_spec(std::move(spec))
{
	if (!m_source)
		throw InvalidArg("No data source selected.");
	const auto& tree = m_source->tree;
	if (m_spec.layer < 0 || m_spec.layer > tree.GetMaxLayer())
		throw InvalidArg("Choose a data layer present in the source.");
	if (m_spec.page_layer < -1 || m_spec.page_layer >= m_spec.layer)
		throw InvalidArg("Page layer must be above the drawing layer (or -1 for all data).");
	auto parse = [&](const std::string& expr, bool numeric)
	{
		auto node = Parse(tree, ExpandVariables(expr, m_spec.variables));
		if (node.GetLayer() > m_spec.layer)
			throw InvalidArg("Expression refers to a deeper layer than the drawing layer: " + expr);
		if (numeric && !DFieldInfo::IsInt(node.GetType()) && !DFieldInfo::IsFlt(node.GetType()))
			throw InvalidArg("A numeric expression is required: " + expr);
		return node;
	};
	auto parse3 = [&](const auto& exprs, auto& nodes)
	{
		for (const auto& expr : exprs)
			nodes.push_back(parse(expr, true));
	};
	m_filter = parse(m_spec.filter.empty() ? "1" : m_spec.filter, true);
	// FilterはI08を受け取る。小数や大きな整数を切り詰めず、0との比較で真偽値にする。
	m_filter = m_filter != 0;
	parse3(m_spec.position, m_position);
	if (m_spec.shape == Shape::Volume)
	{
		if (!m_spec.sort.empty())
			throw InvalidArg("Volume uses grid coordinates; sorting is not supported.");
		for (int axis = 0; axis < 3; ++axis)
		{
			const auto size = m_spec.volume_dimensions[axis];
			if (!std::isfinite(size) || size < 2 || size > INT_MAX || std::floor(size) != size)
				throw InvalidArg("Volume dimensions must be integers of at least two.");
			if (!std::isfinite(m_spec.volume_spacing[axis]) || m_spec.volume_spacing[axis] <= 0 ||
				!std::isfinite(m_spec.volume_origin[axis]))
				throw InvalidArg("Volume spacing must be positive and grid values must be finite.");
		}
	}
	if (m_spec.shape == Shape::Label)
	{
		m_label.emplace(parse(m_spec.label, false));
		m_priority.emplace(parse(m_spec.priority, true));
	}
	else
		parse3(m_spec.color, m_color);
	if (m_spec.shape <= Shape::Plane)
	{
		parse3(m_spec.scale, m_scale);
		parse3(m_spec.direction, m_direction);
	}
	if (m_spec.shape == Shape::Line || m_spec.shape == Shape::Tube)
		parse3(m_spec.end, m_end);
	if (m_spec.shape == Shape::Tube)
		m_radius.emplace(parse(m_spec.radius, true));
	if (m_spec.shape == Shape::Volume || (m_spec.alpha != "1" && m_spec.shape != Shape::Label))
		m_alpha.emplace(eval::cast<FieldType::F64>(parse(m_spec.alpha, true)));
	for (const auto& expression : m_spec.sort)
		(void)parse(expression, false);
	for (const auto& expression : m_spec.information)
		m_information.push_back(parse(expression, false));
	BuildIndex();
}

RenderResult RenderPlan::Build(size_t page, const QSet<QString>& excluded) const
{
	const bool no_pages = PageCount() == 0;
	if (page >= PageCount() && !(no_pages && page == 0))
		throw InvalidArg("Page is outside the data source.");
	const auto& tree = m_source->tree;
	auto base = tree.GetRange(m_spec.layer);
	bool apply_alpha = m_alpha.has_value();
	// 「1.0」等も全行へのalpha付与を省略する。-1層の値は再描画時に評価し直す。
	if (apply_alpha && m_alpha->GetLayer() == -1)
	{
		auto alpha = *m_alpha;
		apply_alpha = alpha(tree).f64() != 1.;
	}
	const bool missing = m_event_pages && !no_pages && PagePosition(page).GetLayer() < 0;
	if (m_spec.page_layer >= 0 && !no_pages && !missing)
		base.Assign(m_spec.page_layer, PagePosition(page), m_spec.layer);
	RenderResult result;
	bool empty = no_pages || missing;
	// 固定層以上の条件が偽ならページ全体が空になる。
	// Filterに固定層を進めさせず、空のRangeとして扱う。
	if (!empty && m_filter.GetLayer() <= m_spec.page_layer)
	{
		auto condition = m_filter;
		empty = m_spec.page_layer < 0 ? !condition(tree).i08() : !condition(tree, PagePosition(page)).i08();
	}
	auto filtered = std::move(base) | Filter(m_filter);
	auto ordered = m_spec.sort.empty() || empty ? std::optional<std::vector<Bpos>>{} : Rows(page, excluded);
	const std::vector<Bpos>* ordered_rows = ordered ? &*ordered : nullptr;
	if (ordered && m_spec.shape != Shape::Volume)
	{
		// ソートで作った位置配列をPickにも使う。描画中に同じ配列をもう一度記録しない。
		result.positions = std::move(*ordered);
		ordered_rows = &result.positions;
	}
	const auto excluded_positions = ExcludedPositions(excluded, m_spec.layer);
	RecordingRange range(std::move(filtered), result.positions, empty, excluded_positions, ordered_rows, !ordered && m_spec.shape != Shape::Volume);
	auto pos = renderer::position(m_position[0], m_position[1], m_position[2]);
	if (m_spec.shape == Shape::Volume)
	{
		auto actor = std::make_unique<renderer::VolumeActor>();
		renderer::RegularGrid grid;
		if (no_pages || missing)
		{
			// 欠測ページもマスクが空の入力を持たせ、VTKへ未接続のMapperを渡さない。
			grid.dimensions = { 2, 2, 2 };
		}
		else
		{
			// 格子の数値はコンストラクタで検証済み。ページごとに必要な整数寸法へ変換する。
			grid.max_voxels = 64 * 1024 * 1024;
			for (int axis = 0; axis < 3; ++axis)
				grid.dimensions[axis] = static_cast<int>(m_spec.volume_dimensions[axis]);
			grid.spacing = m_spec.volume_spacing;
			grid.origin = m_spec.volume_origin;
		}
		actor->SetData(range, pos, renderer::color(m_color[0], m_color[1], m_color[2]), *m_alpha, grid, m_spec.color_mode);
		ApplyProperties(*actor, m_spec.properties);
		result.actor = std::move(actor);
		return result;
	}
	if (m_spec.shape == Shape::Label)
	{
		auto actor = std::make_unique<renderer::Label2D>();
		ApplyProperties(*actor, m_spec.properties);
		actor->SetData(range, pos, renderer::text(m_spec.label_format, Node(*m_label)),
			renderer::priority(Node(*m_priority)));
		ApplyProperties(*actor, m_spec.properties);
		result.actor = std::move(actor);
		return result;
	}
	auto color = renderer::color(m_color[0], m_color[1], m_color[2]);
	const auto color_mode = renderer::color_mode = m_spec.color_mode;
	if (m_spec.shape <= Shape::Plane)
	{
		std::unique_ptr<renderer::Glyph3D> actor;
		switch (m_spec.shape)
		{
		case Shape::Sphere:
			actor = std::make_unique<renderer::Sphere>();
			break;
		case Shape::Cube:
			actor = std::make_unique<renderer::Cube>();
			break;
		case Shape::Arrow:
			actor = std::make_unique<renderer::Arrow>();
			break;
		case Shape::Cylinder:
			actor = std::make_unique<renderer::Cylinder>(m_spec.cylinder_axis);
			break;
		case Shape::Plane:
			actor = std::make_unique<renderer::Plane>();
			break;
		default:
			throw InvalidArg("Unknown glyph.");
		}
		actor->EnableGpuInstancing(m_spec.gpu);
		ApplyProperties(*actor, m_spec.properties);
		actor->SetData(range, pos, renderer::scale(m_scale[0], m_scale[1], m_scale[2]),
			renderer::rotation(m_direction[0], m_direction[1], m_direction[2]), color, color_mode,
			renderer::rotation_mode = m_spec.rotation_mode);
		result.actor = std::move(actor);
	}
	else if (m_spec.shape == Shape::Line)
	{
		auto actor = std::make_unique<renderer::Line>();
		ApplyProperties(*actor, m_spec.properties);
		actor->SetData(range, pos, renderer::end(m_end[0], m_end[1], m_end[2]), color, color_mode);
		result.actor = std::move(actor);
	}
	else if (m_spec.shape == Shape::Tube)
	{
		// 単純なページ描画はRendererのPagedActorに任せる。行の除外・並べ替え等が
		// 指定された場合は、記録付きの走査でPickと元のBposの対応を維持する。
		if (!empty && m_spec.page_layer >= 0 && m_spec.filter == "1" && excluded.isEmpty() &&
			m_spec.sort.empty() && !apply_alpha &&
			std::max({ pos.GetLayer(), renderer::end(m_end[0], m_end[1], m_end[2]).GetLayer(),
				renderer::radius(*m_radius).GetLayer(), color.GetLayer() }) == m_spec.layer &&
			!(result.positions = Rows(page)).empty())
		{
			auto paged = std::unique_ptr<renderer::AbstractPagedActor>(renderer::MakePagedActorAt<renderer::Tube>(
				PagePosition(page),
				[properties = m_spec.properties](renderer::Tube* actor)
				{
					ApplyProperties(*actor, properties);
				},
				tree, m_spec.page_layer, pos, renderer::end(m_end[0], m_end[1], m_end[2]),
				renderer::radius(*m_radius), color, color_mode));
			ApplyProperties(*paged->GetActor(), m_spec.properties);
			result.paged_source = m_source;
			result.paged_actor = std::move(paged);
			return result;
		}
		auto actor = std::make_unique<renderer::Tube>();
		ApplyProperties(*actor, m_spec.properties);
		actor->SetData(range, pos, renderer::end(m_end[0], m_end[1], m_end[2]), renderer::radius(*m_radius), color,
			color_mode);
		result.actor = std::move(actor);
	}
	else if (m_spec.shape == Shape::Delaunay)
	{
		auto actor = std::make_unique<renderer::Delaunay2D>();
		ApplyProperties(*actor, m_spec.properties);
		actor->SetData(range, pos, color, color_mode);
		// 三角形のPickは最も近い入力頂点へ対応させる。
		result.actor = std::move(actor);
	}
	else
		throw InvalidArg("Unknown drawing type.");
	if (apply_alpha)
	{
		auto node = *m_alpha;
		std::vector<float> values;
		values.reserve(result.positions.size());
		Bpos position;
		if (!result.positions.empty())
		{
			position = result.positions.front();
			node.Init(tree, position);
		}
		for (const auto& p : result.positions)
		{
			position = p;
			const auto value = node.Evaluate(tree, position).f64();
			if (!std::isfinite(value))
				throw InvalidArg("Opacity must be finite.");
			values.push_back(float(value));
		}
		dynamic_cast<renderer::Polygon&>(*result.actor).SetObjectOpacities(values);
	}
	ApplyProperties(*result.actor, m_spec.properties);
	return result;
}

std::vector<Bpos> RenderPlan::Rows(std::optional<size_t> page, const QSet<QString>& excluded,
	const std::string& condition, const std::optional<Bpos>& branch) const
{
	if (page && *page >= PageCount())
		throw InvalidArg("Page is outside the data source.");
	if (page && m_event_pages && PagePosition(*page).GetLayer() < 0)
		return {};
	if (branch && (page || branch->GetLayer() < 0 || branch->GetLayer() > m_spec.layer))
		throw InvalidArg("Choose either a page or a branch at or above the drawing layer.");
	const auto& tree = m_source->tree;
	auto node = ParseSearchCondition(condition);
	auto filter = m_filter;
	const auto excluded_positions = ExcludedPositions(excluded, m_spec.layer);
	std::vector<Bpos> result;
	// 固定層と描画層が同じなら走査対象はその行自身。下位のRangeは作らない。
	if (branch && branch->GetLayer() == m_spec.layer)
	{
		filter.Init(tree, *branch);
		node.Init(tree, *branch);
		if (filter.Evaluate(tree, *branch).i08() && node.Evaluate(tree, *branch).i08() &&
			!std::binary_search(excluded_positions.begin(), excluded_positions.end(), *branch))
			result.push_back(*branch);
		return result;
	}
	auto range = tree.GetRange(m_spec.layer);
	if (page && m_spec.page_layer >= 0)
		range.Assign(m_spec.page_layer, PagePosition(*page), m_spec.layer);
	// 関連選択では対象の枝から走査を開始し、他イベントの行を列挙しない。
	if (branch)
		range.Assign(branch->GetLayer(), *branch, m_spec.layer);
	try
	{
		auto it = range.begin();
		filter.Init(it);
		node.Init(it);
		for (; it != range.end(); ++it)
		{
			const auto& trav = *it;
			if (!filter.Evaluate(trav).i08() || !node.Evaluate(trav).i08())
				continue;
			Bpos pos;
			trav.GetBpos(pos);
			if (!std::binary_search(excluded_positions.begin(), excluded_positions.end(), pos))
				result.push_back(std::move(pos));
		}
	}
	catch (const NoElements&)
	{
	}
	if (!m_spec.sort.empty())
	{
		using Key = std::variant<int64_t, double, std::string>;
		std::vector<Node> nodes;
		for (const auto& expression : m_spec.sort)
		{
			auto n = Parse(tree, ExpandVariables(expression, m_spec.variables));
			if (DFieldInfo::IsInt(n.GetType()))
				n = eval::cast<FieldType::I64>(n);
			else if (DFieldInfo::IsFlt(n.GetType()))
				n = eval::cast<FieldType::F64>(n);
			else if (n.GetType() != FieldType::Str)
				throw InvalidArg("Sort keys must be numbers or strings.");
			nodes.push_back(std::move(n));
		}
		// 行ごとのキー配列とBposの複製を避け、キーは連続領域に一度だけ確保する。
		// 並べ替えるのは行番号だけで、文字列キーも比較中に移動・複製しない。
		std::vector<Key> keys;
		if (result.size() > keys.max_size() / nodes.size())
			throw InvalidArg("Too many sort keys.");
		keys.reserve(result.size() * nodes.size());
		// 階層式のInitは内部Traverserを確保する。outerが参照するBposの寿命を固定し、
		// 行ごとにはその値だけを更新することで集約式にも同じ作業領域を使う。
		Bpos position;
		if (!result.empty())
		{
			position = result.front();
			for (auto& n : nodes)
				n.Init(tree, position);
		}
		for (const auto& p : result)
		{
			position = p;
			for (auto& n : nodes)
			{
				if (n.GetType() == FieldType::Str)
					keys.emplace_back(n.Evaluate(tree, position).str());
				else if (DFieldInfo::IsInt(n.GetType()))
					keys.emplace_back(n.Evaluate(tree, position).i64());
				else if (DFieldInfo::IsFlt(n.GetType()))
				{
					double key = n.Evaluate(tree, position).f64();
					if (!std::isfinite(key))
						throw InvalidArg("Sort keys must be finite.");
					keys.emplace_back(key);
				}
				else
					throw InvalidArg("Sort keys must be numbers or strings.");
			}
		}
		std::vector<size_t> order(result.size());
		std::iota(order.begin(), order.end(), size_t(0));
		std::stable_sort(order.begin(), order.end(),
			[&](size_t a, size_t b)
			{
				if (m_spec.descending)
					std::swap(a, b);
				const auto left = keys.begin() + a * nodes.size();
				const auto right = keys.begin() + b * nodes.size();
				return std::lexicographical_compare(left, left + nodes.size(), right, right + nodes.size());
			});
		// permutationをその場で適用し、Bpos配列をもう一つ確保しない。
		for (size_t start = 0; start < order.size(); ++start)
		{
			if (order[start] == start)
				continue;
			auto saved = std::move(result[start]);
			auto current = start;
			while (order[current] != start)
			{
				const auto next = order[current];
				result[current] = std::move(result[next]);
				order[current] = current;
				current = next;
			}
			result[current] = std::move(saved);
			order[current] = current;
		}
	}
	return result;
}

QString RenderPlan::Information(const Bpos& position) const
{
	QStringList lines;
	QString formatted = m_spec.information_format;
	for (size_t i = 0; i < m_information.size(); ++i)
	{
		auto n = m_information[i];
		n.Init(m_source->tree, position);
		auto value = QString::fromStdString(std::format("{}", n.Evaluate(m_source->tree, position)));
		lines.append(QString::fromStdString(m_spec.information[i]) + " = " + value);
		formatted.replace("{" + QString::number(i) + "}", value);
	}
	return m_spec.information_format.isEmpty() ? lines.join('\n') : formatted;
}

} // namespace adapt::ive
