#ifndef ADAPT_RENDERER_ACTOR_H
#define ADAPT_RENDERER_ACTOR_H

#include <array>
#include <vector>

#include <vtkAutoInit.h>
//VTK_MODULE_INIT(vtkRenderingOpenGL2)
//VTK_MODULE_INIT(vtkInteractionStyle)
//VTK_MODULE_INIT(vtkRenderingContextOpenGL2)
//VTK_MODULE_INIT(vtkRenderingFreeType)

#include <map>
#include <vtkProp.h>
#include <vtkCamera.h>
#include <vtkAlgorithm.h>

class vtkAlgorithmOutput;

namespace adapt
{

namespace renderer
{

class AbstractActor
{
public:

	AbstractActor();
	virtual ~AbstractActor() = default;
	AbstractActor(const AbstractActor& v) = delete;
	AbstractActor(AbstractActor&& v) noexcept = default;
	AbstractActor& operator=(const AbstractActor& v) = delete;
	AbstractActor& operator=(AbstractActor&& v) noexcept = default;

	friend class Renderer;
	friend class InteractorStyle;

	bool IsVisible() const { return const_cast<vtkProp*>(GetActor_const())->GetVisibility() != 0; }
	void SetVisibility(bool b) { GetActor()->SetVisibility(b); }
	bool IsPickable() const { return const_cast<vtkProp*>(GetActor_const())->GetPickable() != 0; }
	void SetPickable(bool b) { GetActor()->SetPickable(b); }

	virtual const vtkProp* GetActor_const() const = 0;

	virtual std::array<float, 3> GetCenter(std::size_t i) const;
	virtual std::array<float, 3> GetCenterOfActor() const;

	virtual std::pair<double, double> GetXrange() const
	{
		const double* d = const_cast<vtkProp*>(GetActor_const())->GetBounds();
		return std::make_pair(d[0], d[1]);
	}
	virtual std::pair<double, double> GetYrange() const
	{
		const double* d = const_cast<vtkProp*>(GetActor_const())->GetBounds();
		return std::make_pair(d[2], d[3]);
	}
	virtual std::pair<double, double> GetZrange() const
	{
		const double* d = const_cast<vtkProp*>(GetActor_const())->GetBounds();
		return std::make_pair(d[4], d[5]);
	}

	//virtual vtkAlgorithmOutput* GetOutputPort() = 0;

	virtual AbstractActor* GetSingleObject(vtkIdType id) const;
	virtual void RemoveObject(vtkIdType id);
	virtual void RemoveObjects(const std::vector<vtkIdType>& id);
	virtual void RemoveAllObjects();
	virtual void Modified();

protected:

	virtual vtkProp* GetActor() = 0;

	virtual void Create() = 0;

	virtual void SetCamera(vtkCamera* camera);
};

}
}

#endif