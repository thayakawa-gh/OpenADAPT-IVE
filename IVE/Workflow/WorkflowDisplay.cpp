#include <IVE/Workflow/WorkflowDisplay.h>

namespace adapt::ive
{
WorkflowDisplay PrepareWorkflowDisplay(const WorkflowResult& result, const QMap<QString, QString>& previous_keys,
	const std::function<void(const RenderPlan&, size_t)>& before_build)
{
	struct Candidate
	{
		WorkflowDrawing draw;
		std::unique_ptr<RenderPlan> plan;
		QMap<QString, Bpos> pages;
	};
	std::vector<Candidate> prepared;
	QMap<QString, QStringList> keys;
	QMap<QString, QSet<QString>> seen;
	QMap<QString, FieldType> key_types;
	for (const auto& draw : result.drawings)
	{
		Candidate p{ draw, std::make_unique<RenderPlan>(draw.source, draw.spec), {} };
		if (!draw.scene.isEmpty() && draw.spec.page_layer >= 0)
		{
			if (draw.event_field.isEmpty())
			{
				for (const auto& member : result.drawings)
					if (member.scene == draw.scene && member.spec.page_layer >= 0 &&
						(member.source != draw.source || member.spec.page_layer != draw.spec.page_layer || !member.event_field.isEmpty()))
						throw InvalidArg("Specify eventField to synchronize pages from different sources or layers.");
				prepared.push_back(std::move(p));
				continue;
			}
			auto& tree = draw.source->tree;
			auto ph = tree.GetPlaceholder(draw.event_field.toStdString());
			if (ph.GetLayer() != draw.spec.page_layer || !(DFieldInfo::IsInt(ph.GetType()) || ph.GetType() == FieldType::Str))
				throw InvalidArg("eventField must be an integer or string field on the page layer.");
			auto kind = ph.GetType() == FieldType::Str ? FieldType::Str : FieldType::I64;
			if (key_types.contains(draw.scene) && key_types[draw.scene] != kind)
				throw InvalidArg("Scene inputs have incompatible event key types.");
			key_types[draw.scene] = kind;
			QSet<QString> local;
			try
			{
				for (const auto& row : tree.GetRange(ph.GetLayer()))
				{
					Bpos pos(ph.GetLayer());
					row.GetBpos(pos);
					auto key = FieldText(tree, pos, ph.GetLayer(), ph.GetIndex());
					if (local.contains(key))
						throw InvalidArg("Duplicate event key: " + key.toStdString());
					local.insert(key);
					if (!seen[draw.scene].contains(key))
					{
						keys[draw.scene].append(key);
						seen[draw.scene].insert(key);
					}
				}
			}
			catch (const NoElements&)
			{
			}
			// 描画条件を通過した位置だけを対応付け、欠測・空のイベントを空ページにする。
			for (size_t page = 0; page < p.plan->PageCount(); ++page)
			{
				auto pos = p.plan->PagePosition(page);
				p.pages[FieldText(tree, pos, ph.GetLayer(), ph.GetIndex())] = pos;
			}
		}
		prepared.push_back(std::move(p));
	}
	WorkflowDisplay display;
	display.result = result;
	for (auto& p : prepared)
	{
		const auto& draw = p.draw;
		if (!draw.scene.isEmpty() && draw.spec.page_layer >= 0 && !draw.event_field.isEmpty())
		{
			std::vector<Bpos> pages;
			for (const auto& key : keys.value(draw.scene))
				pages.push_back(p.pages.value(key));
			p.plan->SetEventPages(std::move(pages));
		}
		auto event_keys = draw.spec.page_layer >= 0 ? keys.value(draw.scene) : QStringList{};
		const auto index = previous_keys.contains(draw.scene) ? event_keys.indexOf(previous_keys.value(draw.scene)) : 0;
		const size_t page = index < 0 ? 0 : size_t(index);
		// 全描画を構築してから返す。途中の失敗では画面の既存結果に触れない。
		if (before_build)
			before_build(*p.plan, page);
		auto rendered = p.plan->Build(page);
		display.drawings.push_back({ draw, std::move(p.plan), std::move(rendered), std::move(event_keys), page });
	}
	// すべての画像を登録前に完成させる。途中で失敗した場合は既存のSceneやPlot Viewを変更しない。
	for (const auto& figure : result.plots)
		display.plots.push_back(std::make_shared<PlotResult>(RenderPlot(figure)));
	return display;
}
} // namespace adapt::ive
