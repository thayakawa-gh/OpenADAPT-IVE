#ifndef ADAPT_IVE_CORE_NATIVEJSON_H
#define ADAPT_IVE_CORE_NATIVEJSON_H

#include <IVE/Core/DataSource.h>
namespace adapt::ive
{

std::shared_ptr<DataSource> ReadNativeJson(rapidjson::Document&, const QString& name);
void WrapNativeJson(rapidjson::Document&, const DataSource&);
} // namespace adapt::ive

#endif
