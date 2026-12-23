#include <Renderer/Actor/Volume.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkPiecewiseFunction.h>
#include <vtkNew.h>
#include <algorithm>
namespace adapt::renderer
{
VolumeActor::VolumeActor()
	: m_volume(vtkSmartPointer<vtkVolume>::New()), m_mapper(vtkSmartPointer<vtkGPUVolumeRayCastMapper>::New())
{
	Create();
}
VolumeActor::~VolumeActor() = default;
void VolumeActor::Create()
{
	m_mapper->SetBlendModeToComposite();
	m_mapper->SetMaskTypeToBinary();
	m_mapper->AutoAdjustSampleDistancesOn();
	m_volume->SetMapper(m_mapper);
	m_volume->PickableOff();
	m_volume->GetProperty()->SetInterpolationTypeToLinear();
	m_volume->GetProperty()->ShadeOff();
	m_volume->GetProperty()->IndependentComponentsOff();
	SetOpacity(m_opacity);
}
const vtkProp* VolumeActor::GetActor_const() const
{
	return m_volume;
}
vtkProp* VolumeActor::GetActor()
{
	return m_volume;
}
void VolumeActor::Modified()
{
	m_volume->Modified();
}
bool VolumeActor::IsRenderSupported(vtkRenderWindow* window) const
{
	return window && m_mapper->IsRenderSupported(window, m_volume->GetProperty()) != 0;
}
VolumeActor::GridData VolumeActor::AllocateGrid(const RegularGrid& grid)
{
	std::size_t count = 1;
	for (int axis = 0; axis < 3; ++axis)
	{
		if (grid.dimensions[axis] < 2 || !std::isfinite(grid.spacing[axis]) || grid.spacing[axis] <= 0 ||
			!std::isfinite(grid.origin[axis]) ||
			!std::isfinite(grid.origin[axis] + (grid.dimensions[axis] - 1.) * grid.spacing[axis]))
			throw std::invalid_argument("Volume requires at least 2 samples per axis, positive spacing and finite bounds");
		if (count > grid.max_voxels / static_cast<std::size_t>(grid.dimensions[axis]))
			throw std::length_error("Volume exceeds the voxel budget; reduce the region or resolution");
		count *= grid.dimensions[axis];
	}
	if (count > static_cast<std::size_t>(std::numeric_limits<vtkIdType>::max()) / 4)
		throw std::length_error("Volume dimensions overflow");
	GridData draft{ vtkSmartPointer<vtkImageData>::New(), vtkSmartPointer<vtkImageData>::New() };
	for (auto image : { draft.image, draft.mask })
	{
		image->SetDimensions(grid.dimensions.data());
		image->SetSpacing(grid.spacing.data());
		image->SetOrigin(grid.origin.data());
	}
	draft.image->AllocateScalars(VTK_UNSIGNED_CHAR, 4);
	draft.mask->AllocateScalars(VTK_UNSIGNED_CHAR, 1);
	std::fill_n(static_cast<unsigned char*>(draft.image->GetScalarPointer()), count * 4, 0);
	std::fill_n(static_cast<unsigned char*>(draft.mask->GetScalarPointer()), count, 0);
	return draft;
}
void VolumeActor::CommitGrid(GridData draft, const RegularGrid& grid)
{
	m_image = std::move(draft.image);
	m_mask = std::move(draft.mask);
	m_mapper->SetInputData(m_image);
	m_mapper->SetMaskInput(m_mask);
	const double distance = *std::min_element(grid.spacing.begin(), grid.spacing.end());
	m_mapper->SetSampleDistance(static_cast<float>(distance * .5));
	m_volume->GetProperty()->SetScalarOpacityUnitDistance(distance);
	Modified();
}

std::array<unsigned char, 4> VolumeActor::EncodeColor(double c1, double c2, double c3, double alpha, ColorMode mode)
{
	if (!std::isfinite(c1) || !std::isfinite(c2) || !std::isfinite(c3) || !std::isfinite(alpha))
		throw std::invalid_argument("Volume color and alpha must be finite");
	auto byte = [](double value)
	{
		return static_cast<unsigned char>(std::clamp(value, 0., 1.) * 255.);
	};
	std::array<unsigned char, 4> result{ 0, 0, 0, byte(alpha) };
	// 他のActorと同じ成分規約。HSV/OKLCHの色相は1周=1、VTKにはRGBで渡す。
	if (mode == ColorMode::HSV)
	{
		const auto [r, g, b] = detail::HSVtoRGB(c1, c2, c3);
		result[0] = r;
		result[1] = g;
		result[2] = b;
	}
	else if (mode == ColorMode::OKLCH)
	{
		const colorm::Rgb rgb(colorm::Oklch(std::clamp(c1, 0., 1.), std::clamp(c2, 0., 1.), (c3 - std::floor(c3)) * 360.));
		result[0] = byte(rgb.red() / 255.);
		result[1] = byte(rgb.green() / 255.);
		result[2] = byte(rgb.blue() / 255.);
	}
	else
	{
		result[0] = byte(c1);
		result[1] = byte(c2);
		result[2] = byte(c3);
	}
	return result;
}
void VolumeActor::SetOpacity(float opacity)
{
	if (!std::isfinite(opacity) || opacity < 0.f || opacity > 1.f)
		throw std::invalid_argument("Opacity must be between zero and one");
	// 第4成分は各ボクセルのAlpha。全体のOpacityだけを伝達関数で掛ける。
	// RGBの再評価・再読込は不要で、欠損画素はRGBA=0のまま透明になる。
	vtkNew<vtkPiecewiseFunction> function;
	function->AddPoint(0., 0.);
	function->AddPoint(255., opacity);
	m_volume->GetProperty()->SetScalarOpacity(function);
	m_opacity = opacity;
	Modified();
}
void VolumeActor::IncreaseOpacity(float change)
{
	SetOpacity(std::clamp(GetOpacity() + change, 0.f, 1.f));
}
void VolumeActor::SetLighting(bool enabled)
{
	m_volume->GetProperty()->SetShade(enabled);
	Modified();
}
bool VolumeActor::GetLighting() const
{
	return m_volume->GetProperty()->GetShade() != 0;
}
void VolumeActor::InvertLighting()
{
	SetLighting(!GetLighting());
}
} // namespace adapt::renderer
