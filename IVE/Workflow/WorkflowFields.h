#ifndef ADAPT_IVE_WORKFLOW_WORKFLOWFIELDS_H
#define ADAPT_IVE_WORKFLOW_WORKFLOWFIELDS_H

#include <IVE/Workflow/WorkflowModel.h>

namespace adapt::ive
{
// 公開する項目を型付きメンバで列挙する。ラベルはUI用で、設定を引くキーではない。
// 接続・プリセットの定義・書式構造はEditorで編集し、実行前は値だけを編集する。
template <class Visit>
void VisitWorkflowParameters(WorkflowSettings& settings, Visit&& visit)
{
	std::visit([&](auto& value)
		{
			using T = std::decay_t<decltype(value)>;
			if constexpr (std::is_same_v<T, FilePathSettings> || std::is_same_v<T, FolderPathSettings> || std::is_same_v<T, SaveSettings>)
				visit("path", value.path);
			else if constexpr (std::is_same_v<T, StringFormatSettings>)
				visit("parameters", value.parameters);
			else if constexpr (std::is_same_v<T, ReaderSettings>)
			{
				visit("reader", value.library);
			}
			else if constexpr (std::is_same_v<T, FilterSettings>)
			{
				visit("expression", value.expression);
				visit("parameters", value.parameters);
			}
			else if constexpr (std::is_same_v<T, JoinSettings>)
			{
				for (qsizetype i = 0; i < value.rules.size(); ++i)
				{
					auto& rule = value.rules[i];
					const auto path = QString("rules/%1/").arg(i);
					visit(path + "leftLayer", rule.left_layer);
					visit(path + "leftKey", rule.left_key);
					visit(path + "rightLayer", rule.right_layer);
					visit(path + "rightKey", rule.right_key);
				}
			}
			else if constexpr (std::is_same_v<T, ExtractSettings>)
			{
				visit("allFields", value.all_fields);
				for (qsizetype i = 0; i < value.columns.size(); ++i)
				{
					visit(QString("columns/%1/name").arg(i), value.columns[i].name);
					visit(QString("columns/%1/expression").arg(i), value.columns[i].expression);
				}
				if (value.granularity)
					visit("granularity", *value.granularity);
				visit("variables", value.variables);
			}
			else if constexpr (std::is_same_v<T, CanvasSettings>)
			{
				visit("title", value.title);
				visit("xLabel", value.x_label);
				visit("yLabel", value.y_label);
				auto range = [&](const QString& key, auto& limits)
				{
					if (!limits)
						return;
					if (!value.references.contains(key + "/0"))
						visit(key + "/0", limits->first);
					if (!value.references.contains(key + "/1"))
						visit(key + "/1", limits->second);
				};
				range("xRange", value.x_range);
				range("yRange", value.y_range);
				visit("xLog", value.x_log);
				visit("yLog", value.y_log);
				visit("grid", value.grid);
				visit("legend", value.legend);
				visit("width", value.width);
				visit("height", value.height);
			}
			else if constexpr (std::is_same_v<T, PlotSettings>)
			{
				// 再実行の入力欄に参照先の代わりに仮の数値を出さない。
				auto number = [&](const QString& path, auto& field)
				{
					if (!value.references.contains(path))
						visit(path, field);
				};
				visit("style", value.style);
				visit("layer", value.layer);
				visit("x", value.x);
				if (value.HasBins())
				{
					number("binCount", value.bin_count);
					if (value.bin_range)
					{
						number("binMin", value.bin_range->first);
						number("binMax", value.bin_range->second);
					}
					if (value.IsHistogram())
						visit("binError", value.bin_error);
					else
					{
						number("yBinCount", value.y_bin_count);
						if (value.y_bin_range)
						{
							number("yBinMin", value.y_bin_range->first);
							number("yBinMax", value.y_bin_range->second);
						}
					}
				}
				if (!value.IsHistogram())
				{
					visit("y", value.y);
					if (value.IsHeatmap())
						visit("z", value.z);
					if (value.IsVectors())
					{
						visit("deltaX", value.delta_x);
						visit("deltaY", value.delta_y);
						visit("arrowHead", value.arrow_head);
						visit("arrowFill", value.arrow_fill);
					}
					if (value.IsFilledCurves())
					{
						visit("closed", value.closed);
						if (!value.closed)
							visit("yBelow", value.y_below);
						number("fillOpacity", value.fill_opacity);
					}
					if (value.IsLabels())
					{
						visit("label", value.label);
						visit("labelPosition", value.label_position);
						number("labelSize", value.label_size);
						number("labelRotate", value.label_rotate);
						number("labelOffsetX", value.label_offset_x);
						number("labelOffsetY", value.label_offset_y);
					}
					if (value.SupportsErrors())
					{
						visit("xError", value.x_error);
						visit("yError", value.y_error);
					}
				}
				if (!value.IsMap())
					visit("color", value.color);
				if (value.SupportsVariableColor())
					visit("variableColor", value.variable_color);
				if (value.SupportsVariableColor() || value.IsMap())
				{
					visit("palette", value.palette);
					if (value.color_range)
					{
						number("colorRange/0", value.color_range->first);
						number("colorRange/1", value.color_range->second);
					}
					visit("colorBox", value.color_box);
					visit("colorLabel", value.color_label);
				}
				if (value.SupportsVariableSize())
					visit("variableSize", value.variable_size);
				if (!value.IsMap() && !value.IsFilledCurves() && !value.IsLabels())
					number("lineWidth", value.line_width);
				if (!value.IsMap() && !value.IsFilledCurves() && !value.IsLabels() && !value.IsVectors())
				{
					visit("pointType", value.point_type);
					number("pointSize", value.point_size);
				}
				visit("title", value.title);
				visit("xLabel", value.x_label);
				visit("yLabel", value.y_label);
				visit("variables", value.variables);
			}
			else if constexpr (std::is_same_v<T, DrawSettings>)
			{
				auto& spec = value.mapping;
				visit("shape", spec.shape);
				visit("CylinderAxis", spec.cylinder_axis);
				visit("layer", spec.layer);
				visit("pageLayer", spec.page_layer);
				visit("eventField", value.event_field);
				visit("position", spec.position);
				visit("scale", spec.scale);
				visit("direction", spec.direction);
				visit("end", spec.end);
				visit("color", spec.color);
				visit("radius", spec.radius);
				visit("label", spec.label);
				visit("labelFormat", spec.label_format);
				visit("priority", spec.priority);
				visit("alpha", spec.alpha);
				visit("colorMode", spec.color_mode);
				visit("rotationMode", spec.rotation_mode);
				visit("gpu", spec.gpu);
				visit("VolumeDimensions", value.volume_dimensions);
				visit("VolumeSpacing", value.volume_spacing);
				visit("VolumeOrigin", value.volume_origin);
				visit("properties", value.properties);
				visit("variables", spec.variables);
				visit("sort", spec.sort);
				visit("descending", spec.descending);
				visit("information", spec.information);
				visit("informationFormat", spec.information_format);
				visit("description", spec.description);
			}
		}, settings);
}
} // namespace adapt::ive
#endif
