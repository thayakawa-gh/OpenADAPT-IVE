#ifndef ADAPT_RENDERER_PAGEDACTOR_H
#define ADAPT_RENDERER_PAGEDACTOR_H

#include <deque>
#include <memory>
#include <optional>
#include <OpenADAPT/ADAPT.h>
#include <Renderer/Actor/Actor.h>
#include <Renderer/Core/RenderKeywords.h>

namespace adapt
{

namespace renderer
{

class AbstractPagedActor
{
public:

	AbstractPagedActor() {}
	virtual ~AbstractPagedActor() {};

	// Implementations must keep the actor and its VTK prop alive and stable while
	// registered with a Renderer. Page operations update data in place.
	virtual const AbstractActor* GetActor() const = 0;
	virtual AbstractActor* GetActor() = 0;

	virtual size_t GetNumOfPages() const = 0;
	virtual size_t GetCurrentPage() const = 0;
	virtual LayerType GetPageLayer() const = 0;
	virtual LayerType GetBottomLayer() const = 0;
	virtual const Bpos& GetBpos(size_t index) const = 0;
	virtual const Bpos& GetCurrentBpos() const = 0;
	virtual size_t FindIndex(const Bpos& bpos) const = 0;

	virtual void ShowPage(size_t index) = 0;
	virtual void ShowNextPage() = 0;
	virtual void ShowPrevPage() = 0;

	virtual void Update() = 0;

	//virtual AbstractPagedActor* Clone() const = 0;

};

namespace detail
{

template <class Actor, class InitFunc, any_container Container, class Args, class Indices>
class PagedActor_impl;
template <class Actor, class InitFunc, any_container Container, class ...Args, size_t ...Indices>
class PagedActor_impl<Actor, InitFunc, Container, TypeList<Args...>, std::index_sequence<Indices...>> : public AbstractPagedActor
{
public:

	template <class InitFunc_, class ...Args_>
	PagedActor_impl(InitFunc_&& initfunc, const Container& container, LayerType page_layer, Args_&& ...args)
		: PagedActor_impl(std::nullopt, std::forward<InitFunc_>(initfunc), container, page_layer,
			std::forward<Args_>(args)...)
	{
	}
	template <class InitFunc_, class ...Args_>
	PagedActor_impl(std::optional<Bpos> initial_page, InitFunc_&& initfunc, const Container& container,
		LayerType page_layer, Args_&& ...args)
		: m_init(std::forward<InitFunc_>(initfunc)), m_container(&container), m_page_layer(page_layer),
		m_args(std::forward<Args_>(args)...), m_current_actor(new Actor()), m_current_page(std::numeric_limits<size_t>::max())
	{
		m_init(m_current_actor.get());
		Update(initial_page);
	}
	virtual ~PagedActor_impl() override = default;
	PagedActor_impl(const PagedActor_impl&) = delete;
	PagedActor_impl& operator=(const PagedActor_impl&) = delete;
	PagedActor_impl(PagedActor_impl&&) = default;
	PagedActor_impl& operator=(PagedActor_impl&&) = default;

	// The actor (and its VTK prop) stays stable across page changes.
	virtual AbstractActor* GetActor() override { return m_current_actor.get(); }
	virtual const AbstractActor* GetActor() const override { return m_current_actor.get(); }

	virtual size_t GetNumOfPages() const override { return m_bpos_list.size(); }
	virtual size_t GetCurrentPage() const override { return m_current_page; }
	virtual LayerType GetPageLayer() const override { return m_page_layer; }
	virtual LayerType GetBottomLayer() const override
	{
		auto get_layer = [](const auto& arg) -> LayerType
		{
			if constexpr (render_arg<decltype(arg)>) return arg.GetLayer();
			else return -1_layer;
		};
		LayerType bottomlayer = std::max({ (LayerType)-1_layer, get_layer(std::get<Indices>(m_args))...});
		return bottomlayer;
	}
	virtual const Bpos& GetBpos(size_t index) const override { return m_bpos_list.at(index); }
	virtual const Bpos& GetCurrentBpos() const override { return GetBpos(m_current_page); }
	virtual size_t FindIndex(const Bpos& bpos) const override
	{
		// 旧ADAPTの設計では引数のbposはm_page_layerとは異なる層のbposを許容していたのだが、
		// 今回それが必要なのかどうか分からないので、一旦m_page_layerと同じ層のbposしか許容しないことにする。
		assert(bpos.GetLayer() == m_page_layer);
		auto it = std::lower_bound(m_bpos_list.begin(), m_bpos_list.end(), bpos);
		if (it == m_bpos_list.end() || *it != bpos) throw InvalidArg("bpos not found");
		return it - m_bpos_list.begin();
	}

