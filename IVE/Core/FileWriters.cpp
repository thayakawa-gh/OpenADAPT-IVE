#include <IVE/Core/Extraction.h>
#include <PluginSDK/WriterABI.h>
#include <QLibrary>
#include <QSaveFile>
#include <limits>

namespace adapt::ive
{
namespace
{
bool Prefix(const Bpos& parent, const Bpos& child)
{
	if (parent.GetLayer() > child.GetLayer())
		return false;
	for (LayerType layer = 0; layer <= parent.GetLayer(); ++layer)
		if (parent[layer] != child[layer])
			return false;
	return true;
}

// 書込時だけ位置を正規化する。祖先が選ばれた枝の子孫と、Joinの多対一対応の重複を除く。
void Normalize(const DataSource& source, std::vector<Bpos>& rows)
{
	for (const auto& row : rows)
	{
		if (row.GetLayer() > source.tree.GetMaxLayer())
			throw InvalidArg("Invalid extraction layer.");
		(void)source.tree.GetBranch(row);
	}
	std::sort(rows.begin(), rows.end());
	size_t kept = 0;
	for (size_t i = 0; i < rows.size(); ++i)
		if (!kept || !Prefix(rows[kept - 1], rows[i]))
		{
			if (kept != i)
				rows[kept] = std::move(rows[i]);
			++kept;
		}
	rows.resize(kept);
}

uint32_t AbiType(FieldType type)
{
	switch (type)
	{
	case FieldType::I08:
		return IVE_I08;
	case FieldType::I16:
		return IVE_I16;
	case FieldType::I32:
		return IVE_I32;
	case FieldType::I64:
		return IVE_I64;
	case FieldType::F32:
		return IVE_F32;
	case FieldType::F64:
		return IVE_F64;
	case FieldType::Str:
		return IVE_STR;
	default:
		throw InvalidArg("Field type is not supported by the writer ABI.");
	}
}

struct WriterHost
{
	const DataSource& source;
	const std::vector<Bpos>& rows;
	QSaveFile file;
	std::string error;

	WriterHost(const DataSource& input, const std::vector<Bpos>& selected, const QString& path)
		: source(input), rows(selected), file(path) {}

