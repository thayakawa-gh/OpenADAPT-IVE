#include <IVE/Core/Extraction.h>

namespace adapt::ive
{
std::vector<ExtractionInput> ExtractionInputs(const DataSource& source)
{
	std::vector<ExtractionInput> inputs;
	std::vector<size_t> ranks;
	auto visit = [&](auto&& self, const DataSource& current, const QString& label) -> void
	{
		if (current.input_sources.empty())
		{
			auto name = current.name;
			if (!current.reader_output.isEmpty())
				name += " / " + current.reader_output;
			inputs.push_back({ &current, ranks, label.isEmpty() ? name : label + " — " + name });
			return;
		}
		for (size_t rank = 0; rank < current.input_sources.size(); ++rank)
		{
			ranks.push_back(rank);
			auto next_label = label;
			// 単一入力のExtractは表示上省略し、Joinを遡る順にrank経路を表示する。
			if (current.joined_input || current.input_sources.size() > 1)
				next_label += (label.isEmpty() ? QString() : " / ") + QString("rank %1").arg(rank);
			self(self, *current.input_sources[rank], next_label);
			ranks.pop_back();
		}
	};
	visit(visit, source, {});
	return inputs;
}

std::vector<Bpos> ExtractionRows(const DataSource& source, const ExtractionInput& input,
	const std::vector<Bpos>& rows)
{
	const auto* target = &source;
	for (const auto rank : input.ranks)
		target = target->input_sources.at(rank).get();
	if (target != input.source || !target->input_sources.empty())
		throw InvalidArg("The extraction input does not belong to this drawing.");
	std::vector<Bpos> result;
	result.reserve(rows.size());
	auto trace = [&](auto&& self, const DataSource& current, const Bpos& position, size_t depth) -> void
	{
		if (depth == input.ranks.size())
		{
			result.push_back(position);
			return;
		}
		size_t rank = 0;
		current.VisitInputRows(position, [&](const auto& next, const Bpos& original)
			{
				if (rank++ != input.ranks[depth])
					return true;
				self(self, *next, original, depth + 1);
				return false;
			});
	};
	for (const auto& row : rows)
		trace(trace, source, row, 0);
	return result;
}
} // namespace adapt::ive
