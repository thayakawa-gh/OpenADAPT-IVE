#include <IVE/Core/FileReaders.h>
#include <IVE/Core/ResourcePaths.h>
#include <PluginSDK/ReaderABI.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLibrary>
#include <cmath>
#include <limits>
#include <set>

namespace adapt::ive
{

namespace
{
FieldType NativeType(uint32_t type)
{
	switch (type)
	{
	case IVE_I08:
		return FieldType::I08;
	case IVE_I16:
		return FieldType::I16;
	case IVE_I32:
		return FieldType::I32;
	case IVE_I64:
		return FieldType::I64;
	case IVE_F32:
		return FieldType::F32;
	case IVE_F64:
		return FieldType::F64;
	case IVE_STR:
		return FieldType::Str;
	default:
		throw InvalidArg("Unknown reader field type");
	}
}

std::string String(IVE_String_v1 s)
{
	if (s.size > size_t(std::numeric_limits<int>::max()) || (s.size && !s.data))
		throw InvalidArg("Invalid reader string");
	return s.size ? std::string(s.data, size_t(s.size)) : std::string();
}
// DTreeの確保・更新・解放はすべてホスト側で完結させる。
// 一度失敗した読み込みは再開せず、未完成のソース全体を破棄する。
struct Host
{
	std::shared_ptr<DataSource> source = std::make_shared<DataSource>();
	std::function<bool()> cancelled;
	std::string error;
	bool verified = false;
	bool imported_json = false;
	bool output_context = false;
	std::vector<std::pair<std::string, std::unique_ptr<Host>>> outputs;
	std::vector<std::vector<uint32_t>> types{ 1 };
	std::vector<std::vector<DTree::RttiPlaceholder>> fields;
	std::set<std::string> names;
	template <class F>
	int32_t Guard(F&& f) noexcept
	{
		if (!error.empty())
			return 1;
		try
		{
			if (cancelled && cancelled())
				throw InvalidArg("File loading cancelled");
			f();
			return 0;
		}
		catch (const adapt::Exception& e)
		{
			error = e.what();
		}
		catch (const std::exception& e)
		{
			error = e.what();
		}
		catch (...)
		{
			error = "Unknown host reader error";
		}
		return 1;
	}
	void Ready() const
	{
		if (imported_json)
			throw InvalidArg("JSON import cannot be mixed with storage callbacks");
		if (!verified)
			throw InvalidArg("Call VerifyStructure before storage operations");
	}
	DTree::ElementRef Branch(IVE_Path_v1 path)
	{
		Ready();
		if (path.size > fields.size() - 1 || (path.size && !path.indices))
			throw InvalidArg("Invalid reader branch depth");
		DTree::ElementRef b = source->tree.GetTopElement();
		for (uint32_t i = 0; i < path.size; ++i)
		{
			if (path.indices[i] >= uint64_t(b.GetSize()))
				throw InvalidArg("Reader branch index out of range");
			b = b.GetBranch(BindexType(path.indices[i]));
		}
		return b;
	}
	void Children(IVE_Path_v1 path)
	{
		if (path.size + 1 >= fields.size())
			throw InvalidArg("The last layer has no child storage");
	}
	const DTree::RttiPlaceholder& Field(IVE_Path_v1 path, IVE_Placeholder_v1 p)
	{
		Ready();
		if (p.layer != int32_t(path.size) - 1 || path.size >= fields.size() || p.index >= fields[path.size].size() ||
			p.type != types[path.size][p.index])
			throw InvalidArg("Invalid reader placeholder or layer");
		return fields[path.size][p.index];
	}
	template <class T>
	static T Integer(const IVE_Value_v1& v)
	{
		if (v.type < IVE_I08 || v.type > IVE_I64 || v.integer < std::numeric_limits<T>::min() ||
			v.integer > std::numeric_limits<T>::max())
			throw InvalidArg("Reader integer type/range mismatch");
		return T(v.integer);
	}
	static double Real(const IVE_Value_v1& v)
	{
		if (v.type >= IVE_I08 && v.type <= IVE_I64)
			return double(v.integer);
		if (v.type != IVE_F32 && v.type != IVE_F64)
			throw InvalidArg("Reader numeric type mismatch");
		return v.real;
	}
	static void Store(DTree::FieldRef field, uint32_t type, const IVE_Value_v1& v)
	{
		switch (type)
		{
		case IVE_I08:
			field.i08() = Integer<int8_t>(v);
			break;
		case IVE_I16:
			field.i16() = Integer<int16_t>(v);
			break;
		case IVE_I32:
			field.i32() = Integer<int32_t>(v);
			break;
		case IVE_I64:
			field.i64() = Integer<int64_t>(v);
			break;
		case IVE_F32:
		{
			auto x = Real(v);
			if (std::isfinite(x) && std::abs(x) > std::numeric_limits<float>::max())
				throw InvalidArg("Reader F32 overflow");
			field.f32() = float(x);
			break;
		}
		case IVE_F64:
			field.f64() = Real(v);
			break;
		case IVE_STR:
			if (v.type != IVE_STR)
				throw InvalidArg("Reader string type mismatch");
			field.str() = String(v.string);
			break;
		default:
			throw InvalidArg("Unknown reader value type");
		}
	}
	void Row(DTree::ElementRef b, size_t layer, const IVE_Value_v1* values, uint32_t count)
	{
		if (count != fields[layer].size() || (count && !values))
			throw InvalidArg("Reader row field count mismatch");
		for (uint32_t i = 0; i < count; ++i)
			Store(b[fields[layer][i]], types[layer][i], values[i]);
	}
};
Host& H(void* ctx)
{
	return *static_cast<Host*>(ctx);
}
const IVE_Host_v1 api = {
	1,
	sizeof(IVE_Host_v1),
	[](void* ctx, int32_t layer, const IVE_Field_v1* input, uint32_t n) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				if (!h.outputs.empty() || h.verified || layer < -1 || layer > 63 || (layer >= 0 && size_t(layer) != h.types.size() - 1) ||
					n > 65535 || (n && !input))
					throw InvalidArg("Invalid reader structure definition");
				if (layer == -1 && !h.types[0].empty())
					throw InvalidArg("Top layer was already defined");
				std::vector<std::pair<std::string, FieldType>> fields;
				std::vector<uint32_t> types;
				for (uint32_t i = 0; i < n; ++i)
				{
					auto name = String(input[i].name);
					if (name.empty() || name == "$children" || name.find('\0') != std::string::npos ||
						!h.names.insert(name).second)
						throw InvalidArg("Empty, reserved or duplicate reader field name");
					fields.emplace_back(name, NativeType(input[i].type));
					types.push_back(input[i].type);
				}
				if (layer == -1)
				{
					h.source->tree.SetTopLayer(fields);
					h.types[0] = types;
				}
				else
				{
					h.source->tree.AddLayer(fields);
					h.types.push_back(types);
				}
			});
	},
	[](void* ctx) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				if (!h.outputs.empty() || h.verified || h.types.size() < 2)
					throw InvalidArg("Reader requires at least one row layer and one VerifyStructure call");
				h.source->tree.VerifyStructure();
				for (LayerType l = -1; l <= h.source->tree.GetMaxLayer(); ++l)
				{
					const auto& p = h.source->tree.GetPlaceholdersIn(l);
					h.fields.emplace_back(p.begin(), p.end());
				}
				h.verified = true;
			});
	},
	[](void* ctx, IVE_Path_v1 path, uint64_t n, uint32_t reserve) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				auto b = h.Branch(path);
				h.Children(path);
				if (n > uint64_t(std::numeric_limits<BindexType>::max()))
					throw InvalidArg("Reader row count overflow");
				if (reserve)
					b.Reserve(BindexType(n));
				else
					b.Resize(BindexType(n));
			});
	},
	[](void* ctx, IVE_Path_v1 path, const IVE_Value_v1* values, uint32_t count, uint64_t rows) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				auto b = h.Branch(path);
				h.Children(path);
				if (count != h.fields[path.size + 1].size() || (count && rows && !values))
					throw InvalidArg("Reader append field count mismatch");
				if (rows > uint64_t(std::numeric_limits<BindexType>::max()) - b.GetSize() ||
					(count && rows > SIZE_MAX / count))
					throw InvalidArg("Reader row count overflow");
				for (uint64_t r = 0; r < rows; ++r)
				{
					if ((r % 1024) == 0 && h.cancelled && h.cancelled())
						throw InvalidArg("File loading cancelled");
					b.PushDefaultElement();
					h.Row(b.Back(), path.size + 1, count ? values + r * count : nullptr, count);
				}
			});
	},
	[](void* ctx, IVE_Path_v1 p, const IVE_Value_v1* v, uint32_t n) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				h.Row(h.Branch(p), p.size, v, n);
			});
	},
	[](void* ctx, IVE_String_v1 name, IVE_Placeholder_v1* out) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				h.Ready();
				auto p = h.source->tree.GetPlaceholder(String(name));
				auto l = p.GetLayer();
				const auto& fields = h.fields[size_t(l + 1)];
				for (uint32_t i = 0; i < fields.size(); ++i)
					if (fields[i].GetPtrOffset() == p.GetPtrOffset())
					{
						*out = { l, i, h.types[size_t(l + 1)][i], 0 };
						return;
					}
				throw InvalidArg("Reader field not found");
			});
	},
	[](void* ctx, IVE_Path_v1 path, IVE_Placeholder_v1 p, const IVE_Value_v1* v) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				auto field = h.Field(path, p);
				Host::Store(h.Branch(path)[field], p.type, *v);
			});
	},
	[](void* ctx, IVE_Path_v1 path, IVE_Placeholder_v1 p, IVE_Value_v1* out) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				auto placeholder = h.Field(path, p);
				auto f = h.Branch(path)[placeholder];
				*out = {};
				out->type = p.type;
				switch (p.type)
				{
				case IVE_I08:
					out->integer = f.i08();
					break;
				case IVE_I16:
					out->integer = f.i16();
					break;
				case IVE_I32:
					out->integer = f.i32();
					break;
				case IVE_I64:
					out->integer = f.i64();
					break;
				case IVE_F32:
					out->real = f.f32();
					break;
				case IVE_F64:
					out->real = f.f64();
					break;
				case IVE_STR:
					out->string = { f.str().data(), f.str().size() };
					break;
				}
			});
	},
	[](void* ctx, IVE_Path_v1 p, uint64_t* n) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard(
			[&]
			{
				auto b = h.Branch(p);
				h.Children(p);
				*n = b.GetSize();
			});
	},
	[](void* ctx) -> int32_t
	{
		auto& h = H(ctx);
		try
		{
			return h.cancelled && h.cancelled();
		}
		catch (...)
		{
			return 1;
		}
	},
	[](void* ctx) -> const char*
	{
		return H(ctx).error.c_str();
	},
	[](void* ctx, IVE_String_v1 bytes) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard([&]
			{
				if (!h.outputs.empty() || h.verified || h.types.size() != 1 || !h.names.empty())
					throw InvalidArg("JSON import requires an empty reader context");
				auto text = String(bytes);
				h.source = DataSource::FromJson(QByteArray(text.data(), qsizetype(text.size())), {});
				h.imported_json = true;
				h.verified = true;
			});
	},
	[](void* ctx, IVE_String_v1 name, void** output) -> int32_t
	{
		auto& h = H(ctx);
		return h.Guard([&]
			{
				// ルートは単一Treeか出力集合のいずれか。入れ子の出力集合は作らない。
				if (!output || h.output_context || h.verified || h.types.size() != 1 || !h.names.empty())
					throw InvalidArg("Named outputs require an unused root reader context");
				auto key = String(name);
				if (key.empty() || key.find('\0') != std::string::npos ||
					std::ranges::any_of(h.outputs, [&](const auto& entry)
						{
							return entry.first == key;
						}))
					throw InvalidArg("Reader output names must be nonempty and unique");
				auto child = std::make_unique<Host>();
				child->cancelled = h.cancelled;
				child->output_context = true;
				*output = child.get();
				h.outputs.emplace_back(std::move(key), std::move(child));
			});
	}
};

