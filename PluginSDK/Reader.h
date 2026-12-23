#ifndef ADAPT_IVE_PLUGINSDK_READER_H
#define ADAPT_IVE_PLUGINSDK_READER_H

#include "ReaderABI.h"
#include <algorithm>
#include <array>
#include <concepts>
#include <cstring>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace adapt::ive::plugin
{

// DLL側のプロキシ。DTree本体とその記憶領域はすべてIVE側が所有する。
enum class FieldType : uint32_t
{
	I08 = IVE_I08,
	I16 = IVE_I16,
	I32 = IVE_I32,
	I64 = IVE_I64,
	F32 = IVE_F32,
	F64 = IVE_F64,
	Str = IVE_STR
};
using Value = IVE_Value_v1;
using Placeholder = IVE_Placeholder_v1;
inline IVE_String_v1 Bytes(std::string_view text)
{
	return { text.data(), text.size() };
}
// 説明はコンパイル時に確定する文字列リテラルから返す。関数ローカルな一時バッファは使えない。
template <size_t N>
consteval IVE_String_v1 ReaderInfo(const char (&json)[N])
{
	return { json, N - 1 };
}
template <std::integral T>
Value MakeValue(T v)
{
	if constexpr (std::is_unsigned_v<T>)
		if (v > uint64_t(std::numeric_limits<int64_t>::max()))
			throw std::out_of_range("Integer exceeds I64");
	return { IVE_I64, 0, int64_t(v), 0, {} };
}
template <std::floating_point T>
Value MakeValue(T v)
{
	return { IVE_F64, 0, 0, double(v), {} };
}
inline Value MakeValue(std::string_view v)
{
	return { IVE_STR, 0, 0, 0, Bytes(v) };
}
inline Value MakeValue(const std::string& v)
{
	return MakeValue(std::string_view(v));
}
inline Value MakeValue(const char* v)
{
	return MakeValue(std::string_view(v));
}
inline Value MakeValue(Value v)
{
	return v;
}

class DTree;
class FieldRef;
class Branch
{
protected:
	const IVE_Host_v1* m_api;
	void* m_context;
	std::vector<uint64_t> m_path;
	void Check(int32_t code) const
	{
		if (code)
			throw std::runtime_error(m_api->error(m_context));
	}
	IVE_Path_v1 Path() const
	{
		return { m_path.data(), uint32_t(m_path.size()), 0 };
	}
	Branch(const IVE_Host_v1* api, void* context, std::vector<uint64_t> path = {})
		: m_api(api), m_context(context), m_path(std::move(path))
	{
	}
	friend class FieldRef;

public:
	Branch operator[](uint64_t index) const
	{
		auto path = m_path;
		path.push_back(index);
		return Branch(m_api, m_context, std::move(path));
	}
	Branch GetBranch(uint64_t index) const
	{
		return (*this)[index];
	}
	Branch GetBranch(std::initializer_list<uint64_t> path) const
	{
		auto branch = *this;
		for (auto index : path)
			branch = branch[index];
		return branch;
	}
	template <class... I>
	Branch GetBranch(uint64_t index, I... rest) const
	{
		return (*this)[index].GetBranch(rest...);
	}
	Placeholder GetPlaceholder(std::string_view name) const
	{
		Placeholder result{};
		Check(m_api->find_field(m_context, Bytes(name), &result));
		return result;
	}
	FieldRef operator[](Placeholder field) const;
	FieldRef operator[](std::string_view name) const;
	FieldRef GetField(Placeholder field) const;
	void Reserve(uint64_t size) const
	{
		Check(m_api->resize(m_context, Path(), size, 1));
	}
	void Resize(uint64_t size) const
	{
		Check(m_api->resize(m_context, Path(), size, 0));
	}
	uint64_t GetSize() const
	{
		uint64_t n = 0;
		Check(m_api->count(m_context, Path(), &n));
		return n;
	}
	bool IsEmpty() const
	{
		return GetSize() == 0;
	}
	Branch Back() const
	{
		auto n = GetSize();
		if (!n)
			throw std::out_of_range("Empty branch");
		return (*this)[n - 1];
	}
	Branch Front() const
	{
		if (IsEmpty())
			throw std::out_of_range("Empty branch");
		return (*this)[uint64_t(0)];
	}
	template <class... T>
	void Push(const T&... values) const
	{
		std::array<Value, sizeof...(T)> row{ MakeValue(values)... };
		Check(m_api->append(m_context, Path(), row.data(), uint32_t(row.size()), 1));
	}
	// バッチごとに境界を一度だけ越える。各行で名前検索やJSON変換をしない。
	template <size_t N>
	void PushRows(std::span<const std::array<Value, N>> rows) const
	{
		static_assert(sizeof(std::array<Value, N>) == sizeof(Value) * N);
		if (!rows.empty())
			Check(m_api->append(m_context, Path(), rows.front().data(), uint32_t(N), rows.size()));
	}
	template <class... T>
	void SetFields(const T&... values) const
	{
		std::array<Value, sizeof...(T)> row{ MakeValue(values)... };
		Check(m_api->set_fields(m_context, Path(), row.data(), uint32_t(row.size())));
	}
	bool IsCancelled() const
	{
		return m_api->cancelled(m_context) != 0;
	}
	void CheckCancelled() const
	{
		if (IsCancelled())
			throw std::runtime_error("File loading cancelled");
	}
};
class FieldRef
{
	Branch m_branch;
	Placeholder m_field;
	Value Read() const
	{
		Value value{};
		m_branch.Check(m_branch.m_api->get_field(m_branch.m_context, m_branch.Path(), m_field, &value));
		return value;
	}

public:
	FieldRef(Branch branch, Placeholder field)
		: m_branch(std::move(branch)), m_field(field) {}
	void operator=(const FieldRef& field) const
	{
		auto value = field.Read();
		operator=(value);
	}
	template <class T>
	void operator=(const T& value) const
	{
		auto v = MakeValue(value);
		m_branch.Check(m_branch.m_api->set_field(m_branch.m_context, m_branch.Path(), m_field, &v));
	}
	int64_t i64() const
	{
		auto v = Read();
		if (v.type < IVE_I08 || v.type > IVE_I64)
			throw std::runtime_error("Field is not integer");
		return v.integer;
	}
	int8_t i08() const
	{
		return int8_t(i64());
	}
	int16_t i16() const
	{
		return int16_t(i64());
	}
	int32_t i32() const
	{
		return int32_t(i64());
	}
	double f64() const
	{
		auto v = Read();
		if (v.type == IVE_F32 || v.type == IVE_F64)
			return v.real;
		if (v.type >= IVE_I08 && v.type <= IVE_I64)
			return double(v.integer);
		throw std::runtime_error("Field is not numeric");
	}
	float f32() const
	{
		return float(f64());
	}
	std::string str() const
	{
		auto v = Read();
		if (v.type != IVE_STR)
			throw std::runtime_error("Field is not string");
		return std::string(v.string.data, size_t(v.string.size));
	}
};
inline FieldRef Branch::operator[](Placeholder field) const
{
	return FieldRef(*this, field);
}
inline FieldRef Branch::operator[](std::string_view name) const
{
	return (*this)[GetPlaceholder(name)];
}
inline FieldRef Branch::GetField(Placeholder field) const
{
	return (*this)[field];
}

class DTree : public Branch
{
	int32_t m_next_layer = 0;
	void Define(int32_t layer, const std::vector<std::pair<std::string, FieldType>>& fields)
	{
		std::vector<IVE_Field_v1> abi;
		abi.reserve(fields.size());
		for (const auto& [name, type] : fields)
			abi.push_back({ Bytes(name), uint32_t(type), 0 });
		Check(m_api->define_layer(m_context, layer, abi.data(), uint32_t(abi.size())));
	}

public:
	DTree(const IVE_Host_v1* api, void* context)
		: Branch(api, context)
	{
		if (!api || api->version != 1 || api->size < offsetof(IVE_Host_v1, import_json))
			throw std::runtime_error("Unsupported IVE reader ABI");
	}
	void ImportJson(std::string_view bytes)
	{
		if (m_api->size < offsetof(IVE_Host_v1, import_json) + sizeof(m_api->import_json) || !m_api->import_json)
			throw std::runtime_error("This host does not support JSON import");
		Check(m_api->import_json(m_context, Bytes(bytes)));
	}
	void SetTopLayer(const std::vector<std::pair<std::string, FieldType>>& fields)
	{
		Define(-1, fields);
	}
	void AddLayer(const std::vector<std::pair<std::string, FieldType>>& fields)
	{
		Define(m_next_layer, fields);
		++m_next_layer;
	}
	void VerifyStructure()
	{
		Check(m_api->verify(m_context));
	}
	template <class... T>
	void SetTopFields(const T&... values)
	{
		SetFields(values...);
	}
};
// 複数出力でも各Treeの操作方法は同じ。出力名と生成順はdescribe/readで共通にする。
class Outputs : private Branch
{
public:
	Outputs(const IVE_Host_v1* api, void* context)
		: Branch(api, context)
	{
		if (!api || api->version != 1 || api->size < offsetof(IVE_Host_v1, create_output) + sizeof(api->create_output) || !api->create_output)
			throw std::runtime_error("This host does not support multiple reader outputs");
	}

	DTree Add(std::string_view name) const
	{
		void* context = nullptr;
		Check(m_api->create_output(m_context, Bytes(name), &context));
		return DTree(m_api, context);
	}
};

// 単一出力・複数出力のどちらでも例外をDLL内で捕捉し、C ABIへはエラーだけを返す。
template <class Target, class Reader>
int32_t RunReader(const IVE_Host_v1* api, void* context, IVE_String_v1 input, char* error, uint32_t capacity,
	Reader&& read) noexcept
{
	auto fail = [&](const char* message)
	{
		if (error && capacity)
		{
			auto n = std::min<size_t>(strlen(message), capacity - 1);
			memcpy(error, message, n);
			error[n] = 0;
		}
		return int32_t(1);
	};
	try
	{
		Target tree(api, context);
		auto bytes = std::u8string_view(reinterpret_cast<const char8_t*>(input.data), size_t(input.size));
		read(tree, std::filesystem::path(bytes));
		return 0;
	}
	catch (const std::exception& e)
	{
		return fail(e.what());
	}
	catch (...)
	{
		return fail("Unhandled exception inside reader DLL");
	}
}
template <class Reader>
int32_t Run(const IVE_Host_v1* api, void* context, IVE_String_v1 input, char* error, uint32_t capacity,
	Reader&& read) noexcept
{
	return RunReader<DTree>(api, context, input, error, capacity, std::forward<Reader>(read));
}

template <class Reader>
int32_t RunMany(const IVE_Host_v1* api, void* context, IVE_String_v1 input, char* error, uint32_t capacity,
	Reader&& read) noexcept
{
	return RunReader<Outputs>(api, context, input, error, capacity, std::forward<Reader>(read));
}
} // namespace adapt::ive::plugin

#endif
