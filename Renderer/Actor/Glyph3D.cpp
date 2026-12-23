#include <Renderer/Actor/Glyph3D.h>
#include <vtkArrowSource.h>
#include <vtkCubeSource.h>
#include <vtkCylinderSource.h>
#include <vtkTransform.h>
#include <vtkTransformFilter.h>
#include <vtkPlaneSource.h>
#include <vtkSphereSource.h>
#include <vtkMatrix4x4.h>
#include <vtkFloatArray.h>
#include <vtkIdTypeArray.h>
#include <vtkMath.h>
#include <vtkCleanPolyData.h>
#include <vtkIdList.h>

#include <algorithm>
#include <functional>

namespace adapt
{

namespace renderer
{

void Glyph3D::Create()
{
	if (m_gpu)
	{
		m_gpu_mapper->SetSourceConnection(GetSource()->GetOutputPort());
		m_gpu_mapper->SetInputData(m_gpu_input);
		m_gpu_mapper->SetScaleArray("scale");
		m_gpu_mapper->SetScaleModeToScaleByVectorComponents();
		m_gpu_mapper->SetOrientationArray("rotation");
		m_gpu_mapper->SetOrientationModeToQuaternion();
		m_gpu_mapper->SetSelectionIdArray("identity");
		m_gpu_mapper->UseSelectionIdsOn();
		m_gpu_mapper->SetScalarModeToUsePointFieldData();
		m_gpu_mapper->SelectColorArray("colors");
		m_gpu_mapper->SetColorModeToDirectScalars();
		m_actor->SetMapper(m_gpu_mapper);
		return;
	}
	m_actor->SetMapper(m_poly_data_mapper);
	// 共通形状の四角形・多角形を保ち、全インスタンス分の接続配列を増やさない。
	m_filter->SetInputConnection(GetSource()->GetOutputPort());
	InitMapper(m_filter->GetOutputPort());
}
void Glyph3D::EnableGpuInstancing(bool enabled)
{
	if (m_gpu == enabled)
		return;
	m_gpu = enabled;
	if (enabled)
		Polygon::EnableCellLocator(false);
	if (m_filter->GetNumberOfInstances() > 0)
	{
		Create();
		Modified();
	}
}
void Glyph3D::Modified()
{
	if (!m_gpu)
	{
		Polygon::Modified();
		return;
	}
	vtkNew<vtkPoints> points;
	vtkNew<vtkFloatArray> scales, rotations;
	vtkNew<vtkUnsignedCharArray> colors;
	vtkNew<vtkIdTypeArray> ids;
	scales->SetName("scale");
	scales->SetNumberOfComponents(3);
	rotations->SetName("rotation");
	rotations->SetNumberOfComponents(4);
	colors->SetName("colors");
	colors->SetNumberOfComponents(m_filter->HasTranslucentColors() ? 4 : 3);
	ids->SetName("identity");
	const auto count = m_filter->GetNumberOfInstances();
	points->SetNumberOfPoints(count);
	scales->SetNumberOfTuples(count);
	rotations->SetNumberOfTuples(count);
	colors->SetNumberOfTuples(count);
	ids->SetNumberOfTuples(count);
	for (vtkIdType i = 0; i < count; ++i)
	{
		points->SetPoint(i, m_filter->GetPositions()[size_t(i)].data());
		double scale[3], x[3], y[3], z[3];
		unsigned char rgba[4];
		if (!m_filter->TryGetScale(i, scale) || !m_filter->TryBuildFrame(i, x, y, z) || !m_filter->TryGetColor(i, rgba))
			throw InvalidArg("Incomplete GPU glyph attributes.");
		double matrix[3][3]{{x[0], y[0], z[0]}, {x[1], y[1], z[1]}, {x[2], y[2], z[2]}}, quaternion[4];
		vtkMath::Matrix3x3ToQuaternion(matrix, quaternion);
		scales->SetTuple(i, scale);
		rotations->SetTuple(i, quaternion);
		colors->SetTypedTuple(i, rgba);
		ids->SetValue(i, i);
	}
	m_gpu_input->SetPoints(points);
	m_gpu_input->GetPointData()->Initialize();
	m_gpu_input->GetPointData()->AddArray(scales);
	m_gpu_input->GetPointData()->AddArray(rotations);
	m_gpu_input->GetPointData()->AddArray(colors);
	m_gpu_input->GetPointData()->AddArray(ids);
	m_gpu_input->Modified();
	m_gpu_mapper->Modified();
	m_actor->Modified();
}
void Glyph3D::SetUniformRotation(RotationMode mode, double r1, double r2, double r3)
{
	using Vec3f = vtkInstancedPolyDataFilter::Vec3f;
	Vec3f v{(float)r1, (float)r2, (float)r3};
	if (mode == RotationMode::DIRECTION)
		m_filter->SetUniformDirectionAndRoll(v, 0.0f);
	else if (mode == RotationMode::EULER_XYZ)
		m_filter->SetUniformEulerXYZ(v);
	else if (mode == RotationMode::EULER_ZXZ)
		m_filter->SetUniformEulerZXZ(v);
	else if (mode == RotationMode::RODRIGUES)
		m_filter->SetUniformRodrigues(v);
	if (m_gpu)
		Modified();
}
void Glyph3D::SetObjectOpacities(const std::vector<float>& values)
{
	if (values.size() != size_t(m_filter->GetNumberOfInstances()))
		throw InvalidArg("Opacity count does not match glyph count.");
	auto colors = m_filter->GetColors();
	if (m_filter->GetColorMode() == vtkInstancedPolyDataFilter::ColorMode::Uniform)
		colors.assign(values.size(), m_filter->GetUniformColor());
	for (size_t i = 0; i < values.size(); ++i)
		colors[i][3] = static_cast<unsigned char>(std::clamp(values[i], 0.f, 1.f) * 255);
	m_filter->SetColors(std::move(colors));
	Modified();
}
vtkIdType Glyph3D::PickObjectId(vtkIdType cell, const double*) const
{
	// 元の面を同じ順序で複製しているので、Sourceの面数でインスタンス番号へ戻せる。
	const auto source = vtkPolyData::SafeDownCast(m_filter->GetInputDataObject(0, 0));
	const auto count = source ? source->GetNumberOfPolys() : 0;
	const auto data = m_poly_data_mapper->GetInput();
	if (cell < 0 || count <= 0 || data == nullptr || cell >= data->GetNumberOfCells())
		return -1;
	return cell / count;
}

std::array<float, 3> Glyph3D::GetCenter(std::size_t id) const
{
	const auto& position = m_filter->GetPositions().at(id);
	double point[4] = {position[0], position[1], position[2], 1.};
	double world[4];
	m_actor->GetMatrix()->MultiplyPoint(point, world);
	return {float(world[0]), float(world[1]), float(world[2])};
}
vtkSmartPointer<vtkPolyData> Glyph3D::GetSelectionGeometry(const std::vector<vtkIdType>& ids) const
{
	// 共通形状だけを一度cleanし、その頂点接続を各インスタンス内へ複製する。
	// GPU描画でも全要素のCPU形状を展開せず、選択された要素だけを処理する。
	vtkNew<vtkCleanPolyData> clean;
	clean->SetInputConnection(GetSource()->GetOutputPort());
	clean->Update();
	auto source = clean->GetOutput();
	const auto point_count = source->GetNumberOfPoints();
	vtkNew<vtkPoints> points;
	vtkNew<vtkCellArray> polys;
	vtkNew<vtkIdList> cell;
	points->SetNumberOfPoints(point_count * vtkIdType(ids.size()));
	std::vector<vtkIdType> vertices;
	vtkIdType offset = 0;
	for (auto id : ids)
	{
		if (id < 0 || id >= m_filter->GetNumberOfInstances())
			throw InvalidArg("Selection index is out of range.");
		double scale[3], x[3], y[3], z[3];
		if (!m_filter->TryGetScale(id, scale) || !m_filter->TryBuildFrame(id, x, y, z))
			throw InvalidArg("Incomplete selection attributes.");
		const auto& position = m_filter->GetPositions()[size_t(id)];
		for (vtkIdType i = 0; i < point_count; ++i)
		{
			double local[3], point[3];
			source->GetPoint(i, local);
			for (int axis = 0; axis < 3; ++axis)
				point[axis] = position[axis] + local[0] * scale[0] * x[axis] +
					local[1] * scale[1] * y[axis] + local[2] * scale[2] * z[axis];
			points->SetPoint(offset + i, point);
		}
		source->GetPolys()->InitTraversal();
		while (source->GetPolys()->GetNextCell(cell))
		{
			vertices.resize(size_t(cell->GetNumberOfIds()));
			for (vtkIdType i = 0; i < cell->GetNumberOfIds(); ++i)
				vertices[size_t(i)] = offset + cell->GetId(i);
			polys->InsertNextCell(vtkIdType(vertices.size()), vertices.data());
		}
		offset += point_count;
	}
	auto result = vtkSmartPointer<vtkPolyData>::New();
	result->SetPoints(points);
	result->SetPolys(polys);
	return result;
}

AbstractActor* Glyph3D::GetSingleObject(vtkIdType id) const
{
	using Vec3f = vtkInstancedPolyDataFilter::Vec3f;
	using ColorMode = vtkInstancedPolyDataFilter::ColorMode;
	using ScaleMode = vtkInstancedPolyDataFilter::ScaleMode;

	if (id < 0 || id >= m_filter->GetNumberOfInstances())
		return nullptr;

	// CreateEquivalentSourceで形状パラメータ(半径・分割数等)だけを引き継いだ空のGlyph3Dを作り、
	// そこへ指定インスタンス1つぶんの位置・色・スケール・回転だけを移し替える。
	Glyph3D* obj = CreateEquivalentSource();

	obj->m_filter->SetPositions({m_filter->GetPositions()[id]});

	if (m_filter->GetColorMode() == ColorMode::PerInstance)
	{
		obj->m_filter->SetColors({m_filter->GetColors()[id]});
	}
	else
	{
		auto c = m_filter->GetUniformColor();
		obj->m_filter->SetUniformColor(c[0], c[1], c[2], c[3]);
	}

	switch (m_filter->GetScaleMode())
	{
	case ScaleMode::Uniform:
		obj->m_filter->SetUniformScale(m_filter->GetUniformScale());
		break;
	case ScaleMode::UniformVector:
	{
		auto s = m_filter->GetUniformScaleVector();
		obj->m_filter->SetUniformScale(s[0], s[1], s[2]);
		break;
	}
	case ScaleMode::PerInstance:
		obj->m_filter->SetScales(std::vector<float>{m_filter->GetScales()[id]});
		break;
	case ScaleMode::PerInstanceVector:
		obj->m_filter->SetScales(std::vector<Vec3f>{m_filter->GetScaleVectors()[id]});
		break;
	}

	switch (m_filter->GetRotationMode())
	{
	case vtkInstancedPolyDataFilter::RotationMode::DirectionRoll:
		if (!m_filter->GetDirectionRolls().empty())
			obj->m_filter->SetDirectionAndRolls({m_filter->GetDirectionRolls()[id]});
		else
		{
			auto dr = m_filter->GetUniformDirectionRoll();
			obj->m_filter->SetUniformDirectionAndRoll(dr.Direction, dr.RollDeg);
		}
		break;
	case vtkInstancedPolyDataFilter::RotationMode::EulerXYZ:
		if (!m_filter->GetEulerAnglesDeg().empty())
			obj->m_filter->SetEulerXYZs({m_filter->GetEulerAnglesDeg()[id]});
		else
			obj->m_filter->SetUniformEulerXYZ(m_filter->GetUniformEulerAnglesDeg());
		break;
	case vtkInstancedPolyDataFilter::RotationMode::Rodrigues:
		if (!m_filter->GetEulerAnglesDeg().empty())
			obj->m_filter->SetRodrigues({m_filter->GetEulerAnglesDeg()[id]});
		else
			obj->m_filter->SetUniformRodrigues(m_filter->GetUniformEulerAnglesDeg());
		break;
	case vtkInstancedPolyDataFilter::RotationMode::EulerZXZ:
		if (!m_filter->GetEulerAnglesDeg().empty())
			obj->m_filter->SetEulerZXZs({m_filter->GetEulerAnglesDeg()[id]});
		else
			obj->m_filter->SetUniformEulerZXZ(m_filter->GetUniformEulerAnglesDeg());
		break;
	}

	obj->Create();
	obj->Modified();
	return obj;
}
void Glyph3D::RemoveObject(vtkIdType id)
{
	m_filter->RemoveInstance(id);
	this->Modified();
}
void Glyph3D::RemoveObjects(const std::vector<vtkIdType>& ids)
{
	// vector::eraseによる詰め直しでインデックスがずれるため、大きいIDから順に取り除く。
	std::vector<vtkIdType> sorted(ids);
	std::sort(sorted.begin(), sorted.end(), std::greater<vtkIdType>());
	sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
	for (vtkIdType id : sorted)
		m_filter->RemoveInstance(id);
	this->Modified();
}
void Glyph3D::RemoveAllObjects()
{
	m_filter->SetPositions({});
	if (m_filter->GetColorMode() == vtkInstancedPolyDataFilter::ColorMode::PerInstance)
		m_filter->SetColors({});
	if (m_filter->GetScaleMode() == vtkInstancedPolyDataFilter::ScaleMode::PerInstance)
		m_filter->SetScales(std::vector<float>{});
	else if (m_filter->GetScaleMode() == vtkInstancedPolyDataFilter::ScaleMode::PerInstanceVector)
		m_filter->SetScales(std::vector<vtkInstancedPolyDataFilter::Vec3f>{});
	if (m_filter->GetRotationMode() == vtkInstancedPolyDataFilter::RotationMode::DirectionRoll)
		m_filter->SetDirectionAndRolls({});
	else if (m_filter->GetRotationMode() == vtkInstancedPolyDataFilter::RotationMode::EulerXYZ)
		m_filter->SetEulerXYZs({});
	else if (m_filter->GetRotationMode() == vtkInstancedPolyDataFilter::RotationMode::Rodrigues)
		m_filter->SetRodrigues({});
	else
		m_filter->SetEulerZXZs({});
	this->Modified();
}

Arrow::Arrow() = default;
Arrow::~Arrow() = default;
Arrow::Arrow(Arrow&& v) = default;
Arrow& Arrow::operator=(Arrow&& v) = default;
void Arrow::SetTipHeight(float h)
{
	m_arrow_source->SetTipLength(h);
}
void Arrow::SetTipRadius(float r)
{
	m_arrow_source->SetTipRadius(r);
}
void Arrow::SetShaftRadius(float r)
{
	m_arrow_source->SetShaftRadius(r);
}
void Arrow::SetTipResolution(int r)
{
	m_arrow_source->SetTipResolution(r);
}
void Arrow::SetShaftResolution(int r)
{
	m_arrow_source->SetShaftResolution(r);
}
int Arrow::GetNumOfCells() const
{
	return m_arrow_source->GetTipResolution() + m_arrow_source->GetShaftResolution() + 3;
}
vtkAlgorithm* Arrow::GetSource() const
{
	return m_arrow_source;
}
Glyph3D* Arrow::CreateEquivalentSource() const
{
	Arrow* a = new Arrow();
	a->SetTipHeight(m_arrow_source->GetTipLength());
	a->SetTipRadius(m_arrow_source->GetTipRadius());
	a->SetShaftRadius(m_arrow_source->GetShaftRadius());
	a->SetTipResolution(m_arrow_source->GetTipResolution());
	a->SetShaftResolution(m_arrow_source->GetShaftResolution());
	return a;
}

Cube::Cube() = default;
Cube::~Cube() = default;
Cube::Cube(Cube&& v) = default;
Cube& Cube::operator=(Cube&& v) = default;
void Cube::SetXLength(float x)
{
	m_cube_source->SetXLength(x);
}
void Cube::SetYLength(float y)
{
	m_cube_source->SetYLength(y);
}
void Cube::SetZLength(float z)
{
	m_cube_source->SetZLength(z);
}
int Cube::GetNumOfCells() const
{
	return 6;
}
vtkAlgorithm* Cube::GetSource() const
{
	return m_cube_source;
}
Glyph3D* Cube::CreateEquivalentSource() const
{
	Cube* c = new Cube();
	c->SetXLength(m_cube_source->GetXLength());
	c->SetYLength(m_cube_source->GetYLength());
	c->SetZLength(m_cube_source->GetZLength());
	return c;
}

Cylinder::Cylinder(int xyz) : m_primary_dir(xyz)
{
	assert(xyz >= 0 && xyz <= 2);
	SetRadius(1);
	SetHeight(1);
	// 向き(m_primary_dir)に応じた回転はここで一度だけ設定する。GetSource()内で毎回
	// RotateZ/RotateXしていると、Create()が複数回呼ばれるたびに回転が積み重なってしまう。
	if (m_primary_dir == 0)
		m_transform->RotateZ(90);
	else if (m_primary_dir == 2)
		m_transform->RotateX(90);
}
Cylinder::~Cylinder() = default;
Cylinder::Cylinder(Cylinder&& v) = default;
Cylinder& Cylinder::operator=(Cylinder&& v) = default;
void Cylinder::SetHeight(float h)
{
	m_cylinder_source->SetHeight(h);
}
void Cylinder::SetRadius(float r)
{
	m_cylinder_source->SetRadius(r);
}
void Cylinder::SetResolution(int r)
{
	m_cylinder_source->SetResolution(r);
}
void Cylinder::SetCapping(bool b)
{
	m_cylinder_source->SetCapping(b);
}
int Cylinder::GetNumOfCells() const
{
	return m_cylinder_source->GetResolution() + 2 * m_cylinder_source->GetCapping();
}
vtkAlgorithm* Cylinder::GetSource() const
{
	if (m_primary_dir == 1)
		return m_cylinder_source;

	m_transform_filter->SetInputConnection(m_cylinder_source->GetOutputPort());
	m_transform_filter->SetTransform(m_transform);
	return m_transform_filter;
}
Glyph3D* Cylinder::CreateEquivalentSource() const
{
	// m_primary_dirを引き継がないと、複製先のCylinderが既定の向き(0)で構築されてしまい、
	// 元の形状と向きが食い違う(GetSingleObjectで発覚)。
	Cylinder* c = new Cylinder(m_primary_dir);
	c->SetHeight(m_cylinder_source->GetHeight());
	c->SetRadius(m_cylinder_source->GetRadius());
	c->SetResolution(m_cylinder_source->GetResolution());
	c->SetCapping(m_cylinder_source->GetCapping() != 0);
	return c;
}

Plane::Plane() = default;
Plane::~Plane() = default;
Plane::Plane(Plane&& v) = default;
Plane& Plane::operator=(Plane&& v) = default;
void Plane::SetResolution(int x, int y)
{
	m_plane_source->SetResolution(x, y);
}
void Plane::SetXResolution(int x)
{
	m_plane_source->SetXResolution(x);
}
void Plane::SetYResolution(int y)
{
	m_plane_source->SetYResolution(y);
}
void Plane::SetOrigin(float x, float y, float z)
{
	m_plane_source->SetOrigin(x, y, z);
}
void Plane::SetPoint1(float x, float y, float z)
{
	m_plane_source->SetPoint1(x, y, z);
}
void Plane::SetPoint2(float x, float y, float z)
{
	m_plane_source->SetPoint2(x, y, z);
}
void Plane::SetCenter(float x, float y, float z)
{
	m_plane_source->SetCenter(x, y, z);
}
void Plane::SetNormal(float x, float y, float z)
{
	m_plane_source->SetNormal(x, y, z);
}
int Plane::GetNumOfCells() const
{
	return m_plane_source->GetXResolution() * m_plane_source->GetYResolution();
}
vtkAlgorithm* Plane::GetSource() const
{
	return m_plane_source;
}
Glyph3D* Plane::CreateEquivalentSource() const
{
	Plane* p = new Plane();
	p->SetResolution(m_plane_source->GetXResolution(), m_plane_source->GetYResolution());
	double x[3];
	m_plane_source->GetOrigin(x);
	p->SetOrigin(x[0], x[1], x[2]);
	m_plane_source->GetPoint1(x);
	p->SetPoint1(x[0], x[1], x[2]);
	m_plane_source->GetPoint2(x);
	p->SetPoint2(x[0], x[1], x[2]);
	m_plane_source->GetCenter(x);
	p->SetCenter(x[0], x[1], x[2]);
	m_plane_source->GetNormal(x);
	p->SetNormal(x[0], x[1], x[2]);
	return p;
}

Sphere::Sphere() = default;
Sphere::~Sphere() = default;
Sphere::Sphere(Sphere&& v) = default;
Sphere& Sphere::operator=(Sphere&& v) = default;
void Sphere::SetRadius(float r)
{
	m_sphere_source->SetRadius(r);
}
void Sphere::SetThetaResolution(float r)
{
	m_sphere_source->SetThetaResolution(r);
}
void Sphere::SetPhiResolution(float r)
{
	m_sphere_source->SetPhiResolution(r);
}
void Sphere::SetStartTheta(float t)
{
	m_sphere_source->SetStartTheta(t);
}
void Sphere::SetEndTheta(float t)
{
	m_sphere_source->SetEndTheta(t);
}
void Sphere::SetStartPhi(float f)
{
	m_sphere_source->SetStartPhi(f);
}
void Sphere::SetEndPhi(float f)
{
	m_sphere_source->SetEndPhi(f);
}
void Sphere::SetLatLongTessellation(bool b)
{
	m_sphere_source->SetLatLongTessellation(b);
}
int Sphere::GetNumOfCells() const
{
	int th = m_sphere_source->GetThetaResolution();
	int ph = m_sphere_source->GetPhiResolution() - 1;
	int tes = 2 - m_sphere_source->GetLatLongTessellation();
	int num = (2 + (ph - 2) * tes) * th;
	return num;
}
vtkAlgorithm* Sphere::GetSource() const
{
	return m_sphere_source;
}
Glyph3D* Sphere::CreateEquivalentSource() const
{
	Sphere* s = new Sphere();
	s->SetRadius(m_sphere_source->GetRadius());
	s->SetThetaResolution(m_sphere_source->GetThetaResolution());
	s->SetPhiResolution(m_sphere_source->GetPhiResolution());
	s->SetStartTheta(m_sphere_source->GetStartTheta());
	s->SetEndTheta(m_sphere_source->GetEndTheta());
	s->SetStartPhi(m_sphere_source->GetStartPhi());
	s->SetEndPhi(m_sphere_source->GetEndPhi());
	s->SetLatLongTessellation(m_sphere_source->GetLatLongTessellation() != 0);
	return s;
}

} // namespace renderer
} // namespace adapt
