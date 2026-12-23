#include <IVE/Core/DataInspection.h>
#include <cmath>

namespace adapt::ive
{
namespace
{
using Position = std::vector<BindexType>;

struct LayerSummary
{
	qint64 count = 0;
	Position first, last;
};

// 子を持つ枝だけを走査する。最下層に大量の点がある場合も値の読み出しは標本に限る。
void CountRows(DTree::ConstElementRef parent, Position& path, std::vector<LayerSummary>& layers)
{
	const auto size = parent.GetSize();
	if (!size)
		return;
	auto& layer = layers[path.size()];
	if (!layer.count)
	{
		layer.first = path;
		layer.first.push_back(0);
	}
	layer.count += size;
	layer.last = path;
	layer.last.push_back(size - 1);
	if (path.size() + 1 == layers.size())
		return;
	for (BindexType i = 0; i < size; ++i)
	{
		path.push_back(i);
		CountRows(parent.GetBranch(i), path, layers);
		path.pop_back();
	}
}
} // namespace

QJsonObject ReadDataRow(const DataSource& source, const Position& path, const QStringList& fields)
{
	// 指定されたBposは各親の子数で検証する。空の位置はトップ要素を表す。
	const auto& tree = source.tree;
	if (path.size() > size_t(tree.GetMaxLayer() + 1))
		throw InvalidArg("Bpos is deeper than the last layer.");
	QJsonArray indices;
	DTree::ConstElementRef branch = tree.GetTopElement();
	for (auto index : path)
	{
		if (index < 0 || index >= branch.GetSize())
			throw InvalidArg("Bpos index out of range.");
		indices.append(qint64(index));
		branch = branch.GetBranch(index);
	}
	const auto values = source.RowValues(branch, LayerType(path.size()) - 1, fields);
	const auto children = path.size() < size_t(tree.GetMaxLayer() + 1) ? branch.GetSize() : 0;
	return { { "bpos", indices }, { "values", values }, { "child_count", qint64(children) } };
}

QJsonArray DataLayers(const DataSource& source, bool counts, bool samples)
{
	const auto& tree = source.tree;
	std::vector<LayerSummary> rows(size_t(tree.GetMaxLayer() + 1));
	Position path;
	if (counts && !rows.empty())
		CountRows(tree.GetTopElement(), path, rows);

	QJsonArray layers;
	for (LayerType layer = -1; layer <= tree.GetMaxLayer(); ++layer)
	{
		QJsonArray fields;
		for (const auto& [name, type] : source.Fields(layer))
			fields.append(QJsonObject{ { "name", QString::fromStdString(name) },
				{ "type", QString::fromStdString(std::string(DFieldInfo::GetTagTypeString(type))) } });
		QJsonObject entry{ { "layer", layer }, { "fields", fields } };
		// 固定Schemaだけを取得したときは、件数0や未設定の値を読込結果として返さない。
		if (counts)
		{
			const LayerSummary top{ 1, {}, {} };
			const auto& summary = layer < 0 ? top : rows[size_t(layer)];
			entry["count"] = summary.count;
			if (samples && summary.count)
				entry["first"] = ReadDataRow(source, summary.first);
			if (samples && summary.count > 1)
				entry["last"] = ReadDataRow(source, summary.last);
		}
		layers.append(entry);
	}
	return layers;
}
} // namespace adapt::ive
