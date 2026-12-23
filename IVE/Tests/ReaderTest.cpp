#include <QStandardPaths>
#include <IVE/Core/FileReaders.h>
#include <IVE/Core/RenderPipeline.h>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <iostream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

using namespace adapt;
using namespace adapt::ive;
namespace
{
void Check(bool ok, const char* what)
{
	if (!ok)
		throw std::runtime_error(what);
}
template <class F>
void Throws(F f)
{
	bool threw = false;
	try
	{
		f();
	}
	catch (const adapt::Exception&)
	{
		threw = true;
	}
	catch (const std::exception&)
	{
		threw = true;
	}
	Check(threw, "Expected reader error");
}

void Write(const QString& path, const QByteArray& data)
{
	QFile f(path);
	Check(f.open(QIODevice::WriteOnly), "Fixture open");
	Check(f.write(data) == data.size(), "Fixture write");
}

double Real(const DataSource& s, Bpos p, const char* name)
{
	return s.tree.GetBranch(p)[s.tree.GetPlaceholder(name)].f64();
}
} // namespace
int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	const char* stage = "discovery";
	try
	{
		QTemporaryDir dir;
		Check(dir.isValid(), "Temporary directory");
		auto readers = DiscoverFileReaders();
		// 論理名で解決したReaderが、共有ライブラリの実ファイル名で一度だけ登録されることを確認する。
		const auto fixture = ResolveFileReader(readers, "IVEFixture");
		Check(std::ranges::count(readers, QFileInfo(fixture.library).fileName(), &FileReader::id) == 1,
			"One library in the reader list without format aliases");
		Check(readers.size() >= 2, "Test reader discovery");
		const auto saved = dir.filePath("saved.json");
		auto json_path = dir.filePath("json-without-extension");
		Write(json_path, R"({"rows":[{"x":1},{"x":2}]})");
		auto json = DataSource::Load(json_path, {}, "IVEFixture");
		Check(json->tree.GetSize() == 2 && json->tree.GetPlaceholder("rows_x").GetType() == FieldType::I64,
			"Fixture DLL supplies the field type");
		Throws([&]
			{
				DataSource::Load(json_path, {}, "missing");
			});
		Write(json_path, "{");
		Throws([&]
			{
				DataSource::Load(json_path, {}, "IVEFixture");
			});
		Check(argc == 2 || argc == 4, "Test DLL argument");
		FileReader test{ "sdk-test", "SDK test", QString::fromLocal8Bit(argv[1]) };
		stage = "SDK";
		const auto tpath = dir.filePath("test.sdk");
		Write(tpath, "ok");
		auto sdk = ReadWithPlugin(test, tpath);
#ifdef _WIN32
		Check(GetModuleHandleW(QFileInfo(test.library).fileName().toStdWString().c_str()) == nullptr,
			"Reader DLL really unloaded before using its data");
#endif
		Check(sdk->tree.GetSize(1) == 16387, "SDK batch/resize");
		auto first = sdk->tree.GetBranch(0);
		Check(first[sdk->tree.GetPlaceholder("i8")].i08() == 7 &&
				first[sdk->tree.GetPlaceholder("i64")].i64() == INT64_C(9007199254740993),
			"C ABI exact integer types");
		Check(first[sdk->tree.GetPlaceholder("text")].str() == std::string("owned\0by\0host", 13),
			"C ABI string ownership after DLL unload");
		sdk->Save(saved);
		auto sr = DataSource::Load(saved, {}, "IVEFixture");
		Check(sr->tree.GetBranch(0)[sr->tree.GetPlaceholder("i8")].i08() == 7,
			"I08 is not coerced to bool in native JSON");
		Check(sr->tree.GetBranch(0)[sr->tree.GetPlaceholder("text")].str() == std::string("owned\0by\0host", 13),
			"Native JSON embedded NUL string round trip");
		for (auto mode : { "before_verify", "duplicate", "post_verify", "overflow", "count", "index", "layer", "throw" })
		{
			Write(tpath, mode);
			Throws(
				[&]
				{
					ReadWithPlugin(test, tpath);
				});
		}
		Write(tpath, "ok");
		int checks = 0;
		Throws(
			[&]
			{
				ReadWithPlugin(test, tpath,
					[&]
					{
						return ++checks > 30;
					});
			});
		const auto suffix = QFileInfo(test.library).suffix();
		auto missing = test;
		missing.library = dir.filePath("missing." + suffix);
		Throws(
			[&]
			{
				ReadWithPlugin(missing, tpath);
			});
		const auto external_path = dir.filePath("CustomReader." + suffix);
		Check(QFile::copy(test.library, external_path), "Copy a reader under a new name");
		auto discovered = DiscoverFileReaders({ dir.path() });
		Check(discovered.size() == 1 && discovered[0].id == QFileInfo(external_path).fileName(), "Library discovery needs no manifest");
		auto external = DataSource::Load(tpath, {}, external_path);
		Check(external->tree.GetSize() == 2, "External extension routing without rebuilding IVE");
		if (argc == 4)
		{
			stage = "standalone example DLL";
			FileReader example{ "example", "XYZ example", QString::fromLocal8Bit(argv[2]) };
			auto points = ReadWithPlugin(example, QString::fromLocal8Bit(argv[3]));
			Check(points->tree.GetSize() == 4 && Real(*points, { 1 }, "x") == 10, "Standalone SDK project");
			Check(RenderPlan(points, RenderSpec{}).Build().positions.size() == 4,
				"Standalone SDK rendering");
		}
		std::cout << "Reader DLL, ABI, format, typed extraction and rendering tests passed\n";
		return 0;
	}
	catch (const adapt::Exception& e)
	{
		std::cerr << stage << ": " << e.what() << '\n';
	}
	catch (const std::exception& e)
	{
		std::cerr << stage << ": " << e.what() << '\n';
	}
	return 1;
}
