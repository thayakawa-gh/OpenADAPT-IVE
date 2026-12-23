#include <Renderer/Interactor/Silhouette.h>
#include <vtkTransform.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkCellData.h>

namespace adapt
{

namespace renderer
{

Silhouette::Silhouette() = default;
Silhouette::Silhouette(Polygon* p)
{
	SetPolygon(p);
}
Silhouette::~Silhouette() = default;
Silhouette::Silhouette(Silhouette&& v) noexcept = default;
Silhouette& Silhouette::operator=(Silhouette&& v) noexcept = default;

void Silhouette::SetPolygon(Polygon* p)
{
	m_selection_geometry = nullptr;
	m_polygon = p;
	Create();
}
void Silhouette::SetSelection(const Polygon& polygon, const std::vector<vtkIdType>& ids)
{
	auto geometry = polygon.GetSelectionGeometry(ids);
	// カメラはワールド座標なので、Actorの変換も輪郭抽出前に適用する。
	vtkNew<vtkTransform> transform;
	auto prop = vtkActor::SafeDownCast(const_cast<vtkProp*>(polygon.GetActor_const()));
	transform->SetMatrix(prop->GetMatrix());
	vtkNew<vtkTransformPolyDataFilter> transformed;
	transformed->SetTransform(transform);
	transformed->SetInputData(geometry);
	transformed->Update();
	auto result = vtkSmartPointer<vtkPolyData>::New();
	result->ShallowCopy(transformed->GetOutput());
	result->GetPointData()->Initialize();
	result->GetCellData()->Initialize();
	m_polygon = nullptr;
	m_clean_poly_data->RemoveAllInputs();
	m_selection_geometry = std::move(result);
	// 各Object内部の頂点は既に整理済み。全体をcleanすると別Objectが結合されてしまう。
	if (m_selection_geometry->GetNumberOfPolys() > 0)
	{
		m_silhouette->SetInputData(m_selection_geometry);
		m_poly_data_mapper->SetInputConnection(m_silhouette->GetOutputPort());
	}
	else
	{
		m_silhouette->RemoveAllInputs();
		m_poly_data_mapper->SetInputData(m_selection_geometry);
	}
	m_poly_data_mapper->ScalarVisibilityOff();
	m_actor->SetMapper(m_poly_data_mapper);
	m_actor->GetProperty()->LightingOff();
}
void Silhouette::Create()
{
	// TubeのStripsを輪郭側だけでPolysへ変換する。元Actorの描画・Pick用データは変更しない。
	m_triangle_filter->SetInputConnection(m_polygon->GetOutputPort());
	vtkAlgorithmOutput* out = m_triangle_filter->GetOutputPort();
	if (m_enable_clean_poly_data)
	{
		m_clean_poly_data->SetInputConnection(out);
		out = m_clean_poly_data->GetOutputPort();
	}
	m_silhouette->SetInputConnection(out);
	m_poly_data_mapper->SetInputConnection(m_silhouette->GetOutputPort());
	// 抽出元の色・alphaを引き継がず、選択用の輪郭色を使う。
	m_poly_data_mapper->ScalarVisibilityOff();
	m_actor->SetMapper(m_poly_data_mapper);
	m_actor->GetProperty()->LightingOff();
}

}
}
