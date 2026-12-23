#include <Renderer/Actor/Actor2D.h>

namespace adapt
{

namespace renderer
{

Actor2D::Actor2D()
	: m_xmin(std::numeric_limits<double>::max()), m_xmax(std::numeric_limits<double>::lowest()),
	m_ymin(std::numeric_limits<double>::max()), m_ymax(std::numeric_limits<double>::lowest()),
	m_zmin(std::numeric_limits<double>::max()), m_zmax(std::numeric_limits<double>::lowest())
{
	m_actor_2d = vtkActor2D::New();
}
Actor2D::~Actor2D()
{
	if (m_actor_2d) m_actor_2d->Delete();
}
Actor2D::Actor2D(Actor2D&& v) noexcept
	: AbstractActor(std::move(v)),
	m_xmin(v.m_xmin), m_xmax(v.m_xmax),
	m_ymin(v.m_ymin), m_ymax(v.m_ymax),
	m_zmin(v.m_zmin), m_zmax(v.m_zmax)
{
	m_actor_2d = v.m_actor_2d; v.m_actor_2d = nullptr;
}
Actor2D& Actor2D::operator=(Actor2D&& v) noexcept
{
	AbstractActor::operator=(std::move(v));
	if (m_actor_2d) m_actor_2d->Delete();
	m_actor_2d = v.m_actor_2d; v.m_actor_2d = nullptr;
	m_xmin = v.m_xmin; m_xmax = v.m_xmax;
	m_ymin = v.m_ymin; m_ymax = v.m_ymax;
	m_zmin = v.m_zmin; m_zmax = v.m_zmax;
	return *this;
}

}
}