std::shared_ptr<DataSource> SingleOutput(const ReaderOutputs& outputs)
{
	if (outputs.size() > 1)
		throw InvalidArg("This reader returns multiple trees. Select a named output in a Workflow.");
	return outputs.empty() ? nullptr : outputs.front().source;
}
} // namespace

QStringList ReaderLibraryDirectories()
{
	return ResourceDirectories(ResourceKind::Reader);
}
std::vector<FileReader> DiscoverFileReaders(QStringList directories)
{
	if (directories.isEmpty())
		directories = ReaderLibraryDirectories();
	std::vector<FileReader> readers;
	QSet<QString> libraries;
	QMap<QString, QString> names;
	for (const auto& directory : directories)
		for (const auto& file : QDir(directory).entryInfoList(QDir::Files, QDir::Name))
		{
			if (!QLibrary::isLibrary(file.fileName()) || libraries.contains(file.canonicalFilePath()))
				continue;
			libraries.insert(file.canonicalFilePath());
			if (names.contains(file.fileName()))
				throw InvalidArg(("Duplicate Reader library " + file.fileName() + ":\n" + names[file.fileName()] + "\n" + file.absoluteFilePath()).toStdString());
			names.insert(file.fileName(), file.absoluteFilePath());
			readers.push_back({ file.fileName(), file.fileName(), file.canonicalFilePath() });
		}
	return readers;
}

