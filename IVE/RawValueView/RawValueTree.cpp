#include <IVE/RawValueView/RawValueTree.h>
#include <limits>
#include <algorithm>

namespace adapt::ive
{

struct RawValueTreeModel::Entry
{
	std::shared_ptr<const DataSource> source;
	Entry* parent = nullptr;
	int row = 0;
	bool field = false;
	bool enumerate = false;
	size_t field_index = 0;
	LayerType layer = -1;
	Bpos position;
	BindexType loaded = 0;
	std::vector<std::unique_ptr<Entry>> children;
};
RawValueTreeModel::RawValueTreeModel(QObject* parent)
	: QAbstractItemModel(parent), m_root(std::make_unique<Entry>()) {}

RawValueTreeModel::~RawValueTreeModel() = default;
RawValueTreeModel::Entry* RawValueTreeModel::Get(const QModelIndex& index) const
{
	return index.isValid() ? static_cast<Entry*>(index.internalPointer()) : m_root.get();
}

void RawValueTreeModel::AddFields(Entry& entry, bool ancestors)
{
	for (LayerType layer = ancestors ? -1 : entry.layer; layer <= entry.layer; ++layer)
	{
		const auto& fields = entry.source->tree.GetPlaceholdersIn(layer);
		for (size_t i = 0; i < fields.size(); ++i)
		{
			if (entry.source->IsInternalField(entry.source->tree.GetFieldName(fields[i])))
				continue;
			auto field = std::make_unique<Entry>();
			field->source = entry.source;
			field->parent = &entry;
			field->row = static_cast<int>(entry.children.size());
			field->field = true;
			field->field_index = i;
			field->layer = layer;
			// フィールドごとにBposを複製せず、親の位置を参照する。
			entry.children.push_back(std::move(field));
		}
	}
}

void RawValueTreeModel::SetSource(std::shared_ptr<const DataSource> source)
{
	beginResetModel();
	m_exhaustive = false;
	m_source = std::move(source);
	m_root = std::make_unique<Entry>();
	m_root->source = m_source;
	if (m_source)
		AddFields(*m_root);
	endResetModel();
	// -1層は共通フィールドだけを表示する。0層の行は選択位置から直接追加する。
}

void RawValueTreeModel::SetSources(const std::vector<std::shared_ptr<const DataSource>>& sources, bool exhaustive)
{
	if (sources.size() <= 1)
	{
		SetSource(sources.empty() ? nullptr : sources.front());
		m_exhaustive = exhaustive;
		return;
	}
	beginResetModel();
	m_exhaustive = exhaustive;
	m_source.reset();
	m_root = std::make_unique<Entry>();
	for (const auto& source : sources)
	{
		auto entry = std::make_unique<Entry>();
		entry->source = source;
		entry->parent = m_root.get();
		entry->row = int(m_root->children.size());
		AddFields(*entry);
		m_root->children.push_back(std::move(entry));
	}
	endResetModel();
}

QModelIndex RawValueTreeModel::IndexForPosition(const DataSource* source, const Bpos& position)
{
	QModelIndex parent;
	if (m_root->source.get() != source)
	{
		for (int row = 0; row < rowCount(); ++row)
			if (Get(index(row, 0))->source.get() == source)
			{
				parent = index(row, 0);
				break;
			}
		if (!parent.isValid())
			return {};
	}
	if (!source || position.GetLayer() < 0 || position.GetLayer() > source->tree.GetMaxLayer())
		return {};
	// 無効な位置でモデルの一部だけが作られないよう、最初に全階層を確認する。
	DTree::ConstElementRef branch = source->tree.GetTopElement();
	for (LayerType layer = 0; layer <= position.GetLayer(); ++layer)
	{
		if (position[layer] >= branch.GetSize())
			return {};
		branch = branch.GetBranch(position[layer]);
	}
	for (LayerType layer = 0; layer <= position.GetLayer(); ++layer)
	{
		// 旧版のRootは選択位置のGetRow()、すなわち0層の特定の行を表す。
		// -1層では兄弟を列挙せず、0層以下だけをexhaustive表示の対象とする。
		if (layer > 0 && m_exhaustive)
			while (canFetchMore(parent))
				fetchMore(parent);
		parent = AddBranch(parent, position[layer]);
		if (!parent.isValid())
			return {};
	}
	Get(parent)->enumerate = true;
	return parent;
}

QModelIndex RawValueTreeModel::index(int row, int column, const QModelIndex& parent) const
{
	if (row < 0 || column < 0 || column >= 3 || (parent.isValid() && parent.column() != 0))
		return {};
	auto entry = Get(parent);
	if (static_cast<size_t>(row) >= entry->children.size())
		return {};
	return createIndex(row, column, entry->children[row].get());
}

QModelIndex RawValueTreeModel::parent(const QModelIndex& index) const
{
	if (!index.isValid())
		return {};
	auto parent = Get(index)->parent;
	if (!parent || parent == m_root.get())
		return {};
	return createIndex(parent->row, 0, parent);
}

int RawValueTreeModel::rowCount(const QModelIndex& parent) const
{
	if (parent.isValid() && parent.column() != 0)
		return 0;
	return static_cast<int>(Get(parent)->children.size());
}

QVariant RawValueTreeModel::headerData(int section, Qt::Orientation orientation, int role) const
{
	if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
		return {};
	const QStringList labels = { "Field / branch", "Type / layer", "Value" };
	return labels.value(section);
}

QVariant RawValueTreeModel::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || (role != Qt::DisplayRole && role != Qt::ToolTipRole && role != FullValueRole))
		return {};
	auto entry = Get(index);
	if (!entry->source)
		return {};
	if (!entry->field)
	{
		if (entry->layer == -1 && index.column() == 0)
			return entry->source->name;
		if (index.column() == 0)
			return PositionText(entry->position);
		if (index.column() == 1)
			return QString("Layer %1").arg(entry->layer);
		return QString("%1 children").arg(ChildCount(*entry));
	}
	const auto& tree = entry->source->tree;
	const auto& fields = tree.GetFieldInfosIn(entry->layer);
	if (index.column() == 0)
		return QString::fromStdString(fields[entry->field_index].first);
	if (index.column() == 1)
		return QString::fromStdString(std::string(DFieldInfo::GetTagTypeString(fields[entry->field_index].second)));
	try
	{
		const auto value = FieldText(tree, entry->parent->position, entry->layer, entry->field_index);
		if (role == FullValueRole)
			return value;
		// 先頭行が複数行文字列でも、uniformRowHeightsがその高さを全行へ適用しないようにする。
		// 改行そのものはデータに残し、一覧だけでエスケープする。
		const qsizetype limit = role == Qt::ToolTipRole ? 1024 : 256;
		auto preview = value.left(limit);
		preview.replace('\\', "\\\\");
		preview.replace('\r', "\\r");
		preview.replace('\n', "\\n");
		preview.replace('\t', "\\t");
		preview.replace(QChar(0), "\\0");
		preview.replace(QChar(0x2028), "\\u2028");
		preview.replace(QChar(0x2029), "\\u2029");
		if (preview.size() > limit || value.size() > limit)
			preview = preview.left(limit) + QStringLiteral("…");
		if (role == Qt::ToolTipRole)
		{
			return "<p>" + preview.toHtmlEscaped() + "</p><p>Double-click to view the full value.</p>";
		}
		return preview;
	}
	catch (const adapt::Exception& e)
	{
		return QString::fromUtf8(e.what());
	}
	catch (const std::exception& e)
	{
		return QString::fromUtf8(e.what());
	}
}

