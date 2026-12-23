#ifndef ADAPT_IVE_CORE_FILEREADERS_H
#define ADAPT_IVE_CORE_FILEREADERS_H

#include <IVE/Core/DataSource.h>
#include <QJsonObject>
#include <QStringList>
#include <QDir>
#include <QMap>
#include <functional>
#include <mutex>
#include <optional>

namespace adapt::ive
{

struct FileReader
{
	QString id;
	QString name;
	QString library;
};
// 空の名前は従来の単一出力を表す。複数出力はDLLが与えた名前と生成順を保持する。
struct ReaderOutput
{
	QString name;
	std::shared_ptr<DataSource> source;
};
using ReaderOutputs = std::vector<ReaderOutput>;

// 一覧取得ではライブラリの名前だけを調べ、読み込み実行時にABIを検証する。
QStringList ReaderLibraryDirectories();
std::vector<FileReader> DiscoverFileReaders(QStringList directories = {});
FileReader ResolveFileReader(const std::vector<FileReader>& readers, const QString& selection, const QDir& base = {});
// 説明は要求されたときだけ取得する。未実装のDLLと空の説明を区別する。
std::optional<QJsonObject> GetReaderInfo(const FileReader& reader);
// Readerの入力文字列は加工せずDLLへ渡す。パス・オプション等の解釈は各DLLが行う。
// 固定形式は行を読み込まずに構造を返す。入力依存の形式は空ポインタを返す。
ReaderOutputs DescribeReaderOutputs(const FileReader& reader);
ReaderOutputs ReadAllWithPlugin(const FileReader&, const QString& input, std::function<bool()> cancelled = {});
// 単一出力を要求する呼出元では、複数出力を黙って切り捨てずエラーにする。
std::shared_ptr<DataSource> ReadWithPlugin(const FileReader&, const QString& input,
	std::function<bool()> cancelled = {});

// 同じDLL・入力文字列から得た読込結果を、Workflowと独立した弱参照で登録する。
// コピーも同じ登録表を共有する。最後の利用者が参照を手放した時点で実データは解放される。
class FileReaderCache
{
public:
	ReaderOutputs ReadAll(const FileReader& reader, const QString& input, std::function<bool()> cancelled = {});
	std::shared_ptr<DataSource> Read(const FileReader& reader, const QString& input,
		std::function<bool()> cancelled = {});

private:
	struct Output
	{
		QString name;
		std::weak_ptr<DataSource> source;
	};
	struct Registry
	{
		std::mutex mutex;
		QMap<QPair<QString, QString>, std::vector<Output>> entries;
	};
	static QPair<QString, QString> Key(const FileReader& reader, const QString& input);
	std::shared_ptr<Registry> m_registry = std::make_shared<Registry>();
};
} // namespace adapt::ive

#endif
