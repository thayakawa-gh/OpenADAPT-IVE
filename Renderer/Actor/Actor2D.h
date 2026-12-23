#ifndef ADAPT_RENDERER_ACTOR2D_H
#define ADAPT_RENDERER_ACTOR2D_H

#include <Renderer/Actor/Actor.h>

#include <vtkActor2D.h>

#include <limits>

namespace adapt
{

namespace renderer
{

//vtkActor(vtkProp3D)を使うPolygonと違い、2D表示のvtkActor2Dを使うActorの基底クラス。
//vtkActor2DはGetBounds()を持たないため、Actor::GetXrange()等が使うvtkProp::GetBounds()に頼れず、
//代わりにデータ追加時に更新するm_xmin/m_xmax等の範囲を返す。
class Actor2D : public AbstractActor
{
public:

	Actor2D();
	virtual ~Actor2D();
	Actor2D(Actor2D&& v) noexcept;
	Actor2D& operator=(Actor2D&& v) noexcept;

	virtual const vtkProp* GetActor_const() const override { return m_actor_2d; }

protected:

	virtual std::pair<double, double> GetXrange() const override { return { m_xmin, m_xmax }; }
	virtual std::pair<double, double> GetYrange() const override { return { m_ymin, m_ymax }; }
	virtual std::pair<double, double> GetZrange() const override { return { m_zmin, m_zmax }; }

	virtual vtkProp* GetActor() override { return m_actor_2d; }

	vtkActor2D* m_actor_2d;

	double m_xmin, m_xmax;
	double m_ymin, m_ymax;
	double m_zmin, m_zmax;
};

}
}

#endif
