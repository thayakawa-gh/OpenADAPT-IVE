#ifndef IVE_WRITER_H
#define IVE_WRITER_H

#include "Reader.h"
#include "WriterABI.h"

namespace adapt::ive::plugin
{
// pathと作業配列は呼出側が再利用する。行やフィールドごとの枝オブジェクトを確保しない。
class Writer
{
	const IVE_WriterHost_v1* m_api;
	void* m_context;
	void Check(int32_t result) const
	{
		if (result)
			throw std::runtime_error(m_api->error(m_context));
	}
	static IVE_Path_v1 Path(std::span<const uint64_t> path)
	{
		return { path.data(), uint32_t(path.size()), 0 };
	}

public:
	Writer(const IVE_WriterHost_v1* api, void* context)
		: m_api(api), m_context(context)
	{
		if (!api || api->version != 1 || api->size < sizeof(IVE_WriterHost_v1))
			throw std::runtime_error("Unsupported IVE writer ABI");
	}
	IVE_Placeholder_v1 Field(std::string_view name) const
	{
		IVE_Placeholder_v1 field{};
		Check(m_api->find_field(m_context, Bytes(name), &field));
		return field;
	}
	IVE_Value_v1 Get(std::span<const uint64_t> path, IVE_Placeholder_v1 field) const
	{
		IVE_Value_v1 value{};
		Check(m_api->get_field(m_context, Path(path), field, &value));
		return value;
	}
	void Children(std::span<const uint64_t> path, std::vector<uint64_t>& indices) const
	{
		uint64_t count = 0;
		Check(m_api->children(m_context, Path(path), nullptr, 0, &count));
		indices.resize(size_t(count));
		if (count)
			Check(m_api->children(m_context, Path(path), indices.data(), count, &count));
	}
	void Write(std::string_view bytes) const
	{
		Check(m_api->write(m_context, Bytes(bytes)));
	}
};

template <class F>
int32_t RunWriter(const IVE_WriterHost_v1* api, void* context, char* error, uint32_t capacity, F&& write) noexcept
{
	auto fail = [&](const char* message)
	{
		if (error && capacity)
		{
			const auto size = std::min<size_t>(strlen(message), capacity - 1);
			memcpy(error, message, size);
			error[size] = 0;
		}
		return int32_t(1);
	};
	try
	{
		Writer writer(api, context);
		write(writer);
		return 0;
	}
	catch (const std::exception& e)
	{
		return fail(e.what());
	}
	catch (...)
	{
		return fail("Unhandled exception inside writer DLL");
	}
}
} // namespace adapt::ive::plugin

#endif
