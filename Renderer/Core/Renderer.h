#ifndef ADAPT_RENDERER_RENDERER_H
#define ADAPT_RENDERER_RENDERER_H

#include <array>

#include <vtkSmartPointer.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkActor.h>
#include <vtkTextProperty.h>
#include <vtkCubeAxesActor2D.h>
#include <vtkCubeAxesActor.h>
#include <vtkCamera.h>
#include <vtkLegendScaleActor.h>
#if __has_include(<vtkIOMovieConfigure.h>)
#include <vtkIOMovieConfigure.h>
#endif
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
#include <vtkAVIWriter.h>
#endif
#include <vtkWindowToImageFilter.h>
#include <vtkStreamingDemandDrivenPipeline.h>
#include <vtkInformation.h>

#include <Renderer/Actor/Actor.h>
#include <Renderer/Actor/PagedActor.h>
#include <Renderer/Actor/Polygon.h>
#include <Renderer/Interactor/InteractorStyle.h>

namespace adapt
{

namespace renderer
{

class Animation : public vtkCommand
{
public:
	static Animation *New(vtkCamera* camera, vtkRenderer* renderer);

	virtual ~Animation();

	virtual void Execute(vtkObject *caller, unsigned long event_id,
							void * vtkNotUsed(call_data));

	void SetParam(int aeyp, double degree);

private:
	//int TimerCount;
	vtkCamera* m_camera;
	vtkRenderer* m_renderer;
	int m_aeyp;//0:Azimuth, 1:Elevation, 2:Yaw, 3:Pitch
	double m_degree;
};

class MovieWriter : public vtkCommand
{
public:
	static MovieWriter* New(vtkRenderWindow* rw, const std::string& format = "AVI");

	virtual ~MovieWriter();
	void SetFrameRate(double rate);
	void SetCompressor(const char* c);
	void SetQuality(int q);
	bool StartRecording(const std::string& output);
	virtual void Execute(vtkObject *caller, unsigned long event_id,
							void * vtkNotUsed(call_data));
	bool EndRecording();

private:
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	vtkAVIWriter* m_avi_writer;
#endif
	vtkWindowToImageFilter* m_wti_filter;
	int m_format;
	bool m_recording;
};

class Renderer
{
public:

	Renderer();
	virtual ~Renderer();

	// 注釈などを追加する呼出側は、最初のActorでも現在のカメラを維持できる。
	std::size_t AddActor(AbstractActor* a_polygon, bool reset_camera = true);
	std::size_t AddActors(const std::vector<AbstractActor*>& a_polygons);
	template <class T>
		requires std::derived_from<std::remove_cvref_t<T>, AbstractActor>
	size_t AddActor(T&& actor);

	void RemoveActor(std::size_t index);
	void RemoveActor(const AbstractActor* polygon);
	void RemoveAllActors();



	void ExcludeActor(std::size_t index);
	void ExcludeActor(const AbstractActor* polygon);
	void ExcludeAllActors();

	// Add transfers ownership; Remove deletes; Exclude returns ownership to the caller.
	// Paged actors own their current actor, which must not also be added via AddActor.
	// Indices and All operations are separate for ordinary and paged actors.
	std::size_t AddPagedActor(AbstractPagedActor* actor, bool reset_camera = true);
	template <class T>
		requires std::derived_from<std::remove_cvref_t<T>, AbstractPagedActor>
	std::size_t AddPagedActor(T&& actor)
	{
		auto owned = std::make_unique<std::remove_cvref_t<T>>(std::forward<T>(actor));
		const auto index = AddPagedActor(owned.get());
		owned.release();
		return index;
	}
	std::size_t AddPagedActors(const std::vector<AbstractPagedActor*>& actors);
	void RemovePagedActor(std::size_t index);
	void RemovePagedActor(const AbstractPagedActor* actor);
	void RemoveAllPagedActors();
	void ExcludePagedActor(std::size_t index);
	void ExcludePagedActor(const AbstractPagedActor* actor);
	void ExcludeAllPagedActors();
	const std::vector<AbstractPagedActor*>& GetPagedActors() const;
	// Non-owning snapshot including the current actors of all paged actors.
	std::vector<AbstractActor*> GetAllActors() const;

