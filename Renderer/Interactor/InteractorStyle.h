#ifndef ADAPT_RENDERER_INTERACTORSTYLE_H
#define ADAPT_RENDERER_INTERACTORSTYLE_H

#include <map>
#include <functional>

#include <vtkRenderer.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderWindow.h>
#include <vtkSmartPointer.h>
#include <vtkPoints.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkCellPicker.h>
#include <vtkPointPicker.h>
#include <vtkDataSetMapper.h>
#include <vtkProperty.h>
#include <vtkCubeAxesActor2D.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkInteractorStyleTrackball.h>
#include <vtkRendererCollection.h>
#include <vtkWarpScalar.h>
#include <vtkAxisActor2D.h>
#include <vtkSphereSource.h>
#include <vtkCamera.h>
#include <vtkObjectFactory.h>

namespace adapt
{

namespace renderer
{

class Renderer;
class vtkNamedActor;

class AbstractActor;

class InteractorStyle : public vtkInteractorStyleTrackballCamera
{
public:

	struct MouseInteraction
	{
	public:
		enum MouseButton : uint32_t
		{
			LeftButton = 1u,
			RightButton = 1u << 1,
			MiddleButton = 1u << 2,
			WheelForward = 1u << 3,
			WheelBackward = 1u << 4,
		};
		enum Modifier : uint32_t
		{
			DoubleClick = 1u << 16,
			Shift = 1u << 17,
			Ctrl = 1u << 18,
			Alt = 1u << 19,
		};

		MouseInteraction() : m_value(0) {}
		MouseInteraction(uint32_t m) : m_value(m) {}
		MouseInteraction(MouseButton mb, Modifier mf) : m_value((uint32_t)mb | (uint32_t)mf) {}
		MouseInteraction(bool shift, bool ctrl, bool alt)
			: m_value(shift * Shift | ctrl * Ctrl | alt * Alt) {}
		MouseInteraction(MouseButton m, bool shift, bool ctrl, bool alt)
			: m_value(m | shift * Shift | ctrl * Ctrl | alt * Alt) {}

		uint32_t GetValue() const { return m_value; }

		uint32_t GetButton() const { return m_value & 0x0000ffffu; }
		void SetButton(MouseButton m) { m_value = m_value | m; }

		bool GetShift() const { return (m_value & Shift) != 0; }
		bool GetCtrl() const { return (m_value & Ctrl) != 0; }
		bool GetAlt() const { return (m_value & Alt) != 0; }
		void SetModifier(int m) { m_value = m; }
		void SetShift() { m_value = m_value | Shift; }
		void SetCtrl() { m_value = m_value | Ctrl; }
		void SetAlt() { m_value = m_value | Alt; }

	private:
		uint32_t m_value;
	};

	static InteractorStyle* New();

	void SetDefaultShortcutKey();
	void SetDefaultMouseButton();
	virtual void SetShortcutKey(const std::string& key, const std::string& func);
	void SetShortcutKey(const std::string& key, const std::function<void()>& func);
	void SetShortcutKeys(const std::vector<std::pair<std::string, std::string>>& list);
	virtual void SetMouseButton(const std::string& button, const std::string& func);
	void SetMouseButton(const std::string& button, const std::function<void()>& func);
	void SetMouseMove(const std::string& button, const std::function<void()>& func1, const std::function<void()>& func2);
	void SetMouseButtons(const std::vector<std::pair<std::string, std::string>>& list);
	void ClearShortcutKey();
	void ClearMouseButton();

	void SetRenderer(Renderer* renderer);
	void SetOrigin(double x, double y, double z);
	void SetWidth(double x, double y, double z);

	void SetOpacityStep(double step);

	virtual void OnChar() override;

	void ButtonDown(MouseInteraction::MouseButton m);
	void ButtonUp(MouseInteraction::MouseButton m);
	virtual void OnMouseMove() override;
	virtual void OnLeftButtonDown() override;
	virtual void OnLeftButtonUp() override;
	virtual void OnRightButtonDown() override;
	virtual void OnRightButtonUp() override;
	virtual void OnMiddleButtonDown() override;
	virtual void OnMiddleButtonUp() override;
	virtual void OnMouseWheelForward() override;
	virtual void OnMouseWheelBackward() override;

	void Focus(double a_focal_x, double a_focal_y, double a_focal_z,
				double a_camera_x, double a_camera_y, double a_camera_z, double a_camera_rotation);
	void Focus(double a_focal_x, double a_focal_y, double a_focal_z);

	void AddLocator(vtkAbstractCellLocator* locator);
	void RemoveLocator(vtkAbstractCellLocator* locator);

	virtual void CameraProjection();
	virtual void Lighting();
	virtual void LightingOn();
	virtual void LightingOff();
	virtual void LegendScale();
	virtual void AxesVisibility();
	virtual void StickyAxes();

	virtual void UnscaledYZPlaneView();
	virtual void UnscaledZXPlaneView();
	virtual void UnscaledXYPlaneView();
	virtual void YZPlaneView();
	virtual void ZXPlaneView();
	virtual void XYPlaneView();

	virtual void OppSideUnscaledYZPlaneView();
	virtual void OppSideUnscaledZXPlaneView();
	virtual void OppSideUnscaledXYPlaneView();
	virtual void OppSideYZPlaneView();
	virtual void OppSideZXPlaneView();
	virtual void OppSideXYPlaneView();

	virtual void IncreaseOpacity();
	virtual void DecreaseOpacity();

	virtual void Pick();

	virtual void DollyIn();
	virtual void DollyOut();


	virtual void OpenRotate();
	virtual void CloseRotate();

	virtual void OpenDolly();
	virtual void CloseDolly();

	virtual void OpenPan();
	virtual void ClosePan();

	virtual void OpenSpin();
	virtual void CloseSpin();

protected:

	//virtual void Dolly(double factor) override;

	InteractorStyle();
	virtual ~InteractorStyle();
private:
	InteractorStyle& operator=(const InteractorStyle& i) = delete;

protected:

	std::pair<const AbstractActor*, vtkIdType> PickObject();
	void PickCells(int x, int y);
	std::vector<std::pair<const AbstractActor*, std::vector<vtkIdType>>> PickAllObjects();

	Renderer* m_renderer;

	// Pick from this location.
	vtkCellPicker* m_cell_picker;

	//double mXorg, mYorg, mZorg;
	//double mXwidth, mYwidth, mZwidth;
	double m_opacity_step;

	std::map<std::string, std::function<void()>> m_shortcut_key_map;

	struct MouseFunc
	{
		template <class Func1, class Func2, class Func3>
		MouseFunc(const Func1& f1, const Func2& f2, const Func3& f3)
			: m_click(f1), m_start_move(f2), m_end_move(f3) {}
		std::function<void()> m_click;
		std::function<void()> m_start_move;
		std::function<void()> m_end_move;
	};
	std::map<unsigned int, MouseFunc> m_mouse_button_map;

	std::pair<int, int> m_pre_pos;
	unsigned int m_pressed_button;
};

}
}

#endif
