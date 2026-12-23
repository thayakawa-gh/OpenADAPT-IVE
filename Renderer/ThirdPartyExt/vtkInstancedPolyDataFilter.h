#ifndef ADAPT_RENDERER_INSTANCED_POLYDATA_FILTER_H
#define ADAPT_RENDERER_INSTANCED_POLYDATA_FILTER_H

#include <vtkPolyDataAlgorithm.h>

#include <array>
#include <vector>

class vtkInstancedPolyDataFilter : public vtkPolyDataAlgorithm
{
public:
	struct DirectionRoll
	{
		std::array<float, 3> Direction{0.0f, 1.0f, 0.0f};
		float RollDeg = 0.0f;
	};

	using Vec3f = std::array<float, 3>;
	using Color4ub = std::array<unsigned char, 4>;

	enum class ColorMode
	{
		Uniform,
		PerInstance
	};

	enum class ScaleMode
	{
		Uniform,
		UniformVector,
		PerInstance,
		PerInstanceVector
	};

	enum class RotationMode
	{
		DirectionRoll,
		EulerXYZ,
		EulerZXZ,
		Rodrigues
	};

	static vtkInstancedPolyDataFilter* New();
	vtkTypeMacro(vtkInstancedPolyDataFilter, vtkPolyDataAlgorithm);

	void SetPositions(const std::vector<Vec3f>& positions);
	void SetPositions(std::vector<Vec3f>&& positions);

	void SetUniformColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a = 255);
	void SetColors(const std::vector<Color4ub>& colors);
	void SetColors(std::vector<Color4ub>&& colors);

	void SetUniformScale(float scale);
	void SetUniformScale(float sx, float sy, float sz);
	void SetScales(const std::vector<float>& scales);
	void SetScales(std::vector<float>&& scales);
	void SetScales(const std::vector<Vec3f>& scales);
	void SetScales(std::vector<Vec3f>&& scales);

	void SetUniformDirectionAndRoll(const Vec3f& direction, float rollDeg);
	void SetDirectionAndRolls(const std::vector<DirectionRoll>& rotations);
	void SetDirectionAndRolls(std::vector<DirectionRoll>&& rotations);
	void SetUniformEulerXYZ(const Vec3f& eulerAnglesDeg);
	void SetEulerXYZs(const std::vector<Vec3f>& eulerAnglesDeg);
	void SetEulerXYZs(std::vector<Vec3f>&& eulerAnglesDeg);
	void SetUniformEulerZXZ(const Vec3f& eulerAnglesDeg);
	void SetEulerZXZs(const std::vector<Vec3f>& eulerAnglesDeg);
	void SetEulerZXZs(std::vector<Vec3f>&& eulerAnglesDeg);
	// Axis-angle rotation vector: vector length is the angle in radians.
	void SetRodrigues(std::vector<Vec3f> vectors);
	void SetUniformRodrigues(const Vec3f& vector);

	// 現在保持しているデータを参照するためのアクセサ。
	// AddInstance/RemoveInstanceで内部状態を直接更新できるようにし、
	// 呼び出し側(Glyph3D等)がデータを二重に保持しなくて済むようにする。
	vtkIdType GetNumberOfInstances() const;
	const std::vector<Vec3f>& GetPositions() const;

	ColorMode GetColorMode() const;
	Color4ub GetUniformColor() const;
	const std::vector<Color4ub>& GetColors() const;
	bool HasTranslucentColors() const;

	ScaleMode GetScaleMode() const;
	float GetUniformScale() const;
	Vec3f GetUniformScaleVector() const;
	const std::vector<float>& GetScales() const;
	const std::vector<Vec3f>& GetScaleVectors() const;

	RotationMode GetRotationMode() const;
	DirectionRoll GetUniformDirectionRoll() const;
	const std::vector<DirectionRoll>& GetDirectionRolls() const;
	Vec3f GetUniformEulerAnglesDeg() const;
	const std::vector<Vec3f>& GetEulerAnglesDeg() const;

	// 1インスタンスぶんの追加・削除。位置は常にインスタンスごとの値を持つため必須。
	// 色・スケール・回転は、現在Per-instanceモードになっているものだけ対応するAddXxxを呼ぶこと
	//(Uniformモードのものは呼ばなくてよい)。RemoveInstanceは現在のモードに応じて該当する
	// 全てのvectorから該当indexを取り除く。
	vtkIdType AddInstance(const Vec3f& position);
	void AddColor(const Color4ub& color);
	void AddScale(float scale);
	void AddScale(const Vec3f& scale);
	void AddDirectionAndRoll(const DirectionRoll& rotation);
	void AddEulerAngles(const Vec3f& eulerAnglesDeg);
	void RemoveInstance(vtkIdType index);

protected:
	vtkInstancedPolyDataFilter();
	~vtkInstancedPolyDataFilter() override = default;

	int FillInputPortInformation(int port, vtkInformation* info) override;
	int RequestData(vtkInformation*, vtkInformationVector**, vtkInformationVector*) override;

private:
	std::vector<Vec3f> Positions;

	ColorMode CurrentColorMode = ColorMode::Uniform;
	Color4ub UniformColor{255, 255, 255, 255};
	std::vector<Color4ub> Colors;

	ScaleMode CurrentScaleMode = ScaleMode::Uniform;
	float UniformScale = 1.0f;
	Vec3f UniformScaleVector{1.0f, 1.0f, 1.0f};
	std::vector<float> Scales;
	std::vector<Vec3f> ScaleVectors;

	RotationMode CurrentRotationMode = RotationMode::DirectionRoll;
	DirectionRoll UniformDirectionRoll;
	std::vector<DirectionRoll> DirectionRolls;
	Vec3f UniformEulerAnglesDeg{0.0f, 0.0f, 0.0f};
	std::vector<Vec3f> EulerAnglesDeg;

	static void Normalize(double v[3]);
	static double Dot(const double a[3], const double b[3]);
	static void Cross(const double a[3], const double b[3], double c[3]);
	static void BuildFrameYAlongDirectionWithRoll(const float directionIn[3], float rollDeg, double xAxis[3],
	                                              double yAxis[3], double zAxis[3]);
	static void BuildFrameFromEulerXYZ(const float anglesDeg[3], double xAxis[3], double yAxis[3], double zAxis[3]);
	static void BuildFrameFromEulerZXZ(const float anglesDeg[3], double xAxis[3], double yAxis[3], double zAxis[3]);

public:
	bool TryGetColor(vtkIdType instanceId, unsigned char rgba[4]) const;
	bool TryGetScale(vtkIdType instanceId, double scale[3]) const;
	bool TryBuildFrame(vtkIdType instanceId, double xAxis[3], double yAxis[3], double zAxis[3]) const;

private:
	vtkInstancedPolyDataFilter(const vtkInstancedPolyDataFilter&) = delete;
	void operator=(const vtkInstancedPolyDataFilter&) = delete;
};

#endif // ADAPT_RENDERER_INSTANCED_POLYDATA_FILTER_H