	void Render(bool s = true);
	void Refresh();
	void Modified();
	void StartInteractor();

	void EnableDepthPeeling(bool a_depth_peeling);
	void SetOcclusionRatio(double a_occulusion_ratio);
	void SetMaxPeels(int a_max_peels);

	void SetRenderWindowInteractor(vtkRenderWindowInteractor* iren);
	void SetRenderWindow(vtkRenderWindow* rw);
	void SetInteractorStyle(InteractorStyle* a_interactor_style);

	void SetWindowSize(unsigned int x, unsigned int y);

	void SetBackground(double r, double g, double b);
	void SetBackground2(double r, double g, double b);

	void SetLightingAll(bool b);
	void SetLighting(bool, int index);
	void InvertLightingAll();
	void InvertLighting(int index);

	void SetOpacityAll(float o);
	void SetOpacity(float o, int index);
	void IncreaseOpacityAll(float o);
	void IncreaseOpacity(float o, int index);

	std::array<double, 3> GetFocalPoint() const;
	void SetFocalPoint(double x, double y, double z);
	std::array<double, 3> GetCameraPosition() const;
	void SetCameraPosition(double x, double y, double z);
	double GetRoll() const;
	void SetRoll(double r);
	double GetViewAngle() const;
	void SetViewAngle(double v);
	double GetParallelScale() const;
	void SetParallelScale(double s);

	void Azimuth(double a);
	void Elevation(double e);
	void Yaw(double y);
	void Pitch(double p);

	void AutoAzimuth(double a, unsigned int duration);
	void AutoElevation(double a, unsigned int duration);
	void AutoYaw(double a, unsigned int duration);
	void AutoPitch(double a, unsigned int duration);
	void StopAnimation();

	bool StartRecording(const std::string& output, unsigned int duration, int quality, const char* fourcc);
	bool EndRecording();

	void FocusCenterOfActors();
	void ResetCameraView();

	vtkRenderer* GetRenderer();
	vtkRenderWindow* GetRenderWindow();

	const std::vector<AbstractActor*>& GetActors() const;

	void SetParallelProjection(bool b);
	bool GetParallelProjection() const;

