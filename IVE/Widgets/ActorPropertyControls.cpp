#include <IVE/Widgets/ActorPropertyControls.h>
#include <IVE/Widgets/ParameterHelp.h>
#include <IVE/Widgets/PropertySpinBox.h>
#include <QSettings>
#include <QJsonArray>
#include <vtkPointSetToLabelHierarchy.h>
#include <vtkLabelPlacementMapper.h>
#include <vtkTextProperty.h>

namespace adapt::ive
{
QJsonObject ActorPropertyDefaults(Shape shape)
{
	if (shape == Shape::Volume)
		return { { "Visibility", true }, { "Opacity", .25 }, { "Lighting", false } };
	QJsonObject geometry;
	switch (shape)
	{
	case Shape::Sphere:
		geometry = { { "Radius", .5 },
			{ "ThetaResolution", 8 },
			{ "PhiResolution", 8 },
			{ "StartTheta", 0 },
			{ "EndTheta", 360 },
			{ "StartPhi", 0 },
			{ "EndPhi", 180 },
			{ "LatLongTessellation", false } };
		break;
	case Shape::Cube:
		geometry = { { "XLength", 1 }, { "YLength", 1 }, { "ZLength", 1 } };
		break;
	case Shape::Arrow:
		geometry = { { "TipHeight", .35 },
			{ "TipRadius", .1 },
			{ "ShaftRadius", .03 },
			{ "TipResolution", 6 },
			{ "ShaftResolution", 6 } };
		break;
	case Shape::Cylinder:
		geometry = { { "Height", 1 }, { "Radius", 1 }, { "Resolution", 6 }, { "Capping", true } };
		break;
	case Shape::Tube:
		geometry = { { "NumberOfSides", 6 } };
		break;
	case Shape::Plane:
		geometry = { { "XResolution", 1 },
			{ "YResolution", 1 },
			{ "Origin", QJsonArray{ -.5, -.5, 0 } },
			{ "Point1", QJsonArray{ .5, -.5, 0 } },
			{ "Point2", QJsonArray{ -.5, .5, 0 } } };
		break;
	case Shape::Label:
	{
		// Label2Dと同じVTKオブジェクトから、使用中のバージョンでの初期値を取得する。
		vtkNew<vtkPointSetToLabelHierarchy> hierarchy;
		vtkNew<vtkLabelPlacementMapper> mapper;
		auto text = hierarchy->GetTextProperty();
		auto rgb = [](const double* value)
		{
			return QJsonArray{ value[0], value[1], value[2] };
		};
		auto offset = text->GetShadowOffset();
		geometry = {
			{ "FontSize", text->GetFontSize() }, { "Bold", bool(text->GetBold()) }, { "Italic", bool(text->GetItalic()) },
			{ "Shadow", bool(text->GetShadow()) }, { "ShadowOffset", QJsonArray{ offset[0], offset[1] } },
			{ "Opacity", text->GetOpacity() }, { "Color", rgb(text->GetColor()) }, { "Frame", bool(text->GetFrame()) },
			{ "FrameWidth", text->GetFrameWidth() }, { "FrameColor", rgb(text->GetFrameColor()) },
			{ "Justification", text->GetJustification() }, { "VerticalJustification", text->GetVerticalJustification() },
			{ "BackgroundColor", rgb(text->GetBackgroundColor()) }, { "BackgroundOpacity", text->GetBackgroundOpacity() },
			{ "TargetLabelCount", hierarchy->GetTargetLabelCount() }, { "MaximumDepth", hierarchy->GetMaximumDepth() },
			{ "DepthBuffer", mapper->GetUseDepthBuffer() }, { "PlaceAllLabels", mapper->GetPlaceAllLabels() },
			{ "MaximumLabelFraction", mapper->GetMaximumLabelFraction() }, { "Margin", mapper->GetMargin() },
			{ "IteratorType", mapper->GetIteratorType() }, { "Shape", mapper->GetShape() }, { "Style", mapper->GetStyle() }
		};
		break;
	}
	default:
		break;
	}
	geometry["Pickable"] = true;
	geometry["Visibility"] = true;
	if (shape == Shape::Plane)
	{
		geometry["Center"] = QJsonArray{ 0, 0, 0 };
		geometry["Normal"] = QJsonArray{ 0, 0, 1 };
	}
	if (shape != Shape::Label)
	{
		const QJsonObject surface{
			{ "Opacity", 1 }, { "Lighting", true }, { "BackFace", true }, { "Representation", 2 },
			{ "RenderLinesAsTubes", false }, { "RenderPointsAsSpheres", false }, { "EdgeVisibility", false },
			{ "EdgeColor", QJsonArray{ 0, 0, 0 } }, { "LineWidth", 1 }, { "PointSize", 1 }, { "CellLocator", shape != Shape::Tube },
			{ "Ambient", 0 }, { "Diffuse", 1 }, { "Specular", 0 }, { "SpecularPower", 1 },
			{ "AmbientColor", QJsonArray{ 1, 1, 1 } }, { "DiffuseColor", QJsonArray{ 1, 1, 1 } }, { "SpecularColor", QJsonArray{ 1, 1, 1 } }
		};
		for (auto it = surface.begin(); it != surface.end(); ++it)
			geometry[it.key()] = it.value();
		if (shape > Shape::Plane)
			geometry["UniformScale"] = QJsonArray{ 1, 1, 1 };
	}
	return geometry;
}

QDoubleSpinBox* ActorPropertyNumber(QWidget* parent, const QString& key, double value, bool color)
{
	const QStringList integers{ "ThetaResolution", "PhiResolution", "TipResolution", "ShaftResolution",
		"Resolution", "NumberOfSides", "XResolution", "YResolution", "FontSize", "FrameWidth",
		"Justification", "VerticalJustification", "Shape", "Style", "IteratorType", "TargetLabelCount",
		"MaximumDepth", "ShadowOffset" };
	const QStringList fractions{ "Ambient", "Diffuse", "Specular", "Opacity", "BackgroundOpacity",
		"MaximumLabelFraction", "TipHeight" };
	auto editor = new PropertySpinBox(parent);
	editor->setToolTip(ParameterHelp(key));
	editor->setDecimals(integers.contains(key) ? 0 : 6);
	editor->setRange(0, 1e9);
	if (color || fractions.contains(key))
		editor->setRange(0, 1);
	else if (key == "Origin" || key == "Point1" || key == "Point2" || key == "Center" ||
		key == "Normal" || key == "UniformScale" || key == "ShadowOffset")
		editor->setRange(-1e9, 1e9);
	else if (key.contains("Theta") && !key.contains("Resolution"))
		editor->setRange(0, 360);
	else if (key.contains("Phi") && !key.contains("Resolution"))
		editor->setRange(0, 180);
	else if (key == "SpecularPower")
		editor->setRange(0, 128);
	else if (key.contains("Resolution") || key == "NumberOfSides" || key == "FontSize")
		editor->setMinimum(key == "NumberOfSides" || key == "ThetaResolution" || key == "PhiResolution" ? 3 : 1);
	const QMap<QString, QString> steps{ { "Ambient", "ambient" }, { "Diffuse", "diffuse" },
		{ "Specular", "specular" }, { "SpecularPower", "specularPower" }, { "PointSize", "pointSize" } };
	const auto step_key = color ? QString("color") : steps.value(key);
	editor->setSingleStep(integers.contains(key) ? 1 : step_key.isEmpty() ? (fractions.contains(key) ? .05 : .1)
																		  : QSettings().value("Properties/" + step_key + "Step", color ? .01 : .05).toDouble());
	// 入力途中の値では重い形状更新を行わず、Enter・フォーカス移動・矢印操作で反映する。
	editor->setKeyboardTracking(false);
	editor->setValue(value);
	editor->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	editor->setMinimumWidth(editor->fontMetrics().horizontalAdvance("-0.000000") + 40);
	return editor;
}
} // namespace adapt::ive