	template <class F>
	int32_t Guard(F&& f) noexcept
	{
		if (!error.empty())
			return 1;
		try
		{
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
			error = "Unknown host writer error";
		}
		return 1;
	}
	DTree::ConstElementRef Branch(IVE_Path_v1 path) const
	{
		if (path.size > uint32_t(source.tree.GetMaxLayer() + 1) || (path.size && !path.indices))
			throw InvalidArg("Invalid writer branch depth.");
		DTree::ConstElementRef branch = source.tree.GetTopElement();
		for (uint32_t i = 0; i < path.size; ++i)
		{
			if (path.indices[i] >= uint64_t(branch.GetSize()))
				throw InvalidArg("Writer branch index out of range.");
			branch = branch.GetBranch(BindexType(path.indices[i]));
		}
		return branch;
	}
	void Children(IVE_Path_v1 path, uint64_t* indices, uint64_t capacity, uint64_t* count) const
	{
		const auto branch = Branch(path);
		if (!count || (capacity && !indices))
			throw InvalidArg("Invalid writer child buffer.");
		*count = 0;
		if (path.size == uint32_t(source.tree.GetMaxLayer() + 1))
			return;
		auto emit_index = [&](uint64_t index)
		{
			if (capacity)
			{
				if (*count >= capacity)
					throw InvalidArg("Writer child buffer is too small.");
				indices[*count] = index;
			}
			++*count;
		};
		// Bposを毎回構築せず、ソート済み位置列を借用パスと直接比較する。
		auto less = [](const Bpos& row, IVE_Path_v1 p)
		{
			const auto depth = uint32_t(row.GetLayer() + 1);
			for (uint32_t i = 0; i < std::min(depth, p.size); ++i)
				if (uint64_t(row[LayerType(i)]) != p.indices[i])
					return uint64_t(row[LayerType(i)]) < p.indices[i];
			return depth < p.size;
		};
		auto same_prefix = [](const Bpos& row, IVE_Path_v1 p)
		{
			for (uint32_t i = 0; i < std::min(uint32_t(row.GetLayer() + 1), p.size); ++i)
				if (uint64_t(row[LayerType(i)]) != p.indices[i])
					return false;
			return true;
		};
		auto first = std::lower_bound(rows.begin(), rows.end(), path, less);
		const auto ancestor = first != rows.end() && uint32_t(first->GetLayer() + 1) == path.size && same_prefix(*first, path);
		const auto parent = first != rows.begin() && uint32_t((first - 1)->GetLayer() + 1) < path.size && same_prefix(*(first - 1), path);
		if (ancestor || parent)
		{
			// 親枝そのものを保存する場合、子孫の位置一覧は展開・保持しない。
			for (uint64_t i = 0; i < uint64_t(branch.GetSize()); ++i)
				emit_index(i);
			return;
		}
		uint64_t previous = std::numeric_limits<uint64_t>::max();
		for (auto it = first; it != rows.end() && same_prefix(*it, path); ++it)
		{
			const auto index = uint64_t((*it)[LayerType(path.size)]);
			if (index != previous)
				emit_index(index);
			previous = index;
		}
	}
};

WriterHost& Host(void* context)
{
	return *static_cast<WriterHost*>(context);
}
const IVE_WriterHost_v1 api = {
	1, sizeof(IVE_WriterHost_v1),
	[](void* context, IVE_String_v1 name, IVE_Placeholder_v1* out) -> int32_t
	{
		auto& host = Host(context);
		return host.Guard([&]
			{
				if (!out || !name.data || name.size > size_t(std::numeric_limits<int>::max()))
					throw InvalidArg("Invalid writer field name.");
				const auto field = host.source.tree.GetPlaceholder(std::string(name.data, size_t(name.size)));
				const auto& fields = host.source.tree.GetPlaceholdersIn(field.GetLayer());
				const auto index = std::find_if(fields.begin(), fields.end(), [&](const auto& ph)
					{
						return ph.GetPtrOffset() == field.GetPtrOffset();
					}) - fields.begin();
				*out = { field.GetLayer(), uint32_t(index), AbiType(field.GetType()), 0 };
			});
	},
	[](void* context, IVE_Path_v1 path, IVE_Placeholder_v1 field, IVE_Value_v1* out) -> int32_t
	{
		auto& host = Host(context);
		return host.Guard([&]
			{
				if (!out || field.layer != int32_t(path.size) - 1)
					throw InvalidArg("Invalid writer field layer.");
				const auto branch = host.Branch(path);
				const auto& ph = host.source.tree.GetPlaceholdersIn(field.layer).at(field.index);
				if (field.type != AbiType(ph.GetType()))
					throw InvalidArg("Invalid writer field type.");
				const auto value = branch[ph];
				*out = {};
				out->type = field.type;
				switch (field.type)
				{
				case IVE_I08:
					out->integer = value.i08();
					break;
				case IVE_I16:
					out->integer = value.i16();
					break;
				case IVE_I32:
					out->integer = value.i32();
					break;
				case IVE_I64:
					out->integer = value.i64();
					break;
				case IVE_F32:
					out->real = value.f32();
					break;
				case IVE_F64:
					out->real = value.f64();
					break;
				case IVE_STR:
					out->string = { value.str().data(), value.str().size() };
					break;
				}
			});
	},
	[](void* context, IVE_Path_v1 path, uint64_t* indices, uint64_t capacity, uint64_t* count) -> int32_t
	{
		auto& host = Host(context);
		return host.Guard([&] { host.Children(path, indices, capacity, count); });
	},
	[](void* context, IVE_String_v1 bytes) -> int32_t
	{
		auto& host = Host(context);
		return host.Guard([&]
			{
				if ((bytes.size && !bytes.data) || bytes.size > uint64_t(std::numeric_limits<qint64>::max()))
					throw InvalidArg("Invalid writer output buffer.");
				if (host.file.write(bytes.data, qint64(bytes.size)) != qint64(bytes.size))
					throw InvalidArg(host.file.errorString().toStdString());
			});
	},
	[](void* context) -> const char* { return Host(context).error.c_str(); }
};
} // namespace

ExtractionFormat OriginalExtractionFormat(const DataSource& source)
{
	if (source.reader_library.isEmpty())
		return {};
	QLibrary library(source.reader_library);
	if (!library.load())
		throw InvalidArg(library.errorString().toStdString());
	const auto describe = reinterpret_cast<IVE_DescribeWriterFn_v1>(library.resolve("IVE_DescribeWriter_v1"));
	if (!describe || !library.resolve("IVE_Write_v1"))
		return {};
	const auto output = source.reader_output.toUtf8();
	IVE_WriterInfo_v1 info{ 1, sizeof(IVE_WriterInfo_v1), {}, {} };
	if (describe({ output.constData(), uint64_t(output.size()) }, &info))
		return {};
	if (info.version != 1 || info.size < sizeof(info) || !info.filter.data || !info.suffix.data ||
		info.filter.size > 4096 || info.suffix.size > 64)
		throw InvalidArg("Invalid writer format description.");
	return { QString::fromUtf8(info.filter.data, qsizetype(info.filter.size)),
		QString::fromUtf8(info.suffix.data, qsizetype(info.suffix.size)) };
}

void SaveOriginalExtraction(const DataSource& source, const QString& path, std::vector<Bpos> rows)
{
	if (OriginalExtractionFormat(source).filter.isEmpty())
		throw InvalidArg("This Reader does not provide an original-format writer for the selected input.");
	Normalize(source, rows);
	QLibrary library(source.reader_library);
	const auto write = reinterpret_cast<IVE_WriteFn_v1>(library.resolve("IVE_Write_v1"));
	if (!write)
		throw InvalidArg(library.errorString().toStdString());
	WriterHost host(source, rows, path);
	if (!host.file.open(QIODevice::WriteOnly))
		throw InvalidArg(host.file.errorString().toStdString());
	const auto output = source.reader_output.toUtf8();
	char error[4096]{};
	const auto result = write(&api, &host, { output.constData(), uint64_t(output.size()) }, error, sizeof(error));
	error[sizeof(error) - 1] = 0;
	if (!host.error.empty())
		throw InvalidArg(host.error);
	if (result)
		throw InvalidArg(*error ? error : "Writer failed.");
	if (!host.file.commit())
		throw InvalidArg(host.file.errorString().toStdString());
}
} // namespace adapt::ive