FileReader ResolveFileReader(const std::vector<FileReader>& readers, const QString& selection, const QDir& base)
{
	if (selection.isEmpty())
		throw InvalidArg("Choose a Reader library in the workflow.");
	// ファイル名だけならプラグイン配置先を検索し、相対パスはWorkflowの場所を基準にする。
	if (QFileInfo(selection).fileName() == selection)
		for (const auto& reader : readers)
		{
			auto name = QFileInfo(reader.library).completeBaseName();
#ifdef Q_OS_UNIX
			// Unixの共有ライブラリ接頭辞はWorkflowの論理名に含めない。
			if (name.startsWith("lib"))
				name.remove(0, 3);
#endif
			if (reader.id == selection || name == selection)
				return reader;
		}
	QFileInfo file(base.absoluteFilePath(selection));
	if (!file.isFile() || !QLibrary::isLibrary(file.fileName()))
		throw InvalidArg(("Reader plugin not found: " + selection).toStdString());
	auto path = file.canonicalFilePath();
	return { path, file.fileName(), path };
}
namespace
{
// 説明だけ取得する場合も必須の読込関数を確認し、借用した値のコピー後にDLLを解放する。
template <class F>
auto WithReader(const FileReader& reader, F call)
{
	QLibrary library(reader.library);
	struct Unload
	{
		QLibrary& library;
		~Unload()
		{
			if (library.isLoaded())
				library.unload();
		}
	} unload{ library };
	library.setLoadHints(QLibrary::ResolveAllSymbolsHint);
	auto read = reinterpret_cast<IVE_ReadFn_v1>(library.resolve("IVE_Read_v1"));
	if (!read)
		throw InvalidArg((reader.name + ": " + library.errorString()).toStdString());
	return call(library, read);
}
} // namespace