	//CubeAxes3D
	void SetAxesVisibility(bool b) { m_cube_axes->SetVisibility(b); }
	bool GetAxesVisibility() const { return m_cube_axes->GetVisibility() != 0; }

#define CUBEAXESMACROXYZ2(Head, Foot, Type) \
	void Set##Head##X##Foot(Type b) { m_cube_axes->Set##Head##X##Foot(b); }\
	void Set##Head##Y##Foot(Type b) { m_cube_axes->Set##Head##Y##Foot(b); }\
	void Set##Head##Z##Foot(Type b) { m_cube_axes->Set##Head##Z##Foot(b); }\
	Type Get##Head##X##Foot() const { return m_cube_axes->Get##Head##X##Foot(); }\
	Type Get##Head##Y##Foot() const { return m_cube_axes->Get##Head##Y##Foot(); }\
	Type Get##Head##Z##Foot() const { return m_cube_axes->Get##Head##Z##Foot(); }
#define CUBEAXESMACROXYZ(Foot, Type) \
	void SetX##Foot(Type b) { m_cube_axes->SetX##Foot(b); }\
	void SetY##Foot(Type b) { m_cube_axes->SetY##Foot(b); }\
	void SetZ##Foot(Type b) { m_cube_axes->SetZ##Foot(b); }\
	Type GetX##Foot() const { return m_cube_axes->GetX##Foot(); }\
	Type GetY##Foot() const { return m_cube_axes->GetY##Foot(); }\
	Type GetZ##Foot() const { return m_cube_axes->GetZ##Foot(); }
#define CUBEAXESMACRO(Func, Type) \
	void Set##Func(Type t) { m_cube_axes->Set##Func(t); }\
	Type Get##Func() const { return m_cube_axes->Get##Func(); }
#define CUBEAXESMACROXYZARRAY3(Head, Type) \
	void Set##Head##X(Type t1, Type t2, Type t3) { m_cube_axes->Set##Head##X(t1, t2, t3); }\
	void Set##Head##Y(Type t1, Type t2, Type t3) { m_cube_axes->Set##Head##Y(t1, t2, t3); }\
	void Set##Head##Z(Type t1, Type t2, Type t3) { m_cube_axes->Set##Head##Z(t1, t2, t3); }\
	std::array<Type, 3> Get##Head##X() const { Type* t = m_cube_axes->Get##Head##X(); return std::array<Type, 3>{ t[0], t[1], t[2]}; }\
	std::array<Type, 3> Get##Head##Y() const { Type* t = m_cube_axes->Get##Head##Y(); return std::array<Type, 3>{ t[0], t[1], t[2]}; }\
	std::array<Type, 3> Get##Head##Z() const { Type* t = m_cube_axes->Get##Head##Z(); return std::array<Type, 3>{ t[0], t[1], t[2]}; }
#define CUBEAXESMACROARRAY3(Func, Type) \
	void Set##Func(Type t1, Type t2, Type t3) { m_cube_axes->Set##Func(t1, t2, t3); }\
	std::array<Type, 3> Get##Func() const { Type* t = m_cube_axes->Get##Func(); return std::array<Type, 3>{ t[0], t[1], t[2]}; }
#define CUBEAXESPROPMACROXYZ(Func, Type) \
	void SetX##Func(Type t)\
	{\
		m_cube_axes->GetXAxesLinesProperty()->Set##Func(t);\
		m_cube_axes->GetXAxesGridlinesProperty()->Set##Func(t);\
		m_cube_axes->GetXAxesInnerGridlinesProperty()->Set##Func(t);\
	}\
	void SetY##Func(Type t)\
	{\
		m_cube_axes->GetYAxesLinesProperty()->Set##Func(t);\
		m_cube_axes->GetYAxesGridlinesProperty()->Set##Func(t);\
		m_cube_axes->GetYAxesInnerGridlinesProperty()->Set##Func(t);\
	}\
	void SetZ##Func(Type t)\
	{\
		m_cube_axes->GetZAxesLinesProperty()->Set##Func(t);\
		m_cube_axes->GetZAxesGridlinesProperty()->Set##Func(t);\
		m_cube_axes->GetZAxesInnerGridlinesProperty()->Set##Func(t);\
	}
#define CUBEAXESPROPMACROXYZARRAY3(Func, Type) \
	void SetX##Func(Type t1, Type t2, Type t3)\
	{\
		m_cube_axes->GetXAxesLinesProperty()->Set##Func(t1, t2, t3);\
		m_cube_axes->GetXAxesGridlinesProperty()->Set##Func(t1, t2, t3);\
		m_cube_axes->GetXAxesInnerGridlinesProperty()->Set##Func(t1, t2, t3);\
	}\
	void SetY##Func(Type t1, Type t2, Type t3)\
	{\
		m_cube_axes->GetYAxesLinesProperty()->Set##Func(t1, t2, t3);\
		m_cube_axes->GetYAxesGridlinesProperty()->Set##Func(t1, t2, t3);\
		m_cube_axes->GetYAxesInnerGridlinesProperty()->Set##Func(t1, t2, t3);\
	}\
	void SetZ##Func(Type t1, Type t2, Type t3)\
	{\
		m_cube_axes->GetZAxesLinesProperty()->Set##Func(t1, t2, t3);\
		m_cube_axes->GetZAxesGridlinesProperty()->Set##Func(t1, t2, t3);\
		m_cube_axes->GetZAxesInnerGridlinesProperty()->Set##Func(t1, t2, t3);\
	}
#define CUBEAXESTEXTPROPMACROXYZ(Func, Type)\
	void SetXText##Func(Type t)\
	{\
		m_cube_axes->GetTitleTextProperty(0)->Set##Func(t);\
		m_cube_axes->GetLabelTextProperty(0)->Set##Func(t);\
	}\
	void SetYText##Func(Type t)\
	{\
		m_cube_axes->GetTitleTextProperty(1)->Set##Func(t);\
		m_cube_axes->GetLabelTextProperty(1)->Set##Func(t);\
	}\
	void SetZText##Func(Type t)\
	{\
		m_cube_axes->GetTitleTextProperty(2)->Set##Func(t);\
		m_cube_axes->GetLabelTextProperty(2)->Set##Func(t);\
	}
#define CUBEAXESTEXTPROPMACROXYZARRAY3(Func, Type)\
	void SetXText##Func(Type t1, Type t2, Type t3)\
	{\
		m_cube_axes->GetTitleTextProperty(0)->Set##Func(t1, t2, t3);\
		m_cube_axes->GetLabelTextProperty(0)->Set##Func(t1, t2, t3);\
	}\
	void SetYText##Func(Type t1, Type t2, Type t3)\
	{\
		m_cube_axes->GetTitleTextProperty(1)->Set##Func(t1, t2, t3);\
		m_cube_axes->GetLabelTextProperty(1)->Set##Func(t1, t2, t3);\
	}\
	void SetZText##Func(Type t1, Type t2, Type t3)\
	{\
		m_cube_axes->GetTitleTextProperty(2)->Set##Func(t1, t2, t3);\
		m_cube_axes->GetLabelTextProperty(2)->Set##Func(t1, t2, t3);\
	}

