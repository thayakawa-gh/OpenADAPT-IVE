#include <IVE/Core/DataSource.h>
#include <IVE/Core/FileReaders.h>
#include <IVE/Core/Yaml.h>
#include <QCoreApplication>
#include <IVE/Core/NativeJson.h>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <rapidjson/error/en.h>
#include <rapidjson/prettywriter.h>
#include <format>
#include <map>
#include <limits>

namespace adapt::ive
{

namespace
{
void SaveJson(const QString& path, const QByteArray& bytes)
{
	// 全体保存と抽出保存は同じ置換手順を使い、書き込みに失敗した場合は元のファイルを残す。
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
		throw InvalidArg(file.errorString().toStdString());
}

// DTreeの各層は子配列を一つだけ持つ。兄弟配列や後続行だけにあるフィールドを
// 黙って落とさず、表現できないJSON構造はエラーにする。
// Schemaを明示的に構築し、ネスト配列でInferSchemaの内部参照が無効になる問題も避ける。
class SchemaBuilder
{
	struct Field
	{
		std::string name;
		FieldType type;
		std::vector<std::string> path;
		size_t occurrences = 1;
	};
	struct Layer
	{
		std::vector<std::string> route;
		std::vector<Field> fields;
		std::map<std::string, size_t> indices;
		size_t rows = 0;
		size_t arrays = 0;
	};
	std::vector<Layer> m_layers{ 1 }; // index 0 is the top layer (-1)
	static std::string Join(const std::vector<std::string>& path)
	{
		std::string result;
		for (const auto& part : path)
		{
			if (!result.empty())
				result += '_';
			result += part;
		}
		return result;
	}
	void Visit(const rapidjson::Value& object, size_t layer, std::vector<std::string> path = {})
	{
		if (!object.IsObject())
			throw InvalidArg("JSON rows must be objects.");
		if (path.empty())
			++m_layers[layer].rows;
		std::map<std::string, bool> members;
		for (auto it = object.MemberBegin(); it != object.MemberEnd(); ++it)
		{
			std::string name(it->name.GetString(), it->name.GetStringLength());
			if (!members.emplace(name, true).second)
				throw InvalidArg("Duplicate JSON member: " + name);
			auto field_path = path;
			field_path.push_back(name);
			const auto& value = it->value;
			if (value.IsObject())
			{
				if (value.ObjectEmpty())
					throw InvalidArg("An empty nested object has no DTree field type: " + Join(field_path));
				Visit(value, layer, field_path);
			}
			else if (value.IsArray())
			{
				++m_layers[layer].arrays;
				if (layer + 1 >= static_cast<size_t>(std::numeric_limits<LayerType>::max()))
					throw InvalidArg("JSON nesting is too deep.");
				if (m_layers.size() <= layer + 1)
					m_layers.resize(layer + 2);
				auto& child = m_layers[layer + 1];
				if (!child.route.empty() && child.route != field_path)
					throw InvalidArg("DTree supports one child array per layer; conflicting array: " + Join(field_path));
				child.route = field_path;
				for (const auto& row : value.GetArray())
					Visit(row, layer + 1);
			}
			else
			{
				FieldType type;
				if (value.IsBool())
					type = FieldType::I08;
				else if (value.IsInt64())
					type = FieldType::I64;
				else if (value.IsUint64())
					throw InvalidArg("JSON integer exceeds the signed 64-bit range: " + Join(field_path));
				else if (value.IsNumber())
					type = FieldType::F64;
				else if (value.IsString())
					type = FieldType::Str;
				else
					throw InvalidArg("JSON null has no DTree field type: " + Join(field_path));
				auto& current = m_layers[layer];
				auto key = current.route;
				key.insert(key.end(), field_path.begin(), field_path.end());
				const auto field_name = Join(key);
				auto [found, added] = current.indices.emplace(field_name, current.fields.size());
				if (added)
					current.fields.push_back({ field_name, type, std::move(field_path) });
				else
				{
					auto& field = current.fields[found->second];
					++field.occurrences;
					if (field.path != field_path)
						throw InvalidArg("JSON field names collide after flattening: " + field_name);
					if (field.type != type)
					{
						if (field.type == FieldType::Str || type == FieldType::Str || field.type == FieldType::I08 ||
							type == FieldType::I08)
							throw InvalidArg("Inconsistent JSON field type: " + field_name);
						field.type = FieldType::F64;
					}
				}
			}
		}
	}

public:
	json::Schema Build(const rapidjson::Value& root)
	{
		Visit(root, 0);
		if (m_layers.size() > 1 && m_layers.back().fields.empty())
			throw InvalidArg(
				"Cannot infer fields from an empty child array or empty rows. Include at least one row with scalar fields.");
		json::Schema schema;
		for (size_t i = 0; i < m_layers.size(); ++i)
		{
			std::vector<std::pair<std::string, FieldType>> fields;
			if (m_layers[i].fields.size() > std::numeric_limits<uint16_t>::max())
				throw InvalidArg("Too many fields in a DTree layer.");
			if (i + 1 < m_layers.size() && m_layers[i].arrays != m_layers[i].rows)
				throw InvalidArg("Every row must contain the same child array (it may be empty).");
			for (const auto& field : m_layers[i].fields)
			{
				if (field.occurrences != m_layers[i].rows)
					throw InvalidArg("Missing JSON field in one or more rows: " + field.name);
				fields.emplace_back(field.name, field.type);
			}
			if (i == 0)
				schema.SetTopLayer(fields);
			else
			{
				schema.AddLayer(fields);
				schema.BindLayer(static_cast<LayerType>(i - 1), m_layers[i].route);
			}
		}
		schema.VerifyStructure();
		for (size_t i = 0; i < m_layers.size(); ++i)
			for (const auto& field : m_layers[i].fields)
				schema.BindField(static_cast<LayerType>(i) - 1, field.name, field.path);
		return schema;
	}
};

void RestoreBooleanFields(rapidjson::Value& object, const json::Schema& schema, LayerType layer)
{
	auto resolve = [](rapidjson::Value& value, const std::vector<std::string>& path) -> rapidjson::Value&
	{
		auto* current = &value;
		for (const auto& key : path)
			current = &(*current)[key.c_str()];
		return *current;
	};
	const auto& spec = schema.GetLayerSpec(layer);
	for (size_t i = 0; i < spec.fields.size(); ++i)
		if (spec.fields[i].second == FieldType::I08)
		{
			auto& value = resolve(object, spec.bindings[i].path);
			value.SetBool(value.GetInt() != 0);
		}
	if (layer < schema.MaxLayer())
		for (auto& child : resolve(object, schema.GetLayerSpec(layer + 1).route).GetArray())
			RestoreBooleanFields(child, schema, layer + 1);
}
} // namespace
std::shared_ptr<DataSource> DataSource::FromJson(const QByteArray& bytes, const QString& name)
{
	rapidjson::Document doc;
	doc.Parse(bytes.constData(), static_cast<size_t>(bytes.size()));
	if (doc.HasParseError())
		throw InvalidArg(
			std::format("JSON at byte {}: {}", doc.GetErrorOffset(), rapidjson::GetParseError_En(doc.GetParseError())));
	if (doc.IsObject() && doc.HasMember("$ive"))
		return ReadNativeJson(doc, name);
	auto result = std::make_shared<DataSource>();
	result->name = name;
	if (doc.IsArray())
	{
		result->array_root = true;
		rapidjson::Value rows;
		rows.Swap(doc);
		doc.SetObject();
		doc.AddMember("rows", rows, doc.GetAllocator());
	}
	result->schema = SchemaBuilder().Build(doc);
	// DTreeには0層が必要なため、スカラーだけのオブジェクトも1行として保持する。
	// 保存時は元のオブジェクト形式に戻す。
	if (result->schema.MaxLayer() == -1)
	{
		result->single_object_root = true;
		rapidjson::Value row;
		row.Swap(doc);
		rapidjson::Value rows(rapidjson::kArrayType);
		rows.PushBack(row, doc.GetAllocator());
		doc.SetObject();
		doc.AddMember("rows", rows, doc.GetAllocator());
		result->schema = SchemaBuilder().Build(doc);
	}
	json::ImportOptions options;
	options.allow_string_to_number = false;
	result->tree = json::ImportJson(doc, result->schema, options);
	return result;
}

std::shared_ptr<DataSource> DataSource::Load(const QString& path, std::function<bool()> cancelled,
	const QString& reader_id)
{
	return ReadWithPlugin(ResolveFileReader(DiscoverFileReaders(), reader_id), path, std::move(cancelled));
}
bool DataSource::IsInternalField(std::string_view name) const
{
	return std::ranges::find(input_positions, name) != input_positions.end();
}
std::vector<SourcePosition> DataSource::InputRows(const Bpos& position) const
{
	std::vector<SourcePosition> rows;
	rows.reserve(input_sources.size());
	VisitInputRows(position, [&](const auto& source, const Bpos& original)
		{
			rows.push_back({ source, original });
			return true;
		});
	return rows;
}
std::vector<SourcePosition> DataSource::OriginalRows(const Bpos& position) const
{
	std::vector<SourcePosition> rows;
	auto visit = [&](auto&& self, const DataSource& data, const Bpos& pos) -> void
	{
		data.VisitInputRows(pos, [&](const auto& source, const Bpos& original)
			{
				// 集約結果は元の親枝へ対応する。失われた子の行番号を推測して補わない。
				// -1層は各入力の最上位要素を指し、中間Extractがあればさらにその入力へ遡る。
				if (source->input_sources.empty())
				{
					if (std::ranges::none_of(rows, [&](const auto& row) { return row.source == source && row.position == original; }))
						rows.push_back({ source, original });
				}
				else
					self(self, *source, original);
				return true;
			});
	};
	visit(visit, *this, position);
	return rows;
}

std::vector<Bpos> DataSource::PositionsIn(const DataSource& target, const Bpos& position) const
{
	std::vector<Bpos> positions;
	VisitPositionsIn(target, position, [&](const Bpos& row)
		{
			if (std::ranges::find(positions, row) == positions.end())
				positions.push_back(row);
			return true;
		});
	return positions;
}

void DataSource::SetNativeSchema()
{
	// ReaderやExtractが生成したDTreeの階層・型を、そのまま保存用のSchemaへ写す。
	// 入力JSONの配列名を復元するSchemaとは分け、子配列の名前を$childrenに統一する。
	json::Schema result;
	result.SetTopLayer(tree.GetFieldInfosIn(-1));
	for (LayerType layer = 0; layer <= tree.GetMaxLayer(); ++layer)
	{
		result.AddLayer(tree.GetFieldInfosIn(layer));
		result.BindLayer(layer, { "$children" });
	}
	result.VerifyStructure();
	schema = std::move(result);
	native_schema = true;
}

QByteArray DataSource::ToJson() const
{
	auto doc = json::ExportJson(tree, schema);
	if (native_schema)
		WrapNativeJson(doc, *this);
	else
		RestoreBooleanFields(doc, schema, -1);
	rapidjson::StringBuffer buffer;
	rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
	if (single_object_root)
		doc["rows"][0].Accept(writer);
	else if (array_root)
		doc["rows"].Accept(writer);
	else
		doc.Accept(writer);
	return QByteArray(buffer.GetString(), qsizetype(buffer.GetSize()));
}

void DataSource::Save(const QString& path) const
{
	SaveJson(path, ToJson());
}

QByteArray DataSource::ExtractJson(const std::vector<Bpos>& positions) const
{
	struct Branch
	{
		bool keep = false;
		std::map<size_t, Branch> children;
		size_t order = std::numeric_limits<size_t>::max();
	};
	Branch selected;
	size_t order = 0;
	for (const auto& pos : positions)
	{
		if (pos.GetLayer() < 0 || pos.GetLayer() > tree.GetMaxLayer())
			throw InvalidArg("Invalid extraction layer.");
		(void)tree.GetBranch(pos); // Validate before touching the output file.
		auto* branch = &selected;
		for (LayerType layer = 0; layer <= pos.GetLayer(); ++layer)
		{
			branch = &branch->children[pos[layer]];
			branch->order = std::min(branch->order, order);
		}
		branch->keep = true;
		++order;
	}
	auto doc = json::ExportJson(tree, schema);
	if (!native_schema)
		RestoreBooleanFields(doc, schema, -1);
	auto prune = [&](auto&& self, rapidjson::Value& object, LayerType layer, const Branch& branch) -> void
	{
		if (branch.keep || layer == schema.MaxLayer())
			return;
		auto* rows = &object;
		for (const auto& key : schema.GetLayerSpec(layer + 1).route)
			rows = &(*rows)[key.c_str()];
		rapidjson::Value kept(rapidjson::kArrayType);
		std::vector<size_t> indices;
		for (const auto& [index, child] : branch.children)
			indices.push_back(index);
		std::sort(indices.begin(), indices.end(),
			[&](size_t a, size_t b)
			{
				return branch.children.at(a).order < branch.children.at(b).order;
			});
		for (auto index : indices)
		{
			const auto i = static_cast<rapidjson::SizeType>(index);
			self(self, (*rows)[i], layer + 1, branch.children.at(index));
			kept.PushBack((*rows)[i], doc.GetAllocator());
		}
		rows->Swap(kept);
	};
	prune(prune, doc, -1, selected);
	if (native_schema)
		WrapNativeJson(doc, *this);
	rapidjson::StringBuffer buffer;
	rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
	if (single_object_root && !positions.empty())
		doc["rows"][0].Accept(writer);
	else if (array_root || single_object_root)
		doc["rows"].Accept(writer);
	else
		doc.Accept(writer);
	return QByteArray(buffer.GetString(), static_cast<qsizetype>(buffer.GetSize()));
}

QString PositionText(const Bpos& position)
{
	QStringList parts;
	for (LayerType layer = 0; layer <= position.GetLayer(); ++layer)
		parts.append(QString::number(position[layer]));
	return "[" + parts.join(", ") + "]";
}

QString FieldText(const DTree& tree, const Bpos& position, LayerType layer, size_t field)
{
	const auto& ph = tree.GetPlaceholdersIn(layer).at(field);
	const auto branch = layer == -1 ? DTree::ConstElementRef(tree.GetTopElement()) : tree.GetBranch(position, layer);
	return QString::fromStdString(std::format("{}", branch[ph]));
}
} // namespace adapt::ive
