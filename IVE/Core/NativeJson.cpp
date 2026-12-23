#include <IVE/Core/NativeJson.h>
#include <cmath>
#include <set>

namespace adapt::ive
{

namespace
{
const std::pair<const char*, FieldType> types[] = {
	{ "I08", FieldType::I08 }, { "I16", FieldType::I16 }, { "I32", FieldType::I32 }, { "I64", FieldType::I64 },
	{ "F32", FieldType::F32 }, { "F64", FieldType::F64 }, { "Str", FieldType::Str }
};
FieldType Type(std::string_view name)
{
	for (const auto& [text, type] : types)
		if (name == text)
			return type;
	throw InvalidArg("Unknown native JSON field type");
}
const char* TypeName(FieldType type)
{
	for (const auto& [text, value] : types)
		if (value == type)
			return text;
	throw InvalidArg("Unsupported native JSON field type");
}
// JSONの数値では表現できない値を、型付きフィールドに限って文字列として退避する。
void Special(rapidjson::Value& v, rapidjson::Document::AllocatorType& a)
{
	if (v.IsDouble() && !std::isfinite(v.GetDouble()))
		v.SetString(std::isnan(v.GetDouble()) ? "NaN" : v.GetDouble() < 0 ? "-Infinity"
																		  : "Infinity",
			a);
	else if (v.IsObject())
		for (auto& member : v.GetObject())
			Special(member.value, a);
	else if (v.IsArray())
		for (auto& child : v.GetArray())
			Special(child, a);
}

void Validate(rapidjson::Value& value, const json::Schema& schema, LayerType layer)
{
	if (!value.IsObject())
		throw InvalidArg("Native JSON row must be an object");
	for (const auto& [name, type] : schema.GetLayerSpec(layer).fields)
	{
		if (!value.HasMember(name.c_str()))
			throw InvalidArg("Missing native JSON field: " + name);
		auto& v = value[name.c_str()];
		if (DFieldInfo::IsFlt(type) && v.IsString())
		{
			std::string_view text(v.GetString(), v.GetStringLength());
			if (text == "NaN")
				v.SetDouble(std::numeric_limits<double>::quiet_NaN());
			else if (text == "Infinity")
				v.SetDouble(std::numeric_limits<double>::infinity());
			else if (text == "-Infinity")
				v.SetDouble(-std::numeric_limits<double>::infinity());
		}
		bool ok = type == FieldType::Str ? v.IsString() : DFieldInfo::IsInt(type) ? v.IsInt64()
																				  : v.IsNumber();
		if (ok && DFieldInfo::IsInt(type))
		{
			const auto n = v.GetInt64();
			if (type == FieldType::I08)
				ok = n >= INT8_MIN && n <= INT8_MAX;
			if (type == FieldType::I16)
				ok = n >= INT16_MIN && n <= INT16_MAX;
			if (type == FieldType::I32)
				ok = n >= INT32_MIN && n <= INT32_MAX;
		}
		if (ok && type == FieldType::F32 && std::isfinite(v.GetDouble()))
			ok = std::abs(v.GetDouble()) <= std::numeric_limits<float>::max();
		if (!ok)
			throw InvalidArg("Native JSON type/range mismatch: " + name);
	}
	if (layer < schema.MaxLayer())
	{
		if (!value.HasMember("$children") || !value["$children"].IsArray())
			throw InvalidArg("Native JSON row requires $children array");
		for (auto& child : value["$children"].GetArray())
			Validate(child, schema, layer + 1);
	}
}
} // namespace
std::shared_ptr<DataSource> ReadNativeJson(rapidjson::Document& doc, const QString& name)
{
	auto result = std::make_shared<DataSource>();
	result->name = name;
	result->native_schema = true;
	if (!doc["$ive"].IsString() || std::string_view(doc["$ive"].GetString()) != "tree/1" || !doc.HasMember("layers") ||
		!doc["layers"].IsArray() || doc["layers"].Size() < 2 || doc["layers"].Size() > 65 || !doc.HasMember("data"))
		throw InvalidArg("Invalid or unsupported IVE native JSON envelope");
	std::set<std::string> names;
	LayerType layer = -1;
	for (const auto& definition : doc["layers"].GetArray())
	{
		if (!definition.IsArray() || definition.Size() > 65535)
			throw InvalidArg("Invalid native JSON layer");
		std::vector<std::pair<std::string, FieldType>> fields;
		for (const auto& field : definition.GetArray())
		{
			if (!field.IsObject() || !field.HasMember("name") || !field["name"].IsString() ||
				!field.HasMember("type") || !field["type"].IsString())
				throw InvalidArg("Invalid native JSON field");
			std::string field_name(field["name"].GetString(), field["name"].GetStringLength());
			if (field_name.empty() || field_name == "$children" || field_name.find('\0') != field_name.npos ||
				!names.insert(field_name).second)
				throw InvalidArg("Duplicate/reserved native JSON field");
			fields.emplace_back(field_name, Type({ field["type"].GetString(), field["type"].GetStringLength() }));
		}
		if (layer == -1)
			result->schema.SetTopLayer(fields);
		else
		{
			result->schema.AddLayer(fields);
			result->schema.BindLayer(layer, { "$children" });
		}
		++layer;
	}
	result->schema.VerifyStructure();
	Validate(doc["data"], result->schema, -1);
	json::ImportOptions options;
	options.allow_string_to_number = false;
	result->tree = json::ImportJson(doc["data"], result->schema, options);
	return result;
}

void WrapNativeJson(rapidjson::Document& doc, const DataSource& source)
{
	auto& a = doc.GetAllocator();
	Special(doc, a);
	rapidjson::Value data;
	data.Swap(doc);
	doc.SetObject();
	doc.AddMember("$ive", "tree/1", a);
	rapidjson::Value layers(rapidjson::kArrayType);
	for (LayerType layer = -1; layer <= source.schema.MaxLayer(); ++layer)
	{
		rapidjson::Value fields(rapidjson::kArrayType);
		for (const auto& [name, type] : source.schema.GetLayerSpec(layer).fields)
		{
			rapidjson::Value field(rapidjson::kObjectType);
			field.AddMember("name", rapidjson::Value(name.c_str(), rapidjson::SizeType(name.size()), a), a);
			field.AddMember("type", rapidjson::Value(TypeName(type), a), a);
			fields.PushBack(field, a);
		}
		layers.PushBack(fields, a);
	}
	doc.AddMember("layers", layers, a);
	doc.AddMember("data", data, a);
}
} // namespace adapt::ive
