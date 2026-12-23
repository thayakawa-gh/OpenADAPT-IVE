#ifndef ADAPT_RENDERER_GLYPH3D_H
#define ADAPT_RENDERER_GLYPH3D_H

#include <Renderer/Actor/Polygon.h>
#include <vtkGlyph3DMapper.h>
#include <Renderer/Core/RenderKeywords.h>
#include <Renderer/ThirdPartyExt/vtkInstancedPolyDataFilter.h>

#include <vtkAlgorithmOutput.h>
#include <vtkNew.h>
#include <vtkPolyData.h>
#include <vtkPolyDataAlgorithm.h>

class vtkArrowSource;
class vtkCubeSource;
class vtkCylinderSource;
class vtkTransform;
class vtkTransformFilter;
class vtkPlaneSource;
class vtkSphereSource;

namespace adapt
{

namespace renderer
{

// Sourceは実体化する形状(vtkCylinderSource, vtkSphereSource, vtkCubeSource等)。
// デフォルト引数なしのコンストラクタで生成できるvtkPolyDataAlgorithm派生クラスであること。
// SphereやCubeのような専用の派生クラスをいくつも用意するのではなく、テンプレート引数で切り替える設計にしている。
class Glyph3D : public Polygon
{
public:
	Glyph3D()
	{
		// 既定の形状の向きは円柱ならY軸方向が長さ方向。vtkInstancedPolyDataFilterはY軸をDirectionに一致させる規約なので、
		// rotationのDirectionがそのまま形状の向きになる。
		m_filter = vtkNew<vtkInstancedPolyDataFilter>();
	}
	Glyph3D(Glyph3D&& v) noexcept = default;
	~Glyph3D() override = default;

	Glyph3D& operator=(Glyph3D&& v) noexcept = default;

	// Polygon::SetUniformScaleはvtkActorのトランスフォームとして働くため、既にワールド座標を
	// 焼き込み済みのインスタンス群に適用すると各インスタンスの位置ごと原点方向へずれてしまう。
	// Glyph3Dではm_filter側のSetUniformScale(インスタンスごとのローカル変形として働く)に委譲する。
	void SetUniformScale(float s)
	{
		m_filter->SetUniformScale(s);
		if (m_gpu)
			Modified();
	}
	void SetUniformScale(float sx, float sy, float sz)
	{
		m_filter->SetUniformScale(sx, sy, sz);
		if (m_gpu)
			Modified();
	}
	// 同様の理由で、回転もvtkActorのSetOrientationではなくm_filter側のUniform回転設定に委譲する。
	void SetUniformRotation(RotationMode mode, double r1, double r2, double r3);
	void SetObjectOpacities(const std::vector<float>& values) override;
	void EnableGpuInstancing(bool enabled);
	bool GpuInstancingEnabled() const
	{
		return m_gpu;
	}
	void Modified() override;
	void EnableCellLocator(bool enabled) override
	{
		Polygon::EnableCellLocator(enabled && !m_gpu);
	}
	// 色も同様。Create()(InitMapper)で常にScalarVisibilityOn()にしており、m_filterが書き込む
	// 頂点ごとのスカラー配列が優先されるため、Polygon::SetUniformColor(m_actorのプロパティ色)は
	// 効果がない。m_filter側のUniform色設定に委譲する。
	void SetUniformColor(float r, float g, float b)
	{
		m_filter->SetUniformColor((unsigned char)(r * 255), (unsigned char)(g * 255), (unsigned char)(b * 255));
		if (m_gpu)
			Modified();
	}

	// インスタンス単位でのオブジェクト操作。idはm_filter上のインスタンス番号(挿入順)で、
	// Polygon::LocateAllObjects/GetNumOfCellsが返すオブジェクトIDと一致する。
	virtual AbstractActor* GetSingleObject(vtkIdType id) const override;
	vtkSmartPointer<vtkPolyData> GetSelectionGeometry(const std::vector<vtkIdType>& ids) const override;
	std::array<float, 3> GetCenter(std::size_t id) const override;
	virtual vtkIdType PickObjectId(vtkIdType cell, const double* position) const override;
	virtual void RemoveObject(vtkIdType id) override;
	virtual void RemoveObjects(const std::vector<vtkIdType>& ids) override;
	virtual void RemoveAllObjects() override;

protected:
	virtual void Create() override;

	virtual vtkAlgorithm* GetSource() const = 0;
	virtual Glyph3D* CreateEquivalentSource() const = 0;