	CUBEAXESMACROXYZ(AxisLabelVisibility, bool)
	CUBEAXESMACROXYZ(AxisTickVisibility, bool)
	CUBEAXESMACROXYZ(AxisMinorTickVisibility, bool)
	CUBEAXESMACROXYZ2(Draw, Gridlines, bool)
	CUBEAXESMACROXYZ2(Draw, InnerGridlines, bool)
	CUBEAXESMACROXYZ2(Draw, Gridpolys, bool)
	CUBEAXESMACRO(TickLocation, int)//0:inside, 1:outsize, 2:both
	CUBEAXESMACRO(FlyMode, int)//0:outer_edges, 1:closest_triad, 2:furthest_triad, 3:static_triad, 4:static_edges
	CUBEAXESMACROXYZ(Title, const char*)
	CUBEAXESMACROXYZ(Units, const char*)
	CUBEAXESMACROXYZ(LabelFormat, const char*)
	CUBEAXESMACRO(Inertia, int)
	CUBEAXESMACRO(CornerOffset, double)
	CUBEAXESMACRO(DistanceLODThreshold, double)
	CUBEAXESMACRO(EnableViewAngleLOD, bool)
	CUBEAXESMACRO(ViewAngleLODThreshold, double)
	CUBEAXESMACROXYZ(AxisVisibility, bool)
	CUBEAXESMACRO(UseTextActor3D, bool)
	CUBEAXESMACRO(Use2DMode, bool)
	CUBEAXESMACROXYZARRAY3(AxisBaseFor, double)
	CUBEAXESMACROARRAY3(AxisOrigin, double)
	CUBEAXESMACRO(UseAxisOrigin, bool)
	CUBEAXESMACRO(GridLineLocation, int)//0:all_gridlines, 1:closest_gridlines, 2:furthest_gridlines
	CUBEAXESMACRO(StickyAxes, bool)
	CUBEAXESMACRO(CenterStickyAxes, bool)
	CUBEAXESPROPMACROXYZARRAY3(Color, double)
	CUBEAXESTEXTPROPMACROXYZARRAY3(Color, double)
	CUBEAXESTEXTPROPMACROXYZ(Frame, bool)
	CUBEAXESTEXTPROPMACROXYZ(FrameWidth, int)
	CUBEAXESTEXTPROPMACROXYZARRAY3(FrameColor, double)

#undef CUBEAXESMACRO
#undef CUBEAXZESMACROXYZ
#undef CUBEAXZESMACROXYZ2
#undef CUBEAXESMACROARRAY3
#undef CUBEAXESMACROXYZARRAY3
#undef CUBEAXESPROPMACROXYZARRAY3
#undef CUBEAXESTEXTPROPMACROXYZARRAY3

