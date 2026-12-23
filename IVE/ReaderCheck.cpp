#include <IVE/Core/FileReaders.h>
#include <IVE/Core/DataInspection.h>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <iostream>
#include <limits>

using namespace adapt;
using namespace adapt::ive;
namespace
{
QJsonObject Check(const QCommandLineParser& parser)
{
	const auto args = parser.positionalArguments();
	if (args.size() < 1 || args.size() > 2)
		throw InvalidArg("Expected a Reader library path and optionally one input argument.");
	const bool loaded = args.size() == 2;
	if ((!loaded && parser.isSet("bpos")) || (parser.isSet("output") && !parser.isSet("bpos")))
		throw InvalidArg("Use --bpos with input data and --output only with --bpos.");

	// 試験中のDLLを直接指定する。インストール済みの同名ReaderやGUIのキャッシュを使わない。
	const auto reader = ResolveFileReader({}, args.first(), QDir::current());
	const auto info = GetReaderInfo(reader);
	QElapsedTimer timer;
	timer.start();
	const auto outputs = loaded ? ReadAllWithPlugin(reader, args.last()) : DescribeReaderOutputs(reader);
	const auto elapsed = timer.elapsed();
	QJsonArray summaries;
	for (const auto& output : outputs)
		summaries.append(QJsonObject{ { "name", output.name }, { "layers", DataLayers(*output.source, loaded, loaded) } });
	QJsonObject result{ { "library", reader.library }, { "loaded", loaded }, { "elapsed_ms", elapsed },
		{ "info", info ? QJsonValue(*info) : QJsonValue(QJsonValue::Null) }, { "outputs", summaries } };

	if (parser.isSet("bpos"))
	{
		// 複数出力を先頭のTreeに暗黙変換すると、同じ添字で別のデータを検査してしまう。
		if (outputs.size() != 1 && !parser.isSet("output"))
			throw InvalidArg("Specify --output for a reader with multiple outputs.");
		const auto name = parser.isSet("output") ? parser.value("output") : outputs.front().name;
		const auto it = std::ranges::find(outputs, name, &ReaderOutput::name);
		if (it == outputs.end())
			throw InvalidArg("Unknown reader output.");
		std::vector<BindexType> position;
		for (const auto& token : parser.value("bpos").split(','))
		{
			bool ok = false;
			const auto index = token.toULongLong(&ok);
			if (!ok || index > uint64_t(std::numeric_limits<BindexType>::max()))
				throw InvalidArg("Expected zero-based indices separated by commas.");
			position.push_back(BindexType(index));
		}
		result["sample"] = ReadDataRow(*it->source, position);
		result["sample_output"] = name;
	}
	return result;
}

void Print(const QJsonObject& result)
{
	std::cout << QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString() << '\n';
}
} // namespace

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QCommandLineParser parser;
	parser.setApplicationDescription("Check a Reader DLL without opening an IVE window. Returns UTF-8 JSON.");
	parser.addHelpOption();
	parser.addPositionalArgument("library", "Path to a Reader library.");
	parser.addPositionalArgument("input", "Read data instead of requesting the fixed schema.", "[input]");
	parser.addOption({ "bpos", "Inspect a row by its zero-based indices.", "i,j,..." });
	parser.addOption({ "output", "Named output to inspect with --bpos.", "name" });
	try
	{
		if (!parser.parse(app.arguments()))
			throw InvalidArg(parser.errorText().toStdString());
		if (parser.isSet("help"))
			parser.showHelp();
		Print(Check(parser));
		return 0;
	}
	catch (const adapt::Exception& e)
	{
		Print({ { "error", QString::fromUtf8(e.what()) } });
	}
	catch (const std::exception& e)
	{
		Print({ { "error", QString::fromUtf8(e.what()) } });
	}
	return 1;
}
