#include <Renderer/Actor/Actor.h>
#include <OpenADAPT/Utility/Exception.h>

namespace adapt
{

namespace renderer
{

AbstractActor::AbstractActor()
{}
AbstractActor* AbstractActor::GetSingleObject(vtkIdType) const
{
	return nullptr;
}
void AbstractActor::RemoveObject(vtkIdType)
{
	throw Forbidden("Function RemoveObject is not defined");
}
void AbstractActor::RemoveObjects(const std::vector<vtkIdType>&)
{
	throw Forbidden("Function RemoveObjects is not defined");
}
void AbstractActor::RemoveAllObjects()
{
	throw Forbidden("Function RemoveAllObjects is not defined");
}
void AbstractActor::Modified()
{
	throw Forbidden("Function Modified is not defined");
}
std::array<float, 3> AbstractActor::GetCenter(std::size_t) const
{
	throw Forbidden("Function GetCenter is not defined.");
}
std::array<float, 3> AbstractActor::GetCenterOfActor() const
{
	auto xrange = GetXrange();
	auto yrange = GetYrange();
	auto zrange = GetZrange();
	return { float((xrange.second + xrange.first) / 2),
				float((yrange.second + yrange.first) / 2),
				float((zrange.second + zrange.first) / 2) };
}
void AbstractActor::SetCamera(vtkCamera*) {}

}
}
