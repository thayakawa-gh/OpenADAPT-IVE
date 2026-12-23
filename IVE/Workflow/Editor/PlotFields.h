#ifndef ADAPT_IVE_WORKFLOW_PLOTFIELDS_H
#define ADAPT_IVE_WORKFLOW_PLOTFIELDS_H

#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QLineEdit>

namespace adapt::ive
{
// PlotとCanvasは数値の直接入力と参照名の切替、範囲の省略規則を共有する。
class PlotFields
{
public:
	PlotFields(QDialog& dialog, ReferenceValuesEditor& references)
		: m_dialog(dialog), m_references(references)
	{
	}

	QLineEdit* AddText(QFormLayout* page, const QString& label, QString& field, const QString& hint = {})
	{
		auto line = new QLineEdit(field);
		line->setPlaceholderText(hint);
		QObject::connect(line, &QLineEdit::textChanged, &m_dialog, [&field](const QString& value)
			{
				field = value;
			});
		page->addRow(label, line);
		return line;
	}
	// 直接値に戻せるように編集中の数値欄を残し、参照中は選択した名前だけを表示する。
	QComboBox* AddNumber(QMap<QString, QString>& refs, QFormLayout* page, const QString& label, const QString& key, QWidget* field)
	{
		auto row = new QHBoxLayout;
		auto mode = m_references.Selector(field, refs.value(key));
		row->addWidget(mode);
		row->addWidget(field, 1);
		page->addRow(label, row);
		field->setVisible(!refs.contains(key));
		QObject::connect(mode, &QComboBox::currentIndexChanged, &m_dialog, [mode, field, key, &refs]
			{
				const auto name = mode->currentData().toString();
				if (name.isEmpty())
					refs.remove(key);
				else
					refs.insert(key, name);
				field->setVisible(name.isEmpty());
			});
		return mode;
	}
	// 範囲は指数表記や小さい単位も扱えるようにし、空欄と数値の0を区別する。
	static QLineEdit* Limit(const auto& range, bool minimum)
	{
		auto line = new QLineEdit;
		line->setPlaceholderText("Auto (leave both blank)");
		if (range)
			line->setText(QString::number(minimum ? range->first : range->second, 'g', 17));
		return line;
	}
	static auto Range(const QMap<QString, QString>& refs, QLineEdit* minimum, QLineEdit* maximum, const QString& low_key, const QString& high_key, const char* message) -> std::optional<std::pair<double, double>>
	{
		const bool low_ref = refs.contains(low_key);
		const bool high_ref = refs.contains(high_key);
		if (!low_ref && !high_ref && minimum->text().trimmed().isEmpty() && maximum->text().trimmed().isEmpty())
			return std::nullopt;
		bool valid_min = true, valid_max = true;
		const auto low = low_ref ? 0. : minimum->text().toDouble(&valid_min);
		const auto high = high_ref ? 0. : maximum->text().toDouble(&valid_max);
		if (!valid_min || !valid_max)
			throw InvalidArg(message);
		return std::pair{ low, high };
	}

private:
	QDialog& m_dialog;
	ReferenceValuesEditor& m_references;
};
} // namespace adapt::ive
#endif
