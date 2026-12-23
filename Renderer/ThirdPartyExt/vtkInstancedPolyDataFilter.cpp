#include "vtkInstancedPolyDataFilter.h"

#include <vtkCellArray.h>
#include <vtkDataArray.h>
#include <vtkFloatArray.h>
#include <vtkIdList.h>
#include <vtkIdTypeArray.h>
#include <vtkInformation.h>
#include <vtkInformationVector.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkObjectFactory.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkUnsignedCharArray.h>

#include <cmath>
#include <algorithm>

namespace
{
void MultiplyMatrix3x3(const double a[3][3], const double b[3][3], double out[3][3])
{
	for (int row = 0; row < 3; ++row)
	{
		for (int col = 0; col < 3; ++col)
		{
			out[row][col] = a[row][0] * b[0][col] + a[row][1] * b[1][col] + a[row][2] * b[2][col];
		}
	}
}

void CopyAxesFromMatrix(const double matrix[3][3], double xAxis[3], double yAxis[3], double zAxis[3])
{
	xAxis[0] = matrix[0][0];
	xAxis[1] = matrix[1][0];
	xAxis[2] = matrix[2][0];

	yAxis[0] = matrix[0][1];
	yAxis[1] = matrix[1][1];
	yAxis[2] = matrix[2][1];

	zAxis[0] = matrix[0][2];
	zAxis[1] = matrix[1][2];
	zAxis[2] = matrix[2][2];
}
} // namespace

vtkStandardNewMacro(vtkInstancedPolyDataFilter);

vtkInstancedPolyDataFilter::vtkInstancedPolyDataFilter()
{
	this->SetNumberOfInputPorts(1);
	this->SetNumberOfOutputPorts(1);
}

