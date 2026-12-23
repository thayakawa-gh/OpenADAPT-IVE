#ifndef ADAPT_IVE_CALCULATIONSELECTIONEDITOR_H
#define ADAPT_IVE_CALCULATIONSELECTIONEDITOR_H

#include <IVE/Calculation/CalculationSelection.h>
#include <QWidget>
class QTableWidget;
class QCheckBox;
class QSpinBox;

namespace adapt::ive
{
class CalculationSelectionEditor : public QWidget
{
public:
	explicit CalculationSelectionEditor(QWidget* parent = nullptr);
	CalculationSelectionRule Rule() const;
	void SetRule(const CalculationSelectionRule& rule);
	void UseSelection(const std::vector<CalculationObjectType>& types);

private:
	QTableWidget* m_types;
	QSpinBox* m_anchors;
	QCheckBox *m_any_order, *m_repeated;
};
} // namespace adapt::ive
#endif
