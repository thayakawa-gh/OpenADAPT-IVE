#ifndef ADAPT_IVE_TESTS_READERFIXTURE_H
#define ADAPT_IVE_TESTS_READERFIXTURE_H
#include <IVE/Workflow/WorkflowSerialization.h>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTemporaryFile>

namespace adapt::ive::test
{
// メモリ上で用意した少量の入力も、テスト専用Readerで通常のTreeに変換する。
inline std::shared_ptr<DataSource> LoadFixture(const QByteArray& bytes, const QString& name)
{
	QTemporaryFile file;
	if (!file.open() || file.write(bytes) != bytes.size())
		throw InvalidArg("Cannot write Reader fixture.");
	file.close();
	auto source = DataSource::Load(file.fileName(), {}, "IVEFixture");
	source->name = name;
	return source;
}

// 試験用データも通常のFilePath → Readerを通す。文書にデータを埋め込まず、
// このfixtureが生存する間だけ入力ファイルを保持する。
class ReaderFixture
{
public:
	void Set(WorkflowDocument& document, const QString& id, const QString& json)
	{
		const auto path_id = id + " path";
		const auto filename = m_directory.filePath(QString::number(m_index++) + ".json");
		QFile file(filename);
		const auto bytes = json.toUtf8();
		if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
			throw InvalidArg("Cannot write Reader fixture.");
		WorkflowNode path;
		path.id = path_id;
		path.settings = FilePathSettings{ filename };
		document.nodes[path_id] = path;
		auto& reader = document.nodes[id];
		reader.id = id;
		reader.settings = ReaderSettings{ "IVEFixture" };
		reader.inputs = { path_id };
		reader.input_ports = { 0 };
	}
	QJsonObject Node(const QString& id, const QString& json)
	{
		Set(m_document, id, json);
		return EncodeNode(m_document.nodes[id]);
	}
	WorkflowDocument Document(const QJsonObject& object) const
	{
		auto document = DecodeWorkflow(object);
		for (const auto& node : m_document.nodes)
			if (node.Type() == "FilePath")
				document.nodes[node.id] = node;
		return document;
	}

private:
	static QJsonObject EncodeNode(const WorkflowNode& node)
	{
		WorkflowDocument document;
		document.nodes[node.id] = node;
		return EncodeWorkflow(document)["nodes"].toArray().first().toObject();
	}
	QTemporaryDir m_directory;
	int m_index = 0;
	WorkflowDocument m_document;
};
} // namespace adapt::ive::test
#endif
