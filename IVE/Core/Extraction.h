#ifndef ADAPT_IVE_CORE_EXTRACTION_H
#define ADAPT_IVE_CORE_EXTRACTION_H

#include <IVE/Core/DataSource.h>

namespace adapt::ive
{
// sourceは描画のDataSourceが所有する。自己Joinでも経路を統合せず、rankの役割を残す。
struct ExtractionInput
{
	const DataSource* source;
	std::vector<size_t> ranks;
	QString label;
};
std::vector<ExtractionInput> ExtractionInputs(const DataSource& source);
std::vector<Bpos> ExtractionRows(const DataSource& source, const ExtractionInput& input,
	const std::vector<Bpos>& rows);

struct ExtractionFormat
{
	QString filter;
	QString suffix;
};
// 任意のWriterを持たないReaderは空の形式を返す。未対応の入力を保存するとエラーにする。
ExtractionFormat OriginalExtractionFormat(const DataSource& source);
void SaveOriginalExtraction(const DataSource& source, const QString& path, std::vector<Bpos> rows);
} // namespace adapt::ive

#endif
