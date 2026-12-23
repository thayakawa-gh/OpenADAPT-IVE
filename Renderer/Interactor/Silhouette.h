#ifndef ADAPT_RENDERER_SILHOUETTE_H
#define ADAPT_RENDERER_SILHOUETTE_H

#include <Renderer/Actor/Polygon.h>

#include <vtkActor.h>
#include <vtkCleanPolyData.h>
#include <vtkNew.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyDataSilhouette.h>
#include <vtkProperty.h>
#include <vtkTriangleFilter.h>

namespace adapt
{

namespace renderer
{

// Polygonの輪郭線を、視点方向に応じて抽出する。
// SetPolygonは出力ポートへ接続して元データの更新に追従する。
// SetSelectionは選択形状を一括生成して保持するため、選択や元データの変更時に呼び直す。
class Silhouette : public AbstractActor
{
public:

	Silhouette();
	Silhouette(Polygon* p);
	virtual ~Silhouette();
	Silhouette(Silhouette&& v) noexcept;
	Silhouette& operator=(Silhouette&& v) noexcept;

	void SetPolygon(Polygon* p);
	// 元Actorの選択要素をまとめ、1本の輪郭パイプラインで描画する。空の選択も許容する。
	void SetSelection(const Polygon& polygon, const std::vector<vtkIdType>& ids);

	void SetEnableFeatureAngle(bool b) { m_silhouette->SetEnableFeatureAngle(b); }
	void SetFeatureAngle(double angle) { SetEnableFeatureAngle(true); m_silhouette->SetFeatureAngle(angle); }
	void SetBorderEdges(bool b) { m_silhouette->SetBorderEdges(b); }
	void SetPieceInvariant(bool b) { m_silhouette->SetPieceInvariant(b); }

	//三角形分割されていない面が含まれる場合など、輪郭抽出前にvtkCleanPolyDataで
	//重複点の除去等を行いたい場合に有効にする(デフォルトで有効)。
	void SetEnableCleanPolyData(bool b) { m_enable_clean_poly_data = b; if (m_polygon) Create(); }

	void SetColor(double r, double g, double b) { m_actor->GetProperty()->SetColor(r, g, b); }
	void SetLineWidth(double w) { m_actor->GetProperty()->SetLineWidth(w); }

	virtual const vtkProp* GetActor_const() const override { return m_actor; }

protected:

	virtual vtkProp* GetActor() override { return m_actor; }
	virtual void Create() override;

	virtual void SetCamera(vtkCamera* camera) override { m_silhouette->SetCamera(camera); }

private:

	//輪郭抽出元のPolygon。所有はしない。
	Polygon* m_polygon = nullptr;
	vtkSmartPointer<vtkPolyData> m_selection_geometry;

	bool m_enable_clean_poly_data = true;
	vtkNew<vtkTriangleFilter> m_triangle_filter;
	vtkNew<vtkCleanPolyData> m_clean_poly_data;
	vtkNew<vtkPolyDataSilhouette> m_silhouette;
	vtkNew<vtkPolyDataMapper> m_poly_data_mapper;
	vtkNew<vtkActor> m_actor;
};

}
}

#endif
