#include <IVE/Core/RenderPipeline.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>

namespace adapt::ive
{

std::vector<Bpos> ExcludedPositions(const QSet<QString>& excluded, LayerType layer)
{
	std::vector<Bpos> positions;
	positions.reserve(size_t(excluded.size()));
	for (const auto& key : excluded)
	{
		const auto indices = QJsonDocument::fromJson(key.toUtf8()).array();
		if (indices.size() != layer + 1)
			continue;
		Bpos position(layer);
		for (int depth = 0; depth <= layer; ++depth)
			position[depth] = static_cast<BindexType>(indices[depth].toInteger());
		positions.push_back(std::move(position));
	}
	// 検索は標準の二分探索を使う。除外行ごとのノード確保を伴う連想コンテナは不要。
	std::sort(positions.begin(), positions.end());
	positions.erase(std::unique(positions.begin(), positions.end()), positions.end());
	return positions;
}

void RenderPlan::BuildIndex()
{
	m_extracted_counts.assign(size_t(m_spec.layer) + 1, 0);
	m_page_entries.clear();
	const auto& tree = m_source->tree;
	// -1層が偽でもFilterに固定層を移動させない。Buildと同じく全体を空にする。
	if (m_filter.GetLayer() == -1)
	{
		auto filter = m_filter;
		if (!filter(tree).i08())
		{
			UpdateIndex({});
			return;
		}
	}
	// 条件が最下層に依存しない場合は、親の子要素数を使う。数千万行のBpos配列は作らない。
	const bool bulk = m_filter.GetLayer() < m_spec.layer;
	const auto scan_layer = static_cast<LayerType>(m_spec.layer - (bulk ? 1 : 0));
	if (scan_layer < 0)
	{
		m_extracted_counts[0] = tree.GetSize();
		UpdateIndex({});
		return;
	}
	Bpos previous, position;
	bool have_previous = false;
	auto range = tree.GetRange(scan_layer) | Filter(m_filter);
	try
	{
		for (const auto& trav : range)
		{
			const size_t count = bulk ? trav.GetSize(scan_layer, m_spec.layer) : 1;
			if (!count)
				continue;
			trav.GetBpos(position);
			LayerType first = 0;
			if (have_previous)
				while (first <= scan_layer && previous[first] == position[first])
					++first;
			for (LayerType layer = first; layer < m_spec.layer; ++layer)
				++m_extracted_counts[size_t(layer)];
			m_extracted_counts.back() += count;
			if (m_spec.page_layer >= 0)
			{
				if (m_page_entries.empty() || first <= m_spec.page_layer)
				{
					Bpos page(m_spec.page_layer);
					page.Assign(position);
					m_page_entries.push_back({ std::move(page), 0 });
				}
				m_page_entries.back().size += count;
			}
			// 深いTreeでも、比較に使う二つのBposの領域を行ごとに確保し直さない。
			std::swap(previous, position);
			have_previous = true;
		}
	}
	catch (const NoElements&)
	{
	}
	UpdateIndex({});
}

void RenderPlan::UpdateIndex(const QSet<QString>& excluded)
{
	auto counts = m_extracted_counts;
	std::vector<size_t> page_sizes;
	page_sizes.reserve(m_page_entries.size());
	for (const auto& page : m_page_entries)
		page_sizes.push_back(page.size);
	auto filter = m_filter;
	const auto& tree = m_source->tree;
	for (const auto& position : ExcludedPositions(excluded, m_spec.layer))
	{
		filter.Init(tree, position);
		if (!filter.Evaluate(tree, position).i08())
			continue;
		// 旧ExtractClctのRemoveと同じく、削除した最下層だけを減らし、祖先要素は残す。
		--counts.back();
		if (m_spec.page_layer >= 0)
		{
			Bpos prefix(m_spec.page_layer);
			prefix.Assign(position);
			auto it = std::lower_bound(m_page_entries.begin(), m_page_entries.end(), prefix,
				[](const PageEntry& page, const Bpos& value)
				{
					return page.position < value;
				});
			if (it != m_page_entries.end() && it->position == prefix)
				--page_sizes[size_t(it - m_page_entries.begin())];
		}
	}
	std::vector<size_t> pages;
	pages.reserve(m_page_entries.size());
	for (size_t i = 0; i < page_sizes.size(); ++i)
		if (page_sizes[i])
			pages.push_back(i);
	m_entry_counts = std::move(counts);
	m_pages = std::move(pages);
	m_page_sizes = std::move(page_sizes);
}

size_t RenderPlan::PageRowCount(size_t page) const
{
	if (page >= PageCount())
		throw InvalidArg("Page is outside the data source.");
	if (m_spec.page_layer < 0)
		return m_entry_counts.back();
	if (!m_event_pages)
		return m_page_sizes.at(m_pages.at(page));
	// 複数Actorの共通ページでは、欠測や並び替えを元の枝位置へ対応付ける。
	const auto& position = m_event_pages->at(page);
	if (position.GetLayer() < 0)
		return 0;
	const auto it = std::lower_bound(m_page_entries.begin(), m_page_entries.end(), position,
		[](const PageEntry& entry, const Bpos& value)
		{
			return entry.position < value;
		});
	return it != m_page_entries.end() && it->position == position ?
		m_page_sizes.at(size_t(it - m_page_entries.begin())) : 0;
}

size_t RenderPlan::PageIndex(const Bpos& position) const
{
	if (m_event_pages)
	{
		if (position.GetLayer() < m_spec.page_layer)
			return 0;
		Bpos prefix(m_spec.page_layer);
		prefix.Assign(position);
		auto it = std::ranges::find(*m_event_pages, prefix);
		return it == m_event_pages->end() ? 0 : size_t(it - m_event_pages->begin());
	}
	if (m_pages.empty() || m_spec.page_layer < 0)
		return 0;
	Bpos prefix(m_spec.page_layer);
	prefix.Assign(position);
	const auto it = std::lower_bound(m_pages.begin(), m_pages.end(), prefix,
		[this](size_t page, const Bpos& value)
		{
			return m_page_entries[page].position < value;
		});
	return it == m_pages.end() ? m_pages.size() - 1 : size_t(it - m_pages.begin());
}

} // namespace adapt::ive
