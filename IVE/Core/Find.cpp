#include <IVE/Core/RenderPipeline.h>
#include <OpenADAPT/Parser.h>
#include <algorithm>
#include <ranges>

namespace adapt::ive
{
namespace
{
// 後退時は先頭の一つ前を表すイテレータがない。移動できなかったときの固定層（-1）で終了を判定する。
bool Step(auto& it, bool backward)
{
	return (backward ? it.Decr() : it.Incr()) >= 0;
}

bool StartSearch(auto& it, const std::optional<Bpos>& after, LayerType layer, LayerType advance_layer, bool backward)
{
	if (it.IsEnd())
		return false;
	if (!after)
	{
		if (!backward)
			return true;
		// endからの後退なら、末尾に子を持たない親が並んでいても最後の描画行へ移動できる。
		it.MoveToEnd();
		return Step(it, true);
	}
	if (!it.AssignPartially(*after, layer))
		return false;
	if (advance_layer < 0 || advance_layer >= layer)
		return Step(it, backward);
	// 指定した枝の残りは読み飛ばす。逆方向なら直前の枝の最後の子から探す。
	for (int l = advance_layer; l >= 0; --l)
		if (backward ? it.MoveBackward(LayerType(l)) : it.MoveForward(LayerType(l)))
			return true;
	return false;
}

// ソート済みの場合は同順位の並びも含めて描画順を逆にする。比較条件はRowsと共通にする。
void SearchSorted(const std::vector<Bpos>& rows, const std::optional<Bpos>& after, bool backward, auto accept)
{
	auto search = [&](const auto& ordered)
	{
		auto it = after ? std::ranges::find(ordered, *after) : ordered.end();
		it = it == ordered.end() ? ordered.begin() : std::next(it);
		for (; it != ordered.end(); ++it)
			if (accept(*it))
				break;
	};
	if (backward)
		search(std::views::reverse(rows));
	else
		search(rows);
}
} // namespace

std::vector<Bpos> RenderPlan::FindRows(const DataSource& input, const std::string& condition, const QSet<QString>& excluded,
	FindMode mode, const std::optional<Bpos>& after, LayerType advance_layer) const
{
	const bool first = mode != FindMode::All;
	const bool backward = mode == FindMode::Previous;
	if (&input == m_source.get())
	{
		if (!first)
			return Rows({}, excluded, condition);
		const auto row = FindNext(condition, excluded, after, advance_layer, backward);
		return row ? std::vector<Bpos>{ *row } : std::vector<Bpos>{};
	}
	auto expression = Parse(input.tree, ExpandVariables(condition, m_spec.variables));
	if (!DFieldInfo::IsInt(expression.GetType()) && !DFieldInfo::IsFlt(expression.GetType()))
		throw InvalidArg("Search requires a numeric condition.");
	auto predicate = expression != 0;
	std::vector<Bpos> matches;
	const auto excluded_positions = ExcludedPositions(excluded, m_spec.layer);
	Bpos original_position;
	bool predicate_initialized = false;
	auto accept = [&](const Bpos& row)
	{
		if (std::binary_search(excluded_positions.begin(), excluded_positions.end(), row))
			return false;
		if (first && after && advance_layer >= 0)
		{
			bool same = true;
			for (LayerType layer = 0; layer <= std::min(advance_layer, m_spec.layer); ++layer)
				same &= row[layer] == (*after)[layer];
			if (same)
				return false;
		}
		// 一致判定だけに使う元位置は借用し、各行・各Extract段の一時配列を作らない。
		bool matched = false;
		m_source->VisitPositionsIn(input, row, [&](const Bpos& original)
			{
				// 集約された親に対し、失われた子の行を推測して検索しない。
				if (predicate.GetLayer() > original.GetLayer())
					throw InvalidArg("Search expression is below the corresponding input row. Use an aggregate expression at that row's layer.");
				// outerが保持する位置のアドレスを一定にし、階層式のTraverserも再利用する。
				original_position = original;
				if (!predicate_initialized)
				{
					predicate.Init(input.tree, original_position);
					predicate_initialized = true;
				}
				if (predicate.Evaluate(input.tree, original_position).i08())
				{
					matches.push_back(row);
					matched = true;
					return false;
				}
				return true;
			});
		return matched;
	};
	// 検索結果は描画側の位置で返す。元入力の番号をページ移動やPickへ直接流用しない。
	if (!m_spec.sort.empty())
	{
		SearchSorted(Rows(), first ? after : std::nullopt, backward, [&](const Bpos& row)
			{
				return accept(row) && first;
			});
	}
	else
	{
		auto range = m_source->tree.GetRange(m_spec.layer);
		auto it = range.begin();
		if (StartSearch(it, first ? after : std::nullopt, m_spec.layer, advance_layer, backward))
		{
			auto filter = m_filter;
			filter.Init(it);
			Bpos row;
			do
			{
				if (!filter.Evaluate(*it).i08())
					continue;
				it.GetBpos(row);
				if (accept(row) && first)
					break;
			} while (Step(it, backward));
		}
	}
	return matches;
}

RenderPlan::Node RenderPlan::ParseSearchCondition(const std::string& condition) const
{
	// 全件検索と逐次検索で、式の展開・階層制約・真偽値への変換を揃える。
	auto node = Parse(m_source->tree, ExpandVariables(condition, m_spec.variables));
	if (node.GetLayer() > m_spec.layer || (!DFieldInfo::IsInt(node.GetType()) && !DFieldInfo::IsFlt(node.GetType())))
		throw InvalidArg("Search requires a numeric condition at or above the drawing layer.");
	return node != 0;
}

std::optional<Bpos> RenderPlan::FindNext(const std::string& condition, const QSet<QString>& excluded,
	const std::optional<Bpos>& after, LayerType advance_layer, bool backward) const
{
	auto same_branch = [&](const Bpos& position)
	{
		if (!after || advance_layer < 0)
			return false;
		for (LayerType layer = 0; layer <= std::min(advance_layer, m_spec.layer); ++layer)
			if (position[layer] != (*after)[layer])
				return false;
		return true;
	};
	const auto& tree = m_source->tree;
	auto node = ParseSearchCondition(condition);
	const auto excluded_positions = ExcludedPositions(excluded, m_spec.layer);
	// 明示されたソート順だけはRowsの比較規則を使う。通常のFindNextで全件配列を作らない。
	if (!m_spec.sort.empty())
	{
		Bpos position;
		bool initialized = false;
		bool matched = false;
		SearchSorted(Rows(), after, backward, [&](const Bpos& row)
			{
				if (same_branch(row) || std::binary_search(excluded_positions.begin(), excluded_positions.end(), row))
					return false;
				position = row;
				if (!initialized)
				{
					node.Init(tree, position);
					initialized = true;
				}
				matched = node.Evaluate(tree, position).i08();
				return matched;
			});
		return matched ? std::optional<Bpos>(position) : std::nullopt;
	}
	auto filter = m_filter;
	auto range = tree.GetRange(m_spec.layer);
	try
	{
		auto it = range.begin();
		if (!StartSearch(it, after, m_spec.layer, advance_layer, backward))
			return {};
		filter.Init(it);
		node.Init(it);
		Bpos position;
		do
		{
			it.GetBpos(position);
			if (same_branch(position) || std::binary_search(excluded_positions.begin(), excluded_positions.end(), position))
				continue;
			if (filter.Evaluate(*it).i08() && node.Evaluate(*it).i08())
				return position;
		} while (Step(it, backward));
	}
	catch (const NoElements&)
	{
	}
	return {};
}

} // namespace adapt::ive
