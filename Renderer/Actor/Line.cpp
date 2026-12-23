#include <Renderer/Actor/Line.h>
#include <vtkStaticCleanPolyData.h>
#include <vtkMatrix4x4.h>
#include <vtkCellData.h>
#include <vtkIdTypeArray.h>
#include <stdexcept>

#include <algorithm>

namespace adapt
{

namespace renderer
{

std::array<float, 3> Line::GetCenter(std::size_t id) const
{
	if (id >= static_cast<size_t>(m_lines->GetNumberOfCells()))
		throw std::out_of_range("Line object index");
	double start[3], end[3];
	m_points->GetPoint(static_cast<vtkIdType>(id * 2), start);
	m_points->GetPoint(static_cast<vtkIdType>(id * 2 + 1), end);
	double point[4] = {(start[0] + end[0]) / 2, (start[1] + end[1]) / 2, (start[2] + end[2]) / 2, 1.};
	double world[4];
	m_actor->GetMatrix()->MultiplyPoint(point, world);
	return {float(world[0]), float(world[1]), float(world[2])};
}

Line::Line() = default;
Line::~Line() = default;
Line::Line(Line&& v) = default;
Line& Line::operator=(Line&& v) = default;

void Line::UpdateObjectIds()
{
	vtkNew<vtkIdTypeArray> ids;
	ids->SetName("IVE_object_id");
	ids->SetNumberOfValues(m_lines->GetNumberOfCells());
	for (vtkIdType i = 0; i < m_lines->GetNumberOfCells(); ++i)
		ids->SetValue(i, i);
	m_poly_data->GetCellData()->AddArray(ids);
}

vtkSmartPointer<vtkPolyData> Line::GetSelectionGeometry(const std::vector<vtkIdType>& ids) const
{
	vtkNew<vtkPoints> points;
	vtkNew<vtkCellArray> lines;
	vtkNew<vtkIdTypeArray> objects;
	objects->SetName("IVE_selection_id");
	points->SetNumberOfPoints(vtkIdType(ids.size()) * 2);
	objects->SetNumberOfValues(vtkIdType(ids.size()) * 2);
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const auto id = ids[i];
		if (id < 0 || id >= m_lines->GetNumberOfCells())
			throw InvalidArg("Selection index is out of range.");
		vtkIdType vertices[2]{ vtkIdType(i) * 2, vtkIdType(i) * 2 + 1 };
		for (int j = 0; j < 2; ++j)
		{
			points->SetPoint(vertices[j], m_points->GetPoint(id * 2 + j));
			objects->SetValue(vertices[j], vtkIdType(i));
		}
		lines->InsertNextCell(2, vertices);
	}
	auto result = vtkSmartPointer<vtkPolyData>::New();
	result->SetPoints(points);
	result->SetLines(lines);
	result->GetPointData()->AddArray(objects);
	return result;
}

AbstractActor* Line::GetSingleObject(vtkIdType id) const
{
	const vtkIdType num_segments = m_lines->GetNumberOfCells();
	if (id < 0 || id >= num_segments)
		return nullptr;

	Line* obj = new Line();
	double p1[3], p2[3];
	m_points->GetPoint(id * 2, p1);
	m_points->GetPoint(id * 2 + 1, p2);
	vtkIdType id1 = obj->m_points->InsertNextPoint(p1);
	vtkIdType id2 = obj->m_points->InsertNextPoint(p2);
	obj->m_lines->InsertNextCell(2);
	obj->m_lines->InsertCellPoint(id1);
	obj->m_lines->InsertCellPoint(id2);
	if (m_use_various_colors)
	{
		unsigned char c1[4]{0, 0, 0, 255}, c2[4]{0, 0, 0, 255};
		m_colors_rgb->GetTypedTuple(id * 2, c1);
		m_colors_rgb->GetTypedTuple(id * 2 + 1, c2);
		obj->m_colors_rgb->SetNumberOfComponents(m_colors_rgb->GetNumberOfComponents());
		obj->m_colors_rgb->InsertNextTypedTuple(c1);
		obj->m_colors_rgb->InsertNextTypedTuple(c2);
		obj->m_use_various_colors = true;
	}
	else
	{
		double rgb[3];
		m_actor->GetProperty()->GetColor(rgb);
		obj->SetUniformColor((float)rgb[0], (float)rgb[1], (float)rgb[2]);
	}
	obj->Create();
	obj->Modified();
	return obj;
}
void Line::RemoveObject(vtkIdType id)
{
	// RemoveObjectsは仮想関数なので、thisが実際にはTubeであればTube::RemoveObjectsが呼ばれる。
	RemoveObjects({id});
}
void Line::RemoveObjects(const std::vector<vtkIdType>& ids)
{
	const vtkIdType num_segments = m_lines->GetNumberOfCells();
	std::vector<vtkIdType> to_remove(ids);
	// 範囲外(負値や num_segments 以上)のIDが混じっていると、後段のスキャンでの
	// 昇順一致判定がずれて以降のIDが正しく削除できなくなるため、ここで弾いておく。
	to_remove.erase(std::remove_if(to_remove.begin(), to_remove.end(),
	                               [num_segments](vtkIdType id)
	                               {
		                               return id < 0 || id >= num_segments;
	                               }),
	                to_remove.end());
	std::sort(to_remove.begin(), to_remove.end());
	to_remove.erase(std::unique(to_remove.begin(), to_remove.end()), to_remove.end());
	if (to_remove.empty())
		return;

	std::vector<std::array<double, 3>> starts(num_segments), ends(num_segments);
	for (vtkIdType i = 0; i < num_segments; ++i)
	{
		m_points->GetPoint(i * 2, starts[i].data());
		m_points->GetPoint(i * 2 + 1, ends[i].data());
	}
	std::vector<std::array<unsigned char, 4>> start_colors, end_colors;
	if (m_use_various_colors)
	{
		start_colors.resize(num_segments);
		end_colors.resize(num_segments);
		for (vtkIdType i = 0; i < num_segments; ++i)
		{
			m_colors_rgb->GetTypedTuple(i * 2, start_colors[i].data());
			m_colors_rgb->GetTypedTuple(i * 2 + 1, end_colors[i].data());
		}
	}

	m_points->Reset();
	m_lines->Reset();
	if (m_use_various_colors)
		m_colors_rgb->Reset();

	std::size_t skip = 0;
	for (vtkIdType i = 0; i < num_segments; ++i)
	{
		if (skip < to_remove.size() && to_remove[skip] == i)
		{
			++skip;
			continue;
		}
		vtkIdType id1 = m_points->InsertNextPoint(starts[i].data());
		vtkIdType id2 = m_points->InsertNextPoint(ends[i].data());
		m_lines->InsertNextCell(2);
		m_lines->InsertCellPoint(id1);
		m_lines->InsertCellPoint(id2);
		if (m_use_various_colors)
		{
			m_colors_rgb->InsertNextTypedTuple(start_colors[i].data());
			m_colors_rgb->InsertNextTypedTuple(end_colors[i].data());
		}
	}

	Create();
	this->Modified();
}
void Line::RemoveAllObjects()
{
	m_points->Reset();
	m_lines->Reset();
	if (m_use_various_colors)
		m_colors_rgb->Reset();
	Create();
	this->Modified();
}

Tube::Tube()
{
	// 初回描画では空間索引を作らない。大量形状のPick用には設定から有効化できる。
	EnableCellLocator(false);
	m_tube_filter->SetNumberOfSides(6);
	m_tube_filter->CappingOn();
}
Tube::~Tube() = default;
Tube::Tube(Tube&& v) = default;
Tube& Tube::operator=(Tube&& v) = default;

void Tube::EnableVariousRadii(bool b)
{
	m_use_various_radii = b;
	if (b)
		m_tube_filter->SetVaryRadiusToVaryRadiusByAbsoluteScalar();
	else
		m_tube_filter->SetVaryRadiusToVaryRadiusOff();
}
void Tube::SetUniformRadius(float r)
{
	m_use_various_radii = false;
	m_tube_filter->SetVaryRadiusToVaryRadiusOff();
	m_tube_filter->SetRadius(r);
}
void Tube::SetNumberOfSides(int sides)
{
	m_tube_filter->SetNumberOfSides(sides);
}
vtkSmartPointer<vtkPolyData> Tube::GetSelectionGeometry(const std::vector<vtkIdType>& ids) const
{
	auto lines = Line::GetSelectionGeometry(ids);
	if (ids.empty()) return lines;
	vtkNew<vtkTubeFilter> tube;
	tube->SetInputData(lines);
	tube->SetNumberOfSides(m_tube_filter->GetNumberOfSides());
	tube->SetCapping(m_tube_filter->GetCapping());
	tube->SetRadius(m_tube_filter->GetRadius());
	if (m_use_various_radii)
	{
		vtkNew<vtkFloatArray> radii;
		radii->SetName("radii");
		for (auto id : ids)
		{
			radii->InsertNextValue(m_radii->GetValue(id * 2));
			radii->InsertNextValue(m_radii->GetValue(id * 2 + 1));
		}
		lines->GetPointData()->SetScalars(radii);
		tube->SetVaryRadiusToVaryRadiusByAbsoluteScalar();
	}
	vtkNew<vtkTriangleFilter> triangles;
	triangles->SetInputConnection(tube->GetOutputPort());
	vtkNew<vtkStaticCleanPolyData> clean;
	clean->SetInputConnection(triangles->GetOutputPort());
	// キャップと側面は接続するが、接触する別Objectの端点は結合しない。
	clean->SetMergingArray("IVE_selection_id");
	clean->Update();
	auto result = vtkSmartPointer<vtkPolyData>::New();
	result->ShallowCopy(clean->GetOutput());
	return result;
}

AbstractActor* Tube::GetSingleObject(vtkIdType id) const
{
	const vtkIdType num_segments = m_lines->GetNumberOfCells();
	if (id < 0 || id >= num_segments)
		return nullptr;

	Tube* obj = new Tube();
	obj->SetNumberOfSides(m_tube_filter->GetNumberOfSides());

	double p1[3], p2[3];
	m_points->GetPoint(id * 2, p1);
	m_points->GetPoint(id * 2 + 1, p2);
	vtkIdType pid1 = obj->m_points->InsertNextPoint(p1);
	vtkIdType pid2 = obj->m_points->InsertNextPoint(p2);
	obj->m_lines->InsertNextCell(2);
	obj->m_lines->InsertCellPoint(pid1);
	obj->m_lines->InsertCellPoint(pid2);

	if (m_use_various_radii)
	{
		obj->EnableVariousRadii(true);
		obj->m_radii->InsertNextValue(m_radii->GetValue(id * 2));
		obj->m_radii->InsertNextValue(m_radii->GetValue(id * 2 + 1));
	}
	else
	{
		obj->SetUniformRadius(m_tube_filter->GetRadius());
	}

	if (m_use_various_colors)
	{
		unsigned char c1[4]{0, 0, 0, 255}, c2[4]{0, 0, 0, 255};
		m_colors_rgb->GetTypedTuple(id * 2, c1);
		m_colors_rgb->GetTypedTuple(id * 2 + 1, c2);
		obj->m_colors_rgb->SetNumberOfComponents(m_colors_rgb->GetNumberOfComponents());
		obj->m_colors_rgb->InsertNextTypedTuple(c1);
		obj->m_colors_rgb->InsertNextTypedTuple(c2);
		obj->m_use_various_colors = true;
	}
	else
	{
		double rgb[3];
		m_actor->GetProperty()->GetColor(rgb);
		obj->SetUniformColor((float)rgb[0], (float)rgb[1], (float)rgb[2]);
	}

	obj->Create();
	obj->Modified();
	return obj;
}
void Tube::RemoveObjects(const std::vector<vtkIdType>& ids)
{
	const vtkIdType num_segments = m_lines->GetNumberOfCells();
	std::vector<vtkIdType> to_remove(ids);
	// 範囲外(負値や num_segments 以上)のIDが混じっていると、後段のスキャンでの
	// 昇順一致判定がずれて以降のIDが正しく削除できなくなるため、ここで弾いておく。
	to_remove.erase(std::remove_if(to_remove.begin(), to_remove.end(),
	                               [num_segments](vtkIdType id)
	                               {
		                               return id < 0 || id >= num_segments;
	                               }),
	                to_remove.end());
	std::sort(to_remove.begin(), to_remove.end());
	to_remove.erase(std::unique(to_remove.begin(), to_remove.end()), to_remove.end());
	if (to_remove.empty())
		return;

	std::vector<std::array<double, 3>> starts(num_segments), ends(num_segments);
	for (vtkIdType i = 0; i < num_segments; ++i)
	{
		m_points->GetPoint(i * 2, starts[i].data());
		m_points->GetPoint(i * 2 + 1, ends[i].data());
	}
	std::vector<std::array<unsigned char, 4>> start_colors, end_colors;
	if (m_use_various_colors)
	{
		start_colors.resize(num_segments);
		end_colors.resize(num_segments);
		for (vtkIdType i = 0; i < num_segments; ++i)
		{
			m_colors_rgb->GetTypedTuple(i * 2, start_colors[i].data());
			m_colors_rgb->GetTypedTuple(i * 2 + 1, end_colors[i].data());
		}
	}
	std::vector<float> start_radii, end_radii;
	if (m_use_various_radii)
	{
		start_radii.resize(num_segments);
		end_radii.resize(num_segments);
		for (vtkIdType i = 0; i < num_segments; ++i)
		{
			start_radii[i] = m_radii->GetValue(i * 2);
			end_radii[i] = m_radii->GetValue(i * 2 + 1);
		}
	}

	m_points->Reset();
	m_lines->Reset();
	if (m_use_various_colors)
		m_colors_rgb->Reset();
	if (m_use_various_radii)
		m_radii->Reset();

	std::size_t skip = 0;
	for (vtkIdType i = 0; i < num_segments; ++i)
	{
		if (skip < to_remove.size() && to_remove[skip] == i)
		{
			++skip;
			continue;
		}
		vtkIdType id1 = m_points->InsertNextPoint(starts[i].data());
		vtkIdType id2 = m_points->InsertNextPoint(ends[i].data());
		m_lines->InsertNextCell(2);
		m_lines->InsertCellPoint(id1);
		m_lines->InsertCellPoint(id2);
		if (m_use_various_colors)
		{
			m_colors_rgb->InsertNextTypedTuple(start_colors[i].data());
			m_colors_rgb->InsertNextTypedTuple(end_colors[i].data());
		}
		if (m_use_various_radii)
		{
			m_radii->InsertNextValue(start_radii[i]);
			m_radii->InsertNextValue(end_radii[i]);
		}
	}

	Create();
	this->Modified();
}
void Tube::RemoveAllObjects()
{
	m_points->Reset();
	m_lines->Reset();
	if (m_use_various_colors)
		m_colors_rgb->Reset();
	if (m_use_various_radii)
		m_radii->Reset();
	Create();
	this->Modified();
}

} // namespace renderer
} // namespace adapt
