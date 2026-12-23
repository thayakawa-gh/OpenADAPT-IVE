#ifndef ADAPT_RENDERER_DELAUNAY2D_H
#define ADAPT_RENDERER_DELAUNAY2D_H

#include <Renderer/Actor/Polygon.h>
#include <Renderer/Core/RenderKeywords.h>

#include <vtkDelaunay2D.h>
#include <vtkNew.h>
#include <vtkPointData.h>

namespace adapt
{

namespace renderer
{

// 指定した点群をvtkDelaunay2Dで三角形分割した面として描画する。Glyph3Dのような共通source形状の
// インスタンス化ではなく、Lineと同様にPolygonが保持するm_points/m_poly_data/m_colors_rgbへ
// 直接書き込む。
class Delaunay2D : public Polygon
{
public:
	Delaunay2D();
	virtual ~Delaunay2D();
	Delaunay2D(Delaunay2D&& v);
	Delaunay2D& operator=(Delaunay2D&& v);

	template <traversal_range Range, position_arg PosArg, color_arg ColorArg, keyword_arg... Options>
	void SetData(const Range& range, PosArg&& pos, ColorArg&& color, Options&&... options)
	{
		ProcessData_rec(*this, range, std::tuple<>{}, std::make_tuple(options...), std::forward<PosArg>(pos),
		                std::forward<ColorArg>(color));
	}
	template <any_container Container, position_arg PosArg, color_arg ColorArg, keyword_arg... Options>
	void SetData(const Container& c, PosArg&& pos, ColorArg&& color, Options&&... options)
	{
		LayerType layer = -1_layer;
		layer = std::max(layer, pos.GetLayer());
		layer = std::max(layer, color.GetLayer());
		SetData(c.GetRange(layer), std::forward<PosArg>(pos), std::forward<ColorArg>(color),
		        std::forward<Options>(options)...);
	}

	// Picking identifies the nearest input vertex in the hit triangle. Its highlight
	// is a point marker. Removing input rows requires rebuilding the triangulation.
	virtual void RemoveAllObjects() override;
	vtkIdType PickObjectId(vtkIdType cell, const double* world) const override;
	std::array<float, 3> GetCenter(size_t id) const override;
	AbstractActor* GetSingleObject(vtkIdType id) const override;
	vtkSmartPointer<vtkPolyData> GetSelectionGeometry(const std::vector<vtkIdType>& ids) const override;

protected:
	virtual void Create() override
	{
		// InitMapperはScalarModeをUsePointData・ScalarVisibilityOnへ無条件に戻してしまうため、
		// ScalarVisibilityOffにする分岐は必ずInitMapperの後に置く(Tube::Createと同じ理由)。
		m_delaunay_2d->SetInputData(m_poly_data);
		InitMapper(m_delaunay_2d->GetOutputPort());
		if (m_use_various_colors)
		{
			m_poly_data->GetPointData()->SetScalars(m_colors_rgb);
			m_poly_data_mapper->SetScalarModeToUsePointData();
			m_poly_data_mapper->ScalarVisibilityOn();
		}
		else
		{
			m_poly_data_mapper->ScalarVisibilityOff();
		}
	}

private:
	template <class Self, traversal_range Range, any_tuple F, any_tuple Options>
	friend void detail::ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options);

	template <traversal_range Range, class... F, keyword_arg... Options>
	void SetData_impl(const Range& range, std::tuple<F...> f, std::tuple<Options...> options)
	{
		auto&& posfunc = std::get<0>(f);
		auto&& colorfunc = std::get<1>(f);

		constexpr bool has_color = !std::same_as<std::decay_t<decltype(colorfunc)>, std::nullptr_t>;
		m_use_various_colors = has_color;

		m_points->Reset();
		if constexpr (has_color)
		{
			m_colors_rgb->Reset();
			m_colors_rgb->SetNumberOfComponents(3);
		}

		for (const auto& trav : range)
		{
			auto [x, y, z] = posfunc(trav);
			m_points->InsertNextPoint(x, y, z);
			if constexpr (has_color)
			{
				auto [r, g, b] = colorfunc(trav);
				unsigned char t[3] = {(unsigned char)r, (unsigned char)g, (unsigned char)b};
				m_colors_rgb->InsertNextTypedTuple(t);
			}
		}

		Create();
		this->Modified();
	}

	bool m_use_various_colors = false;
	vtkNew<vtkDelaunay2D> m_delaunay_2d;
};

} // namespace renderer
} // namespace adapt

#endif
