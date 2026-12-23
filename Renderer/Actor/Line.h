#ifndef ADAPT_RENDERER_LINE_H
#define ADAPT_RENDERER_LINE_H

#include <Renderer/Actor/Polygon.h>
#include <Renderer/Core/RenderKeywords.h>

#include <vtkCellArray.h>
#include <vtkFloatArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkTriangleFilter.h>
#include <vtkTubeFilter.h>

namespace adapt
{

namespace renderer
{

// Glyph3Dと違い、Lineはインスタンス化する共通のsource形状を持たず、線分ごとに2点を直接
// vtkPoints/vtkCellArrayへ書き込む。そのためvtkInstancedPolyDataFilterは使わず、Polygonが
// 保持するm_points/m_poly_data/m_colors_rgbへ直接アクセスする(Polygon側でprotectedに公開)。
class Line : public Polygon
{
public:
	Line();
	virtual ~Line();
	Line(Line&& v);
	Line& operator=(Line&& v);

	template <traversal_range Range, position_arg StartArg, position_arg EndArg, color_arg ColorArg,
	          keyword_arg... Options>
	void SetData(const Range& range, StartArg&& start, EndArg&& end, ColorArg&& color, Options&&... options)
	{
		ProcessData_rec(*this, range, std::tuple<>{}, std::make_tuple(options...), std::forward<StartArg>(start),
		                std::forward<EndArg>(end), std::forward<ColorArg>(color));
	}
	template <any_container Container, position_arg StartArg, position_arg EndArg, color_arg ColorArg,
	          keyword_arg... Options>
	void SetData(const Container& c, StartArg&& start, EndArg&& end, ColorArg&& color, Options&&... options)
	{
		LayerType layer = -1_layer;
		layer = std::max(layer, start.GetLayer());
		layer = std::max(layer, end.GetLayer());
		layer = std::max(layer, color.GetLayer());
		SetData(c.GetRange(layer), std::forward<StartArg>(start), std::forward<EndArg>(end),
		        std::forward<ColorArg>(color), std::forward<Options>(options)...);
	}

	virtual int GetNumOfCells() const override
	{
		return 1;
	}

	// idはm_lines上のセル番号(=線分の挿入順)で、Polygon::LocateAllObjectsが返す
	// オブジェクトIDと一致する(GetNumOfCells()が1のため、cell_id自体がそのままid)。
	virtual AbstractActor* GetSingleObject(vtkIdType id) const override;
	vtkSmartPointer<vtkPolyData> GetSelectionGeometry(const std::vector<vtkIdType>& ids) const override;
	std::array<float, 3> GetCenter(std::size_t id) const override;
	virtual void RemoveObject(vtkIdType id) override;
	virtual void RemoveObjects(const std::vector<vtkIdType>& ids) override;
	virtual void RemoveAllObjects() override;

protected:
	virtual void Create() override
	{
		m_poly_data->SetLines(m_lines);
		UpdateObjectIds();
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
		BuildLocator(m_poly_data);
	}

private:
	template <class Self, traversal_range Range, any_tuple F, any_tuple Options>
	friend void detail::ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options);

	template <traversal_range Range, class... F, keyword_arg... Options>
	void SetData_impl(const Range& range, std::tuple<F...> f, std::tuple<Options...> options)
	{
		auto&& start_func = std::get<0>(f);
		auto&& end_func = std::get<1>(f);
		auto&& color_func = std::get<2>(f);

		constexpr bool has_color = !std::same_as<std::decay_t<decltype(color_func)>, std::nullptr_t>;
		m_use_various_colors = has_color;

		m_points->Reset();
		m_lines->Reset();
		if constexpr (has_color)
		{
			m_colors_rgb->Reset();
			m_colors_rgb->SetNumberOfComponents(3);
		}

		for (const auto& trav : range)
		{
			auto [x1, y1, z1] = start_func(trav);
			auto [x2, y2, z2] = end_func(trav);
			vtkIdType id1 = m_points->InsertNextPoint(x1, y1, z1);
			vtkIdType id2 = m_points->InsertNextPoint(x2, y2, z2);
			m_lines->InsertNextCell(2);
			m_lines->InsertCellPoint(id1);
			m_lines->InsertCellPoint(id2);
			if constexpr (has_color)
			{
				auto [r, g, b] = color_func(trav);
				unsigned char t[3] = {(unsigned char)r, (unsigned char)g, (unsigned char)b};
				m_colors_rgb->InsertNextTypedTuple(t);
				m_colors_rgb->InsertNextTypedTuple(t);
			}
		}

		Create();
		this->Modified();
	}

protected:
	// 入力線分に元の行番号を付ける。Tube/三角形化の各フィルタがこの値を伝播する。
	void UpdateObjectIds();
	// Tubeがvtkpolyデータの再構築(Create())やSetData_implと同等の処理を自前で行う際に
	// 直接読み書きできるよう、Lineの内部状態をここだけprotectedにしている。
	bool m_use_various_colors = false;
	vtkNew<vtkCellArray> m_lines;
};

// Lineの2点をvtkTubeFilterに通し、半径を持つ3D管状メッシュとして描画する。
// 色は(半径をvtkTubeFilterの可変半径入力として使うため)m_poly_dataの"アクティブなScalars"ではなく、
//"colors"という名前を付けた別のPointDataフィールド配列として持たせ、マッパー側で明示的に選択する。
class Tube : public Line
{
public:
	Tube();
	virtual ~Tube();
	Tube(Tube&& v);
	Tube& operator=(Tube&& v);