std::optional<QJsonObject> GetReaderInfo(const FileReader& reader)
{
	return WithReader(reader, [&](QLibrary& library, IVE_ReadFn_v1) -> std::optional<QJsonObject>
		{
			auto info = reinterpret_cast<IVE_GetReaderInfoFn_v1>(library.resolve("IVE_GetReaderInfo_v1"));
			if (!info)
				return std::nullopt;
			const auto data = QByteArray::fromStdString(String(info()));
			const auto document = QJsonDocument::fromJson(data);
			if (!document.isObject())
				throw InvalidArg(reader.name.toStdString() + ": IVE_GetReaderInfo_v1 must return a JSON object.");
			return document.object();
		});
}

static ReaderOutputs CallReader(const FileReader& reader, const QString& path,
	std::function<bool()> cancelled, bool describe, QLibrary& library, IVE_ReadFn_v1 read)
{
	Host host;
	host.cancelled = std::move(cancelled);
	const auto input = path.toUtf8();
	std::array<char, 4096> error{};
	int32_t status;
	if (describe)
	{
		auto schema = reinterpret_cast<IVE_DescribeFn_v1>(library.resolve("IVE_Describe_v1"));
		if (!schema)
			return {};
		status = schema(&api, &host, error.data(), uint32_t(error.size()));
	}
	else
		status = read(&api, &host, { input.constData(), uint64_t(input.size()) }, error.data(), uint32_t(error.size()));
	error.back() = 0;
	if (status)
		throw InvalidArg(reader.name.toStdString() + ": " +
			(error[0] ? error.data() : "Reader failed without error details"));
	if (!host.error.empty())
		throw InvalidArg(reader.name.toStdString() + ": " + host.error);
	if (host.cancelled && host.cancelled())
		throw InvalidArg("File loading cancelled");

	ReaderOutputs outputs;
	const QFileInfo input_file(path);
	auto finish = [&](Host& tree, const QString& name)
	{
		// すべての出力が成功した場合だけ呼出元へ渡し、途中まで完成したTreeは公開しない。
		if (!tree.error.empty())
			throw InvalidArg(reader.name.toStdString() + ": " + tree.error);
		if (!tree.verified)
			throw InvalidArg("Reader returned without verifying its structure");
		auto source = tree.source;
		if (!tree.imported_json)
			source->SetNativeSchema();
		source->name = name.isEmpty() ? (input_file.exists() ? input_file.fileName() : reader.name) : name;
		source->path = input_file.exists() ? input_file.absoluteFilePath() : path;
		source->reader_library = reader.library;
		source->reader_argument = path;
		source->reader_output = name;
		outputs.push_back({ name, std::move(source) });
	};
	if (host.outputs.empty())
		finish(host, {});
	else
		for (auto& [name, tree] : host.outputs)
			finish(*tree, QString::fromStdString(name));
	return outputs; // DLL内のメモリやコールバックはソースに残さない。
}
ReaderOutputs ReadAllWithPlugin(const FileReader& reader, const QString& path, std::function<bool()> cancelled)
{
	return WithReader(reader, [&](QLibrary& library, IVE_ReadFn_v1 read)
		{
			return CallReader(reader, path, std::move(cancelled), false, library, read);
		});
}
ReaderOutputs DescribeReaderOutputs(const FileReader& reader)
{
	return WithReader(reader, [&](QLibrary& library, IVE_ReadFn_v1 read)
		{
			return CallReader(reader, {}, {}, true, library, read);
		});
}
std::shared_ptr<DataSource> ReadWithPlugin(const FileReader& reader, const QString& path, std::function<bool()> cancelled)
{
	return SingleOutput(ReadAllWithPlugin(reader, path, std::move(cancelled)));
}

