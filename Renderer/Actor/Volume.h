#ifndef ADAPT_RENDERER_VOLUME_H
#define ADAPT_RENDERER_VOLUME_H
#include <Renderer/Actor/Actor.h>
#include <Renderer/Core/RenderKeywords.h>
#include <vtkImageData.h>
#include <vtkSmartPointer.h>
#include <functional>
#include <limits>
#include <stdexcept>
class vtkVolume;
class vtkGPUVolumeRayCastMapper;
class vtkRenderWindow;
namespace adapt::renderer
{
struct RegularGrid
{
	std::array<int, 3> dimensions{ 1, 1, 1 };
	std::array<double, 3> spacing{ 1., 1., 1. };
	std::array<double, 3> origin{ 0., 0., 0. };
	// 描画用のRGBA(4 bytes)と有効マスク(byte)を確保する前の上限。
	std::size_t max_voxels = 128 * 1024 * 1024;
};
template <class X, class Y, class Z>
auto voxel_index(X&& x, Y&& y, Z&& z)
{
	return position(std::forward<X>(x), std::forward<Y>(y), std::forward<Z>(z));
}
// DTree/Rangeの値を所有する描画用キャッシュへ評価する。
// ファイル読込や補間は扱わず、後から別の格子構築処理を追加できる境界とする。
class VolumeActor : public AbstractActor
{
public:
	VolumeActor();
	~VolumeActor() override;
	const vtkProp* GetActor_const() const override;
	void Modified() override;
	template <traversal_range Range, position_arg Index, color_arg Color, class Alpha>
	void SetData(const Range& range, Index&& index, const Color& color, const Alpha& alpha,
		const RegularGrid& grid, ColorMode mode = ColorMode::RGB, std::function<bool()> cancelled = {})
	{
		if (cancelled && cancelled())
			throw std::runtime_error("Volume loading cancelled");
		auto draft = AllocateGrid(grid);
		auto x = AddStatType<FieldType::F64>(index.x());
		auto y = AddStatType<FieldType::F64>(index.y());
		auto z = AddStatType<FieldType::F64>(index.z());
		auto c1 = AddStatType<FieldType::F64>(color.c1());
		auto c2 = AddStatType<FieldType::F64>(color.c2());
		auto c3 = AddStatType<FieldType::F64>(color.c3());
		auto opacity = AddStatType<FieldType::F64>(alpha);
		if (mode != ColorMode::RGB && mode != ColorMode::HSV && mode != ColorMode::OKLCH)
			throw std::invalid_argument("Invalid volume color space");
		auto values = static_cast<unsigned char*>(draft.image->GetScalarPointer());
		auto valid = static_cast<unsigned char*>(draft.mask->GetScalarPointer());
		std::size_t visited = 0;
		for (const auto& trav : range)
		{
			if ((visited++ % 4096) == 0 && cancelled && cancelled())
				throw std::runtime_error("Volume loading cancelled");
			const std::array<double, 3> coords{ x(trav), y(trav), z(trav) };
			std::array<std::size_t, 3> indices{};
			for (int axis = 0; axis < 3; ++axis)
			{
				const auto coordinate = coords[axis];
				if (!std::isfinite(coordinate) || coordinate < 0 || coordinate >= grid.dimensions[axis] ||
					std::floor(coordinate) != coordinate)
					throw std::invalid_argument("Voxel index must be an integer inside the grid");
				indices[axis] = static_cast<std::size_t>(coordinate);
			}
			const auto offset = (indices[2] * grid.dimensions[1] + indices[1]) * grid.dimensions[0] + indices[0];
			if (valid[offset])
				throw std::invalid_argument("Duplicate voxel index");
			const auto rgba = EncodeColor(c1(trav), c2(trav), c3(trav), opacity(trav), mode);
			std::copy(rgba.begin(), rgba.end(), values + 4 * offset);
			valid[offset] = 255;
		}
		if (cancelled && cancelled())
			throw std::runtime_error("Volume loading cancelled");
		// 検証・評価に失敗した場合は既存の描画を保持する。
		CommitGrid(std::move(draft), grid);
		m_sample_count = visited;
	}
	template <any_container Container, position_arg Index, color_arg Color, class Alpha>
	void SetData(const Container& tree, Index&& index, const Color& color, const Alpha& alpha,
		const RegularGrid& grid, ColorMode mode = ColorMode::RGB, std::function<bool()> cancelled = {})
	{
		auto layer = std::max(index.GetLayer(), color.GetLayer());
		if constexpr (node_or_placeholder<Alpha>)
			layer = std::max(layer, alpha.GetLayer());
		SetData(tree.GetRange(layer), std::forward<Index>(index), color, alpha, grid, mode, std::move(cancelled));
	}
	void SetOpacity(float opacity);
	float GetOpacity() const { return m_opacity; }
	void IncreaseOpacity(float change);
	void SetLighting(bool enabled);
	bool GetLighting() const;
	void InvertLighting();
	std::size_t GetSampleCount() const { return m_sample_count; }
	bool IsRenderSupported(vtkRenderWindow* window) const;
	// 読み取り専用の検査用。DTree本体への参照は保持しない。
	const vtkImageData* GetImageData() const { return m_image; }
	const vtkImageData* GetValidityMask() const { return m_mask; }

protected:
	vtkProp* GetActor() override;
	void Create() override;

private:
	struct GridData
	{
		vtkSmartPointer<vtkImageData> image;
		vtkSmartPointer<vtkImageData> mask;
	};
	static GridData AllocateGrid(const RegularGrid& grid);
	void CommitGrid(GridData draft, const RegularGrid& grid);
	static std::array<unsigned char, 4> EncodeColor(double c1, double c2, double c3, double alpha, ColorMode mode);
	vtkSmartPointer<vtkVolume> m_volume;
	vtkSmartPointer<vtkGPUVolumeRayCastMapper> m_mapper;
	vtkSmartPointer<vtkImageData> m_image;
	vtkSmartPointer<vtkImageData> m_mask;
	float m_opacity = .25f;
	std::size_t m_sample_count = 0;
};
} // namespace adapt::renderer
#endif