	virtual void ShowPage(size_t index) override
	{
		if (index >= this->m_bpos_list.size()) throw NoElements();
		if (!m_current_actor || !m_container) throw NotInitialized("PagedActor is not initialized");
		const Bpos& bpos = m_bpos_list[index];
		m_current_actor->SetData(m_container->GetRange(m_page_layer, bpos, std::max(m_page_layer, GetBottomLayer())),
			std::get<Indices>(m_args)...);
		m_current_page = index;
	}
	virtual void ShowNextPage() override
	{
		assert(this->m_current_page + 1 < this->m_bpos_list.size());
		ShowPage(this->m_current_page + 1);
	}
	virtual void ShowPrevPage() override
	{
		assert(this->m_current_page - 1 < this->m_bpos_list.size());
		ShowPage(this->m_current_page - 1);
	}

	// 外部でContainerの内容が変化した場合に呼び出す。m_bpos_listを更新する。
	virtual void Update() override
	{
		Update(std::nullopt);
	}

private:
	// 指定ページから開始する場合、先頭ページの形状を一時的に構築しない。
	void Update(const std::optional<Bpos>& initial_page)
	{
		if (m_container->GetSize(m_page_layer) == 0)
		{
			m_bpos_list.clear();
			m_current_actor->RemoveAllObjects();
			m_current_page = std::numeric_limits<size_t>::max();
			return;
		}
		auto range = m_container->GetRange(m_page_layer);
		m_bpos_list.reserve(m_container->GetSize(m_page_layer));
		size_t bi = 0;
		LayerType bottomlayer = GetBottomLayer();
		for (const auto& t : range)
		{
			if (bottomlayer > m_page_layer && t.GetSize(m_page_layer, bottomlayer) == 0) continue;
			if (bi == m_bpos_list.size())
			{
				m_bpos_list.emplace_back();
				Bpos& bpos = m_bpos_list.back();
				t.GetBpos(bpos);
			}
			else t.GetBpos(m_bpos_list[bi]);
			++bi;
		}

		m_bpos_list.resize(bi);
		if (m_bpos_list.empty())
		{
			m_current_actor->RemoveAllObjects();
			m_current_page = std::numeric_limits<size_t>::max();
		}
		else
		{
			size_t c = m_current_page;
			if (m_current_page == std::numeric_limits<size_t>::max()) c = 0;
			else if (c >= m_bpos_list.size()) c = m_bpos_list.size() - 1;
			if (initial_page) c = FindIndex(*initial_page);
			ShowPage(c);
		}
	}

private:

	InitFunc m_init;
	const Container* m_container;
	LayerType m_page_layer;
	std::tuple<Args...> m_args;
	std::vector<Bpos> m_bpos_list;
	std::unique_ptr<Actor> m_current_actor;
	size_t m_current_page;
};

}

template <class Actor, class InitFunc, any_container Container, class ...Args>
using PagedActor = detail::PagedActor_impl<Actor, InitFunc, Container, TypeList<Args...>, std::make_index_sequence<sizeof...(Args)>>;

template <class Actor, class InitFunc, any_container Container, class ...Args>
PagedActor<Actor, std::decay_t<InitFunc>, Container, std::decay_t<Args>...>*
MakePagedActor(InitFunc&& initfunc, const Container& container, LayerType page_layer, Args&& ...args)
{
	return new PagedActor<Actor, std::decay_t<InitFunc>, Container, std::decay_t<Args>...>(std::forward<InitFunc>(initfunc), container, page_layer, std::forward<Args>(args)...);
}
template <class Actor, any_container Container, class ...Args>
auto MakePagedActor(const Container& container, LayerType page_layer, Args&& ...args)
{
	return MakePagedActor<Actor>([](Actor*) {}, container, page_layer, std::forward<Args>(args)...);
}

template <class Actor, class InitFunc, any_container Container, class ...Args>
auto MakePagedActorAt(const Bpos& initial_page, InitFunc&& initfunc, const Container& container,
	LayerType page_layer, Args&& ...args)
{
	return new PagedActor<Actor, std::decay_t<InitFunc>, Container, std::decay_t<Args>...>(
		std::optional<Bpos>(initial_page), std::forward<InitFunc>(initfunc), container, page_layer,
		std::forward<Args>(args)...);
}

}

}

#endif
