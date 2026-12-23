#ifndef ADAPT_IVE_EXPRESSIONDEFINITIONSEDITOR_H
#define ADAPT_IVE_EXPRESSIONDEFINITIONSEDITOR_H

#include <IVE/Core/ExpressionDefinitions.h>
#include <QWidget>
class QTableWidget;

namespace adapt::ive
{
// OKで確定したときだけ呼出側の定義を更新する共通ダイアログ。
bool EditExpressionDefinitions(QWidget* parent, ExpressionDefinitions& definitions, const QString& title);

// 定義の保存形式を利用者へ露出せず、式・数値・関数・参照表を同じ操作で編集する。
class ExpressionDefinitionsEditor : public QWidget
{
public:
	explicit ExpressionDefinitionsEditor(QWidget* parent = nullptr, bool scalar_parameters = false);
	void SetDefinitions(const ExpressionDefinitions& definitions);
	ExpressionDefinitions Definitions() const;

private:
	void Append(const QString& name, const ExpressionDefinition& value);
	void EditDetails(int row);
	void UpdateValue(int row);
	QTableWidget* m_table;
	bool m_scalar_parameters;
	std::vector<ExpressionDefinition> m_values;
};
} // namespace adapt::ive

#endif
