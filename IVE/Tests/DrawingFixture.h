#ifndef ADAPT_IVE_TESTS_DRAWINGFIXTURE_H
#define ADAPT_IVE_TESTS_DRAWINGFIXTURE_H
#include <IVE/Workflow/Workflow.h>

namespace adapt::ive::test
{
// Reader検証でも描画条件は配布Workflowから取得する。DLLの出力に描画設定を混ぜない。
inline RenderSpec SampleDrawing(const QString& id)
{
	for (const auto& workflow : FileWorkflows())
		if (workflow.id == id)
		{
			RenderSpec spec;
			QString condition = "1";
			for (const auto& value : workflow.document.nodes)
			{
				const auto& node = value;
				if (node.Type() == "Draw")
				{
					spec = ResolveDrawing(node.Get<DrawSettings>());
					// RenderPlan単体の試験ではReaderのTreeを直接渡すため、入力に対する式へ戻す。
					const auto input = workflow.document.nodes.value(node.inputs.value(0));
					if (input.Type() == "Extract")
					{
						const auto& extract = input.Get<ExtractSettings>();
						auto restore = [&](std::string& expression)
						{
							for (const auto& column : extract.columns)
								if (column.name.toStdString() == expression)
								{
									expression = column.expression.toStdString();
									break;
								}
						};
						for (auto values : { &spec.position, &spec.end, &spec.scale, &spec.direction, &spec.color })
							for (auto& expression : *values)
								restore(expression);
						for (auto expression : { &spec.radius, &spec.label, &spec.priority, &spec.alpha })
							restore(*expression);
						for (auto values : { &spec.sort, &spec.information })
							for (auto& expression : *values)
								restore(expression);
						spec.variables.insert(extract.variables);
					}
				}
				if (node.Type() == "Filter")
					condition = node.Get<FilterSettings>().expression;
			}
			spec.filter = condition.toStdString();
			return spec;
		}
	throw InvalidArg("Missing drawing fixture.");
}
} // namespace adapt::ive::test
#endif
