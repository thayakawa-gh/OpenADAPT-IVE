#ifndef ADAPT_IVE_ACTORPROPERTYCONTROLS_H
#define ADAPT_IVE_ACTORPROPERTYCONTROLS_H

#include <IVE/Core/RenderPipeline.h>
#include <QDoubleSpinBox>

namespace adapt::ive
{
QJsonObject ActorPropertyDefaults(Shape shape);
QDoubleSpinBox* ActorPropertyNumber(QWidget* parent, const QString& key, double value, bool color);
} // namespace adapt::ive
#endif
