#include <Renderer/Interactor/CellLocator.h>
#include <vtkObjectFactory.h>
#include <vtkIdList.h>
#include <vtkGenericCell.h>
#include <vtkDataSet.h>
#include <vtkSmartPointer.h>

namespace adapt
{

namespace renderer
{

vtkStandardNewMacro(CellLocator);

CellLocator::CellLocator() {}
CellLocator::~CellLocator() {}

static bool vtkCellLocator_Inside(const double bounds[6], const double point[3])
{
	if (point[0] < bounds[0] || point[0] > bounds[1] ||
		point[1] < bounds[2] || point[1] > bounds[3] ||
		point[2] < bounds[4] || point[2] > bounds[5]) return false;
	return true;
}

void CellLocator::FindCells(double x[3], vtkIdList* reslist)
{
	vtkGenericCell* cell = this->GenericCell;
	vtkIdList* cell_ids;
	int ijk[3];
	int sub_id;
	double dist2;
	double cell_bounds[6];
	double pcoords[3];
	double weights[32];

	this->BuildLocator();

	int leaf_start = this->NumberOfOctants
		- this->NumberOfDivisions * this->NumberOfDivisions * this->NumberOfDivisions;

	for (int j = 0; j < 3; j++)
	{
		ijk[j] = static_cast<int>((x[j] - this->Bounds[2 * j]) / this->H[j]);

		if (ijk[j] < 0)
		{
			ijk[j] = 0;
		}
		else if (ijk[j] >= this->NumberOfDivisions)
		{
			ijk[j] = this->NumberOfDivisions - 1;
		}
	}

	if ((cell_ids =
			this->Tree[leaf_start + ijk[0] + ijk[1] * this->NumberOfDivisions +
			ijk[2] * this->NumberOfDivisions * this->NumberOfDivisions]) != nullptr)
	{
		for (int j = 0; j < cell_ids->GetNumberOfIds(); j++)
		{
			int cell_id = cell_ids->GetId(j);
			if (this->CacheCellBounds)
			{
				if (this->InsideCellBounds(x, cell_id))
				{
					this->DataSet->GetCell(cell_id, cell);
					if (cell->EvaluatePosition(x, nullptr, sub_id, pcoords, dist2, weights) == 1)
					{
						reslist->InsertNextId(cell_id);
					}
				}
			}
			else
			{
				this->DataSet->GetCellBounds(cell_id, cell_bounds);
				if (vtkCellLocator_Inside(cell_bounds, x))
				{
					this->DataSet->GetCell(cell_id, cell);
					if (cell->EvaluatePosition(x, nullptr, sub_id, pcoords, dist2, weights) == 1)
					{
						reslist->InsertNextId(cell_id);
					}
				}
			}
		}
	}
}

}
}
