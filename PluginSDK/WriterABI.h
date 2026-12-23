#ifndef IVE_WRITER_ABI_H
#define IVE_WRITER_ABI_H

#include "ReaderABI.h"

#ifdef __cplusplus
extern "C"
{
#endif
	// Readerとは独立した任意拡張。データ変更・所有権移譲・ファイルパスの受け渡しを行わない。
	// ホストが選択と出力ファイルを所有し、失敗時は書きかけの内容を破棄する。
	typedef struct IVE_WriterHost_v1
	{
		uint32_t version, size;
		int32_t(IVE_CALL* find_field)(void*, IVE_String_v1, IVE_Placeholder_v1*);
		int32_t(IVE_CALL* get_field)(void*, IVE_Path_v1, IVE_Placeholder_v1, IVE_Value_v1*);
		// 元Treeの添字を返す。capacity=0で必要数を取得し、呼出側の再利用バッファに格納する。
		// 選択枝の祖先・子孫を含む。添字は入力順で重複せず、pathも元Treeの添字を使う。
		int32_t(IVE_CALL* children)(void*, IVE_Path_v1, uint64_t* indices, uint64_t capacity, uint64_t* count);
		int32_t(IVE_CALL* write)(void*, IVE_String_v1);
		const char*(IVE_CALL* error)(void*);
	} IVE_WriterHost_v1;
	typedef struct IVE_WriterInfo_v1
	{
		uint32_t version, size;
		IVE_String_v1 filter, suffix;
	} IVE_WriterInfo_v1;
	// IVE_DescribeWriter_v1(output, info): 0=対応、1=非対応。文字列はDLLの静的領域を借用する。
	typedef int32_t(IVE_CALL* IVE_DescribeWriterFn_v1)(IVE_String_v1 output, IVE_WriterInfo_v1*);
	// IVE_Write_v1: 例外はDLL内で捕捉。文字列とcallbackはこの同期呼出中だけ有効。
	typedef int32_t(IVE_CALL* IVE_WriteFn_v1)(const IVE_WriterHost_v1*, void*, IVE_String_v1 output,
		char* error, uint32_t capacity);
#ifdef __cplusplus
}
#endif

#endif
