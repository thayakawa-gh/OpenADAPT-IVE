#ifndef ADAPT_RENDERER_LABEL2D_H
#define ADAPT_RENDERER_LABEL2D_H

#include <Renderer/Actor/Actor2D.h>
#include <Renderer/Core/RenderKeywords.h>

#include <vtkIntArray.h>
#include <vtkLabelPlacementMapper.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPointSetToLabelHierarchy.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkStringArray.h>
#include <vtkTextProperty.h>

namespace adapt
{

namespace renderer
{

// 指定した位置にラベル文字列を配置する。文字列は text(format, values...) で{}形式
//(std::format)のフォーマット文字列と埋め込む値(ノード/プレースホルダ、個数は自由)を指定する。
// 優先度(priority)はvtkPointSetToLabelHierarchyが重なったラベルの取捨選択に使う値で、
// 常に1点ごとの配列として渡す(uniform/per-instanceの区別はしない)。
class Label2D : public Actor2D
{
public:
	Label2D();
	virtual ~Label2D();
	Label2D(Label2D&& v);
	Label2D& operator=(Label2D&& v);

	virtual void Modified() override;
	std::array<float, 3> GetCenter(std::size_t id) const override;

	// vtkPointSetToLabelHierarchy
	void SetTargetLabelCount(int i)
	{
		m_hierarchy->SetTargetLabelCount(i);
	}
	void SetMaximumDepth(int d)
	{
		m_hierarchy->SetMaximumDepth(d);
	}

	// vtkTextProperty
	void SetColor(float r, float g, float b)
	{
		m_hierarchy->GetTextProperty()->SetColor(r, g, b);
	}
	void SetOpacity(float o)
	{
		m_hierarchy->GetTextProperty()->SetOpacity(o);
	}
	void SetFrameColor(float r, float g, float b)
	{
		m_hierarchy->GetTextProperty()->SetFrameColor(r, g, b);
	}
	void SetFrame(bool b)
	{
		m_hierarchy->GetTextProperty()->SetFrame(b);
	}
	void SetFrameWidth(int w)
	{
		m_hierarchy->GetTextProperty()->SetFrameWidth(w);
	}
	void SetFontSize(int i)
	{
		m_hierarchy->GetTextProperty()->SetFontSize(i);
	}
	void SetBold(bool b)
	{
		m_hierarchy->GetTextProperty()->SetBold(b);
	}
	void SetItalic(bool b)
	{
		m_hierarchy->GetTextProperty()->SetItalic(b);
	}
	void SetShadow(bool b)
	{
		m_hierarchy->GetTextProperty()->SetShadow(b);
	}
	void SetShadowOffset(int i, int j)
	{
		m_hierarchy->GetTextProperty()->SetShadowOffset(i, j);
	}
	void SetJustification(int i)
	{
		m_hierarchy->GetTextProperty()->SetJustification(i);
	} // 0:left 1:centered 2:right
	void SetVerticalJustification(int i)
	{
		m_hierarchy->GetTextProperty()->SetVerticalJustification(i);
	} // 0:bottom 1:middle 2:top

	// vtkLabelPlacementMapper
	void SetMaximumLabelFraction(float d)
	{
		m_mapper->SetMaximumLabelFraction(d);
	}
	void SetIteratorType(int i)
	{
		m_mapper->SetIteratorType(i);
	} // 0:FULL_SORT 1:QUEUE 2:DEPTH_FIRST 3:FRUSTUM
	void SetDepthBuffer(bool b)
	{
		m_mapper->SetUseDepthBuffer(b);
	}
	void SetPlaceAllLabels(bool b)
	{
		m_mapper->SetPlaceAllLabels(b);
	}
	void SetShape(int i)
	{
		m_mapper->SetShape(i);
	}
	void SetStyle(int i)
	{
		m_mapper->SetStyle(i);
	} // 0:FILLED, 1:OUTLINE
	void SetMargin(float d)
	{
		m_mapper->SetMargin(d);
	}
	void SetBackgroundColor(float r, float g, float b)
	{
		m_hierarchy->GetTextProperty()->SetBackgroundColor(r, g, b);
	}
	void SetBackgroundOpacity(float d)
	{
		m_hierarchy->GetTextProperty()->SetBackgroundOpacity(d);
	}

