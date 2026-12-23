#ifndef ADAPT_IVE_CORE_INTERACTORSTYLE_H
#define ADAPT_IVE_CORE_INTERACTORSTYLE_H

#include <Renderer/Interactor/InteractorStyle.h>
#include <functional>

namespace adapt::ive
{

class InteractorStyle : public renderer::InteractorStyle
{
public:
	static InteractorStyle* New();
	using renderer::InteractorStyle::PickObject;
	std::function<void(const renderer::AbstractActor*, vtkIdType)> on_pick;
	void Pick() override;

protected:
	InteractorStyle() = default;
	~InteractorStyle() override = default;
};
} // namespace adapt::ive

#endif