QPair<QString, QString> FileReaderCache::Key(const FileReader& reader, const QString& input)
{
	// 表示名・選択時の別名ではなくDLLの実体を使う。引数はDLLが受け取る文字列を保つ。
	const QFileInfo library(reader.library);
	const auto canonical = library.canonicalFilePath();
	return { canonical.isEmpty() ? library.absoluteFilePath() : canonical, input };
}
ReaderOutputs FileReaderCache::ReadAll(const FileReader& reader, const QString& input,
	std::function<bool()> cancelled)
{
	if (cancelled && cancelled())
		throw InvalidArg("File loading cancelled");
	const auto key = Key(reader, input);
	// 検索から登録まで直列化し、別のWorkflowが同時に同じ入力を要求しても二度読まない。
	const std::lock_guard lock(m_registry->mutex);
	if (cancelled && cancelled())
		throw InvalidArg("File loading cancelled");
	auto& entries = m_registry->entries;
	if (const auto entry = entries.constFind(key); entry != entries.cend())
	{
		ReaderOutputs outputs;
		for (const auto& output : *entry)
		{
			auto source = output.source.lock();
			if (!source)
				break;
			outputs.push_back({ output.name, std::move(source) });
		}
		if (outputs.size() == entry->size())
			return outputs;
	}
	// 解放済み入力のキーも次の読込時に整理する。失敗・キャンセルした読込は登録しない。
	for (auto it = entries.begin(); it != entries.end();)
		if (std::ranges::all_of(it.value(), [](const auto& output) { return output.source.expired(); }))
			it = entries.erase(it);
		else
			++it;
	auto storage = std::make_shared<ReaderOutputs>(ReadAllWithPlugin(reader, input, std::move(cancelled)));
	ReaderOutputs outputs;
	std::vector<Output> registered;
	for (const auto& output : *storage)
	{
		// 複数Treeは一回の読込単位で寿命を共有する。片方だけが利用中でも残りを再読込しない。
		// aliasing shared_ptrは個々のTreeを指し、所有するのは出力一覧全体。循環参照は作らない。
		std::shared_ptr<DataSource> source(storage, output.source.get());
		registered.push_back({ output.name, source });
		outputs.push_back({ output.name, std::move(source) });
	}
	entries[key] = std::move(registered);
	return outputs;
}
std::shared_ptr<DataSource> FileReaderCache::Read(const FileReader& reader, const QString& input, std::function<bool()> cancelled)
{
	return SingleOutput(ReadAll(reader, input, std::move(cancelled)));
}
} // namespace adapt::ive
