#ifndef ADAPT_RENDERER_POLYGON_H
#define ADAPT_RENDERER_POLYGON_H

#include <Renderer/Actor/Actor.h>
#include <Renderer/Interactor/CellLocator.h>

#include <vtkActor.h>
#include <vtkAlgorithm.h>
#include <vtkAlgorithmOutput.h>
#include <vtkPoints.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProp.h>
#include <vtkProperty.h>
#include <vtkUnsignedCharArray.h>
#include <vtkSmartPointer.h>

namespace adapt
{

namespace renderer
{

class Polygon : public AbstractActor
{
public:
	Polygon();
	virtual ~Polygon() override;
	Polygon(const Polygon&) = delete;
	Polygon(Polygon&& v) noexcept;
	Polygon& operator=(const Polygon&) = delete;
	Polygon& operator=(Polygon&& v) noexcept;

	// 他の色関連API(colorやSetEdgeColor等)と同様、0-1の範囲で指定する。
	void SetUniformColor(float r, float g, float b);
	void SetUniformScale(float s);
	void SetUniformScale(float sx, float sy, float sz);

	void SetOpacity(float opacity);
	virtual void SetObjectOpacities(const std::vector<float>& values);
	void IncreaseOpacity(float opacity);
	float GetOpacity() const
	{
		return (float)m_actor->GetProperty()->GetOpacity();
	}
	void SetLighting(bool lighting);
	void InvertLighting();
	bool GetLighting() const
	{
		return m_actor->GetProperty()->GetLighting() != 0;
	}
	void SetBackFace(bool backface);
	bool GetBackFace() const
	{
		return m_actor->GetProperty()->GetBackfaceCulling() == 0;
	}
	void SetRenderPointsAsSpheres(bool b);
	bool GetRenderPointsAsSpheres() const
	{
		return m_actor->GetProperty()->GetRenderPointsAsSpheres() != 0;
	}
	void SetRenderLinesAsTubes(bool b);
	bool GetRenderLinesAsTubes() const
	{
		return m_actor->GetProperty()->GetRenderLinesAsTubes() != 0;
	}
	void SetRepresentation(int i); // 0:points, 1:wireframe, 2:surface
	int GetRepresentation() const
	{
		return m_actor->GetProperty()->GetRepresentation();
	}
	void SetEdgeVisibility(bool b);
	bool GetEdgeVisibility() const
	{
		return m_actor->GetProperty()->GetEdgeVisibility() != 0;
	}
	void SetEdgeColor(float r, float g, float b);
	std::array<float, 3> GetEdgeColor() const
	{
		double* c = m_actor->GetProperty()->GetEdgeColor();
		return std::array<float, 3>{(float)c[0], (float)c[1], (float)c[2]};
	}
	void SetLineWidth(float w);
	float GetLineWidth() const
	{
		return m_actor->GetProperty()->GetLineWidth();
	}
	void SetPointSize(float s);
	float GetPointSize() const
	{
		return m_actor->GetProperty()->GetPointSize();
	}

	void SetAmbient(float ambient);
	void SetAmbientColor(float ac1, float ac2, float ac3);
	float GetAmbient() const;
	std::array<float, 3> GetAmbientColor() const;

	void SetDiffuse(float diffuse);
	void SetDiffuseColor(float dc1, float dc2, float dc3);
	float GetDiffuse() const;
	std::array<float, 3> GetDiffuseColor() const;

	void SetSpecular(float specular);
	void SetSpecularPower(float sp);
	void SetSpecularColor(float sc1, float sc2, float sc3);
	float GetSpecular() const;
	float GetSpecularPower() const;
	std::array<float, 3> GetSpecularColor() const;

	virtual const vtkProp* GetActor_const() const override
	{
		return m_actor;
	}
	// Silhouette等、このPolygonが描画するポリゴンデータを別のパイプラインの入力として
	// さらに繋げたい場合に使う。m_poly_data_mapperへの入力(SetInputData/SetInputConnection
	// のどちらで設定していても、VTKは内部でvtkTrivialProducerを介した接続にするため
	// GetInputConnectionで取得できる)をそのまま返すので、以後のデータ更新(Modified())にも
	// パイプライン経由で自動的に追従する。
	vtkAlgorithmOutput* GetOutputPort() const
	{
		return m_poly_data_mapper->GetInputConnection(0, 0);
	}

	virtual void Modified() override;

	// ピッキング(LocateAllObjects)を無効化したい場合(例えば大量のインスタンスがあり、
	// CellLocatorの構築コストを払いたくない場合)にfalseにする。
	virtual void EnableCellLocator(bool b);
	bool CellLocatorIsEnabled() const
	{
		return m_use_cell_locator;
	}
	void RebuildCellLocator();
	CellLocator* GetLocator()
	{
		return m_cell_locator;
	}

	virtual int GetNumOfCells() const
	{
		return 0;
	}
	virtual vtkIdType PickObjectId(vtkIdType cell, const double* position) const;
	// 選択形状をActorのローカル座標でまとめる。別Object間では頂点を共有しない。
	virtual vtkSmartPointer<vtkPolyData> GetSelectionGeometry(const std::vector<vtkIdType>& ids) const;
	virtual std::vector<vtkIdType> LocateAllObjects(double x, double y, double z) const;

protected:
	virtual vtkProp* GetActor() override
	{
		return m_actor;
	}
	virtual void Create() override {}

	void InitMapper(vtkAlgorithmOutput* output);

	// 接続先だけを記録する。Createに続くModifiedで形状と色を確定してから索引を一度構築する。
	void BuildLocator(vtkAlgorithm* output);
	// Lineのように自前でvtkPolyDataを直接構築し、パイプライン(vtkAlgorithm)を介さないサブクラス向け。
	// データは直接書き換えるため、RebuildCellLocatorは追加のUpdateなしでそのままCellLocatorに反映される。
	void BuildLocator(vtkDataSet* dataset);

	// Glyph3D以外の(m_poly_data/m_pointsを自前で組み立てる)サブクラス向けに公開する。
	vtkPolyData* m_poly_data;
	vtkPoints* m_points;
	vtkUnsignedCharArray* m_colors_rgb;
	vtkPolyDataMapper* m_poly_data_mapper;
	vtkActor* m_actor;

private:
	std::array<unsigned char, 3> m_uniform_color{255, 255, 255};
	std::array<float, 3> m_uniform_scale{1.f, 1.f, 1.f};

	bool m_use_cell_locator = true;
	CellLocator* m_cell_locator;
	// BuildLocatorに渡されたアルゴリズム。RebuildCellLocatorで再実行し、CellLocatorに渡す
	// データセットを最新の状態に保つために保持する(所有はしない)。
	vtkAlgorithm* m_locator_source = nullptr;
};

} // namespace renderer
} // namespace adapt

#endif
