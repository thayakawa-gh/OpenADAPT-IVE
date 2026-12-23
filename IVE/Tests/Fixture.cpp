#include <Reader.h>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariant>
#include <map>

using namespace adapt::ive::plugin;

namespace
{
// テストデータは各層に子配列を一つだけ持つ。SDKの通常の構造定義と代入を経由し、
// ホストにはファイル形式もQtのオブジェクトも渡さない。
struct Layer
{
	QString children, prefix;
	std::vector<std::pair<std::string, FieldType>> fields;
};

void Describe(std::vector<Layer>& layers, size_t depth, const QJsonObject& row)
{
	for (auto it = row.begin(); it != row.end(); ++it)
	{
		const auto value = it.value();
		if (value.isArray())
		{
			layers[depth].children = it.key();
			if (layers.size() == depth + 1)
				layers.emplace_back();
			layers[depth + 1].prefix = it.key() + "_";
			for (const auto& child : value.toArray())
				Describe(layers, depth + 1, child.toObject());
			continue;
		}
		auto& layer = layers[depth];
		const auto name = (layer.prefix + it.key()).toStdString();
		const auto type = value.isString() ? FieldType::Str :
			value.toVariant().typeId() == QMetaType::Double ? FieldType::F64 : FieldType::I64;
		auto field = std::ranges::find(layer.fields, name, &std::pair<std::string, FieldType>::first);
		if (field == layer.fields.end())
			layer.fields.emplace_back(name, type);
		else if (type == FieldType::F64)
			field->second = type;
	}
}

// 保存結果を検証する場合は、空行や整数幅も含めて出力された型をそのまま使用する。
std::vector<Layer> SavedLayers(const QJsonArray& definitions)
{
	using enum FieldType;
	const std::map<QString, FieldType> types{ { "I08", I08 }, { "I16", I16 }, { "I32", I32 },
		{ "I64", I64 }, { "F32", F32 }, { "F64", F64 }, { "Str", Str } };
	std::vector<Layer> layers;
	for (const auto& fields : definitions)
	{
		auto& layer = layers.emplace_back();
		layer.children = "$children";
		for (const QJsonValue field : fields.toArray())
			layer.fields.emplace_back(field["name"].toString().toStdString(), types.at(field["type"].toString()));
	}
	return layers;
}

void Fill(const std::vector<Layer>& layers, size_t depth, Branch branch, const QJsonObject& row)
{
	const auto& layer = layers.at(depth);
	for (const auto& [name, type] : layer.fields)
	{
		const auto value = row[QString::fromStdString(name).mid(layer.prefix.size())];
		if (value.isUndefined() || value.isNull())
			throw std::runtime_error("Missing test field: " + name);
		if (type == FieldType::Str)
			branch[name] = value.toString().toStdString();
		else if (type == FieldType::F32 || type == FieldType::F64)
			branch[name] = value.toDouble();
		else
			branch[name] = value.toInteger();
	}
	if (depth + 1 == layers.size())
		return;
	const auto children = row[layer.children].toArray();
	branch.Resize(children.size());
	for (qsizetype i = 0; i < children.size(); ++i)
		Fill(layers, depth + 1, branch[uint64_t(i)], children[i].toObject());
}
} // namespace

extern "C" IVE_READER_EXPORT int32_t IVE_CALL
IVE_Read_v1(const IVE_Host_v1* api, void* context, IVE_String_v1 input, char* error, uint32_t capacity)
{
	return Run(api, context, input, error, capacity, [](DTree& tree, const std::filesystem::path& path)
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly))
				throw std::runtime_error("Cannot open test input");
			const auto doc = QJsonDocument::fromJson(file.readAll());
			if (doc.isNull())
				throw std::runtime_error("Invalid test input");
			auto root = doc.isArray() ? QJsonObject{ { "rows", doc.array() } } : doc.object();
			std::vector<Layer> layers;
			if (root.value("$ive").toString() == "tree/1")
			{
				layers = SavedLayers(root["layers"].toArray());
				root = root["data"].toObject();
			}
			else
			{
				layers.emplace_back();
				Describe(layers, 0, root);
			}
			tree.SetTopLayer(layers.at(0).fields);
			for (size_t i = 1; i < layers.size(); ++i)
				tree.AddLayer(layers[i].fields);
			tree.VerifyStructure();
			Fill(layers, 0, tree, root);
		});
}
