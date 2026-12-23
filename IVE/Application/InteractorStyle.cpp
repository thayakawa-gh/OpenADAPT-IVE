#include <IVE/Application/InteractorStyle.h>
namespace adapt::ive
{

vtkStandardNewMacro(InteractorStyle);
void InteractorStyle::Pick()
{
	auto [actor, id] = PickObject();
	if (on_pick)
		on_pick(actor, id);
}
} // namespace adapt::ive
