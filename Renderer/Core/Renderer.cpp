#include <Renderer/Actor/Volume.h>
#include <Renderer/Core/Renderer.h>
#include <vtkDepthSortPolyData.h>
#include <vtkVRMLExporter.h>
#include <vtkX3DExporter.h>
#include <vtkOBJExporter.h>
#ifdef _MSC_VER
// VTKの出力先を切り替えるMSVC版でのみWindows用ヘッダが必要になる。
#include <vtkWin32OutputWindow.h>
#endif
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <Renderer/Actor/Actor2D.h>

namespace adapt
{

namespace renderer
{

Animation* Animation::New(vtkCamera* camera, vtkRenderer* renderer)
{
	Animation *cb = new Animation;
	cb->InitializeObjectBase();
	//cb->TimerCount = 0;
	cb->m_camera = camera;
	cb->m_renderer = renderer;
	cb->m_aeyp = -1;
	cb->m_degree = 1;
	return cb;
}

Animation::~Animation()
{}

void Animation::Execute(vtkObject *caller, unsigned long /*eventId*/,
						void * vtkNotUsed(call_data))
{
	//if (vtkCommand::TimerEvent == eventId)
	//{
	//	++this->TimerCount;
	//}
	//std::cout << this->TimerCount << std::endl;
	//actor->SetPosition(this->TimerCount, this->TimerCount, 0);
	switch (m_aeyp)
	{
	case 0: m_camera->Azimuth(m_degree); break;
	case 1: m_camera->Elevation(m_degree); break;
	case 2: m_camera->Yaw(m_degree); break;
	case 3: m_camera->Pitch(m_degree); break;
	}
	m_camera->OrthogonalizeViewUp();
	vtkRenderWindowInteractor *iren = vtkRenderWindowInteractor::SafeDownCast(caller);
	m_renderer->ResetCameraClippingRange();
	iren->GetRenderWindow()->Render();
}

void Animation::SetParam(int aeyp, double degree)
{
	m_aeyp = aeyp;
	m_degree = degree;
}

MovieWriter* MovieWriter::New(vtkRenderWindow* rw, const std::string& format)
{
	MovieWriter* res = new MovieWriter();
	res->InitializeObjectBase();
	res->m_wti_filter = vtkWindowToImageFilter::New();
	res->m_wti_filter->SetInput(rw);
	res->m_format = -1;
	if (format == "") res->m_format = -1;
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	else if (format == "AVI")
	{
		res->m_format = 0;
		res->m_avi_writer = vtkAVIWriter::New();
		res->m_avi_writer->SetInputConnection(res->m_wti_filter->GetOutputPort());
	}
#endif
	res->m_recording = false;
	//res->m_avi_writer->SetQuality(2);
	//res->m_avi_writer->SetCompressorFourCC("H264");
	return res;
}

MovieWriter::~MovieWriter()
{
	switch (m_format)
	{
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	case 0: m_avi_writer->Delete(); break;
#endif
	default: break;
	}
	m_wti_filter->Delete();
}
void MovieWriter::SetFrameRate(double rate)
{
	switch (m_format)
	{
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	case 0: m_avi_writer->SetRate(rate); break;
#endif
	default: break;
	}
}
void MovieWriter::SetCompressor(const char* c)
{
	switch (m_format)
	{
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	case 0: m_avi_writer->SetCompressorFourCC(c); break;
#endif
	default: break;
	}
}
void MovieWriter::SetQuality(int q)
{
	switch (m_format)
	{
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	case 0: m_avi_writer->SetQuality(q); break;
#endif
	default: break;
	}
}
bool MovieWriter::StartRecording(const std::string& output)
{
	if (m_recording) return false;
	m_recording = true;
	switch (m_format)
	{
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	case 0:
		m_avi_writer->SetFileName(output.c_str());
		int w[6]; m_avi_writer->GetInputAlgorithm(0, 0)->UpdateInformation();
		m_avi_writer->GetInputInformation(0, 0)->Get(vtkStreamingDemandDrivenPipeline::WHOLE_EXTENT(), w);
		std::cout << std::format("{} {} {} {} {} {}\n", w[0], w[1], w[2], w[3], w[4], w[5]);
		m_avi_writer->Start();
		break;
#endif
	default: break;
	}

	return true;
}
void MovieWriter::Execute(vtkObject* /*caller*/, unsigned long /*eventId*/,
						void * vtkNotUsed(call_data))
{
	if (!m_recording) return;
	m_wti_filter->Modified();
	switch (m_format)
	{
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	case 0: m_avi_writer->Write(); break;
#endif
	default: break;
	}
}
bool MovieWriter::EndRecording()
{
	if (!m_recording) return false;
	switch (m_format)
	{
#ifdef VTK_USE_VIDEO_FOR_WINDOWS
	case 0: m_avi_writer->End(); break;
#endif
	default: break;
	}
	m_recording = false;
	return true;
}


Renderer::Renderer()
	: m_interactor_style(nullptr),
	m_renderer(nullptr), m_render_window(nullptr), m_interactor(nullptr),
	m_animation(nullptr), m_animation_id(-1), m_movie_writer(nullptr), m_movie_writer_id(-1)
{
	m_renderer = vtkRenderer::New();

#ifdef _MSC_VER
	//vtkObject::GlobalWarningDisplayOff();
	vtkSmartPointer<vtkWin32OutputWindow> output_window = vtkSmartPointer<vtkWin32OutputWindow>::New();
	output_window->SetDisplayMode(vtkOutputWindow::ALWAYS_STDERR);
	vtkOutputWindow::SetInstance(output_window);
#endif
	//m_render_window = vtkGenericOpenGLRenderWindow::New();
	//m_render_window->AddRenderer(m_renderer);
	//m_render_window->SetSize(1280, 800);

	m_camera = vtkCamera::New();
	m_renderer->SetActiveCamera(m_camera);
	m_renderer->SetBackground(0.2, 0.2, 0.2);
	m_cube_axes = vtkCubeAxesActor::New();
	m_cube_axes->SetCamera(m_camera);
	m_cube_axes->SetFlyModeToStaticTriad();
	//m_cube_axes->SetUse2DMode(true);
	m_cube_axes->SetXTitle("X");
	m_cube_axes->SetYTitle("Y");
	m_cube_axes->SetZTitle("Z");

	//m_cube_axes->SetStickyAxes(true);
	//m_cube_axes->SetCenterStickyAxes(true);
	//m_cube_axes2D = vtkCubeAxesActor2D::New();
	//m_cube_axes2D->SetCamera(m_camera);
	m_renderer->AddViewProp(m_cube_axes);
	m_legend_scale = vtkLegendScaleActor::New();
	m_legend_scale->SetLabelModeToDistance();
	m_legend_scale->SetRightBorderOffset(100);
	m_legend_scale->SetLeftBorderOffset(100);
	SetLegendScaleVisibility(false);
	m_renderer->AddViewProp(m_legend_scale);
	//InitRange();
	UpdateRange();
	m_prepare_render_observer = m_renderer->AddObserver(vtkCommand::StartEvent, this, &Renderer::PrepareRender);
}
Renderer::~Renderer()
{
	m_renderer->RemoveObserver(m_prepare_render_observer);
	m_renderer->Delete();
	m_camera->Delete();
	m_legend_scale->Delete();
	m_cube_axes->Delete();
	//m_cube_axes2D->Delete();
	if (m_animation) m_animation->Delete();
	if (m_movie_writer) m_movie_writer->Delete();
	if (m_interactor) m_interactor->Delete();
	if (m_interactor_style) m_interactor_style->Delete();
	if (m_render_window) m_render_window->Delete();
	for (auto p : m_actors) delete p;
	for (auto p : m_paged_actors) delete p;
}

std::size_t Renderer::AddActor(AbstractActor* ap_polygon, bool reset_camera)
{
	if (!ap_polygon) throw std::invalid_argument("Actor must not be null");
	for (auto p : m_paged_actors)
		if (p->GetActor() == ap_polygon) throw std::invalid_argument("Actor belongs to a paged actor");
	auto existing = std::find(m_actors.begin(), m_actors.end(), ap_polygon);
	if (existing != m_actors.end()) return existing - m_actors.begin();
	bool flag = m_actors.empty() && m_paged_actors.empty();
	if (!m_interactor) SetRenderWindowInteractor(vtkRenderWindowInteractor::New());
	if (!m_interactor_style) SetInteractorStyle(InteractorStyle::New());
	if (!m_render_window) SetRenderWindow(vtkRenderWindow::New());
	if (!m_animation) m_animation = Animation::New(m_camera, m_renderer);
	if (!m_movie_writer) m_movie_writer = MovieWriter::New(m_render_window);
	size_t res = m_actors.size();
	m_actors.push_back(ap_polygon);
	ap_polygon->SetCamera(m_camera);
	m_renderer->AddActor(ap_polygon->GetActor());
	UpdateRange();
	if (flag && reset_camera) ResetCameraView();
	return res;
}
std::size_t Renderer::AddActors(const std::vector<AbstractActor*>& actors)
{
	const auto index = m_actors.size();
	for (auto actor : actors) AddActor(actor);
	return index;
}
void Renderer::RemoveActor(std::size_t index)
{
	if (index >= m_actors.size())
	{
		std::cerr << "ERROR : Polygon Index is out of range." << std::endl;
		return;
	}
	AbstractActor* polygon = m_actors[index];
	m_renderer->RemoveActor(polygon->GetActor());
	m_actors.erase(m_actors.begin() + index);
	delete polygon;
	UpdateRange();
}
void Renderer::RemoveActor(const AbstractActor* polygon)
{
	std::size_t index = 0;
	for (auto& p : m_actors)
	{
		if (p != polygon) { ++index; continue; }
		return RemoveActor(index);
	}
	std::cerr << "ERROR : Polygon not found." << std::endl;
}
void Renderer::RemoveAllActors()
{
	for (auto& p : m_actors)
	{
		m_renderer->RemoveActor(p->GetActor());
		delete p;
	}
	m_actors.clear();
	UpdateRange();
}
void Renderer::ExcludeActor(std::size_t index)
{
	if (index >= m_actors.size())
	{
		std::cerr << "ERROR : Polygon Index is out of range." << std::endl;
		return;
	}
	AbstractActor* polygon = m_actors[index];
	m_renderer->RemoveActor(polygon->GetActor());
	m_actors.erase(m_actors.begin() + index);
	UpdateRange();
}
void Renderer::ExcludeActor(const AbstractActor* polygon)
{
	std::size_t index = 0;
	for (auto& p : m_actors)
	{
		if (p != polygon) { ++index; continue; }
		return ExcludeActor(index);
	}
	std::cerr << "ERROR : Polygon not found." << std::endl;
}
void Renderer::ExcludeAllActors()
{
	for (auto p : m_actors) m_renderer->RemoveActor(p->GetActor());
	m_actors.clear();
	UpdateRange();
}

std::size_t Renderer::AddPagedActor(AbstractPagedActor* actor, bool reset_camera)
{
	if (!actor || !actor->GetActor()) throw std::invalid_argument("Paged actor must have an actor");
	auto existing = std::find(m_paged_actors.begin(), m_paged_actors.end(), actor);
	if (existing != m_paged_actors.end()) return existing - m_paged_actors.begin();
	for (auto p : GetAllActors())
		if (p == actor->GetActor()) throw std::invalid_argument("Actor is already owned by the renderer");
	const bool first = m_actors.empty() && m_paged_actors.empty();
	if (!m_interactor) SetRenderWindowInteractor(vtkRenderWindowInteractor::New());
	if (!m_interactor_style) SetInteractorStyle(InteractorStyle::New());
	if (!m_render_window) SetRenderWindow(vtkRenderWindow::New());
	if (!m_animation) m_animation = Animation::New(m_camera, m_renderer);
	if (!m_movie_writer) m_movie_writer = MovieWriter::New(m_render_window);
	const auto index = m_paged_actors.size();
	m_paged_actors.push_back(actor);
	actor->GetActor()->SetCamera(m_camera);
	m_renderer->AddActor(actor->GetActor()->GetActor());
	UpdateRange();
	if (first && reset_camera) ResetCameraView();
	return index;
}

std::size_t Renderer::AddPagedActors(const std::vector<AbstractPagedActor*>& actors)
{
	const auto index = m_paged_actors.size();
	for (auto actor : actors) AddPagedActor(actor);
	return index;
}

void Renderer::ExcludePagedActor(std::size_t index)
{
	if (index >= m_paged_actors.size()) throw std::out_of_range("Paged actor index");
	m_renderer->RemoveActor(m_paged_actors[index]->GetActor()->GetActor());
	m_paged_actors.erase(m_paged_actors.begin() + index);
	UpdateRange();
}

void Renderer::ExcludePagedActor(const AbstractPagedActor* actor)
{
	auto it = std::find(m_paged_actors.begin(), m_paged_actors.end(), actor);
	if (it != m_paged_actors.end()) ExcludePagedActor(static_cast<std::size_t>(it - m_paged_actors.begin()));
}

void Renderer::RemovePagedActor(std::size_t index)
{
	auto actor = m_paged_actors.at(index);
	ExcludePagedActor(index);
	delete actor;
}

void Renderer::RemovePagedActor(const AbstractPagedActor* actor)
{
	auto it = std::find(m_paged_actors.begin(), m_paged_actors.end(), actor);
	if (it != m_paged_actors.end()) RemovePagedActor(static_cast<std::size_t>(it - m_paged_actors.begin()));
}

void Renderer::ExcludeAllPagedActors()
{
	for (auto p : m_paged_actors) m_renderer->RemoveActor(p->GetActor()->GetActor());
	m_paged_actors.clear();
	UpdateRange();
}

void Renderer::RemoveAllPagedActors()
{
	for (auto p : m_paged_actors)
	{
		m_renderer->RemoveActor(p->GetActor()->GetActor());
		delete p;
	}
	m_paged_actors.clear();
	UpdateRange();
}

const std::vector<AbstractPagedActor*>& Renderer::GetPagedActors() const
{
	return m_paged_actors;
}

std::vector<AbstractActor*> Renderer::GetAllActors() const
{
	auto actors = m_actors;
	for (auto p : m_paged_actors) actors.push_back(p->GetActor());
	return actors;
}

void Renderer::PrepareRender()
{
	// Also runs for VTK interactor, animation and direct render-window renders.
	// Do not call Update(): it reloads page data and discards edits to the current page.
	UpdateRange();
	m_renderer->ResetCameraClippingRange();
}

void Renderer::Render(bool b)
{
	if (!m_interactor) SetRenderWindowInteractor(vtkRenderWindowInteractor::New());
	if (!m_interactor_style) SetInteractorStyle(InteractorStyle::New());
	if (!m_render_window) SetRenderWindow(vtkRenderWindow::New());
	if (!m_animation) m_animation = Animation::New(m_camera, m_renderer);
	if (!m_movie_writer) m_movie_writer = MovieWriter::New(m_render_window);
	m_interactor->TerminateApp();

	m_interactor_style->SetRenderer(this);

	m_interactor->Initialize();
	m_renderer->ResetCameraClippingRange();
	m_render_window->Render();
	if (b) m_interactor->Start();
}
void Renderer::Refresh()
{
	//m_render_window->Render();
	m_renderer->ResetCameraClippingRange();
	m_render_window->Render();
}
void Renderer::Modified()
{
	UpdateRange();
}
void Renderer::StartInteractor()
{
	m_interactor->Start();
}
void Renderer::EnableDepthPeeling(bool a_depth_peeling)
{
	// 1. Use a render window with alpha bits (as initial value is 0 (false)):
	m_render_window->SetAlphaBitPlanes(a_depth_peeling);
	// 2. Force to not pick a framebuffer with a multisample buffer
	// (as initial value is 8):
	m_render_window->SetMultiSamples(a_depth_peeling ? 0 : 8);
	// 3. Choose to use depth peeling (if supported) (initial value is 0 (false)):
	m_renderer->SetUseDepthPeeling(a_depth_peeling);
}
void Renderer::SetOcclusionRatio(double a_occulusion_ratio)
{
	// - Set the occlusion ratio (initial value is 0.0, exact image):
	m_renderer->SetOcclusionRatio(a_occulusion_ratio);
}
void Renderer::SetMaxPeels(int a_max_peels)
{
	// 4. Set depth peeling parameters
	// - Set the maximum number of rendering passes (initial value is 4):
	m_renderer->SetMaximumNumberOfPeels(a_max_peels);
}
void Renderer::SetRenderWindow(vtkRenderWindow* rw)
{
	if (m_render_window)
	{
		std::cerr << "WARNING : vtkRenderWindows has already been set, argument will be ignored." << std::endl;
		return;
	}
	if (!m_interactor) SetRenderWindowInteractor(vtkRenderWindowInteractor::New());
	m_render_window = rw;
	m_render_window->AddRenderer(m_renderer);
	m_interactor->SetRenderWindow(m_render_window);
	//m_render_window->SetSize(1280, 800);
}
void Renderer::SetRenderWindowInteractor(vtkRenderWindowInteractor* iren)
{
	if (m_interactor)
	{
		std::cerr << "WARNING : vtkRenderWindowInteractor has already been set, argument will be ignored." << std::endl;
		return;
	}
	m_interactor = iren;
	//m_interactor_style->SetCamera(m_camera);
}
void Renderer::SetInteractorStyle(InteractorStyle* a_interactor_style)
{
	if (m_interactor_style)
	{
		std::cerr << "WARNING : InteractorStyle has already been set, argument will be ignored." << std::endl;
		return;
	}
	if (!m_interactor) SetRenderWindowInteractor(vtkRenderWindowInteractor::New());
	m_interactor_style = a_interactor_style;
	//m_interactor_style->SetCamera(m_camera);
	m_interactor_style->SetRenderer(this);
	m_interactor->SetInteractorStyle(m_interactor_style);
}
void Renderer::SetWindowSize(unsigned int x, unsigned int y)
{
	m_render_window->SetSize(x, y);
}
void Renderer::SetBackground(double r, double g, double b)
{
	m_renderer->SetBackground(r, g, b);
}
void Renderer::SetBackground2(double r, double g, double b)
{
	m_renderer->SetBackground2(r, g, b);
	m_renderer->SetGradientBackground(true);
}
void Renderer::SetLightingAll(bool b)
{
	auto f = [](auto* p, bool b) { p->SetLighting(b); };
	ApplyToActors<Polygon, VolumeActor>(f, b);
}
void Renderer::SetLighting(bool b, int index)
{
	auto f = [](auto* p, bool b) { p->SetLighting(b); };
	ApplyToActor<Polygon, VolumeActor>(index, f, b);
}
void Renderer::InvertLightingAll()
{
	auto f = [](auto* p) { p->InvertLighting(); };
	ApplyToActors<Polygon, VolumeActor>(f);
}
void Renderer::InvertLighting(int index)
{
	auto f = [](auto* p) { p->InvertLighting(); };
	ApplyToActor<Polygon, VolumeActor>(index, f);
}

void Renderer::SetOpacityAll(float o)
{
	auto f = [](auto* p, float o) { p->SetOpacity(o); };
	ApplyToActors<Polygon, VolumeActor>(f, o);
}
void Renderer::SetOpacity(float o, int index)
{
	auto f = [](auto* p, float o) { p->SetOpacity(o); };
	ApplyToActor<Polygon, VolumeActor>(index, f, o);
}
void Renderer::IncreaseOpacityAll(float o)
{
	auto f = [](auto* p, float o) { p->IncreaseOpacity(o); };
	ApplyToActors<Polygon, VolumeActor>(f, o);
}
void Renderer::IncreaseOpacity(float o, int index)
{
	auto f = [](auto* p, float o) { p->IncreaseOpacity(o); };
	ApplyToActor<Polygon, VolumeActor>(index, f, o);
}
std::array<double, 3> Renderer::GetFocalPoint() const
{
	std::array<double, 3> p;
	m_camera->GetFocalPoint(p.data());
	return p;
}
void Renderer::SetFocalPoint(double x, double y, double z)
{
	m_camera->SetFocalPoint(x, y, z);
}
std::array<double, 3> Renderer::GetCameraPosition() const
{
	std::array<double, 3> p;
	m_camera->GetPosition(p.data());
	return p;
}
void Renderer::SetCameraPosition(double x, double y, double z)
{
	m_camera->SetPosition(x, y, z);
}
double Renderer::GetRoll() const
{
	return m_camera->GetRoll();
}
void Renderer::SetRoll(double r)
{
	m_camera->SetRoll(r);
}
double Renderer::GetViewAngle() const
{
	return m_camera->GetViewAngle();
}
void Renderer::SetViewAngle(double v)
{
	m_camera->SetViewAngle(v);
}
double Renderer::GetParallelScale() const
{
	return m_camera->GetParallelScale();
}
void Renderer::SetParallelScale(double s)
{
	m_camera->SetParallelScale(s);
}
void Renderer::Azimuth(double a)
{
	m_camera->Azimuth(a);
	m_camera->OrthogonalizeViewUp();
}
void Renderer::Elevation(double e)
{
	m_camera->Elevation(e);
	m_camera->OrthogonalizeViewUp();
}
void Renderer::Yaw(double y)
{
	m_camera->Yaw(y);
	m_camera->OrthogonalizeViewUp();
}
void Renderer::Pitch(double p)
{
	m_camera->Pitch(p);
	m_camera->OrthogonalizeViewUp();
}
void Renderer::AutoAzimuth(double a, unsigned int duration)
{
	if (m_animation_id != -1) return;
	m_animation->SetParam(0, a);
	m_interactor->AddObserver(vtkCommand::TimerEvent, m_animation);
	m_animation_id = m_interactor->CreateRepeatingTimer(duration);
}
void Renderer::AutoElevation(double a, unsigned int duration)
{
	if (m_animation_id != -1) return;
	m_animation->SetParam(1, a);
	m_interactor->AddObserver(vtkCommand::TimerEvent, m_animation);
	m_animation_id = m_interactor->CreateRepeatingTimer(duration);
}
void Renderer::AutoYaw(double a, unsigned int duration)
{
	if (m_animation_id != -1) return;
	m_animation->SetParam(2, a);
	m_interactor->AddObserver(vtkCommand::TimerEvent, m_animation);
	m_animation_id = m_interactor->CreateRepeatingTimer(duration);
}
void Renderer::AutoPitch(double a, unsigned int duration)
{
	if (m_animation_id != -1) return;
	m_animation->SetParam(3, a);
	m_interactor->AddObserver(vtkCommand::TimerEvent, m_animation);
	m_animation_id = m_interactor->CreateRepeatingTimer(duration);
}
void Renderer::StopAnimation()
{
	if (m_animation_id == -1) return;
	m_interactor->DestroyTimer(m_animation_id);
	m_interactor->RemoveObserver(m_animation);
	m_animation_id = -1;
}
bool Renderer::StartRecording(const std::string& output, unsigned int duration, int quality, const char* fourcc)
{
	if (m_movie_writer_id != -1) return false;
	m_movie_writer->SetFrameRate(1000. / duration);
	m_movie_writer->SetQuality(quality);
	m_movie_writer->SetCompressor(fourcc);
	m_movie_writer->StartRecording(output);
	m_interactor->AddObserver(vtkCommand::TimerEvent, m_movie_writer);
	m_movie_writer_id = m_interactor->CreateRepeatingTimer(duration);
	return true;
}
bool Renderer::EndRecording()
{
	if (m_movie_writer_id == -1) return false;
	m_interactor->DestroyTimer(m_movie_writer_id);
	m_interactor->RemoveObserver(m_movie_writer);
	m_movie_writer_id = -1;
	m_movie_writer->EndRecording();
	return true;
}

void Renderer::FocusCenterOfActors()
{
	auto c = GetCameraPosition();
	m_interactor_style->Focus(c[0], c[1], c[2]);
}
void Renderer::ResetCameraView()
{
	m_interactor_style->UnscaledXYPlaneView();
}
vtkRenderer* Renderer::GetRenderer()
{
	return m_renderer;
}
vtkRenderWindow* Renderer::GetRenderWindow()
{
	return m_render_window;
}

const std::vector<AbstractActor*>& Renderer::GetActors() const
{
	return m_actors;
}
void Renderer::SetParallelProjection(bool b)
{
	m_camera->SetParallelProjection(b);
}
bool Renderer::GetParallelProjection() const
{
	return m_camera->GetParallelProjection() != 0;
}
void Renderer::UpdateRange()
{
	auto range = GetRange();
	m_cube_axes->SetBounds(range[0].first, range[0].second,
							range[1].first, range[1].second,
							range[2].first, range[2].second);
}
std::array<std::pair<double, double>, 3> Renderer::GetRange() const
{
	std::array<std::pair<double, double>, 3> res;
	for (auto& r : res) r = { std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest() };
	bool found = false;
	for (auto actor : GetAllActors())
	{
		// Empty data and 2D props have invalid or absent bounds.
		if (!actor->GetActor()->GetBounds() && !dynamic_cast<Actor2D*>(actor)) continue;
		const auto x = actor->GetXrange(), y = actor->GetYrange(), z = actor->GetZrange();
		const double bounds[] = { x.first, x.second, y.first, y.second, z.first, z.second };
		bool valid = true;
		for (int i = 0; i < 3; ++i)
			valid = valid && std::isfinite(bounds[2*i]) && std::isfinite(bounds[2*i+1]) && bounds[2*i] <= bounds[2*i+1];
		if (!valid) continue;
		found = true;
		for (int i = 0; i < 3; ++i)
		{
			res[i].first = std::min(res[i].first, bounds[2*i]);
			res[i].second = std::max(res[i].second, bounds[2*i+1]);
		}
	}
	if (!found) for (auto& r : res) r = { -1, 1 };
	return res;
}
void Renderer::ExportVRML(const std::string& output) const
{
	vtkVRMLExporter* exp = vtkVRMLExporter::New();
	exp->SetRenderWindow(m_render_window);
	exp->SetFileName(output.c_str());
	exp->Write();
	exp->Delete();
}
void Renderer::ExportX3D(const std::string& output) const
{
	vtkX3DExporter* exp = vtkX3DExporter::New();
	exp->SetRenderWindow(m_render_window);
	exp->SetFileName(output.c_str());
	exp->Write();
	exp->Delete();
}
void Renderer::ExportObj(const std::string& output) const
{
	vtkOBJExporter* exp = vtkOBJExporter::New();
	exp->SetRenderWindow(m_render_window);
	exp->SetFilePrefix(output.c_str());
	exp->Write();
	exp->Delete();
}
void Renderer::Terminate()
{
	m_interactor->TerminateApp();
}

}
}