	//LegendScale
	void SetLegendScaleVisibility(bool b)
	{
		m_legend_scale->SetLegendVisibility(b);
		m_legend_scale->SetTopAxisVisibility(b);
		m_legend_scale->SetBottomAxisVisibility(b);
		m_legend_scale->SetRightAxisVisibility(b);
		m_legend_scale->SetLeftAxisVisibility(b);
	}
	bool GetLegendScaleVisibility() const { return m_legend_scale->GetLegendVisibility(); }

	vtkCamera* GetCamera() { return m_camera; }

	//void ExportU3D(const std::string& output) const;
	void ExportVRML(const std::string& output) const;
	void ExportX3D(const std::string& output) const;
	void ExportObj(const std::string& output) const;

	void Terminate();

	void UpdateRange();

	std::array<std::pair<double, double>, 3> GetRange() const;

protected:

	//void InitRange();

	template <class ...Type, class ...Args, class Func>
	void ApplyToActors(const Func& f, Args&& ...args);
	template <class ...Type, class ...Args, class Func>
	void ApplyToActor(int index, const Func& f, Args&& ...args);
	template <class TypeHead, class ...TypeBody, class ...Args, class Func>
	void ApplyIf(AbstractActor* actor, const Func& f, Args&& ...args);
	template <class ...Args, class Func>
	void ApplyIf(AbstractActor* actor, const Func& f, Args&& ...args);

	//void SetDepthPeeling();

	std::vector<AbstractActor*> m_actors;
	std::vector<AbstractPagedActor*> m_paged_actors;
	void PrepareRender();
	unsigned long m_prepare_render_observer;

	vtkRenderer* m_renderer;
	//vtkRenderWindow* m_render_window;
	vtkRenderWindow* m_render_window;
	vtkRenderWindowInteractor* m_interactor;

	vtkCubeAxesActor* m_cube_axes;
	//vtkCubeAxesActor2D* m_cube_axes2D;
	vtkLegendScaleActor *m_legend_scale;

	vtkCamera* m_camera;
	InteractorStyle* m_interactor_style;

	Animation* m_animation;
	int m_animation_id;

	MovieWriter* m_movie_writer;
	int m_movie_writer_id;

	//double m_xmin, m_xmax;
	//double m_ymin, m_ymax;
	//double m_zmin, m_zmax;
	//std::array<double, 3> mOrigin;
	//std::array<double, 3> mWidth;
};

template <class T>
	requires std::derived_from<std::remove_cvref_t<T>, AbstractActor>
size_t Renderer::AddActor(T&& actor)
{
	T* ptr = new T(std::move(actor));
	return AddActor(ptr);
}

template <class ...Type, class ...Args, class Func>
void Renderer::ApplyToActors(const Func& f, Args&& ...args)
{
	for (auto p : GetAllActors())
	{
		ApplyIf<Type...>(p, f, std::forward<Args>(args)...);
	}
}
template <class ...Type, class ...Args, class Func>
void Renderer::ApplyToActor(int index, const Func& f, Args&& ...args)
{
	ApplyIf<Type...>(m_actors[index], f, std::forward<Args>(args)...);
}

template <class TypeHead, class ...TypeBody, class ...Args, class Func>
void Renderer::ApplyIf(AbstractActor* actor, const Func& f, Args&&... args)
{
	TypeHead* p = dynamic_cast<TypeHead*>(actor);
	if (p != nullptr) return f(p, std::forward<Args>(args)...);
	return ApplyIf<TypeBody...>(actor, f, std::forward<Args>(args)...);
}
template <class ...Args, class Func>
void Renderer::ApplyIf(AbstractActor* /*actor*/, const Func& /*f*/, Args&& .../*args*/)
{}

}
}

#endif