BindexType RawValueTreeModel::ChildCount(const Entry& entry) const
{
	if (!entry.source || entry.field || entry.layer >= entry.source->tree.GetMaxLayer())
		return 0;
	if (entry.layer == -1)
		return entry.source->tree.GetSize();
	return entry.source->tree.GetBranch(entry.position).GetSize();
}

bool RawValueTreeModel::canFetchMore(const QModelIndex& parent) const
{
	if (parent.isValid() && parent.column() != 0)
		return false;
	auto entry = Get(parent);
	return entry->enumerate && entry->children.size() < static_cast<size_t>(std::numeric_limits<int>::max()) &&
		entry->loaded < ChildCount(*entry);
}

bool RawValueTreeModel::hasChildren(const QModelIndex& parent) const
{
	return rowCount(parent) > 0 || canFetchMore(parent);
}

QModelIndex RawValueTreeModel::AddBranch(const QModelIndex& parent, BindexType position)
{
	auto entry = Get(parent);
	if (position >= ChildCount(*entry))
		return {};
	const auto begin = std::ranges::find_if(entry->children, [](const auto& child) { return !child->field; });
	auto found = std::lower_bound(begin, entry->children.end(), position,
		[](const auto& child, BindexType value)
		{
			return child->position[child->layer] < value;
		});
	if (found != entry->children.end() && (*found)->position[(*found)->layer] == position)
		return index((*found)->row, 0, parent);
	if (entry->children.size() >= size_t(std::numeric_limits<int>::max()))
		return {};
	const auto row = int(found - entry->children.begin());
	auto child = std::make_unique<Entry>();
	child->source = entry->source;
	child->parent = entry;
	child->row = row;
	child->layer = entry->layer + 1;
	child->enumerate = m_exhaustive;
	child->position = Bpos(child->layer);
	for (LayerType layer = 0; layer <= entry->layer; ++layer)
		child->position[layer] = entry->position[layer];
	child->position[child->layer] = position;
	AddFields(*child);
	beginInsertRows(parent, row, row);
	entry->children.insert(entry->children.begin() + row, std::move(child));
	for (size_t i = row + 1; i < entry->children.size(); ++i)
		entry->children[i]->row = int(i);
	endInsertRows();
	return index(row, 0, parent);
}

void RawValueTreeModel::fetchMore(const QModelIndex& parent)
{
	if (!canFetchMore(parent))
		return;
	auto entry = Get(parent);
	const auto count = std::min<BindexType>(128, ChildCount(*entry) - entry->loaded);
	// 128件は既存の読み込み単位であり、表示上限ではない。
	// 選択位置の直接追加と逐次読み込みが重なっても同じ枝を二重に作らない。
	for (BindexType i = 0; i < count; ++i)
		AddBranch(parent, entry->loaded++);
}
} // namespace adapt::ive
