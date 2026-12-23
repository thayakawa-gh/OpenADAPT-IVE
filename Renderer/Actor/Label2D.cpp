#include <Renderer/Actor/Label2D.h>
#include <stdexcept>

namespace adapt
{

namespace renderer
{

std::array<float, 3> Label2D::GetCenter(std::size_t id) const
{
	if (id >= static_cast<size_t>(m_points->GetNumberOfPoints()))
		throw std::out_of_range("Label object index");
	double point[3];
	m_points->GetPoint(static_cast<vtkIdType>(id), point);
	return {float(point[0]), float(point[1]), float(point[2])};
}

Label2D::Label2D()
{
	m_labels->SetName("labels");
	m_priorities->SetName("sizes");
	m_poly_data->SetPoints(m_points);
}
Label2D::~Label2D() = default;
Label2D::Label2D(Label2D&& v) = default;
Label2D& Label2D::operator=(Label2D&& v) = default;

void Label2D::Modified()
{
	m_points->Modified();
	m_labels->Modified();
	m_priorities->Modified();
	m_poly_data->Modified();
}
void Label2D::RemoveAllObjects()
{
	m_points->Reset();
	m_labels->Reset();
	m_priorities->Reset();
	m_xmin = std::numeric_limits<double>::max();
	m_xmax = std::numeric_limits<double>::lowest();
	m_ymin = std::numeric_limits<double>::max();
	m_ymax = std::numeric_limits<double>::lowest();
	m_zmin = std::numeric_limits<double>::max();
	m_zmax = std::numeric_limits<double>::lowest();
	Create();
	this->Modified();
}

} // namespace renderer
} // namespace adapt
