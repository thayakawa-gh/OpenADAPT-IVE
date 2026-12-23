#ifndef ADAPT_IVE_RAWVALUEVIEW_RAWVALUETREE_H
#define ADAPT_IVE_RAWVALUEVIEW_RAWVALUETREE_H

#include <IVE/Core/DataSource.h>
#include <QAbstractItemModel>
#include <optional>

namespace adapt::ive
{

// フィールドの値はDTreeを参照する。子孫のノードは枝を開いたときに確保する。
class RawValueTreeModel : public QAbstractItemModel
{
public:
	// 全文の取得は明示的な表示・コピー操作だけに限定し、通常描画では短い一行を返す。
	static constexpr int FullValueRole = Qt::UserRole + 1;
	explicit RawValueTreeModel(QObject* parent = nullptr);
	~RawValueTreeModel() override;
	void SetSource(std::shared_ptr<const DataSource> source);
	void SetSources(const std::vector<std::shared_ptr<const DataSource>>& sources, bool exhaustive = false);
	QModelIndex IndexForPosition(const DataSource* source, const Bpos& position);
	QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
	QModelIndex parent(const QModelIndex& index) const override;
	int rowCount(const QModelIndex& parent = {}) const override;
	int columnCount(const QModelIndex& = {}) const override
	{
		return 3;
	}
	QVariant data(const QModelIndex& index, int role) const override;
	QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
	bool canFetchMore(const QModelIndex& parent) const override;
	void fetchMore(const QModelIndex& parent) override;
	bool hasChildren(const QModelIndex& parent = {}) const override;

private:
	struct Entry;
	Entry* Get(const QModelIndex& index) const;
	void AddFields(Entry& entry, bool ancestors = false);
	BindexType ChildCount(const Entry& entry) const;
	QModelIndex AddBranch(const QModelIndex& parent, BindexType position);
	bool m_exhaustive = false;
	std::shared_ptr<const DataSource> m_source;
	std::unique_ptr<Entry> m_root;
};
} // namespace adapt::ive

#endif
