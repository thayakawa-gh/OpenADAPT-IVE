#ifndef ADAPT_IVE_PROPERTYSPINBOX_H
#define ADAPT_IVE_PROPERTYSPINBOX_H

#include <QDoubleSpinBox>

namespace adapt::ive
{

class PropertySpinBox : public QDoubleSpinBox
{
public:
	using QDoubleSpinBox::QDoubleSpinBox;

protected:
	QString textFromValue(double value) const override
	{
		// 入力精度を維持したまま末尾の0だけ省き、横並びでも値を読み取りやすくする。
		auto text = QDoubleSpinBox::textFromValue(value);
		const auto decimal_point = locale().decimalPoint();
		const auto zero = locale().zeroDigit();
		if (text.contains(decimal_point))
		{
			while (text.endsWith(zero))
				text.chop(zero.size());
			if (text.endsWith(decimal_point))
				text.chop(decimal_point.size());
		}
		return text;
	}
};

} // namespace adapt::ive

#endif