	// virtual vtkAlgorithmOutput* GetOutputPort() override { return m_filter->GetOutputPort(); }

private:
	template <class Self, traversal_range Range, any_tuple F, any_tuple Options>
	friend void detail::ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options);

	template <traversal_range Range, class... F, keyword_arg... Options>
	void SetData_impl(const Range& range, std::tuple<F...> f, std::tuple<Options...> options)
	{
		auto&& posfunc = std::get<0>(f);
		auto&& scalefunc = std::get<1>(f);
		auto&& rotfunc = std::get<2>(f);
		auto&& colorfunc = std::get<3>(f);

		constexpr bool has_color = !std::same_as<std::decay_t<decltype(colorfunc)>, std::nullptr_t>;
		constexpr bool has_scale = !std::same_as<std::decay_t<decltype(scalefunc)>, std::nullptr_t>;
		constexpr bool has_rotation = !std::same_as<std::decay_t<decltype(rotfunc)>, std::nullptr_t>;

		using Vec3f = vtkInstancedPolyDataFilter::Vec3f;
		using Color4ub = vtkInstancedPolyDataFilter::Color4ub;
		using DirectionRoll = vtkInstancedPolyDataFilter::DirectionRoll;

		RotationMode rmode = GetKeywordArg(rotation_mode, RotationMode::DIRECTION, options);

		std::vector<Vec3f> positions;
		std::vector<Color4ub> colors;
		std::vector<float> scales1;
		std::vector<Vec3f> scales3;
		std::vector<DirectionRoll> rotations_dir;
		std::vector<Vec3f> rotations_euler;

		for (const auto& trav : range)
		{
			if constexpr (has_color)
			{
				auto [r, g, b] = colorfunc(trav);
				colors.push_back(Color4ub{(unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)255});
			}
			if constexpr (has_scale)
			{
				auto scale = scalefunc(trav);
				if constexpr (std::tuple_size_v<std::decay_t<decltype(scale)>> == 1)
				{
					auto [s] = scale;
					scales1.push_back((float)s);
				}
				else
				{
					auto [sx, sy, sz] = scale;
					scales3.push_back(Vec3f{(float)sx, (float)sy, (float)sz});
				}
			}
			if constexpr (has_rotation)
			{
				auto [rx, ry, rz] = rotfunc(trav);
				if (rmode == RotationMode::DIRECTION)
					rotations_dir.push_back(DirectionRoll{Vec3f{(float)rx, (float)ry, (float)rz}, 0.0f});
				else
					rotations_euler.push_back(Vec3f{(float)rx, (float)ry, (float)rz});
			}
			auto [x, y, z] = posfunc(trav);
			positions.push_back(Vec3f{(float)x, (float)y, (float)z});
		}

		m_filter->SetPositions(std::move(positions));
		if constexpr (has_color)
			m_filter->SetColors(std::move(colors));
		if constexpr (has_scale)
		{
			if (!scales1.empty())
				m_filter->SetScales(std::move(scales1));
			else
				m_filter->SetScales(std::move(scales3));
		}
		if constexpr (has_rotation)
		{
			if (rmode == RotationMode::DIRECTION)
				m_filter->SetDirectionAndRolls(std::move(rotations_dir));
			else if (rmode == RotationMode::EULER_XYZ)
				m_filter->SetEulerXYZs(std::move(rotations_euler));
			else if (rmode == RotationMode::EULER_ZXZ)
				m_filter->SetEulerZXZs(std::move(rotations_euler));
			else if (rmode == RotationMode::RODRIGUES)
				m_filter->SetRodrigues(std::move(rotations_euler));
		}
		Create();
		m_filter->Modified();
		this->Modified();
	}

public:
	template <traversal_range Range, position_arg PosArg, scale_arg ScaleArg, rotation_arg RotArg, color_arg ColorArg,
	          keyword_arg... Options>
	void SetData(const Range& range, PosArg&& pos, ScaleArg&& scale, RotArg&& rot, ColorArg&& color, Options... options)
	{
		ProcessData_rec(*this, range, std::tuple<>{}, std::make_tuple(options...), std::forward<PosArg>(pos),
		                std::forward<ScaleArg>(scale), std::forward<RotArg>(rot), std::forward<ColorArg>(color));
	}
	template <any_container Container, position_arg PosArg, scale_arg ScaleArg, rotation_arg RotArg, color_arg ColorArg,
	          keyword_arg... Options>
	void SetData(const Container& c, PosArg&& pos, ScaleArg&& scale, RotArg&& rot, ColorArg&& color, Options... options)
	{
		LayerType layer = -1_layer;
		layer = std::max(layer, pos.GetLayer());
		layer = std::max(layer, scale.GetLayer());
		layer = std::max(layer, rot.GetLayer());
		layer = std::max(layer, color.GetLayer());
		SetData(c.GetRange(layer), std::forward<PosArg>(pos), std::forward<ScaleArg>(scale), std::forward<RotArg>(rot),
		        std::forward<ColorArg>(color), std::forward<Options>(options)...);
	}

private:
	vtkNew<vtkInstancedPolyDataFilter> m_filter;
	vtkNew<vtkGlyph3DMapper> m_gpu_mapper;
	vtkNew<vtkPolyData> m_gpu_input;
	bool m_gpu = false;
};

class Arrow : public Glyph3D
{
public:
	Arrow();
	virtual ~Arrow();
	Arrow(Arrow&& v);
	Arrow& operator=(Arrow&& v);