	template <traversal_range Range, position_arg PosArg, text_arg TextArg, priority_arg PriorityArg,
	          keyword_arg... Options>
	void SetData(const Range& range, PosArg&& pos, TextArg&& text, PriorityArg&& priority, Options&&... options)
	{
		ProcessData_rec(*this, range, std::tuple<>{}, std::make_tuple(options...), std::forward<PosArg>(pos),
		                std::forward<TextArg>(text), std::forward<PriorityArg>(priority));
	}
	template <any_container Container, position_arg PosArg, text_arg TextArg, priority_arg PriorityArg,
	          keyword_arg... Options>
	void SetData(const Container& c, PosArg&& pos, TextArg&& text, PriorityArg&& priority, Options&&... options)
	{
		LayerType layer = -1_layer;
		layer = std::max(layer, pos.GetLayer());
		layer = std::max(layer, text.GetLayer());
		layer = std::max(layer, priority.GetLayer());
		SetData(c.GetRange(layer), std::forward<PosArg>(pos), std::forward<TextArg>(text),
		        std::forward<PriorityArg>(priority), std::forward<Options>(options)...);
	}

	// Actor2Dには(Polygonが持つCellLocatorのような)3Dピッキング機構がまだ無く、ラベル単位の
	// GetSingleObject/RemoveObject/RemoveObjectsには別途2D用の仕組みが要るため未対応とし、
	// 全データを消去するRemoveAllObjectsのみ対応する。
	virtual void RemoveAllObjects() override;

protected:
	virtual void Create() override
	{
		m_poly_data->GetPointData()->AddArray(m_labels);
		m_poly_data->GetPointData()->AddArray(m_priorities);

		m_hierarchy->SetInputData(m_poly_data);
		m_hierarchy->SetLabelArrayName("labels");
		m_hierarchy->SetPriorityArrayName("sizes");

		m_mapper->SetInputConnection(m_hierarchy->GetOutputPort());
		m_actor_2d->SetMapper(m_mapper);
	}

private:
	template <class Self, traversal_range Range, any_tuple F, any_tuple Options>
	friend void detail::ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options);

	template <traversal_range Range, class... F, keyword_arg... Options>
	void SetData_impl(const Range& range, std::tuple<F...> f, std::tuple<Options...> /*options*/)
	{
		auto&& posfunc = std::get<0>(f);
		auto&& textfunc = std::get<1>(f);
		auto&& priorityfunc = std::get<2>(f);

		m_points->Reset();
		m_labels->Reset();
		m_priorities->Reset();
		m_xmin = std::numeric_limits<double>::max();
		m_xmax = std::numeric_limits<double>::lowest();
		m_ymin = std::numeric_limits<double>::max();
		m_ymax = std::numeric_limits<double>::lowest();
		m_zmin = std::numeric_limits<double>::max();
		m_zmax = std::numeric_limits<double>::lowest();

		for (const auto& trav : range)
		{
			auto [x, y, z] = posfunc(trav);
			m_points->InsertNextPoint(x, y, z);
			if (m_xmin > x)
				m_xmin = x;
			if (m_xmax < x)
				m_xmax = x;
			if (m_ymin > y)
				m_ymin = y;
			if (m_ymax < y)
				m_ymax = y;
			if (m_zmin > z)
				m_zmin = z;
			if (m_zmax < z)
				m_zmax = z;

			m_labels->InsertNextValue(textfunc(trav));
			m_priorities->InsertNextValue((int)priorityfunc(trav));
		}

		Create();
		this->Modified();
	}

	vtkNew<vtkPoints> m_points;
	vtkNew<vtkPolyData> m_poly_data;
	vtkNew<vtkStringArray> m_labels;
	vtkNew<vtkIntArray> m_priorities;
	vtkNew<vtkPointSetToLabelHierarchy> m_hierarchy;
	vtkNew<vtkLabelPlacementMapper> m_mapper;
};

} // namespace renderer

} // namespace adapt

#endif
