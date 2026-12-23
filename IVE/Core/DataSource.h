#ifndef ADAPT_IVE_CORE_DATASOURCE_H
#define ADAPT_IVE_CORE_DATASOURCE_H

#include <OpenADAPT/ADAPT.h>
#include <OpenADAPT/FileIO.h>
#include <QString>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>
#include <functional>
#include <memory>

namespace adapt::ive
{

struct DataSource;
struct SourcePosition
{
	std::shared_ptr<const DataSource> source;
	Bpos position;
};

// 描画が参照中のソースは変更しない。元のSchemaを保持し、保存時にも階層と型を維持する。
struct DataSource
{
	// 同名の入力や再実行で生成した別のExtractを区別する。共有中は同じIDを使い、保存はしない。
	QString data_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	DTree tree;
	json::Schema schema;
	QString name;
	QString path;
	// Sourceの表示に使う読込元。引数はファイル名と限らないので、DLLに渡した文字列を保つ。
	QString reader_library, reader_argument, reader_output;
	bool array_root = false;
	bool single_object_root = false;
	bool native_schema = false;
	// Extractが同じ並列走査で記録した枝位置。保存用Schemaには含めない。
	std::vector<std::shared_ptr<const DataSource>> input_sources;
	std::vector<std::string> input_positions;
	bool joined_input = false;
	bool IsInternalField(std::string_view name) const;
	// 直前の入力における対応行。多段Extractの各段階も、この参照から辿れる。
	std::vector<SourcePosition> InputRows(const Bpos& position) const;
	std::vector<SourcePosition> OriginalRows(const Bpos& position) const;
	std::vector<Bpos> PositionsIn(const DataSource& target, const Bpos& position) const;
	// 大量行の検索では、各段の位置をvectorへ複製せずTree内の記録を借用する。
	// callbackの間だけ位置を参照でき、falseを返すと残りのrankを走査せず終了する。
	template <class F>
	bool VisitInputRows(const Bpos& position, F&& visit) const
	{
		if (input_sources.empty())
			return true;
		if (position.GetLayer() < 0)
		{
			const Bpos top;
			for (const auto& source : input_sources)
				if (!visit(source, top))
					return false;
			return true;
		}
		const auto layer = std::min<LayerType>(position.GetLayer(), LayerType(input_positions.size()) - 1);
		const auto ph = tree.GetPlaceholder(input_positions.at(size_t(layer)));
		const auto branch = tree.GetBranch(position, layer);
		if (joined_input)
		{
			const auto& original = branch[ph].jbp();
			for (size_t rank = 0; rank < input_sources.size(); ++rank)
				if (!visit(input_sources[rank], original[RankType(rank)]))
					return false;
		}
		else
		{
			const auto& original = branch[ph].bps();
			// 通常のbpos(layer)はそのまま借用できる。下層まで記録された位置だけ親枝へ切り詰める。
			Bpos parent;
			if (original.GetLayer() != layer)
			{
				parent.Init(layer);
				parent.Assign(original, layer);
			}
			for (const auto& source : input_sources)
				if (!visit(source, original.GetLayer() == layer ? original : parent))
					return false;
		}
		return true;
	}
	template <class F>
	bool VisitPositionsIn(const DataSource& target, const Bpos& position, F&& visit) const
	{
		// 中間Extractも従来どおり辿るが、経路ごとの結果配列は作らない。
		// 自己Joinの別rankはここでは統合せず、用途側で重複の扱いを決める。
		auto trace = [&](auto&& self, const DataSource& source, const Bpos& row) -> bool
		{
			if (&source == &target)
				return visit(row);
			return source.VisitInputRows(row, [&](const auto& input, const Bpos& original)
				{
					return self(self, *input, original);
				});
		};
		return trace(trace, *this, position);
	}

	static std::shared_ptr<DataSource> Load(const QString& path, std::function<bool()> cancelled, const QString& reader_id);
	static std::shared_ptr<DataSource> FromJson(const QByteArray& bytes, const QString& name);
	void SetNativeSchema();
	void Save(const QString& path) const;
	QByteArray ToJson() const;
	// 選択枝の祖先と子孫を残す。空の抽出結果もJSONとして保存できるが、
	// 型の推定に必要な行がない場合は再読み込みできない。
	QByteArray ExtractJson(const std::vector<Bpos>& positions) const;
};

QString PositionText(const Bpos& position);
QString FieldText(const DTree& tree, const Bpos& position, LayerType layer, size_t field);
} // namespace adapt::ive

#endif