	void SetTipHeight(float h);

	void SetTipRadius(float r);
	void SetShaftRadius(float r);

	void SetTipResolution(int r);
	void SetShaftResolution(int r);

	virtual int GetNumOfCells() const override;

protected:
	vtkAlgorithm* GetSource() const override;
	virtual Glyph3D* CreateEquivalentSource() const override;

private:
	vtkNew<vtkArrowSource> m_arrow_source;
};

class Cube : public Glyph3D
{
public:
	Cube();
	virtual ~Cube();
	Cube(Cube&& v);
	Cube& operator=(Cube&& v);

	void SetXLength(float x);
	void SetYLength(float y);
	void SetZLength(float z);

	virtual int GetNumOfCells() const override;

protected:
	vtkAlgorithm* GetSource() const override;
	virtual Glyph3D* CreateEquivalentSource() const override;

private:
	vtkNew<vtkCubeSource> m_cube_source;
};

class Cylinder : public Glyph3D
{
public:
	Cylinder(int xyz = 0); // 0:x, 1:y, 2:z　円筒はデフォルトでこの指定された軸方向を向く。
	virtual ~Cylinder();
	Cylinder(Cylinder&& v);
	Cylinder& operator=(Cylinder&& v);

	void SetHeight(float h);
	void SetRadius(float r);

	void SetResolution(int r);

	void SetCapping(bool b);

	virtual int GetNumOfCells() const override;

protected:
	vtkAlgorithm* GetSource() const override;
	virtual Glyph3D* CreateEquivalentSource() const override;

private:
	int m_primary_dir;
	vtkNew<vtkCylinderSource> m_cylinder_source;
	vtkNew<vtkTransform> m_transform;
	vtkNew<vtkTransformFilter> m_transform_filter;
};

class Plane : public Glyph3D
{
public:
	Plane();
	virtual ~Plane();
	Plane(Plane&& v);
	Plane& operator=(Plane&& v);

	void SetResolution(int x, int y);
	void SetXResolution(int x);
	void SetYResolution(int y);

	void SetOrigin(float x, float y, float z);
	void SetPoint1(float x, float y, float z);
	void SetPoint2(float x, float y, float z);

	void SetCenter(float x, float y, float z);
	void SetNormal(float x, float y, float z);

	virtual int GetNumOfCells() const override;

protected:
	vtkAlgorithm* GetSource() const override;
	virtual Glyph3D* CreateEquivalentSource() const override;

private:
	vtkNew<vtkPlaneSource> m_plane_source;
};

class Sphere : public Glyph3D
{
public:
	Sphere();
	virtual ~Sphere();
	Sphere(Sphere&& v);
	Sphere& operator=(Sphere&& v);

	void SetRadius(float r);

	void SetThetaResolution(float r);
	void SetPhiResolution(float r);

	void SetStartTheta(float t);
	void SetEndTheta(float t);

	void SetStartPhi(float f);
	void SetEndPhi(float f);

	void SetLatLongTessellation(bool b);

	virtual int GetNumOfCells() const override;

protected:
	vtkAlgorithm* GetSource() const override;
	virtual Glyph3D* CreateEquivalentSource() const override;

private:
	vtkNew<vtkSphereSource> m_sphere_source;
};

} // namespace renderer
} // namespace adapt

#endif
