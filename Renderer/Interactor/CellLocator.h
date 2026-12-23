#ifndef ADAPT_RENDERER_CELLLOCATOR_H
#define ADAPT_RENDERER_CELLLOCATOR_H

#include <vtkCellLocator.h>

namespace adapt
{

namespace renderer
{

class CellLocator : public vtkCellLocator
{
public:
	static CellLocator* New();

	void FindCells(double x[3], vtkIdList* idlist);

protected:
	CellLocator();
	virtual ~CellLocator();

private:
	CellLocator& operator=(const CellLocator& i) = delete;
};

}
}

#endif
