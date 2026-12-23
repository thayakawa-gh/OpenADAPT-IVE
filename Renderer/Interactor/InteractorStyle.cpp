#include <Renderer/Interactor/InteractorStyle.h>
#include <Renderer/Actor/Glyph3D.h>
#include <vtkHardwareSelector.h>
#include <vtkSelection.h>
#include <vtkSelectionNode.h>
#include <vtkInformation.h>
#include <vtkIdTypeArray.h>
#include <vtkDataObject.h>
#include <Renderer/Actor/Actor.h>
#include <Renderer/Core/Renderer.h>
#include <sstream>
#include <vtkCallbackCommand.h>

namespace adapt
{

namespace renderer
{

vtkStandardNewMacro(InteractorStyle)

    InteractorStyle::InteractorStyle()
    : m_opacity_step(0.1), m_pre_pos(-1, -1), m_pressed_button(0)
{
	m_cell_picker = vtkCellPicker::New();
	SetDefaultShortcutKey();
	SetDefaultMouseButton();
}
InteractorStyle::~InteractorStyle()
{
	m_cell_picker->Delete();
}
void InteractorStyle::SetDefaultShortcutKey()
{
	m_shortcut_key_map.clear();
	m_shortcut_key_map.insert(std::make_pair("c", std::bind(&InteractorStyle::CameraProjection, this)));
	m_shortcut_key_map.insert(std::make_pair("l", std::bind(&InteractorStyle::Lighting, this)));
	m_shortcut_key_map.insert(std::make_pair("m", std::bind(&InteractorStyle::LegendScale, this)));
	m_shortcut_key_map.insert(std::make_pair("s", std::bind(&InteractorStyle::StickyAxes, this)));
	m_shortcut_key_map.insert(std::make_pair("a", std::bind(&InteractorStyle::AxesVisibility, this)));
	m_shortcut_key_map.insert(std::make_pair("x", std::bind(&InteractorStyle::UnscaledYZPlaneView, this)));
	m_shortcut_key_map.insert(std::make_pair("X", std::bind(&InteractorStyle::YZPlaneView, this)));
	m_shortcut_key_map.insert(std::make_pair("y", std::bind(&InteractorStyle::UnscaledZXPlaneView, this)));
	m_shortcut_key_map.insert(std::make_pair("Y", std::bind(&InteractorStyle::ZXPlaneView, this)));
	m_shortcut_key_map.insert(std::make_pair("z", std::bind(&InteractorStyle::UnscaledXYPlaneView, this)));
	m_shortcut_key_map.insert(std::make_pair("Z", std::bind(&InteractorStyle::XYPlaneView, this)));
	m_shortcut_key_map.insert(std::make_pair("plus", std::bind(&InteractorStyle::IncreaseOpacity, this)));
	// m_shortcut_key_map.insert(std::make_pair(, std::bind(&IncreaseOpacity, this)));
	m_shortcut_key_map.insert(std::make_pair("minus", std::bind(&InteractorStyle::DecreaseOpacity, this)));
}
void InteractorStyle::SetDefaultMouseButton()
{
	m_mouse_button_map.clear();
	// ボタンと修飾キーは別の列挙型なので、マップのキーと同じ整数型で組み合わせる。
	const unsigned int left_button = MouseInteraction::LeftButton;
	m_mouse_button_map.emplace(
	    std::make_pair(left_button, MouseFunc([]() {}, std::bind(&InteractorStyle::OpenRotate, this),
	                                                   std::bind(&InteractorStyle::CloseRotate, this))));
	m_mouse_button_map.insert(std::make_pair(
	    left_button | MouseInteraction::Shift,
	    MouseFunc([]() {}, std::bind(&InteractorStyle::OpenPan, this), std::bind(&InteractorStyle::ClosePan, this))));
	m_mouse_button_map.insert(std::make_pair(
	    left_button | MouseInteraction::Ctrl,
	    MouseFunc([]() {}, std::bind(&InteractorStyle::OpenSpin, this), std::bind(&InteractorStyle::CloseSpin, this))));
	m_mouse_button_map.insert(
	    std::make_pair(left_button | MouseInteraction::Shift | MouseInteraction::Ctrl,
	                   MouseFunc([]() {}, std::bind(&InteractorStyle::OpenDolly, this),
	                             std::bind(&InteractorStyle::CloseDolly, this))));
	m_mouse_button_map.insert(
	    std::make_pair(MouseInteraction::MiddleButton, MouseFunc([]() {}, std::bind(&InteractorStyle::OpenPan, this),
	                                                             std::bind(&InteractorStyle::ClosePan, this))));
	m_mouse_button_map.insert(
	    std::make_pair(MouseInteraction::RightButton,
	                   MouseFunc(std::bind(&InteractorStyle::Pick, this), std::bind(&InteractorStyle::OpenDolly, this),
	                             std::bind(&InteractorStyle::CloseDolly, this))));
	m_mouse_button_map.insert(std::make_pair(MouseInteraction::WheelForward,
	                                         MouseFunc(std::bind(&InteractorStyle::DollyIn, this), []() {}, []() {})));
	m_mouse_button_map.insert(std::make_pair(MouseInteraction::WheelBackward,
	                                         MouseFunc(std::bind(&InteractorStyle::DollyOut, this), []() {}, []() {})));
}

void InteractorStyle::SetShortcutKey(const std::string& key, const std::string& func)
{
#define IF_INSERT_SHORTCUTKEY(FUNC)                                                                                    \
	if (func == #FUNC)                                                                                                 \
		SetShortcutKey(key, std::bind(&InteractorStyle::FUNC, this));
#define ELSEIF_INSERT_SHORTCUTKEY(FUNC)                                                                                \
	else if (func == #FUNC) SetShortcutKey(key, std::bind(&InteractorStyle::FUNC, this));

	IF_INSERT_SHORTCUTKEY(CameraProjection)
	ELSEIF_INSERT_SHORTCUTKEY(Lighting)
	ELSEIF_INSERT_SHORTCUTKEY(LegendScale)
	ELSEIF_INSERT_SHORTCUTKEY(StickyAxes)
	ELSEIF_INSERT_SHORTCUTKEY(AxesVisibility)
	ELSEIF_INSERT_SHORTCUTKEY(UnscaledYZPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(UnscaledZXPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(UnscaledXYPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(YZPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(ZXPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(XYPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(OppSideUnscaledYZPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(OppSideUnscaledZXPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(OppSideUnscaledXYPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(OppSideYZPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(OppSideZXPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(OppSideXYPlaneView)
	ELSEIF_INSERT_SHORTCUTKEY(IncreaseOpacity)
	ELSEIF_INSERT_SHORTCUTKEY(DecreaseOpacity)
	ELSEIF_INSERT_SHORTCUTKEY(Pick)
	// ELSEIF_INSERT_SHORTCUTKEY(PickAllObjects)
	ELSEIF_INSERT_SHORTCUTKEY(DollyIn)
	ELSEIF_INSERT_SHORTCUTKEY(DollyOut)
	else if (func == "None") m_shortcut_key_map.erase(key);
	else std::cerr << "WARNING : function named \"" + func + "\" not found." << std::endl;

#undef IF_INSERT_SHORTCUTKEY
#undef ELSEIF_INSERT_SHORTCUTKEY
}
void InteractorStyle::SetShortcutKey(const std::string& key, const std::function<void()>& func)
{
	auto it = m_shortcut_key_map.find(key);
	if (it != m_shortcut_key_map.end())
		m_shortcut_key_map.erase(key);
	m_shortcut_key_map.insert(std::make_pair(key, func));
}
void InteractorStyle::SetShortcutKeys(const std::vector<std::pair<std::string, std::string>>& list)
{
	for (const auto& l : list)
	{
		SetShortcutKey(l.first, l.second);
	}
}

void InteractorStyle::SetMouseButton(const std::string& button, const std::string& func)
{
#define IF_INSERT_MOUSEBUTTON(FUNC)                                                                                    \
	if (func == #FUNC)                                                                                                 \
		SetMouseButton(button, std::bind(&InteractorStyle::FUNC, this));
#define ELSEIF_INSERT_MOUSEBUTTON(FUNC)                                                                                \
	else if (func == #FUNC) SetMouseButton(button, std::bind(&InteractorStyle::FUNC, this));
#define ELSEIF_INSERT_MOUSEMOVE(FUNC)                                                                                  \
	else if (func == #FUNC) SetMouseMove(button, std::bind(&InteractorStyle::Open##FUNC, this),                        \
	                                     std::bind(&InteractorStyle::Close##FUNC, this));

	IF_INSERT_MOUSEBUTTON(CameraProjection)
	ELSEIF_INSERT_MOUSEBUTTON(Lighting)
	ELSEIF_INSERT_MOUSEBUTTON(LegendScale)
	ELSEIF_INSERT_MOUSEBUTTON(StickyAxes)
	ELSEIF_INSERT_MOUSEBUTTON(UnscaledYZPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(UnscaledZXPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(UnscaledXYPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(YZPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(ZXPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(XYPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(OppSideUnscaledYZPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(OppSideUnscaledZXPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(OppSideUnscaledXYPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(OppSideYZPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(OppSideZXPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(OppSideXYPlaneView)
	ELSEIF_INSERT_MOUSEBUTTON(IncreaseOpacity)
	ELSEIF_INSERT_MOUSEBUTTON(DecreaseOpacity)
	ELSEIF_INSERT_MOUSEBUTTON(Pick)
	// ELSEIF_INSERT_MOUSEBUTTON(PickAllObjects)
	ELSEIF_INSERT_MOUSEBUTTON(DollyIn)
	ELSEIF_INSERT_MOUSEBUTTON(DollyOut)

	ELSEIF_INSERT_MOUSEMOVE(Rotate)
	ELSEIF_INSERT_MOUSEMOVE(Dolly)
	ELSEIF_INSERT_MOUSEMOVE(Pan)
	ELSEIF_INSERT_MOUSEMOVE(Spin)
	else if (func == "None") SetMouseButton(button, std::function<void()>());
	else std::cerr << "WARNING : function named \"" + func + "\" not found." << std::endl;

#undef IF_INSERT_MOUSEBUTTON
#undef ELSEIF_INSERT_MOUSEBUTTON
#undef ELSEIF_INSERT_MOUSEMOVE
}

std::pair<unsigned int, bool> GetMouseOption(const std::string& button)
{
	bool move = false;
	InteractorStyle::MouseInteraction m;
	std::vector<std::string> split;
	std::istringstream input(button);
	for (std::string part; std::getline(input, part, '+');)
		split.push_back(part);
	for (const auto& s : split)
	{
		if (s == "Shift")
			m.SetShift();
		else if (s == "Ctrl")
			m.SetCtrl();
		else if (s == "Alt")
			m.SetAlt();
		else if (s == "LeftButton")
			m.SetButton(InteractorStyle::MouseInteraction::LeftButton);
		else if (s == "RightButton")
			m.SetButton(InteractorStyle::MouseInteraction::RightButton);
		else if (s == "MiddleButton")
			m.SetButton(InteractorStyle::MouseInteraction::MiddleButton);
		else if (s == "WheelForward")
			m.SetButton(InteractorStyle::MouseInteraction::WheelForward);
		else if (s == "WheelBackward")
			m.SetButton(InteractorStyle::MouseInteraction::WheelBackward);
		else if (s == "Move")
			move = true;
		else
			std::cerr << "WARNING : MouseButton or Modifier named \"" + s + "\" does not exist.";
	}
	return std::make_pair(m.GetValue(), move);
}
void InteractorStyle::SetMouseButton(const std::string& button, const std::function<void()>& func)
{
	auto tmp = GetMouseOption(button);
	unsigned int m = tmp.first;
	bool move = tmp.second;

	if (move)
		std::cerr << std::string("WARNING : ") + func.target_type().name() + " cannot be used with Move option."
		          << std::endl;

	auto it = m_mouse_button_map.find(m);
	if (it == m_mouse_button_map.end())
	{
		if (func)
		{
			m_mouse_button_map.insert(
			    std::make_pair(m, MouseFunc(func, std::function<void()>(), std::function<void()>())));
		}
	}
	else
	{
		if (move)
			it->second.m_start_move = func, it->second.m_end_move = func;
		else
			it->second.m_click = func;
		if (!it->second.m_click && !it->second.m_start_move && !it->second.m_end_move)
			m_mouse_button_map.erase(it);
	}
}
void InteractorStyle::SetMouseMove(const std::string& button, const std::function<void()>& func1,
                                   const std::function<void()>& func2)
{
	auto tmp = GetMouseOption(button);
	unsigned int m = tmp.first;
	bool move = tmp.second;

	if (!move)
		std::cerr << std::string("WARNING : ") + func1.target_type().name() + " must be used with Move option."
		          << std::endl;

	auto it = m_mouse_button_map.find(m);
	if (it == m_mouse_button_map.end())
	{
		if (!func1)
		{
			m_mouse_button_map.insert(std::make_pair(m, MouseFunc(std::function<void()>(), func1, func2)));
		}
	}
	else
	{
		it->second.m_start_move = func1, it->second.m_end_move = func2;
	}
}
void InteractorStyle::SetMouseButtons(const std::vector<std::pair<std::string, std::string>>& list)
{
	for (const auto& l : list)
	{
		SetMouseButton(l.first, l.second);
	}
}
void InteractorStyle::ClearShortcutKey()
{
	m_shortcut_key_map.clear();
}
void InteractorStyle::ClearMouseButton()
{
	m_mouse_button_map.clear();
}

// void InteractorStyle::SetCamera(vtkCamera* aCamera) { m_camera = aCamera; }
// void InteractorStyle::SetActorCollection(vtkActorCollection* aActorCollection) { mActorCollection = aActorCollection;
// }
void InteractorStyle::SetRenderer(Renderer* a_renderer)
{
	m_renderer = a_renderer;
}
// void InteractorStyle::SetOrigin(double x, double y, double z) { mXorg = x, mYorg = y, mZorg = z; }
// void InteractorStyle::SetWidth(double x, double y, double z) { mXwidth = x, mYwidth = y, mZwidth = z; }

void InteractorStyle::SetOpacityStep(double step)
{
	m_opacity_step = step;
}

void InteractorStyle::OnChar()
{
	std::string key = this->Interactor->GetKeySym();
	// char code = this->Interactor->GetKeyCode();
	// std::cout << "keysym : " << key << ", keycode : " << code << std::endl;
	auto it = m_shortcut_key_map.find(key);
	if (it != m_shortcut_key_map.end())
	{
		it->second();
	}

	// forward events
	// vtkInteractorStyleTrackballCamera::OnChar();

	m_renderer->Refresh();
}
void InteractorStyle::ButtonDown(InteractorStyle::MouseInteraction::MouseButton m)
{
	if (m_pressed_button != 0)
		return;
	this->FindPokedRenderer(this->Interactor->GetEventPosition()[0], this->Interactor->GetEventPosition()[1]);
	if (this->CurrentRenderer == nullptr)
		return;
	this->GrabFocus(this->EventCallbackCommand);

	m_renderer->StopAnimation();
	MouseInteraction mi(m, this->Interactor->GetShiftKey() != 0, this->Interactor->GetControlKey() != 0,
	                    this->Interactor->GetAltKey() != 0);

	m_pressed_button = mi.GetValue();
	m_pre_pos.first = this->Interactor->GetEventPosition()[0];
	m_pre_pos.second = this->Interactor->GetEventPosition()[1];
	auto it = m_mouse_button_map.find(m_pressed_button);
	if (it != m_mouse_button_map.end())
	{
		if (it->second.m_start_move)
			it->second.m_start_move();
	}
}
void InteractorStyle::ButtonUp(InteractorStyle::MouseInteraction::MouseButton m)
{

	if (m_pressed_button & m)
	{
		if (this->Interactor)
		{
			int movex = this->Interactor->GetEventPosition()[0] - m_pre_pos.first;
			int movey = this->Interactor->GetEventPosition()[1] - m_pre_pos.second;
			auto tmp = m_pressed_button;
			m_pre_pos.first = -1;
			m_pre_pos.second = -1;
			m_pressed_button = 0;

			auto it = m_mouse_button_map.find(tmp);
			if (it != m_mouse_button_map.end())
			{
				if (movex == 0 && movey == 0 && it->second.m_click)
					it->second.m_click();
				if (it->second.m_end_move)
					it->second.m_end_move();
			}
			this->ReleaseFocus();
		}
	}
}
void InteractorStyle::OnMouseMove()
{
	vtkInteractorStyleTrackballCamera::OnMouseMove();
}

void InteractorStyle::OnLeftButtonDown()
{
	ButtonDown(MouseInteraction::LeftButton);
}
void InteractorStyle::OnLeftButtonUp()
{
	ButtonUp(MouseInteraction::LeftButton);
}
void InteractorStyle::OnRightButtonDown()
{
	ButtonDown(MouseInteraction::RightButton);
}
void InteractorStyle::OnRightButtonUp()
{
	ButtonUp(MouseInteraction::RightButton);
}
void InteractorStyle::OnMiddleButtonDown()
{
	ButtonDown(MouseInteraction::MiddleButton);
}
void InteractorStyle::OnMiddleButtonUp()
{
	ButtonUp(MouseInteraction::MiddleButton);
}
void InteractorStyle::OnMouseWheelForward()
{
	ButtonDown(MouseInteraction::WheelForward);
	ButtonUp(MouseInteraction::WheelForward);
}
void InteractorStyle::OnMouseWheelBackward()
{
	ButtonDown(MouseInteraction::WheelBackward);
	ButtonUp(MouseInteraction::WheelBackward);
}
void InteractorStyle::CameraProjection()
{
	bool c = m_renderer->GetParallelProjection();
	c = !c;
	std::array<double, 3> x = m_renderer->GetCameraPosition();
	std::array<double, 3> f = m_renderer->GetFocalPoint();
	double dist = sqrt((x[0] - f[0]) * (x[0] - f[0]) + (x[1] - f[1]) * (x[1] - f[1]) + (x[2] - f[2]) * (x[2] - f[2]));
	if (c)
	{
		// Perspective->Parallel
		double height = dist * tan(m_renderer->GetViewAngle() * 3.1415926535897932 / 360);
		m_renderer->SetParallelScale(height);
	}
	else
	{
		// Parallel->Perspective
		double height = m_renderer->GetParallelScale();
		double newdist = height / tan(m_renderer->GetViewAngle() * 3.1415926535897932 / 360);
		std::array<double, 3> v{(x[0] - f[0]) * newdist / dist, (x[1] - f[1]) * newdist / dist,
		                        (x[2] - f[2]) * newdist / dist};
		m_renderer->SetCameraPosition(v[0] + f[0], v[1] + f[1], v[2] + f[2]);
	}
	m_renderer->SetParallelProjection(c);
	if (this->AutoAdjustCameraClippingRange)
	{
		m_renderer->GetRenderer()->ResetCameraClippingRange();
	}
	m_renderer->Refresh();
}
void InteractorStyle::Lighting()
{
	m_renderer->InvertLightingAll();
	m_renderer->Refresh();
}
void InteractorStyle::LightingOn()
{
	m_renderer->SetLightingAll(true);
	m_renderer->Refresh();
}
void InteractorStyle::LightingOff()
{
	m_renderer->SetLightingAll(false);
	m_renderer->Refresh();
}
void InteractorStyle::LegendScale()
{
	m_renderer->SetLegendScaleVisibility(!m_renderer->GetLegendScaleVisibility());
	m_renderer->Refresh();
}
void InteractorStyle::AxesVisibility()
{
	m_renderer->SetAxesVisibility(!m_renderer->GetAxesVisibility());
	m_renderer->Refresh();
}
void InteractorStyle::StickyAxes()
{
	m_renderer->SetStickyAxes(!m_renderer->GetStickyAxes());
	m_renderer->Refresh();
}
void InteractorStyle::UnscaledYZPlaneView()
{
	auto range = m_renderer->GetRange();
	double xorg = (range[0].second + range[0].first) / 2;
	double yorg = (range[1].second + range[1].first) / 2;
	double zorg = (range[2].second + range[2].first) / 2;
	double ywidth = (range[1].second - range[1].first);
	double zwidth = (range[2].second - range[2].first);
	double height = std::max(ywidth, zwidth) * 3 * tan(m_renderer->GetViewAngle() * 3.1415926535897932 / 360);
	m_renderer->SetParallelScale(height);
	double dist = std::max(ywidth, zwidth) * 3;
	Focus(xorg, yorg, zorg, xorg + dist, yorg, zorg, 0);
	m_renderer->Refresh();
}
void InteractorStyle::UnscaledZXPlaneView()
{
	auto range = m_renderer->GetRange();
	double xorg = (range[0].second + range[0].first) / 2;
	double yorg = (range[1].second + range[1].first) / 2;
	double zorg = (range[2].second + range[2].first) / 2;
	double xwidth = (range[0].second - range[0].first);
	double zwidth = (range[2].second - range[2].first);
	double height = std::max(xwidth, zwidth) * 3 * tan(m_renderer->GetViewAngle() * 3.1415926535897932 / 360);
	m_renderer->SetParallelScale(height);
	double dist = std::max(xwidth, zwidth) * 3;
	Focus(xorg, yorg, zorg, xorg, yorg + dist, zorg, 0);
	m_renderer->Refresh();
}
void InteractorStyle::UnscaledXYPlaneView()
{
	auto range = m_renderer->GetRange();
	double xorg = (range[0].second + range[0].first) / 2;
	double yorg = (range[1].second + range[1].first) / 2;
	double zorg = (range[2].second + range[2].first) / 2;
	double xwidth = (range[0].second - range[0].first);
	double ywidth = (range[1].second - range[1].first);
	double height = std::max(xwidth, ywidth) * 3 * tan(m_renderer->GetViewAngle() * 3.1415926535897932 / 360);
	m_renderer->SetParallelScale(height);
	double dist = std::max(xwidth, ywidth) * 3;
	Focus(xorg, yorg, zorg, xorg, yorg, zorg + dist, 0);
	m_renderer->Refresh();
}
void InteractorStyle::YZPlaneView()
{
	auto x = m_renderer->GetCameraPosition();
	auto f = m_renderer->GetFocalPoint();
	double dist = (x[0] - f[0]) * (x[0] - f[0]) + (x[1] - f[1]) * (x[1] - f[1]) + (x[2] - f[2]) * (x[2] - f[2]);
	Focus(f[0], f[1], f[2], f[0] + sqrt(dist), f[1], f[2], 0);
	m_renderer->Refresh();
}
void InteractorStyle::ZXPlaneView()
{
	auto x = m_renderer->GetCameraPosition();
	auto f = m_renderer->GetFocalPoint();
	double dist = (x[0] - f[0]) * (x[0] - f[0]) + (x[1] - f[1]) * (x[1] - f[1]) + (x[2] - f[2]) * (x[2] - f[2]);
	Focus(f[0], f[1], f[2], f[0], f[1] + sqrt(dist), f[2], 0);
	m_renderer->Refresh();
}
void InteractorStyle::XYPlaneView()
{
	auto x = m_renderer->GetCameraPosition();
	auto f = m_renderer->GetFocalPoint();
	double dist = (x[0] - f[0]) * (x[0] - f[0]) + (x[1] - f[1]) * (x[1] - f[1]) + (x[2] - f[2]) * (x[2] - f[2]);
	Focus(f[0], f[1], f[2], f[0], f[1], f[2] + sqrt(dist), 0);
	m_renderer->Refresh();
}
void InteractorStyle::OppSideUnscaledYZPlaneView()
{
	auto range = m_renderer->GetRange();
	double xorg = (range[0].second + range[0].first) / 2;
	double yorg = (range[1].second + range[1].first) / 2;
	double zorg = (range[2].second + range[2].first) / 2;
	double ywidth = (range[1].second - range[1].first);
	double zwidth = (range[2].second - range[2].first);
	double height = std::max(ywidth, zwidth) * 3 * tan(m_renderer->GetViewAngle() * 3.1415926535897932 / 360);
	m_renderer->SetParallelScale(height);
	double dist = std::max(ywidth, zwidth) * 3;
	Focus(xorg, yorg, zorg, xorg - dist, yorg, zorg, 0);
	m_renderer->Refresh();
}
void InteractorStyle::OppSideUnscaledZXPlaneView()
{
	auto range = m_renderer->GetRange();
	double xorg = (range[0].second + range[0].first) / 2;
	double yorg = (range[1].second + range[1].first) / 2;
	double zorg = (range[2].second + range[2].first) / 2;
	double xwidth = (range[0].second - range[0].first);
	double zwidth = (range[2].second - range[2].first);
	double height = std::max(xwidth, zwidth) * 3 * tan(m_renderer->GetViewAngle() * 3.1415926535897932 / 360);
	m_renderer->SetParallelScale(height);
	double dist = std::max(xwidth, zwidth) * 3;
	Focus(xorg, yorg, zorg, xorg, yorg - dist, zorg, 0);
	m_renderer->Refresh();
}
void InteractorStyle::OppSideUnscaledXYPlaneView()
{
	auto range = m_renderer->GetRange();
	double xorg = (range[0].second + range[0].first) / 2;
	double yorg = (range[1].second + range[1].first) / 2;
	double zorg = (range[2].second + range[2].first) / 2;
	double xwidth = (range[0].second - range[0].first);
	double ywidth = (range[1].second - range[1].first);
	double height = std::max(xwidth, ywidth) * 3 * tan(m_renderer->GetViewAngle() * 3.1415926535897932 / 360);
	m_renderer->SetParallelScale(height);
	double dist = std::max(xwidth, ywidth) * 3;
	Focus(xorg, yorg, zorg, xorg, yorg, zorg - dist, 0);
	m_renderer->Refresh();
}
void InteractorStyle::OppSideYZPlaneView()
{
	auto x = m_renderer->GetCameraPosition();
	auto f = m_renderer->GetFocalPoint();
	double dist = (x[0] - f[0]) * (x[0] - f[0]) + (x[1] - f[1]) * (x[1] - f[1]) + (x[2] - f[2]) * (x[2] - f[2]);
	Focus(f[0], f[1], f[2], f[0] - sqrt(dist), f[1], f[2], 0);
	m_renderer->Refresh();
}
void InteractorStyle::OppSideZXPlaneView()
{
	auto x = m_renderer->GetCameraPosition();
	auto f = m_renderer->GetFocalPoint();
	double dist = (x[0] - f[0]) * (x[0] - f[0]) + (x[1] - f[1]) * (x[1] - f[1]) + (x[2] - f[2]) * (x[2] - f[2]);
	Focus(f[0], f[1], f[2], f[0], f[1] - sqrt(dist), f[2], 0);
	m_renderer->Refresh();
}
void InteractorStyle::OppSideXYPlaneView()
{
	auto x = m_renderer->GetCameraPosition();
	auto f = m_renderer->GetFocalPoint();
	double dist = (x[0] - f[0]) * (x[0] - f[0]) + (x[1] - f[1]) * (x[1] - f[1]) + (x[2] - f[2]) * (x[2] - f[2]);
	Focus(f[0], f[1], f[2], f[0], f[1], f[2] - sqrt(dist), 0);
	m_renderer->Refresh();
}
void InteractorStyle::IncreaseOpacity()
{
	m_renderer->IncreaseOpacityAll(m_opacity_step);
	m_renderer->Refresh();
}
void InteractorStyle::DecreaseOpacity()
{
	m_renderer->IncreaseOpacityAll(-m_opacity_step);
	m_renderer->Refresh();
}
void InteractorStyle::Pick()
{
	PickObject();
}

void InteractorStyle::OpenRotate()
{
	this->StartRotate();
}
void InteractorStyle::CloseRotate()
{
	this->EndRotate();
}
void InteractorStyle::OpenDolly()
{
	this->StartDolly();
}
void InteractorStyle::CloseDolly()
{
	this->EndDolly();
}
void InteractorStyle::DollyIn()
{
	this->StartDolly();
	// std::cout << "MotionFactor = " << this->MotionFactor << ", MouseWheelMotionFactor = " <<
	// this->MouseWheelMotionFactor << std::endl;
	double factor = this->MotionFactor * 0.2; // *this->MouseWheelMotionFactor;
	this->Dolly(std::pow(1.1, factor));
	this->EndDolly();
	m_renderer->Refresh();
}
void InteractorStyle::DollyOut()
{
	this->StartDolly();
	// std::cout << "MotionFactor = " << this->MotionFactor << ", MouseWheelMotionFactor = " <<
	// this->MouseWheelMotionFactor << std::endl;
	double factor = this->MotionFactor * -0.2; // *this->MouseWheelMotionFactor;
	this->Dolly(pow(1.1, factor));
	this->EndDolly();
	m_renderer->Refresh();
}

void InteractorStyle::OpenPan()
{
	this->StartPan();
}
void InteractorStyle::ClosePan()
{
	this->EndPan();
}
void InteractorStyle::OpenSpin()
{
	this->StartSpin();
}
void InteractorStyle::CloseSpin()
{
	this->EndSpin();
}
void InteractorStyle::PickCells(int x, int y)
{
	// 現在のActorだけを登録する。ページ切替・削除後の古いデータをpickerに保持させない。
	for (auto actor : m_renderer->GetAllActors())
	{
		auto polygon = dynamic_cast<Polygon*>(actor);
		if (polygon && polygon->CellLocatorIsEnabled() && polygon->IsVisible() && polygon->IsPickable())
			m_cell_picker->AddLocator(polygon->GetLocator());
	}
	m_cell_picker->Pick(x, y, 0, m_renderer->GetRenderer());
	for (auto actor : m_renderer->GetAllActors())
	{
		if (auto polygon = dynamic_cast<Polygon*>(actor))
			m_cell_picker->RemoveLocator(polygon->GetLocator());
	}
}

std::pair<const AbstractActor*, vtkIdType> InteractorStyle::PickObject()
{
	int* clickpos = this->GetInteractor()->GetEventPosition();
	const auto all_actors = m_renderer->GetAllActors();
	const bool gpu = std::ranges::any_of(all_actors,
	                                     [](auto actor)
	                                     {
		                                     auto glyph = dynamic_cast<Glyph3D*>(actor);
		                                     return glyph && glyph->GpuInstancingEnabled() && glyph->IsVisible() &&
		                                            glyph->IsPickable();
	                                     });
	if (gpu && clickpos[0] >= 0 && clickpos[1] >= 0)
	{
		vtkNew<vtkHardwareSelector> selector;
		selector->SetRenderer(m_renderer->GetRenderer());
		selector->SetFieldAssociation(vtkDataObject::FIELD_ASSOCIATION_POINTS);
		selector->SetArea(clickpos[0], clickpos[1], clickpos[0], clickpos[1]);
		vtkSmartPointer<vtkSelection> selection;
		selection.TakeReference(selector->Select());
		if (selection)
			for (unsigned int i = 0; i < selection->GetNumberOfNodes(); ++i)
			{
				auto node = selection->GetNode(i);
				auto prop = node->GetProperties()->Get(vtkSelectionNode::PROP());
				auto ids = vtkIdTypeArray::SafeDownCast(node->GetSelectionList());
				if (!ids || !ids->GetNumberOfTuples())
					continue;
				for (auto actor : all_actors)
					if (auto glyph = dynamic_cast<Glyph3D*>(actor);
					    glyph && glyph->GpuInstancingEnabled() && glyph->GetActor_const() == prop)
						return {glyph, ids->GetValue(0)};
			}
	}

	this->FindPokedRenderer(clickpos[0], clickpos[1]);

	PickCells(clickpos[0], clickpos[1]);

	vtkIdType id = this->m_cell_picker->GetPointId();
	vtkActor* actor = this->m_cell_picker->GetActor();
	AbstractActor* abstactor = nullptr;
	bool found = false;

	const auto& actors = m_renderer->GetAllActors();
	{
		for (const auto p : actors)
		{
			if (p->GetActor() == actor)
			{
				found = true;
				abstactor = p;
				break;
			}
		}
	}
	if (!found)
	{
		// std::cerr << "no actors are selected." << std::endl;
		return std::make_pair(nullptr, -1);
	}
	Polygon* polygon = dynamic_cast<Polygon*>(abstactor);
	if (polygon == nullptr)
	{
		std::cerr << "selected actor is not Polygon." << std::endl;
		return std::make_pair(abstactor, -1);
	}

	if (id >= 0 && actor != nullptr)
	{
		vtkIdType t = polygon->PickObjectId(m_cell_picker->GetCellId(), m_cell_picker->GetPickPosition());
		// std::cout << "Picked PointID : " << id << ", CellID : " << t << std::endl;

		return std::make_pair(polygon, t);
	}
	return std::make_pair(nullptr, -1);
}
std::vector<std::pair<const AbstractActor*, std::vector<vtkIdType>>> InteractorStyle::PickAllObjects()
{
	int* clickpos = this->GetInteractor()->GetEventPosition();
	// bool shift = this->GetInteractor()->GetShiftKey() != 0;
	// bool ctrl = this->GetInteractor()->GetControlKey() != 0;
	// bool alt = this->GetInteractor()->GetAltKey() != 0;

	this->FindPokedRenderer(clickpos[0], clickpos[1]);

	PickCells(clickpos[0], clickpos[1]);
	const double* pos = this->m_cell_picker->GetPickPosition();

	// vtkIdType id = this->m_cell_picker->GetPointId();
	vtkActorCollection* actors = this->m_cell_picker->GetActors();
	std::vector<std::pair<const AbstractActor*, std::vector<vtkIdType>>> res;

	const auto& polys = m_renderer->GetAllActors();
	{
		actors->InitTraversal();
		for (int a = 0; a < actors->GetNumberOfItems(); ++a)
		{
			vtkActor* actor = actors->GetNextActor();
			int actorid = -1;
			AbstractActor* abstactor = nullptr;
			int i = 0;
			for (const auto p : polys)
			{
				if (p->GetActor() == actor)
				{
					actorid = i;
					abstactor = p;
					break;
				}
				++i;
			}
			if (actorid == -1)
			{
				std::cerr << "WARNING : Picked actor does not exist in the list of Actor." << std::endl;
				continue;
			}
			Polygon* polygon = dynamic_cast<Polygon*>(abstactor);
			if (polygon == nullptr)
			{
				std::cerr << "selected actor is not Polygon." << std::endl;
				continue;
			}
			if (polygon->GetNumOfCells() == 0)
			{
				std::cerr << "Number of cells is 0." << std::endl;
				continue;
			}

			std::vector<vtkIdType> ids = polygon->LocateAllObjects(pos[0], pos[1], pos[2]);
			std::cout << ids.size() << " objects have been picked." << std::endl;
			if (ids.empty())
				continue;
			res.push_back(std::make_pair(abstactor, ids));
		}
	}
	return std::move(res);
}

void InteractorStyle::Focus(double a_focal_x, double a_focal_y, double a_focal_z, double a_camera_x, double a_camera_y,
                            double a_camera_z, double a_camera_rotation)
{
	m_renderer->SetFocalPoint(a_focal_x, a_focal_y, a_focal_z);
	m_renderer->SetCameraPosition(a_camera_x, a_camera_y, a_camera_z);
	m_renderer->SetRoll(a_camera_rotation);
	if (this->AutoAdjustCameraClippingRange)
	{
		m_renderer->GetRenderer()->ResetCameraClippingRange();
	}
}
void InteractorStyle::Focus(double a_focal_x, double a_focal_y, double a_focal_z)
{
	auto c = m_renderer->GetCameraPosition();
	double rot = m_renderer->GetCamera()->GetRoll();
	Focus(a_focal_x, a_focal_y, a_focal_z, c[0], c[1], c[2], rot);
}
void InteractorStyle::AddLocator(vtkAbstractCellLocator* locator)
{
	m_cell_picker->AddLocator(locator);
}
void InteractorStyle::RemoveLocator(vtkAbstractCellLocator* locator)
{
	m_cell_picker->RemoveLocator(locator);
}

} // namespace renderer
} // namespace adapt
