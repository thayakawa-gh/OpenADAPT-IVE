#ifndef IVE_READER_ABI_H
#define IVE_READER_ABI_H

// 公開関数と型はIVE_ + PascalCase + _v1とする。関数ポインタ型には処理名の後にFnを付ける。
// コールバックを格納するメンバは他の変数と同様にスネークケースとする。
/* Version 1 C ABI. No STL, exceptions, ownership transfer or DTree objects.
   All input buffers are borrowed for the duration of the call only.
   One context is used by one reader thread; callbacks must not be retained. */
#include <stdint.h>
// C++オブジェクトは渡さず、固定幅の値と借用バッファだけで境界を構成する。
// DLLの公開指定と呼出規約は標準C++で表せないため、このOS境界にだけ限定する。
#ifdef _WIN32
#define IVE_CALL __cdecl
#define IVE_READER_EXPORT __declspec(dllexport)
#else
#define IVE_CALL
#define IVE_READER_EXPORT __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C"
{
#endif
	enum IVE_Type_v1
	{
		IVE_I08 = 1,
		IVE_I16,
		IVE_I32,
		IVE_I64,
		IVE_F32,
		IVE_F64,
		IVE_STR
	};
	typedef struct IVE_String_v1
	{
		const char* data;
		uint64_t size;
	} IVE_String_v1;
	typedef struct IVE_Field_v1
	{
		IVE_String_v1 name;
		uint32_t type;
		uint32_t reserved;
	} IVE_Field_v1;
	typedef struct IVE_Value_v1
	{
		uint32_t type, reserved;
		int64_t integer;
		double real;
		IVE_String_v1 string;
	} IVE_Value_v1;
	/* Empty path addresses the top element (-1). Indices address rows, not pointers. */
	typedef struct IVE_Path_v1
	{
		const uint64_t* indices;
		uint32_t size, reserved;
	} IVE_Path_v1;
	typedef struct IVE_Placeholder_v1
	{
		int32_t layer;
		uint32_t index, type, reserved;
	} IVE_Placeholder_v1;
	typedef struct IVE_Host_v1
	{
		uint32_t version, size;
		int32_t(IVE_CALL* define_layer)(void*, int32_t, const IVE_Field_v1*, uint32_t);
		int32_t(IVE_CALL* verify)(void*);
		int32_t(IVE_CALL* resize)(void*, IVE_Path_v1, uint64_t, uint32_t reserve_only);
		/* Row-major values; field_count values per row. Copies strings immediately. */
		int32_t(IVE_CALL* append)(void*, IVE_Path_v1, const IVE_Value_v1*, uint32_t field_count, uint64_t rows);
		int32_t(IVE_CALL* set_fields)(void*, IVE_Path_v1, const IVE_Value_v1*, uint32_t);
		int32_t(IVE_CALL* find_field)(void*, IVE_String_v1, IVE_Placeholder_v1*);
		int32_t(IVE_CALL* set_field)(void*, IVE_Path_v1, IVE_Placeholder_v1, const IVE_Value_v1*);
		/* Returned string is borrowed until the next host call. */
		int32_t(IVE_CALL* get_field)(void*, IVE_Path_v1, IVE_Placeholder_v1, IVE_Value_v1*);
		int32_t(IVE_CALL* count)(void*, IVE_Path_v1, uint64_t*);
		int32_t(IVE_CALL* cancelled)(void*);
		const char*(IVE_CALL* error)(void*);
		// 末尾の任意拡張。JSONのSchemaとデータの所有権もホスト内で完結させる。
		int32_t(IVE_CALL* import_json)(void*, IVE_String_v1);
		// 名前付き出力用の任意拡張。返すのはホスト所有の不透明コンテキストであり、DTree本体ではない。
		// 子コンテキストにも同じAPIを使う。名前は呼出中にコピーし、重複・空文字を禁止する。
		int32_t(IVE_CALL* create_output)(void*, IVE_String_v1 name, void** output_context);
	} IVE_Host_v1;
	/* Export IVE_Read_v1. Return 0 on success, nonzero on failure. Catch all exceptions
	   inside the DLL. error is a host-owned UTF-8 buffer, terminated by the reader. */
	typedef int32_t(IVE_CALL* IVE_ReadFn_v1)(const IVE_Host_v1*, void*, IVE_String_v1 input, char* error,
		uint32_t error_capacity);
	/* Optional IVE_Describe_v1 export for formats with a fixed schema. */
	typedef int32_t(IVE_CALL* IVE_DescribeFn_v1)(const IVE_Host_v1*, void*, char*, uint32_t);
	// 任意のIVE_GetReaderInfo_v1。DLLが静的に保持するUTF-8のJSONオブジェクトを返す。
	// 終端NULは長さに含めない。呼出側がアンロード前にコピーし、解放は行わない。
	typedef IVE_String_v1(IVE_CALL* IVE_GetReaderInfoFn_v1)(void);
#ifdef __cplusplus
}
#endif
#endif
