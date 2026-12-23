#include <Renderer/Actor/Delaunay2D.h>
#include <vtkIdList.h>
#include <vtkMatrix4x4.h>
#include <vtkSphereSource.h>
#include <Renderer/ThirdPartyExt/vtkInstancedPolyDataFilter.h>

namespace adapt
{

namespace renderer
{
std::array<float, 3> Delaunay2D::GetCenter(size_t id) const
{
	if (id >= size_t(m_points->GetNumberOfPoints()))
		throw InvalidArg("Delaunay point index is out of range.");
	double p[4]{0, 0, 0, 1}, world[4];
	m_points->GetPoint(vtkIdType(id), p);
	m_actor->GetMatrix()->MultiplyPoint(p, world);
	return {float(world[0]), float(world[1]), float(world[2])};
}
vtkIdType Delaunay2D::PickObjectId(vtkIdType cell, const double* world) const
{
	m_delaunay_2d->Update();
	auto mesh = m_delaunay_2d->GetOutput();
	if (cell < 0 || cell >= mesh->GetNumberOfCells())
		return -1;
	vtkNew<vtkIdList> ids;
	mesh->GetCellPoints(cell, ids);
	double nearest = std::numeric_limits<double>::max();
	vtkIdType selected = -1;
	for (vtkIdType i = 0; i < ids->GetNumberOfIds(); ++i)
	{
		const auto id = ids->GetId(i);
		if (id < 0 || id >= m_points->GetNumberOfPoints())
			continue;
		const auto p = GetCenter(size_t(id));
		double d = 0;
		for (int axis = 0; axis < 3; ++axis)
			d += (p[axis] - world[axis]) * (p[axis] - world[axis]);
		if (d < nearest)
		{
			nearest = d;
			selected = id;
		}
	}
	return selected;
}
vtkSmartPointer<vtkPolyData> Delaunay2D::GetSelectionGeometry(const std::vector<vtkIdType>& ids) const
{
	std::vector<vtkInstancedPolyDataFilter::Vec3f> positions;
	positions.reserve(ids.size());
	for (auto id : ids)
	{
		if (id < 0 || id >= m_points->GetNumberOfPoints())
			throw InvalidArg("Selection index is out of range.");
		auto point = m_points->GetPoint(id);
		positions.push_back({ float(point[0]), float(point[1]), float(point[2]) });
	}
	auto bounds = m_points->GetBounds();
	vtkNew<vtkSphereSource> sphere;
	sphere->SetRadius(std::max({ bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4], 1e-3 }) * .01);
	vtkNew<vtkInstancedPolyDataFilter> markers;
	markers->SetInputConnection(sphere->GetOutputPort());
	markers->SetPositions(std::move(positions));
	markers->Update();
	auto result = vtkSmartPointer<vtkPolyData>::New();
	result->ShallowCopy(markers->GetOutput());
	return result;
}

AbstractActor* Delaunay2D::GetSingleObject(vtkIdType id) const
{
	if (id < 0 || id >= m_points->GetNumberOfPoints())
		return nullptr;
	class Marker : public Polygon
	{
		vtkNew<vtkSphereSource> source;

	public:
		Marker(const std::array<float, 3>& p, double radius)
		{
			source->SetCenter(p[0], p[1], p[2]);
			source->SetRadius(radius);
			InitMapper(source->GetOutputPort());
			Modified();
		}
	};
	auto x = GetXrange(), y = GetYrange(), z = GetZrange();
	const double radius = std::max({x.second - x.first, y.second - y.first, z.second - z.first, 1e-3}) * .01;
	return new Marker(GetCenter(size_t(id)), radius);
}

Delaunay2D::Delaunay2D() = default;
Delaunay2D::~Delaunay2D() = default;
Delaunay2D::Delaunay2D(Delaunay2D&& v) = default;
Delaunay2D& Delaunay2D::operator=(Delaunay2D&& v) = default;

void Delaunay2D::RemoveAllObjects()
{
	m_points->Reset();
	if (m_use_various_colors)
		m_colors_rgb->Reset();
	Create();
	this->Modified();
}

} // namespace renderer
} // namespace adapt