	template <traversal_range Range, position_arg StartArg, position_arg EndArg, radius_arg RadiusArg,
	          color_arg ColorArg, keyword_arg... Options>
	void SetData(const Range& range, StartArg&& start, EndArg&& end, RadiusArg&& radius, ColorArg&& color,
	             Options&&... options)
	{
		ProcessData_rec(*this, range, std::tuple<>{}, std::make_tuple(options...), std::forward<StartArg>(start),
		                std::forward<EndArg>(end), std::forward<RadiusArg>(radius), std::forward<ColorArg>(color));
	}
	template <any_container Container, position_arg StartArg, position_arg EndArg, radius_arg RadiusArg,
	          color_arg ColorArg, keyword_arg... Options>
	void SetData(const Container& c, StartArg&& start, EndArg&& end, RadiusArg&& radius, ColorArg&& color,
	             Options&&... options)
	{
		LayerType layer = -1_layer;
		layer = std::max(layer, start.GetLayer());
		layer = std::max(layer, end.GetLayer());
		layer = std::max(layer, radius.GetLayer());
		layer = std::max(layer, color.GetLayer());
		SetData(c.GetRange(layer), std::forward<StartArg>(start), std::forward<EndArg>(end),
		        std::forward<RadiusArg>(radius), std::forward<ColorArg>(color), std::forward<Options>(options)...);
	}

	void EnableVariousRadii(bool b);
	void SetUniformRadius(float r);
	void SetNumberOfSides(int sides);

	virtual int GetNumOfCells() const override
	{
		return m_tube_filter->GetNumberOfSides() + 2 * m_tube_filter->GetCapping();
	}

	// 半径(m_radii)もLineのm_points/m_lines/m_colors_rgbと同様に1線分あたり2要素持つため、
	// Line::RemoveObjects/RemoveAllObjectsをそのまま使わずオーバーライドして同期させる。
	// RemoveObjectはLineのものが内部でRemoveObjectsを(仮想関数として)呼ぶため、
	// Tube側で改めて用意する必要はない。
	virtual AbstractActor* GetSingleObject(vtkIdType id) const override;
	vtkSmartPointer<vtkPolyData> GetSelectionGeometry(const std::vector<vtkIdType>& ids) const override;
	virtual void RemoveObjects(const std::vector<vtkIdType>& ids) override;
	virtual void RemoveAllObjects() override;

protected:
	virtual void Create() override
	{
		m_poly_data->SetLines(m_lines);
		UpdateObjectIds();
		if (m_use_various_radii)
		{
			m_poly_data->GetPointData()->SetScalars(m_radii);
		}
		m_tube_filter->SetInputData(m_poly_data);
		// 通常描画はStripsのまま渡す。輪郭用のPolysへの変換は選択側だけで行う。
		// InitMapperはScalarModeをUsePointData(=アクティブなScalars、ここでは半径)に戻してしまうため、
		// 色を名前付きフィールド配列として選択する設定は必ずこの後に行う。
		InitMapper(m_tube_filter->GetOutputPort());
		if (m_use_various_colors)
		{
			m_poly_data->GetPointData()->AddArray(m_colors_rgb);
			m_poly_data_mapper->SetScalarModeToUsePointFieldData();
			m_poly_data_mapper->SelectColorArray("colors");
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
		auto&& start_func = std::get<0>(f);
		auto&& end_func = std::get<1>(f);
		auto&& radius_func = std::get<2>(f);
		auto&& color_func = std::get<3>(f);

		constexpr bool has_color = !std::same_as<std::decay_t<decltype(color_func)>, std::nullptr_t>;
		constexpr bool has_radius = !std::same_as<std::decay_t<decltype(radius_func)>, std::nullptr_t>;
		if constexpr (has_radius)
			EnableVariousRadii(true);
		m_use_various_colors = has_color;

		m_points->Reset();
		m_lines->Reset();
		if constexpr (has_radius)
			m_radii->Reset();
		if constexpr (has_color)
		{
			m_colors_rgb->Reset();
			m_colors_rgb->SetNumberOfComponents(3);
		}

		for (const auto& trav : range)
		{
			auto [x1, y1, z1] = start_func(trav);
			auto [x2, y2, z2] = end_func(trav);
			vtkIdType id1 = m_points->InsertNextPoint(x1, y1, z1);
			vtkIdType id2 = m_points->InsertNextPoint(x2, y2, z2);
			m_lines->InsertNextCell(2);
			m_lines->InsertCellPoint(id1);
			m_lines->InsertCellPoint(id2);
			if constexpr (has_radius)
			{
				float rad = radius_func(trav);
				m_radii->InsertNextValue(rad);
				m_radii->InsertNextValue(rad);
			}
			if constexpr (has_color)
			{
				auto [r, g, b] = color_func(trav);
				unsigned char t[3] = {(unsigned char)r, (unsigned char)g, (unsigned char)b};
				m_colors_rgb->InsertNextTypedTuple(t);
				m_colors_rgb->InsertNextTypedTuple(t);
			}
		}

		Create();
		this->Modified();
	}

	bool m_use_various_radii = false;
	vtkNew<vtkTubeFilter> m_tube_filter;
	vtkNew<vtkFloatArray> m_radii;
};

} // namespace renderer
} // namespace adapt

#endif
