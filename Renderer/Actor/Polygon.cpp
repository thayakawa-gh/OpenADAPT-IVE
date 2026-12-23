#include <Renderer/Actor/Polygon.h>

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <memory>
#include <vtkIdList.h>
#include <vtkCellData.h>
#include <vtkIdTypeArray.h>
#include <vtkNew.h>
#include <vtkAppendPolyData.h>
#include <vtkCleanPolyData.h>

namespace adapt
{

namespace renderer
{

Polygon::Polygon()
{
	m_poly_data = vtkPolyData::New();
	m_points = vtkPoints::New();
	m_poly_data->SetPoints(m_points);
	m_colors_rgb = vtkUnsignedCharArray::New();
	m_colors_rgb->SetName("colors");
	m_colors_rgb->SetNumberOfComponents(3);
	m_poly_data_mapper = vtkPolyDataMapper::New();
	m_poly_data_mapper->SetInputData(m_poly_data);
	m_actor = vtkActor::New();
	m_actor->SetMapper(m_poly_data_mapper);
	m_cell_locator = CellLocator::New();
}
Polygon::~Polygon()
{
	if (m_actor)
		m_actor->Delete();
	if (m_poly_data_mapper)
		m_poly_data_mapper->Delete();
	if (m_colors_rgb)
		m_colors_rgb->Delete();
	if (m_points)
		m_points->Delete();
	if (m_poly_data)
		m_poly_data->Delete();
	if (m_cell_locator)
		m_cell_locator->Delete();
}
void Polygon::SetObjectOpacities(const std::vector<float>& values)
{
	if (values.empty())
		return;
	const auto count = m_colors_rgb->GetNumberOfTuples();
	if (count % values.size() != 0 || count == 0)
		throw std::invalid_argument("Opacity count does not match actor colors.");
	const size_t stride = size_t(count) / values.size();
	vtkNew<vtkUnsignedCharArray> colors;
	colors->SetNumberOfComponents(4);
	colors->SetNumberOfTuples(count);
	for (vtkIdType i = 0; i < count; ++i)
	{
		unsigned char rgba[4]{0, 0, 0, 255};
		m_colors_rgb->GetTypedTuple(i, rgba);
		rgba[3] = static_cast<unsigned char>(std::clamp(values[size_t(i) / stride], 0.f, 1.f) * 255);
		colors->SetTypedTuple(i, rgba);
	}
	m_colors_rgb->DeepCopy(colors);
	m_colors_rgb->SetName("colors");
	Modified();
}
Polygon::Polygon(Polygon&& v) noexcept
    : AbstractActor(std::move(v)), m_uniform_color(v.m_uniform_color), m_uniform_scale(v.m_uniform_scale),
      m_use_cell_locator(v.m_use_cell_locator)
{
	m_poly_data = v.m_poly_data;
	v.m_poly_data = nullptr;
	m_points = v.m_points;
	v.m_points = nullptr;
	m_colors_rgb = v.m_colors_rgb;
	v.m_colors_rgb = nullptr;
	m_poly_data_mapper = v.m_poly_data_mapper;
	v.m_poly_data_mapper = nullptr;
	m_actor = v.m_actor;
	v.m_actor = nullptr;
	m_cell_locator = v.m_cell_locator;
	v.m_cell_locator = nullptr;
	m_locator_source = v.m_locator_source;
	v.m_locator_source = nullptr;
}
Polygon& Polygon::operator=(Polygon&& v) noexcept
{
	AbstractActor::operator=(std::move(v));
	if (m_actor)
		m_actor->Delete();
	if (m_poly_data_mapper)
		m_poly_data_mapper->Delete();
	if (m_colors_rgb)
		m_colors_rgb->Delete();
	if (m_points)
		m_points->Delete();
	if (m_poly_data)
		m_poly_data->Delete();
	if (m_cell_locator)
		m_cell_locator->Delete();

	m_poly_data = v.m_poly_data;
	v.m_poly_data = nullptr;
	m_points = v.m_points;
	v.m_points = nullptr;
	m_colors_rgb = v.m_colors_rgb;
	v.m_colors_rgb = nullptr;
	m_poly_data_mapper = v.m_poly_data_mapper;
	v.m_poly_data_mapper = nullptr;
	m_actor = v.m_actor;
	v.m_actor = nullptr;
	m_cell_locator = v.m_cell_locator;
	v.m_cell_locator = nullptr;
	m_locator_source = v.m_locator_source;
	v.m_locator_source = nullptr;
	m_uniform_color = v.m_uniform_color;
	m_uniform_scale = v.m_uniform_scale;
	m_use_cell_locator = v.m_use_cell_locator;
	return *this;
}

void Polygon::SetUniformColor(float r, float g, float b)
{
	m_uniform_color = {(unsigned char)(r * 255), (unsigned char)(g * 255), (unsigned char)(b * 255)};
	m_actor->GetProperty()->SetColor(r, g, b);
}
void Polygon::SetUniformScale(float s)
{
	m_uniform_scale = {s, s, s};
	m_actor->SetScale(s, s, s);
}
void Polygon::SetUniformScale(float sx, float sy, float sz)
{
	m_uniform_scale = {sx, sy, sz};
	m_actor->SetScale(sx, sy, sz);
}

void Polygon::SetOpacity(float opacity)
{
	m_actor->GetProperty()->SetOpacity(opacity);
}
void Polygon::IncreaseOpacity(float opacity)
{
	auto* p = m_actor->GetProperty();
	float o = (float)p->GetOpacity() + opacity;
	if (o > 1)
		o = 1;
	if (o < 0)
		o = 0;
	p->SetOpacity(o);
}
void Polygon::SetLighting(bool lighting)
{
	m_actor->GetProperty()->SetLighting(lighting);
}
void Polygon::InvertLighting()
{
	auto* p = m_actor->GetProperty();
	p->SetLighting(!p->GetLighting());
}
void Polygon::SetBackFace(bool backface)
{
	m_actor->GetProperty()->SetBackfaceCulling(!backface);
}
void Polygon::SetRenderPointsAsSpheres(bool b)
{
	m_actor->GetProperty()->SetRenderPointsAsSpheres(b);
}
void Polygon::SetRenderLinesAsTubes(bool b)
{
	m_actor->GetProperty()->SetRenderLinesAsTubes(b);
}
void Polygon::SetRepresentation(int i) // 0:points, 1:wireframe, 2:surface
{
	m_actor->GetProperty()->SetRepresentation(i);
}
void Polygon::SetEdgeVisibility(bool b)
{
	m_actor->GetProperty()->SetEdgeVisibility(b);
}
void Polygon::SetEdgeColor(float r, float g, float b)
{
	m_actor->GetProperty()->SetEdgeColor(r, g, b);
}
void Polygon::SetLineWidth(float w)
{
	m_actor->GetProperty()->SetLineWidth(w);
}
void Polygon::SetPointSize(float s)
{
	m_actor->GetProperty()->SetPointSize(s);
}
void Polygon::SetAmbient(float ambient)
{
	m_actor->GetProperty()->SetAmbient(ambient);
}
void Polygon::SetAmbientColor(float ac1, float ac2, float ac3)
{
	m_actor->GetProperty()->SetAmbientColor(ac1, ac2, ac3);
}
float Polygon::GetAmbient() const
{
	return (float)m_actor->GetProperty()->GetAmbient();
}
std::array<float, 3> Polygon::GetAmbientColor() const
{
	double* a = m_actor->GetProperty()->GetAmbientColor();
	return std::array<float, 3>{(float)a[0], (float)a[1], (float)a[2]};
}

void Polygon::SetDiffuse(float diffuse)
{
	m_actor->GetProperty()->SetDiffuse(diffuse);
}
void Polygon::SetDiffuseColor(float dc1, float dc2, float dc3)
{
	m_actor->GetProperty()->SetDiffuseColor(dc1, dc2, dc3);
}
float Polygon::GetDiffuse() const
{
	return (float)m_actor->GetProperty()->GetDiffuse();
}
std::array<float, 3> Polygon::GetDiffuseColor() const
{
	double* a = m_actor->GetProperty()->GetDiffuseColor();
	return std::array<float, 3>{(float)a[0], (float)a[1], (float)a[2]};
}

void Polygon::SetSpecular(float specular)
{
	m_actor->GetProperty()->SetSpecular(specular);
}
void Polygon::SetSpecularPower(float sp)
{
	m_actor->GetProperty()->SetSpecularPower(sp);
}
void Polygon::SetSpecularColor(float sc1, float sc2, float sc3)
{
	m_actor->GetProperty()->SetSpecularColor(sc1, sc2, sc3);
}
float Polygon::GetSpecular() const
{
	return (float)m_actor->GetProperty()->GetSpecular();
}
float Polygon::GetSpecularPower() const
{
	return (float)m_actor->GetProperty()->GetSpecularPower();
}
std::array<float, 3> Polygon::GetSpecularColor() const
{
	double* a = m_actor->GetProperty()->GetSpecularColor();
	return std::array<float, 3>{(float)a[0], (float)a[1], (float)a[2]};
}

void Polygon::Modified()
{
	m_points->Modified();
	m_colors_rgb->Modified();
	m_poly_data->Modified();
	RebuildCellLocator();
}
void Polygon::InitMapper(vtkAlgorithmOutput* output)
{
	m_poly_data_mapper->SetInputConnection(output);
	m_poly_data_mapper->SetScalarModeToUsePointData();
	m_poly_data_mapper->ScalarVisibilityOn();
	BuildLocator(output->GetProducer());
}

void Polygon::EnableCellLocator(bool b)
{
	m_use_cell_locator = b;
}
void Polygon::BuildLocator(vtkAlgorithm* output)
{
	m_locator_source = output;
}
void Polygon::BuildLocator(vtkDataSet* dataset)
{
	// アルゴリズムを介さないため追跡するproducerはない。
	m_locator_source = nullptr;
	m_cell_locator->SetDataSet(dataset);
}
void Polygon::RebuildCellLocator()
{
	if (!m_use_cell_locator)
		return;
	if (m_locator_source != nullptr)
		m_locator_source->Update();
	auto dataset = m_poly_data_mapper->GetInput();
	if (dataset == nullptr || dataset->GetNumberOfCells() == 0)
	{
		m_cell_locator->SetDataSet(nullptr);
		return;
	}
	// 強制的なModifiedは行わず、入力の更新時刻で再構築の必要性を判定する。
	// 直接PolyDataを編集するLineにも、フィルタ経由のTube/Glyphにも適用する。
	m_cell_locator->SetDataSet(dataset);
	m_cell_locator->SetCacheCellBounds(0);
	m_cell_locator->AutomaticOn();
	m_cell_locator->BuildLocator();
}
vtkSmartPointer<vtkPolyData> Polygon::GetSelectionGeometry(const std::vector<vtkIdType>& ids) const
{
	// 独自Polygon向けの互換経路。標準のGlyph/Line/Tube/Delaunayは一括生成を実装する。
	vtkNew<vtkAppendPolyData> append;
	for (auto id : ids)
	{
		std::unique_ptr<AbstractActor> object(GetSingleObject(id));
		auto polygon = dynamic_cast<Polygon*>(object.get());
		if (!polygon) continue;
		vtkNew<vtkCleanPolyData> clean;
		clean->SetInputConnection(polygon->GetOutputPort());
		clean->Update();
		vtkNew<vtkPolyData> geometry;
		geometry->ShallowCopy(clean->GetOutput());
		geometry->GetPointData()->Initialize();
		geometry->GetCellData()->Initialize();
		append->AddInputData(geometry);
	}
	auto result = vtkSmartPointer<vtkPolyData>::New();
	if (append->GetNumberOfInputConnections(0) > 0)
	{
		append->Update();
		result->ShallowCopy(append->GetOutput());
	}
	return result;
}

vtkIdType Polygon::PickObjectId(vtkIdType cell, const double*) const
{
	if (cell < 0)
		return -1;
	auto data = m_poly_data_mapper->GetInput();
	if (data == nullptr || cell >= data->GetNumberOfCells())
		return -1;
	// Tube等でセルが分割・省略されても、元の行番号はCellDataに引き継がれる。
	// 形状ごとの固定セル数から逆算すると、三角形化や長さ0の線分で対応がずれる。
	if (auto ids = vtkIdTypeArray::SafeDownCast(data->GetCellData()->GetArray("IVE_object_id")))
	{
		return cell < ids->GetNumberOfTuples() ? ids->GetValue(cell) : -1;
	}
	const auto count = GetNumOfCells();
	return count > 0 ? cell / count : -1;
}
std::vector<vtkIdType> Polygon::LocateAllObjects(double x, double y, double z) const
{
	if (!m_use_cell_locator)
	{
		std::cerr << "ERROR : CellLocator is disabled." << std::endl;
		return {};
	}
	// RemoveAllObjects等でデータが空になっている場合、BuildLocatorを回避するため
	// DataSetが未設定のままになっている。何も見つからないものとして扱う。
	if (m_cell_locator->GetDataSet() == nullptr)
		return {};

	vtkNew<vtkIdList> ids;
	double p[3] = {x, y, z};
	m_cell_locator->FindCells(p, ids);

	std::vector<vtkIdType> res(ids->GetNumberOfIds(), -1);
	for (vtkIdType i = 0; i < ids->GetNumberOfIds(); ++i)
	{
		res[i] = PickObjectId(ids->GetId(i), p);
	}
	std::sort(res.begin(), res.end());
	res.erase(std::unique(res.begin(), res.end()), res.end());
	res.erase(std::remove(res.begin(), res.end(), vtkIdType(-1)), res.end());
	return res;
}

} // namespace renderer
} // namespace adapt
