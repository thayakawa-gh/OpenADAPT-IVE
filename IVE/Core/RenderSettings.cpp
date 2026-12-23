#include <Renderer/Actor/Volume.h>
#include <IVE/Core/RenderPipeline.h>
#include <Renderer/Actor/Glyph3D.h>
#include <Renderer/Actor/Label2D.h>
#include <Renderer/Actor/Line.h>
#include <QJsonArray>
#include <QRegularExpression>
#include <vtkActor.h>

namespace adapt::ive
{

void SetRenderShape(RenderSpec& spec, Shape shape)
{
	if (spec.shape == shape)
		return;
	const auto previous = spec.shape;
	spec.shape = shape;
	if (shape == Shape::Volume)
	{
		spec.layer = 2;
		spec.page_layer = -1;
		spec.position = { "pos(2)", "pos(1)", "pos(0)" };
		spec.sort.clear();
		spec.gpu = false;
		spec.properties = { { "Opacity", .25 }, { "Lighting", false }, { "Visibility", true } };
		return;
	}
	if (previous == Shape::Volume)
		spec.properties = {};
	const QStringList common{ "Visibility", "Pickable",
		"CellLocator",
		"Opacity",
		"Lighting",
		"BackFace",
		"RenderPointsAsSpheres",
		"RenderLinesAsTubes",
		"Representation",
		"EdgeVisibility",
		"PointSize",
		"LineWidth",
		"Ambient",
		"Diffuse",
		"Specular",
		"SpecularPower",
		"EdgeColor",
		"AmbientColor",
		"DiffuseColor",
		"SpecularColor" };
	for (const auto& key : spec.properties.keys())
		if (!common.contains(key) || (spec.shape == Shape::Label && key != "Opacity" && key != "Pickable" && key != "Visibility"))
			spec.properties.remove(key);
}

QJsonObject SpecToJson(const RenderSpec& s)
{
	auto triple = [](const auto& values)
	{
		QJsonArray a;
		for (const auto& v : values)
			if constexpr (std::is_arithmetic_v<std::decay_t<decltype(v)>>)
				a.append(v);
			else
				a.append(QString::fromStdString(v));
		return a;
	};
	return { { "version", 1 },
		{ "shape", int(s.shape) },
		{ "CylinderAxis", s.cylinder_axis },
		{ "gpu", s.gpu },
		{ "VolumeDimensions", triple(s.volume_dimensions) },
		{ "VolumeSpacing", triple(s.volume_spacing) },
		{ "VolumeOrigin", triple(s.volume_origin) },
		{ "layer", int(s.layer) },
		{ "pageLayer", int(s.page_layer) },
		{ "filter", QString::fromStdString(s.filter) },
		{ "position", triple(s.position) },
		{ "scale", triple(s.scale) },
		{ "direction", triple(s.direction) },
		{ "end", triple(s.end) },
		{ "color", triple(s.color) },
		{ "radius", QString::fromStdString(s.radius) },
		{ "label", QString::fromStdString(s.label) },
		{ "labelFormat", QString::fromStdString(s.label_format) },
		{ "priority", QString::fromStdString(s.priority) },
		{ "alpha", QString::fromStdString(s.alpha) },
		{ "colorMode", int(s.color_mode) },
		{ "rotationMode", int(s.rotation_mode) },
		{ "properties", s.properties },
		{ "variables", EncodeDefinitions(s.variables) },
		{ "description", s.description },
		{ "sort", triple(s.sort) },
		{ "descending", s.descending },
		{ "information", triple(s.information) },
		{ "informationFormat", s.information_format } };
}

RenderSpec SpecFromJson(const QJsonObject& o)
{
	if (o.value("version").toInt() != 1)
		throw InvalidArg("Unsupported drawing preset version.");
	RenderSpec s;
	const int shape = o.value("shape").toInt(-1), color = o.value("colorMode").toInt(),
			  rotation = o.value("rotationMode").toInt();
	if (shape < 0 || shape > int(Shape::Volume) || color < 0 || color > 2 || rotation < 0 || rotation > 3)
		throw InvalidArg("Invalid shape, color mode or rotation mode in preset.");
	s.shape = Shape(shape);
	if (s.shape == Shape::Volume && (o.contains("VolumeScalar") || o.contains("VolumeMinimum") || o.contains("VolumeMaximum")))
		throw InvalidArg("Volume now uses Color / ColorMode / Alpha expressions. Update the drawing settings.");
	s.cylinder_axis = o.value("CylinderAxis").toInt(1);
	if (s.cylinder_axis < 0 || s.cylinder_axis > 2)
		throw InvalidArg("Cylinder axis must be X, Y or Z.");
	s.color_mode = renderer::ColorMode(color);
	s.rotation_mode = renderer::RotationMode(rotation);
	s.gpu = o.value("gpu").toBool();
	s.layer = LayerType(o.value("layer").toInt());
	s.page_layer = LayerType(o.value("pageLayer").toInt(-1));
	auto expr = [&](const char* key, std::string& value)
	{
		if (o.contains(key))
			value = o.value(key).toVariant().toString().toStdString();
	};
	expr("filter", s.filter);
	expr("radius", s.radius);
	expr("label", s.label);
	expr("priority", s.priority);
	expr("alpha", s.alpha);
	expr("labelFormat", s.label_format);
	auto triple = [&](const char* key, auto& values)
	{
		if (!o.contains(key))
			return;
		auto a = o.value(key).toArray();
		if (a.size() != 3)
			throw InvalidArg(std::string(key) + " requires three expressions.");
		for (int i = 0; i < 3; ++i)
			values[i] = a[i].toVariant().toString().toStdString();
	};
	auto numbers = [&](const char* key, auto& values)
	{
		if (!o.contains(key))
			return;
		const auto items = o.value(key).toArray();
		if (items.size() != 3)
			throw InvalidArg(std::string(key) + " requires three numeric values.");
		for (int i = 0; i < 3; ++i)
		{
			if (!items[i].isDouble())
				throw InvalidArg(std::string(key) + " accepts numbers only. Use Workflow value calculations for container expressions.");
			values[i] = items[i].toDouble();
		}
	};
	numbers("VolumeDimensions", s.volume_dimensions);
	numbers("VolumeSpacing", s.volume_spacing);
	numbers("VolumeOrigin", s.volume_origin);
	triple("position", s.position);
	triple("scale", s.scale);
	triple("direction", s.direction);
	triple("end", s.end);
	triple("color", s.color);
	s.properties = o.value("properties").toObject();
	s.variables = DecodeDefinitions(o.value("variables").toObject());
	s.description = o.value("description").toString();
	for (const auto& key : o.value("sort").toArray())
		s.sort.push_back(key.toString().toStdString());
	s.descending = o.value("descending").toBool();
	for (const auto& value : o.value("information").toArray())
		s.information.push_back(value.toString().toStdString());
	s.information_format = o.value("informationFormat").toString();
	return s;
}

void CopyProperties(const renderer::AbstractActor& source, renderer::AbstractActor& target)
{
	auto from = dynamic_cast<const renderer::Polygon*>(&source);
	auto to = dynamic_cast<renderer::Polygon*>(&target);
	if (from && to)
	{
		auto a = vtkActor::SafeDownCast(const_cast<vtkProp*>(from->GetActor_const()));
		auto b = vtkActor::SafeDownCast(const_cast<vtkProp*>(to->GetActor_const()));
		b->GetProperty()->DeepCopy(a->GetProperty());
		to->SetPickable(from->IsPickable());
		to->EnableCellLocator(from->CellLocatorIsEnabled());
	}
}

void ApplyProperties(renderer::AbstractActor& actor, const QJsonObject& properties)
{
	if (auto volume = dynamic_cast<renderer::VolumeActor*>(&actor))
	{
		for (auto it = properties.begin(); it != properties.end(); ++it)
		{
			const auto key = it.key();
			const auto v = it.value();
			if (key == "Opacity")
				volume->SetOpacity(float(v.toDouble()));
			else if (key == "Visibility")
				volume->SetVisibility(v.isBool() ? v.toBool() : v.toDouble() != 0);
			else if (key == "Lighting")
				volume->SetLighting(v.isBool() ? v.toBool() : v.toDouble() != 0);
			else if (key != "Pickable")
				throw InvalidArg("Unsupported volume property: " + key.toStdString());
		}
		// ポリゴン用のPick/行削除経路へボリュームを渡さない。
		volume->SetPickable(false);
		return;
	}
	auto polygon = dynamic_cast<renderer::Polygon*>(&actor);
	auto label = dynamic_cast<renderer::Label2D*>(&actor);
	auto sphere = dynamic_cast<renderer::Sphere*>(&actor);
	auto cube = dynamic_cast<renderer::Cube*>(&actor);
	auto arrow = dynamic_cast<renderer::Arrow*>(&actor);
	auto cylinder = dynamic_cast<renderer::Cylinder*>(&actor);
	auto plane = dynamic_cast<renderer::Plane*>(&actor);
	auto tube = dynamic_cast<renderer::Tube*>(&actor);
	auto keys = properties.keys();
	if (plane)
	{
		// 三つの頂点で大きさを決めた後に、指定された中心と法線へ平面を移動・回転する。
		for (const auto& pose : { QString("Center"), QString("Normal") })
			if (keys.removeOne(pose))
				keys.append(pose);
	}
	for (const auto& key : keys)
	{
		const auto v = properties.value(key);
		bool applied = false;
#define PROP(obj, name, type)                                                      \
	if (obj && key == #name)                                                       \
	{                                                                              \
		obj->Set##name(static_cast<type>(v.isBool() ? v.toBool() : v.toDouble())); \
		applied = true;                                                            \
	}
#define COLOR(obj, name)                                                                        \
	if (obj && key == #name)                                                                    \
	{                                                                                           \
		auto a = v.toArray();                                                                   \
		if (a.size() != 3)                                                                      \
			throw InvalidArg("Color/vector requires three components.");                        \
		obj->Set##name(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble())); \
		applied = true;                                                                         \
	}
		PROP((&actor), Pickable, bool)
		PROP((&actor), Visibility, bool)
		COLOR(polygon, UniformScale)
		PROP(polygon, Opacity, float)
		PROP(polygon, Lighting, bool)
		PROP(polygon, BackFace, bool)
		PROP(polygon, RenderPointsAsSpheres, bool)
		PROP(polygon, RenderLinesAsTubes, bool)
		PROP(polygon, Representation, int)
		PROP(polygon, EdgeVisibility, bool)
		PROP(polygon, PointSize, float)
		PROP(polygon, LineWidth, float)
		PROP(polygon, Ambient, float)
		PROP(polygon, Diffuse, float)
		PROP(polygon, Specular, float)
		PROP(polygon, SpecularPower, float)
		COLOR(polygon, AmbientColor)
		COLOR(polygon, DiffuseColor)
		COLOR(polygon, SpecularColor)
		COLOR(polygon, EdgeColor)
		if (polygon && key == "CellLocator")
		{
			polygon->EnableCellLocator(v.isBool() ? v.toBool() : v.toDouble() != 0);
			applied = true;
		}
		PROP(sphere, Radius, float)
		PROP(sphere, ThetaResolution, int)
		PROP(sphere, PhiResolution, int)
		PROP(sphere, StartTheta, float)
		PROP(sphere, EndTheta, float)
		PROP(sphere, StartPhi, float)
		PROP(sphere, EndPhi, float)
		PROP(sphere, LatLongTessellation, bool)
		PROP(cube, XLength, float)
		PROP(cube, YLength, float)
		PROP(cube, ZLength, float)
		PROP(arrow, TipHeight,
			float)
		PROP(arrow, TipRadius, float)
		PROP(arrow, ShaftRadius, float)
		PROP(arrow, TipResolution, int)
		PROP(arrow, ShaftResolution, int)
		PROP(cylinder, Height, float)
		PROP(cylinder, Radius, float)
		PROP(cylinder, Resolution, int)
		PROP(cylinder, Capping, bool)
		PROP(tube, NumberOfSides, int)
		PROP(plane, XResolution, int)
		PROP(plane, YResolution, int)
		COLOR(plane, Origin)
		COLOR(plane, Point1)
		COLOR(plane, Point2)
		COLOR(plane, Center)
		COLOR(plane, Normal)
		PROP(label, Opacity, float)
		COLOR(label, Color)
		COLOR(label, FrameColor)
		PROP(
			label, Frame, bool)
		PROP(label, FrameWidth, int)
		PROP(label, FontSize, int)
		PROP(label, Bold, bool)
		PROP(label, Italic, bool)
		PROP(label, Shadow, bool)
		PROP(label, Justification, int)
		PROP(label, VerticalJustification, int)
		PROP(label, MaximumLabelFraction, float)
		PROP(label, IteratorType, int)
		PROP(label, DepthBuffer, bool)
		PROP(label, PlaceAllLabels, bool)
		PROP(label, Shape, int)
		PROP(label, Style, int)
		PROP(label, Margin, float)
		COLOR(label, BackgroundColor)
		PROP(label, BackgroundOpacity, float)
		PROP(label, TargetLabelCount, int)
		PROP(
			label, MaximumDepth,
			int)
		if (label && key == "ShadowOffset")
		{
			auto a = v.toArray();
			if (a.size() != 2)
				throw InvalidArg("ShadowOffset requires two components.");
			label->SetShadowOffset(a[0].toInt(), a[1].toInt());
			applied = true;
		}
#undef COLOR
#undef PROP
		if (!applied)
			throw InvalidArg("Unsupported property for this shape: " + key.toStdString());
	}
}
} // namespace adapt::ive
