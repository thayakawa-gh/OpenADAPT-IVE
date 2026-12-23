#ifndef ADAPT_IVE_PARAMETERHELP_H
#define ADAPT_IVE_PARAMETERHELP_H

#include <QMap>
#include <QString>

namespace adapt::ive
{
// ノード、詳細ダイアログ、プロパティドックで同じパラメータの説明を共有する。
inline QString ParameterHelp(const QString& key)
{
	static const QMap<QString, QString> help{
		{ "VolumeDimensions", "Numeric grid sizes NX, NY, NZ (integers >= 2). Use calculated setting values to read container metadata." },
		{ "VolumeSpacing", "Positive numeric spacing for the drawing. Use a calculated setting value to read container metadata." },
		{ "VolumeOrigin", "Numeric coordinates of voxel (0, 0, 0). Use a calculated setting value to read container metadata." },
		{ "reader", "Reader library (DLL) used to define the schema and load the input data." },
		// Plotのpngcairo端末では4以降は輪郭と塗りつぶしが対になる。番号はWorkflowに保存する値と揃える。
		{ "pointType", "0 Dot     1 Plus (+)     2 Cross (×)     3 Star (✳)\n\n"
					   "Open / filled markers\n"
					   "4 / 5     Square (□ / ■)\n"
					   "6 / 7     Circle (○ / ●)\n"
					   "8 / 9     Up triangle (△ / ▲)\n"
					   "10 / 11  Down triangle (▽ / ▼)\n"
					   "12 / 13  Diamond (◇ / ◆)\n"
					   "14 / 15  Pentagon" },
		{ "path", "Input file. Relative paths are resolved from the workflow YAML directory." },
		{ "expression", "Keep rows for which this expression is nonzero. 1 keeps all rows; combine conditions with && or ||. Use ${name} for a parameter." },
		{ "parameters", "Named values or expressions substituted as ${name}. Changing a value lets you reuse the same condition." },
		{ "preset", "Load a named condition and its parameter defaults. You can then edit both the expression and the values." },
		{ "layer", "Draw one object per element at this data layer (0 is the outermost row layer). Parent fields and constants are repeated at this layer. Expressions must not refer to deeper layers. This is currently explicit, not automatically inferred." },
		{ "pageLayer", "No paging displays all selected rows together. Otherwise, each element at this ancestor layer becomes a page. The page layer must be above the drawing layer." },
		{ "eventField", "Optional event ID field used to match pages of Draw nodes in the same Scene. Use a unique integer or string field at the page layer. Required when synchronizing different sources or page layers. Ignored when paging is disabled." },
		{ "position", "Position expressions in X, Y, Z order, in your data's coordinate units. Each expression may use fields, constants and ${parameters}." },
		{ "end", "End-point expressions in X, Y, Z order for a line or tube. Position specifies the start point." },
		{ "scale", "Per-object scale factors in X, Y, Z order, applied to the base shape's dimensions." },
		{ "direction", "Orientation components. Direction mode uses a vector; Euler XYZ/ZXZ uses angles in degrees; Rodrigues uses a rotation vector in radians." },
		{ "rotationMode", "Interpret orientation as a direction vector, Euler XYZ/ZXZ angles (degrees), or a Rodrigues rotation vector (radians)." },
		{ "color", "Three per-object/per-voxel expressions in RGB, HSV or OKLCH (L, C, H). Hue uses 0–1 for one turn in HSV and OKLCH. RGB and alpha use 0–1." },
		{ "colorMode", "Choose how the three color components are interpreted: RGB, HSV or OKLCH." },
		{ "alpha", "Per-object/per-voxel opacity expression: 0 is transparent and 1 is opaque. Multiplied by the overall Opacity." },
		{ "radius", "Tube radius expression, evaluated for each row in the same coordinate units as position." },
		{ "gpu", "Draw repeated shapes using GPU instancing. Useful for large numbers of objects." },
		{ "label", "Expression whose value is shown as the label text." },
		{ "labelFormat", "Format the label value, for example {} or {:.2f}. Leave empty to use the default text." },
		{ "priority", "Label priority expression. Higher priority labels are preferred when labels overlap." },
		{ "sort", "Sort expressions, one per line, evaluated at the drawing layer. Earlier expressions take precedence." },
		{ "information", "Expressions shown when an object is selected, one per line." },
		{ "informationFormat", "Format the selected object's information with {0}, {1}, etc. referring to the information expressions." },
		{ "description", "Description stored with this drawing." },
		{ "variables", "Expression definitions: edit names, kinds and values in the table. ${name} substitutes a value or expression; @name(...) expands a function or lookup table. Use Edit function / table for argument names, lookup entries and the default value. Lookup keys are matched exactly." },
		{ "Opacity", "Actor opacity: 0 is transparent and 1 is opaque." },
		{ "Lighting", "Apply scene lighting to this actor. Turn off for colors unaffected by light direction." },
		{ "Representation", "Display the geometry as points, wireframe, or filled surfaces." },
		{ "BackFace", "Display back-facing polygons as well as front-facing polygons." },
		{ "Visibility", "Show or hide this actor." },
		{ "Pickable", "Allow mouse selection of this actor." },
		{ "CellLocator", "Build a spatial lookup structure to accelerate picking. Uses additional memory." },
		{ "EdgeVisibility", "Show polygon edges over the filled surface." },
		{ "LineWidth", "Width of rendered lines in screen pixels." },
		{ "PointSize", "Size of rendered points in screen pixels." },
		{ "RenderLinesAsTubes", "Shade rendered lines as tubes." },
		{ "RenderPointsAsSpheres", "Shade rendered points as spheres." },
		{ "Ambient", "Ambient lighting contribution (0–1), independent of light direction." },
		{ "Diffuse", "Diffuse lighting contribution (0–1), controlled by the surface and light directions." },
		{ "Specular", "Strength of specular highlights (0–1)." },
		{ "SpecularPower", "Highlight sharpness (0–128). Larger values make narrower highlights." },
		{ "Radius", "Radius of the base shape in local coordinates, before per-object scaling." },
		{ "Height", "Height of the base shape in local coordinates, before per-object scaling." },
		{ "XLength", "Base cube length along X, before per-object scaling." },
		{ "YLength", "Base cube length along Y, before per-object scaling." },
		{ "ZLength", "Base cube length along Z, before per-object scaling." },
		{ "TipHeight", "Arrow tip length as a fraction of the unit arrow's length (0–1)." },
		{ "TipRadius", "Arrow tip radius in local coordinates, before scaling." },
		{ "ShaftRadius", "Arrow shaft radius in local coordinates, before scaling." },
		{ "StartTheta", "Start of the sphere's azimuth sweep in degrees (0–360)." },
		{ "EndTheta", "End of the sphere's azimuth sweep in degrees (0–360)." },
		{ "StartPhi", "Start of the sphere's polar sweep in degrees (0–180)." },
		{ "EndPhi", "End of the sphere's polar sweep in degrees (0–180)." },
		{ "LatLongTessellation", "Use a latitude/longitude mesh instead of triangulating the sphere's bands." },
		{ "Capping", "Close the end faces of the cylinder." },
		{ "NumberOfSides", "Number of sides around a tube. More sides give a smoother surface at a higher rendering cost." },
		{ "Origin", "Plane corner in local X, Y, Z coordinates." },
		{ "Point1", "End of the plane's first edge from Origin, in local X, Y, Z coordinates." },
		{ "Point2", "End of the plane's second edge from Origin, in local X, Y, Z coordinates." },
		{ "Center", "Plane center in local X, Y, Z coordinates." },
		{ "Normal", "Plane normal vector in local X, Y, Z coordinates." },
		{ "UniformScale", "Scale the whole actor along X, Y, Z after generating its geometry." },
		{ "CylinderAxis", "Local axis along which the cylinder is generated." },
		{ "FontSize", "Label font size in points." },
		{ "Bold", "Use bold label text." },
		{ "Italic", "Use italic label text." },
		{ "Shadow", "Draw a shadow behind label text." },
		{ "ShadowOffset", "Text shadow offset in horizontal and vertical screen pixels." },
		{ "Frame", "Draw a frame around label text." },
		{ "FrameWidth", "Label frame width in screen pixels." },
		{ "BackgroundOpacity", "Label background opacity (0 transparent, 1 opaque)." },
		{ "Justification", "Horizontal alignment of label text: left, center or right." },
		{ "VerticalJustification", "Vertical alignment of label text: bottom, center or top." },
		{ "DepthBuffer", "Use scene depth to hide labels behind geometry." },
		{ "PlaceAllLabels", "Attempt to place all labels even when they overlap." },
		{ "MaximumLabelFraction", "Maximum fraction of the screen used for labels (0–1)." },
		{ "TargetLabelCount", "Target number of labels in each label-hierarchy node." },
		{ "MaximumDepth", "Maximum depth of the spatial hierarchy used for label placement." },
		{ "Margin", "Margin around labels in screen pixels." },
		{ "IteratorType", "Traversal strategy for label placement: full sort, queue, depth first or frustum." },
		{ "Shape", "Shape of the label background: none, rectangle or rounded rectangle." },
		{ "Style", "Draw the label background filled or outlined." }
	};
	if (help.contains(key))
		return help.value(key);
	if (key.endsWith("Color") || key == "Color")
		return "Color components in R, G, B order; each component ranges from 0 to 1.";
	if (key.endsWith("Resolution"))
		return "Number of subdivisions for this part of the base shape. More subdivisions give a smoother surface at a higher rendering cost.";
	return {};
}
} // namespace adapt::ive
#endif
