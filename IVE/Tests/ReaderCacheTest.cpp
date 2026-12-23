#include <QStandardPaths>
#include <IVE/Workflow/Workflow.h>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QDateTime>
#include <future>
#include <iostream>

using namespace adapt;
using namespace adapt::ive;

namespace
{
void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}
void Write(const QString& path, const QByteArray& text)
{
	QFile file(path);
	Check(file.open(QIODevice::WriteOnly) && file.write(text) == text.size(), "Write cache fixture");
}
template <class Action>
void Rejects(Action action)
{
	try
	{
		action();
	}
	catch (const adapt::Exception&)
	{
		return;
	}
	throw std::runtime_error("Expected failed or cancelled read");
}
WorkflowDocument Document(const FileReader& reader, const QString& input, const QString& id)
{
	WorkflowDocument document;
	document.id = id + " workflow";
	WorkflowNode arguments;
	arguments.id = "arguments";
	StringFormatSettings settings;
	settings.parameters = { { "value", input } };
	settings.outputs = { { "input", "{value}" } };
	arguments.settings = settings;
	document.nodes[arguments.id] = arguments;
	WorkflowNode source;
	source.id = id;
	source.inputs = { arguments.id };
	source.input_ports = { 0 };
	source.settings = ReaderSettings{ reader.library };
	document.nodes[id] = source;
	return document;
}
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		Check(argc == 2, "Test reader DLL argument");
		QTemporaryDir directory;
		Check(directory.isValid(), "Cache fixture directory");
		const QDir base(directory.path());
		const FileReader reader{ "test", "Test reader", QString::fromLocal8Bit(argv[1]) };
		const auto input = base.filePath("input.sdk");
		Write(input, "ok");
		FileReaderCache cache;
		const auto first = cache.Read(reader, input);
		int checks = 0;
		Check(cache.Read(reader, input, [&] { ++checks; return false; }) == first && checks == 2,
			"A cache hit returns the same source without invoking the reader");
		auto alias = reader;
		alias.id = "other selection";
		alias.name = "other display name";
		Check(cache.Read(alias, input) == first, "Reader display names do not affect identity");

		// 引数ごとに保持するので、別の入力へ切り替えた後も元の実体を使える。
		const auto other_input = base.filePath("other.sdk");
		Write(other_input, "ok");
		Check(cache.Read(reader, other_input) != first && cache.Read(reader, input) == first, "Independent arguments");
		for (const auto& argument : { directory.path(), QString("--event 7 --path arbitrary") })
		{
			const auto source = cache.Read(reader, argument);
			Check(cache.Read(reader, argument) == source, "Folders and opaque argument strings can be shared");
		}
		// 同じID・同じファイル名でも、別の場所にあるDLLを混同しない。
		auto other_reader = reader;
		other_reader.library = base.filePath(QFileInfo(reader.library).fileName());
		Check(QFile::copy(reader.library, other_reader.library), "Copy independent reader library");
		const auto other_source = cache.Read(other_reader, input);
		Check(other_source != first, "Distinct DLL paths do not share data");
		QFile library(other_reader.library);
		Check(library.open(QIODevice::ReadWrite), "Open copied DLL attributes");
		Check(library.setFileTime(QDateTime::currentDateTimeUtc().addSecs(60), QFileDevice::FileModificationTime), "Update DLL timestamp");
		library.close();
		Check(cache.Read(other_reader, input) == other_source, "Loaded data survives DLL timestamp changes");

		Write(input, "ok updated");
		const auto updated = cache.Read(reader, input);
		Check(updated == first && cache.Read(reader, input) == updated, "Loaded input remains stable after a file change");
		Rejects([&] { cache.Read(reader, input, [] { return true; }); });
		Check(cache.Read(reader, input) == updated, "Cancelled cache lookup leaves completed input intact");
		Write(other_input, "throw");
		Rejects([&] { cache.Read(reader, other_input); });
		Write(other_input, "ok");
		checks = 0;
		Rejects([&] { cache.Read(reader, other_input, [&] { return ++checks > 30; }); });
		const auto recovered = cache.Read(reader, other_input);
		Check(cache.Read(reader, other_input) == recovered, "Failures and cancelled reads do not populate the cache");

		// コピーも同じ登録表を使い、同時要求の両方が同じ実体を受け取る。
		const auto concurrent_input = base.filePath("concurrent.sdk");
		Write(concurrent_input, "ok");
		auto shared_registry = cache;
		std::weak_ptr<DataSource> released;
		{
			auto left = std::async(std::launch::async, [&] { return cache.Read(reader, concurrent_input); });
			auto right = std::async(std::launch::async, [&] { return shared_registry.Read(reader, concurrent_input); });
			const auto a = left.get(), b = right.get();
			Check(a == b, "Concurrent requests share one load");
			released = a;
		}
		Check(released.expired(), "The registry does not keep unused data alive");
		Write(concurrent_input, "throw");
		Rejects([&] { cache.Read(reader, concurrent_input); });
		Write(concurrent_input, "ok");
		Check(cache.Read(reader, concurrent_input) != nullptr, "An unloaded input is read again on the next request");

		// 実行モデルもノードID・Workflow IDから独立する。来歴は各グラフのIDを保持する。
		WorkflowCache workflows;
		const auto original = Document(reader, input, "first");
		auto different = Document(alias, input, "second");
		const auto a = ExecuteWorkflow(original, base, {}, &workflows);
		const auto b = ExecuteWorkflow(different, base, {}, &workflows);
		Check(a.sources["first"] == b.sources["second"], "Different workflows share Reader data");
		Check(a.origins["first"].contains("first") && b.origins["second"].contains("second") &&
			!b.origins["second"].contains("first"), "Shared storage preserves separate graph origins");
		different.name = "Edited workflow";
		Check(ExecuteWorkflow(different, base, {}, &workflows).sources["second"] == a.sources["first"],
			"Editing a workflow does not reload its input");
		auto duplicate = original;
		auto node = original.nodes["first"];
		node.id = "duplicate";
		duplicate.nodes[node.id] = node;
		const auto local = ExecuteWorkflow(duplicate, base);
		Check(local.sources["first"] == local.sources["duplicate"], "Duplicate nodes share even without a persistent cache");

		// DescribeReaderの構造だけの結果を、実データとして登録しない。
		const auto json_reader = ResolveFileReader(DiscoverFileReaders(), "IVEFixture");
		Write(base.filePath("rows.json"), R"([{"x":3}])");
		const auto json_document = Document(json_reader, base.filePath("rows.json"), "json");
		AnalyzeWorkflow(json_document, base, {}, &workflows);
		Check(ExecuteWorkflow(json_document, base, {}, &workflows).sources["json"]->tree.GetSize() == 1,
			"Preview does not substitute a schema for input rows");
		std::cout << "Reader cache tests passed\n";
		return 0;
	}
	catch (const adapt::Exception& error)
	{
		std::cerr << error.what() << '\n';
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
	}
	return 1;
}