void vtkInstancedPolyDataFilter::SetPositions(const std::vector<Vec3f>& positions)
{
	this->Positions = positions;
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetPositions(std::vector<Vec3f>&& positions)
{
	this->Positions = std::move(positions);
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetUniformColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
	this->CurrentColorMode = ColorMode::Uniform;
	this->UniformColor = {r, g, b, a};
	this->Colors.clear();
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetColors(const std::vector<Color4ub>& colors)
{
	this->CurrentColorMode = ColorMode::PerInstance;
	this->Colors = colors;
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetColors(std::vector<Color4ub>&& colors)
{
	this->CurrentColorMode = ColorMode::PerInstance;
	this->Colors = std::move(colors);
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetUniformScale(float scale)
{
	this->CurrentScaleMode = ScaleMode::Uniform;
	this->UniformScale = scale;
	this->Scales.clear();
	this->ScaleVectors.clear();
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetUniformScale(float sx, float sy, float sz)
{
	this->CurrentScaleMode = ScaleMode::UniformVector;
	this->UniformScaleVector = {sx, sy, sz};
	this->Scales.clear();
	this->ScaleVectors.clear();
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetScales(const std::vector<float>& scales)
{
	this->CurrentScaleMode = ScaleMode::PerInstance;
	this->Scales = scales;
	this->ScaleVectors.clear();
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetScales(std::vector<float>&& scales)
{
	this->CurrentScaleMode = ScaleMode::PerInstance;
	this->Scales = std::move(scales);
	this->ScaleVectors.clear();
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetScales(const std::vector<Vec3f>& scales)
{
	this->CurrentScaleMode = ScaleMode::PerInstanceVector;
	this->ScaleVectors = scales;
	this->Scales.clear();
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetScales(std::vector<Vec3f>&& scales)
{
	this->CurrentScaleMode = ScaleMode::PerInstanceVector;
	this->ScaleVectors = std::move(scales);
	this->Scales.clear();
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetUniformDirectionAndRoll(const Vec3f& direction, float rollDeg)
{
	this->CurrentRotationMode = RotationMode::DirectionRoll;
	this->UniformDirectionRoll.Direction = direction;
	this->UniformDirectionRoll.RollDeg = rollDeg;
	this->DirectionRolls.clear();
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetDirectionAndRolls(const std::vector<DirectionRoll>& rotations)
{
	this->CurrentRotationMode = RotationMode::DirectionRoll;
	this->DirectionRolls = rotations;
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetDirectionAndRolls(std::vector<DirectionRoll>&& rotations)
{
	this->CurrentRotationMode = RotationMode::DirectionRoll;
	this->DirectionRolls = std::move(rotations);
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetRodrigues(std::vector<Vec3f> vectors)
{
	this->CurrentRotationMode = RotationMode::Rodrigues;
	this->EulerAnglesDeg = std::move(vectors);
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetUniformRodrigues(const Vec3f& vector)
{
	this->CurrentRotationMode = RotationMode::Rodrigues;
	this->UniformEulerAnglesDeg = vector;
	this->EulerAnglesDeg.clear();
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetUniformEulerXYZ(const Vec3f& eulerAnglesDeg)
{
	this->CurrentRotationMode = RotationMode::EulerXYZ;
	this->UniformEulerAnglesDeg = eulerAnglesDeg;
	this->EulerAnglesDeg.clear();
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetEulerXYZs(const std::vector<Vec3f>& eulerAnglesDeg)
{
	this->CurrentRotationMode = RotationMode::EulerXYZ;
	this->EulerAnglesDeg = eulerAnglesDeg;
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetEulerXYZs(std::vector<Vec3f>&& eulerAnglesDeg)
{
	this->CurrentRotationMode = RotationMode::EulerXYZ;
	this->EulerAnglesDeg = std::move(eulerAnglesDeg);
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetUniformEulerZXZ(const Vec3f& eulerAnglesDeg)
{
	this->CurrentRotationMode = RotationMode::EulerZXZ;
	this->UniformEulerAnglesDeg = eulerAnglesDeg;
	this->EulerAnglesDeg.clear();
	this->Modified();
}

void vtkInstancedPolyDataFilter::SetEulerZXZs(const std::vector<Vec3f>& eulerAnglesDeg)
{
	this->CurrentRotationMode = RotationMode::EulerZXZ;
	this->EulerAnglesDeg = eulerAnglesDeg;
	this->Modified();
}
void vtkInstancedPolyDataFilter::SetEulerZXZs(std::vector<Vec3f>&& eulerAnglesDeg)
{
	this->CurrentRotationMode = RotationMode::EulerZXZ;
	this->EulerAnglesDeg = std::move(eulerAnglesDeg);
	this->Modified();
}

vtkIdType vtkInstancedPolyDataFilter::GetNumberOfInstances() const
{
	return static_cast<vtkIdType>(this->Positions.size());
}
const std::vector<vtkInstancedPolyDataFilter::Vec3f>& vtkInstancedPolyDataFilter::GetPositions() const
{
	return this->Positions;
}

vtkInstancedPolyDataFilter::ColorMode vtkInstancedPolyDataFilter::GetColorMode() const
{
	return this->CurrentColorMode;
}
vtkInstancedPolyDataFilter::Color4ub vtkInstancedPolyDataFilter::GetUniformColor() const
{
	return this->UniformColor;
}
const std::vector<vtkInstancedPolyDataFilter::Color4ub>& vtkInstancedPolyDataFilter::GetColors() const
{
	return this->Colors;
}

vtkInstancedPolyDataFilter::ScaleMode vtkInstancedPolyDataFilter::GetScaleMode() const
{
	return this->CurrentScaleMode;
}
float vtkInstancedPolyDataFilter::GetUniformScale() const
{
	return this->UniformScale;
}
vtkInstancedPolyDataFilter::Vec3f vtkInstancedPolyDataFilter::GetUniformScaleVector() const
{
	return this->UniformScaleVector;
}
const std::vector<float>& vtkInstancedPolyDataFilter::GetScales() const
{
	return this->Scales;
}
const std::vector<vtkInstancedPolyDataFilter::Vec3f>& vtkInstancedPolyDataFilter::GetScaleVectors() const
{
	return this->ScaleVectors;
}

vtkInstancedPolyDataFilter::RotationMode vtkInstancedPolyDataFilter::GetRotationMode() const
{
	return this->CurrentRotationMode;
}
vtkInstancedPolyDataFilter::DirectionRoll vtkInstancedPolyDataFilter::GetUniformDirectionRoll() const
{
	return this->UniformDirectionRoll;
}
const std::vector<vtkInstancedPolyDataFilter::DirectionRoll>& vtkInstancedPolyDataFilter::GetDirectionRolls() const
{
	return this->DirectionRolls;
}
vtkInstancedPolyDataFilter::Vec3f vtkInstancedPolyDataFilter::GetUniformEulerAnglesDeg() const
{
	return this->UniformEulerAnglesDeg;
}
const std::vector<vtkInstancedPolyDataFilter::Vec3f>& vtkInstancedPolyDataFilter::GetEulerAnglesDeg() const
{
	return this->EulerAnglesDeg;
}

vtkIdType vtkInstancedPolyDataFilter::AddInstance(const Vec3f& position)
{
	this->Positions.push_back(position);
	this->Modified();
	return static_cast<vtkIdType>(this->Positions.size() - 1);
}
void vtkInstancedPolyDataFilter::AddColor(const Color4ub& color)
{
	this->Colors.push_back(color);
	this->Modified();
}
void vtkInstancedPolyDataFilter::AddScale(float scale)
{
	this->Scales.push_back(scale);
	this->Modified();
}
void vtkInstancedPolyDataFilter::AddScale(const Vec3f& scale)
{
	this->ScaleVectors.push_back(scale);
	this->Modified();
}
void vtkInstancedPolyDataFilter::AddDirectionAndRoll(const DirectionRoll& rotation)
{
	this->DirectionRolls.push_back(rotation);
	this->Modified();
}
void vtkInstancedPolyDataFilter::AddEulerAngles(const Vec3f& eulerAnglesDeg)
{
	this->EulerAnglesDeg.push_back(eulerAnglesDeg);
	this->Modified();
}
void vtkInstancedPolyDataFilter::RemoveInstance(vtkIdType index)
{
	if (index < 0 || index >= static_cast<vtkIdType>(this->Positions.size()))
	{
		return;
	}
	this->Positions.erase(this->Positions.begin() + index);

	if (this->CurrentColorMode == ColorMode::PerInstance && index < static_cast<vtkIdType>(this->Colors.size()))
	{
		this->Colors.erase(this->Colors.begin() + index);
	}

	if (this->CurrentScaleMode == ScaleMode::PerInstance && index < static_cast<vtkIdType>(this->Scales.size()))
	{
		this->Scales.erase(this->Scales.begin() + index);
	}
	else if (this->CurrentScaleMode == ScaleMode::PerInstanceVector &&
	         index < static_cast<vtkIdType>(this->ScaleVectors.size()))
	{
		this->ScaleVectors.erase(this->ScaleVectors.begin() + index);
	}

	if (this->CurrentRotationMode == RotationMode::DirectionRoll &&
	    index < static_cast<vtkIdType>(this->DirectionRolls.size()))
	{
		this->DirectionRolls.erase(this->DirectionRolls.begin() + index);
	}
	else if ((this->CurrentRotationMode != RotationMode::DirectionRoll) &&
	         index < static_cast<vtkIdType>(this->EulerAnglesDeg.size()))
	{
		this->EulerAnglesDeg.erase(this->EulerAnglesDeg.begin() + index);
	}

	this->Modified();
}

int vtkInstancedPolyDataFilter::FillInputPortInformation(int port, vtkInformation* info)
{
	if (port == 0)
	{
		info->Set(vtkAlgorithm::INPUT_REQUIRED_DATA_TYPE(), "vtkPolyData");
		return 1;
	}

	return 0;
}

int vtkInstancedPolyDataFilter::RequestData(vtkInformation*, vtkInformationVector** inputVector,
                                            vtkInformationVector* outputVector)
{
	vtkPolyData* source = vtkPolyData::GetData(inputVector[0], 0);
	vtkPolyData* output = vtkPolyData::GetData(outputVector, 0);
	if (source == nullptr || output == nullptr)
	{
		return 0;
	}

	vtkPoints* sourcePoints = source->GetPoints();
	vtkCellArray* sourcePolys = source->GetPolys();
	if (sourcePoints == nullptr || sourcePolys == nullptr)
	{
		return 0;
	}
	// vtkSphereSource/vtkCylinderSource等は滑らかな曲面を近似するための解析的な頂点法線を持っている。
	// vtkGlyph3Dはインスタンスごとにこの法線を回転させて引き継ぐことで低ポリゴンでも滑らかに見せているため、
	// ここでも同様に法線を各インスタンスの回転(・非一様スケールの場合は逆転置)を適用して引き継ぐ。
	vtkDataArray* sourceNormals = source->GetPointData()->GetNormals();

	const vtkIdType sourcePointCount = sourcePoints->GetNumberOfPoints();
	const vtkIdType instanceCount = static_cast<vtkIdType>(this->Positions.size());
	const vtkIdType sourceCellCount = sourcePolys->GetNumberOfCells();
	const vtkIdType totalPointCount = sourcePointCount * instanceCount;
	const vtkIdType totalCellCount = sourceCellCount * instanceCount;

	vtkNew<vtkPoints> outPoints;
	vtkNew<vtkFloatArray> outPointData;
	outPointData->SetNumberOfComponents(3);
	float* outPointPtr = outPointData->WritePointer(0, totalPointCount * 3);

	vtkNew<vtkUnsignedCharArray> outColors;
	// 不透明な描画にはalpha配列を展開しない。
	const int color_components = this->HasTranslucentColors() ? 4 : 3;
	outColors->SetNumberOfComponents(color_components);
	unsigned char* outColorPtr = outColors->WritePointer(0, totalPointCount * color_components);

	vtkNew<vtkFloatArray> outNormalData;
	float* outNormalPtr = nullptr;
	if (sourceNormals != nullptr)
	{
		outNormalData->SetNumberOfComponents(3);
		outNormalData->SetName("Normals");
		outNormalPtr = outNormalData->WritePointer(0, totalPointCount * 3);
	}

	vtkNew<vtkCellArray> outPolys;
	vtkNew<vtkIdTypeArray> offsets;
	vtkNew<vtkIdTypeArray> connectivity;
	vtkIdType* offsetPtr = offsets->WritePointer(0, totalCellCount + 1);
	// 四角形や円柱の端面も分割せずに複製する。接続数は面数の3倍とは限らない。
	const vtkIdType source_connectivity_count = sourcePolys->GetNumberOfConnectivityIds();
	vtkIdType* connPtr = connectivity->WritePointer(0, source_connectivity_count * instanceCount);
	vtkIdType connection_index = 0;

	vtkNew<vtkIdList> cellPoints;
	vtkIdType globalPointBase = 0;
	vtkIdType globalCell = 0;

	for (vtkIdType instanceId = 0; instanceId < instanceCount; ++instanceId)
	{
		const Vec3f& position = this->Positions[static_cast<std::size_t>(instanceId)];

		unsigned char rgba[4];
		double scale[3];
		double xAxis[3];
		double yAxis[3];
		double zAxis[3];
		if (!this->TryGetColor(instanceId, rgba) || !this->TryGetScale(instanceId, scale) ||
		    !this->TryBuildFrame(instanceId, xAxis, yAxis, zAxis))
		{
			return 0;
		}

		// 法線は点と違い、非一様スケールがある場合は逆転置行列で変換する必要があるため、
		// スケール適用前の(回転のみの)単位軸を別途残しておく。
		const double xAxisUnit[3] = {xAxis[0], xAxis[1], xAxis[2]};
		const double yAxisUnit[3] = {yAxis[0], yAxis[1], yAxis[2]};
		const double zAxisUnit[3] = {zAxis[0], zAxis[1], zAxis[2]};

		// TryBuildFrameが生成する基底は(direction/rollの組み合わせによっては)左手系、
		// すなわち鏡映になることがある。点の位置計算では対称形状ゆえに問題にならないが、
		// 法線の逆転置変換は鏡映の下では符号が反転してしまうため、行列式の符号で補正する。
		double axisCross[3];
		Cross(yAxisUnit, zAxisUnit, axisCross);
		const double handedness = (Dot(xAxisUnit, axisCross) < 0.0) ? -1.0 : 1.0;

		xAxis[0] *= scale[0];
		xAxis[1] *= scale[0];
		xAxis[2] *= scale[0];
		yAxis[0] *= scale[1];
		yAxis[1] *= scale[1];
		yAxis[2] *= scale[1];
		zAxis[0] *= scale[2];
		zAxis[1] *= scale[2];
		zAxis[2] *= scale[2];

		for (vtkIdType sourcePointId = 0; sourcePointId < sourcePointCount; ++sourcePointId)
		{
			double local[3];
			sourcePoints->GetPoint(sourcePointId, local);
			const vtkIdType pointBase = (globalPointBase + sourcePointId) * 3;
			const vtkIdType colorBase = (globalPointBase + sourcePointId) * color_components;

			outPointPtr[pointBase + 0] =
			    static_cast<float>(position[0] + local[0] * xAxis[0] + local[1] * yAxis[0] + local[2] * zAxis[0]);
			outPointPtr[pointBase + 1] =
			    static_cast<float>(position[1] + local[0] * xAxis[1] + local[1] * yAxis[1] + local[2] * zAxis[1]);
			outPointPtr[pointBase + 2] =
			    static_cast<float>(position[2] + local[0] * xAxis[2] + local[1] * yAxis[2] + local[2] * zAxis[2]);

			outColorPtr[colorBase + 0] = rgba[0];
			outColorPtr[colorBase + 1] = rgba[1];
			outColorPtr[colorBase + 2] = rgba[2];
			if (color_components == 4)
				outColorPtr[colorBase + 3] = rgba[3];

			if (outNormalPtr != nullptr)
			{
				double n[3];
				sourceNormals->GetTuple(sourcePointId, n);
				// 非一様スケールの下での法線変換は逆転置行列(=単位軸はそのまま、各軸成分をスケールで割る)を用いる。
				const double nx = n[0] / scale[0];
				const double ny = n[1] / scale[1];
				const double nz = n[2] / scale[2];
				double outN[3];
				outN[0] = handedness * (nx * xAxisUnit[0] + ny * yAxisUnit[0] + nz * zAxisUnit[0]);
				outN[1] = handedness * (nx * xAxisUnit[1] + ny * yAxisUnit[1] + nz * zAxisUnit[1]);
				outN[2] = handedness * (nx * xAxisUnit[2] + ny * yAxisUnit[2] + nz * zAxisUnit[2]);
				Normalize(outN);

				outNormalPtr[pointBase + 0] = static_cast<float>(outN[0]);
				outNormalPtr[pointBase + 1] = static_cast<float>(outN[1]);
				outNormalPtr[pointBase + 2] = static_cast<float>(outN[2]);
			}
		}

		sourcePolys->InitTraversal();
		while (sourcePolys->GetNextCell(cellPoints))
		{
			// 面の順序を保つことで、Pick時も面番号から元のインスタンスを求められる。
			offsetPtr[globalCell] = connection_index;
			for (vtkIdType vertex = 0; vertex < cellPoints->GetNumberOfIds(); ++vertex)
				connPtr[connection_index++] = globalPointBase + cellPoints->GetId(vertex);
			++globalCell;
		}

		globalPointBase += sourcePointCount;
	}

	offsetPtr[totalCellCount] = connection_index;
	outPoints->SetData(outPointData);
	outPolys->SetData(offsets, connectivity);
	output->SetPoints(outPoints);
	output->SetPolys(outPolys);
	output->GetPointData()->SetScalars(outColors);
	if (outNormalPtr != nullptr)
	{
		output->GetPointData()->SetNormals(outNormalData);
	}
	return 1;
}

void vtkInstancedPolyDataFilter::Normalize(double v[3])
{
	const double n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	if (n > 1e-12)
	{
		v[0] /= n;
		v[1] /= n;
		v[2] /= n;
	}
	else
	{
		v[0] = 0.0;
		v[1] = 1.0;
		v[2] = 0.0;
	}
}

double vtkInstancedPolyDataFilter::Dot(const double a[3], const double b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void vtkInstancedPolyDataFilter::Cross(const double a[3], const double b[3], double c[3])
{
	c[0] = a[1] * b[2] - a[2] * b[1];
	c[1] = a[2] * b[0] - a[0] * b[2];
	c[2] = a[0] * b[1] - a[1] * b[0];
}

void vtkInstancedPolyDataFilter::BuildFrameYAlongDirectionWithRoll(const float directionIn[3], float rollDeg,
                                                                   double xAxis[3], double yAxis[3], double zAxis[3])
{
	yAxis[0] = directionIn[0];
	yAxis[1] = directionIn[1];
	yAxis[2] = directionIn[2];
	Normalize(yAxis);

	double tmp[3] = {0.0, 0.0, 1.0};
	if (std::fabs(Dot(yAxis, tmp)) > 0.999)
	{
		tmp[0] = 1.0;
		tmp[1] = 0.0;
		tmp[2] = 0.0;
	}

	double x0[3];
	Cross(tmp, yAxis, x0);
	Normalize(x0);

	double z0[3];
	Cross(yAxis, x0, z0);
	Normalize(z0);

	const double r = vtkMath::RadiansFromDegrees(static_cast<double>(rollDeg));
	const double cr = std::cos(r);
	const double sr = std::sin(r);

	xAxis[0] = cr * x0[0] + sr * z0[0];
	xAxis[1] = cr * x0[1] + sr * z0[1];
	xAxis[2] = cr * x0[2] + sr * z0[2];

	zAxis[0] = -sr * x0[0] + cr * z0[0];
	zAxis[1] = -sr * x0[1] + cr * z0[1];
	zAxis[2] = -sr * x0[2] + cr * z0[2];
}

void vtkInstancedPolyDataFilter::BuildFrameFromEulerXYZ(const float anglesDeg[3], double xAxis[3], double yAxis[3],
                                                        double zAxis[3])
{
	const double rx = vtkMath::RadiansFromDegrees(static_cast<double>(anglesDeg[0]));
	const double ry = vtkMath::RadiansFromDegrees(static_cast<double>(anglesDeg[1]));
	const double rz = vtkMath::RadiansFromDegrees(static_cast<double>(anglesDeg[2]));

	const double mx[3][3] = {{1.0, 0.0, 0.0}, {0.0, std::cos(rx), -std::sin(rx)}, {0.0, std::sin(rx), std::cos(rx)}};
	const double my[3][3] = {{std::cos(ry), 0.0, std::sin(ry)}, {0.0, 1.0, 0.0}, {-std::sin(ry), 0.0, std::cos(ry)}};
	const double mz[3][3] = {{std::cos(rz), -std::sin(rz), 0.0}, {std::sin(rz), std::cos(rz), 0.0}, {0.0, 0.0, 1.0}};

	double mxy[3][3];
	double mxyz[3][3];
	MultiplyMatrix3x3(mx, my, mxy);
	MultiplyMatrix3x3(mxy, mz, mxyz);
	CopyAxesFromMatrix(mxyz, xAxis, yAxis, zAxis);
}

void vtkInstancedPolyDataFilter::BuildFrameFromEulerZXZ(const float anglesDeg[3], double xAxis[3], double yAxis[3],
                                                        double zAxis[3])
{
	const double rz0 = vtkMath::RadiansFromDegrees(static_cast<double>(anglesDeg[0]));
	const double rx = vtkMath::RadiansFromDegrees(static_cast<double>(anglesDeg[1]));
	const double rz1 = vtkMath::RadiansFromDegrees(static_cast<double>(anglesDeg[2]));

	const double mz0[3][3] = {
	    {std::cos(rz0), -std::sin(rz0), 0.0}, {std::sin(rz0), std::cos(rz0), 0.0}, {0.0, 0.0, 1.0}};
	const double mx[3][3] = {{1.0, 0.0, 0.0}, {0.0, std::cos(rx), -std::sin(rx)}, {0.0, std::sin(rx), std::cos(rx)}};
	const double mz1[3][3] = {
	    {std::cos(rz1), -std::sin(rz1), 0.0}, {std::sin(rz1), std::cos(rz1), 0.0}, {0.0, 0.0, 1.0}};

	double mzx[3][3];
	double mzxz[3][3];
	MultiplyMatrix3x3(mz0, mx, mzx);
	MultiplyMatrix3x3(mzx, mz1, mzxz);
	CopyAxesFromMatrix(mzxz, xAxis, yAxis, zAxis);
}

bool vtkInstancedPolyDataFilter::HasTranslucentColors() const
{
	if (this->CurrentColorMode == ColorMode::Uniform)
		return this->UniformColor[3] < 255;
	return std::any_of(this->Colors.begin(), this->Colors.end(),
		[](const auto& color) { return color[3] < 255; });
}

bool vtkInstancedPolyDataFilter::TryGetColor(vtkIdType instanceId, unsigned char rgba[4]) const
{
	if (this->CurrentColorMode == ColorMode::Uniform)
	{
		rgba[0] = this->UniformColor[0];
		rgba[1] = this->UniformColor[1];
		rgba[2] = this->UniformColor[2];
		rgba[3] = this->UniformColor[3];
		return true;
	}

	if (instanceId < 0 || instanceId >= static_cast<vtkIdType>(this->Colors.size()))
	{
		return false;
	}

	const Color4ub& color = this->Colors[static_cast<std::size_t>(instanceId)];
	rgba[0] = color[0];
	rgba[1] = color[1];
	rgba[2] = color[2];
	rgba[3] = color[3];
	return true;
}

bool vtkInstancedPolyDataFilter::TryGetScale(vtkIdType instanceId, double scale[3]) const
{
	switch (this->CurrentScaleMode)
	{
	case ScaleMode::Uniform:
		scale[0] = this->UniformScale;
		scale[1] = this->UniformScale;
		scale[2] = this->UniformScale;
		return true;
	case ScaleMode::UniformVector:
		scale[0] = this->UniformScaleVector[0];
		scale[1] = this->UniformScaleVector[1];
		scale[2] = this->UniformScaleVector[2];
		return true;
	case ScaleMode::PerInstance:
		if (instanceId < 0 || instanceId >= static_cast<vtkIdType>(this->Scales.size()))
		{
			return false;
		}
		scale[0] = this->Scales[static_cast<std::size_t>(instanceId)];
		scale[1] = scale[0];
		scale[2] = scale[0];
		return true;
	case ScaleMode::PerInstanceVector:
		if (instanceId < 0 || instanceId >= static_cast<vtkIdType>(this->ScaleVectors.size()))
		{
			return false;
		}
		scale[0] = this->ScaleVectors[static_cast<std::size_t>(instanceId)][0];
		scale[1] = this->ScaleVectors[static_cast<std::size_t>(instanceId)][1];
		scale[2] = this->ScaleVectors[static_cast<std::size_t>(instanceId)][2];
		return true;
	}

	return false;
}

bool vtkInstancedPolyDataFilter::TryBuildFrame(vtkIdType instanceId, double xAxis[3], double yAxis[3],
                                               double zAxis[3]) const
{
	switch (this->CurrentRotationMode)
	{
	case RotationMode::DirectionRoll:
		if (this->DirectionRolls.empty())
		{
			BuildFrameYAlongDirectionWithRoll(this->UniformDirectionRoll.Direction.data(),
			                                  this->UniformDirectionRoll.RollDeg, xAxis, yAxis, zAxis);
			return true;
		}
		if (instanceId < 0 || instanceId >= static_cast<vtkIdType>(this->DirectionRolls.size()))
		{
			return false;
		}
		{
			const DirectionRoll& rotation = this->DirectionRolls[static_cast<std::size_t>(instanceId)];
			BuildFrameYAlongDirectionWithRoll(rotation.Direction.data(), rotation.RollDeg, xAxis, yAxis, zAxis);
			return true;
		}
	case RotationMode::Rodrigues:
	{
		if (!this->EulerAnglesDeg.empty() &&
		    (instanceId < 0 || instanceId >= static_cast<vtkIdType>(this->EulerAnglesDeg.size())))
			return false;
		const auto& v = this->EulerAnglesDeg.empty() ? this->UniformEulerAnglesDeg
		                                             : this->EulerAnglesDeg[static_cast<size_t>(instanceId)];
		const double angle = std::hypot(double(v[0]), double(v[1]), double(v[2]));
		if (angle < 1e-15)
		{
			for (int i = 0; i < 3; ++i)
			{
				xAxis[i] = i == 0;
				yAxis[i] = i == 1;
				zAxis[i] = i == 2;
			}
			return true;
		}
		const double x = v[0] / angle, y = v[1] / angle, z = v[2] / angle, c = std::cos(angle), s = std::sin(angle),
		             t = 1 - c;
		xAxis[0] = c + x * x * t;
		xAxis[1] = y * x * t + z * s;
		xAxis[2] = z * x * t - y * s;
		yAxis[0] = x * y * t - z * s;
		yAxis[1] = c + y * y * t;
		yAxis[2] = z * y * t + x * s;
		zAxis[0] = x * z * t + y * s;
		zAxis[1] = y * z * t - x * s;
		zAxis[2] = c + z * z * t;
		return true;
	}
	case RotationMode::EulerXYZ:
		if (this->EulerAnglesDeg.empty())
		{
			BuildFrameFromEulerXYZ(this->UniformEulerAnglesDeg.data(), xAxis, yAxis, zAxis);
			return true;
		}
		if (instanceId < 0 || instanceId >= static_cast<vtkIdType>(this->EulerAnglesDeg.size()))
		{
			return false;
		}
		BuildFrameFromEulerXYZ(this->EulerAnglesDeg[static_cast<std::size_t>(instanceId)].data(), xAxis, yAxis, zAxis);
		return true;
	case RotationMode::EulerZXZ:
		if (this->EulerAnglesDeg.empty())
		{
			BuildFrameFromEulerZXZ(this->UniformEulerAnglesDeg.data(), xAxis, yAxis, zAxis);
			return true;
		}
		if (instanceId < 0 || instanceId >= static_cast<vtkIdType>(this->EulerAnglesDeg.size()))
		{
			return false;
		}
		BuildFrameFromEulerZXZ(this->EulerAnglesDeg[static_cast<std::size_t>(instanceId)].data(), xAxis, yAxis, zAxis);
		return true;
	}

	return false;
}
