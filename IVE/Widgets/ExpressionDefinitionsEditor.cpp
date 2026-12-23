#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <OpenADAPT/Utility/Exception.h>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace adapt::ive
{
namespace
{
int Kind(const ExpressionDefinition& value)
{
	if (const auto scalar = std::get_if<ScalarValue>(&value))
		return int(scalar->index());
	return std::holds_alternative<ExpressionFunction>(value) ? 4 : 5;
}
ScalarValue ReadScalar(const QString& text, int kind)
{
	if (kind == 0)
		return text;
	if (kind == 3)
		return ParseScalarText(text, false);
	bool valid = false;
	if (kind == 1)
	{
		const auto value = text.toLongLong(&valid);
		if (!valid)
			throw InvalidArg("Enter an integer value.");
		return value;
	}
	const auto value = text.toDouble(&valid);
	if (!valid || !std::isfinite(value))
		throw InvalidArg("Enter a finite real value.");
	return value;
}

void RowButtons(QVBoxLayout* layout, QTableWidget* table)
{
	auto row = new QHBoxLayout;
	layout->addLayout(row);
	auto add = new QPushButton("Add row"), remove = new QPushButton("Remove row");
	row->addWidget(add);
	row->addWidget(remove);
	row->addStretch();
	QObject::connect(add, &QPushButton::clicked, table, [table]
		{
			const int index = table->rowCount();
			table->insertRow(index);
			for (int column = 0; column < table->columnCount(); ++column)
				table->setItem(index, column, new QTableWidgetItem);
		});
	QObject::connect(remove, &QPushButton::clicked, table, [table]
		{
			table->removeRow(table->currentRow());
		});
}
} // namespace

bool EditExpressionDefinitions(QWidget* parent, ExpressionDefinitions& definitions, const QString& title)
{
	QDialog dialog(parent);
	dialog.setObjectName("expressionDefinitionsDialog");
	dialog.setWindowTitle(title);
	QVBoxLayout layout(&dialog);
	ExpressionDefinitionsEditor editor;
	editor.SetDefinitions(definitions);
	layout.addWidget(&editor);
	QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout.addWidget(&buttons);
	QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			try
			{
				definitions = editor.Definitions();
				dialog.accept();
			}
			catch (const adapt::Exception& error)
			{
				QMessageBox::warning(&dialog, "Expression definitions", error.what());
			}
			catch (const std::exception& error)
			{
				QMessageBox::warning(&dialog, "Expression definitions", error.what());
			}
		});
	dialog.resize(600, 350);
	return dialog.exec() == QDialog::Accepted;
}

ExpressionDefinitionsEditor::ExpressionDefinitionsEditor(QWidget* parent, bool scalar_parameters)
	: QWidget(parent), m_scalar_parameters(scalar_parameters)
{
	auto layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	auto help = new QLabel("In Name, enter only an identifier, e.g. gain (letters, digits and underscores; no leading digit).\nIn expressions, refer to that definition as ${gain}, or @name(arguments) for functions and lookup tables. Do not put ${...} or @ in Name. No YAML or JSON quoting is needed.");
	help->setWordWrap(true);
	if (m_scalar_parameters)
		help->setText("Enter a parameter name and choose its value type. Use {name} in output templates; inputN is reserved for connected inputs.");
	layout->addWidget(help);
	m_table = new QTableWidget(0, 3, this);
	m_table->setObjectName("definitionsTable");
	m_table->setHorizontalHeaderLabels({ "Name", "Kind", "Value / expression" });
	if (m_scalar_parameters)
		m_table->setHorizontalHeaderLabels({ "Name", "Type", "Value" });
	m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
	m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_table->setSelectionMode(QAbstractItemView::SingleSelection);
	layout->addWidget(m_table);
	auto buttons = new QHBoxLayout;
	layout->addLayout(buttons);
	auto add = new QPushButton("Add definition"), remove = new QPushButton("Remove definition"), edit = new QPushButton("Edit function / table…");
	for (auto button : { add, remove, edit })
	{
		button->setAutoDefault(false);
		buttons->addWidget(button);
	}
	buttons->addStretch();
	if (m_scalar_parameters)
	{
		add->setText("Add parameter");
		remove->setText("Remove parameter");
		edit->hide();
	}
	connect(add, &QPushButton::clicked, this, [this]
		{
			Append({}, ScalarValue(QString("0")));
			m_table->setCurrentCell(m_table->rowCount() - 1, 0);
			m_table->editItem(m_table->item(m_table->rowCount() - 1, 0));
		});
	connect(remove, &QPushButton::clicked, this, [this]
		{
			const int row = m_table->currentRow();
			if (row < 0)
				return;
			m_values.erase(m_values.begin() + row);
			m_table->removeRow(row);
		});
	connect(edit, &QPushButton::clicked, this, [this]
		{
			EditDetails(m_table->currentRow());
		});
	connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int column)
		{
			if (column == 2 && Kind(m_values[row]) >= 4)
				EditDetails(row);
		});
}

void ExpressionDefinitionsEditor::Append(const QString& name, const ExpressionDefinition& value)
{
	const int row = m_table->rowCount();
	m_values.push_back(value);
	m_table->insertRow(row);
	auto key = new QTableWidgetItem(name);
	m_table->setItem(row, 0, key);
	m_table->setItem(row, 2, new QTableWidgetItem);
	auto kind = new QComboBox;
	if (m_scalar_parameters)
		kind->addItems({ "String", "Integer", "Real", "Boolean" });
	else
		kind->addItems({ "Expression", "Integer", "Real", "Boolean", "Function", "Lookup table" });
	kind->setCurrentIndex(Kind(value));
	m_table->setCellWidget(row, 1, kind);
	UpdateValue(row);
	connect(kind, &QComboBox::currentIndexChanged, this, [this, key](int type)
		{
			const int row = key->row();
			// 種類変更は明示的な操作。複雑な定義を文字列やJSONへ変換して隠し持たない。
			if (type == 4)
				m_values[row] = ExpressionFunction{ {}, QString("0") };
			else if (type == 5)
				m_values[row] = ExpressionLookup{ {}, QString("0") };
			else
				m_values[row] = type == 0 ? ScalarValue(m_table->item(row, 2)->text())
					: type == 1			  ? ScalarValue(qint64(0))
					: type == 2			  ? ScalarValue(0.)
										  : ScalarValue(false);
			UpdateValue(row);
		});
}

void ExpressionDefinitionsEditor::UpdateValue(int row)
{
	auto item = m_table->item(row, 2);
	const auto& value = m_values[row];
	item->setFlags(Kind(value) < 4 ? item->flags() | Qt::ItemIsEditable : item->flags() & ~Qt::ItemIsEditable);
	if (auto scalar = std::get_if<ScalarValue>(&value))
		item->setText(ScalarText(*scalar));
	else if (auto function = std::get_if<ExpressionFunction>(&value))
		item->setText("(" + function->parameters.join(", ") + ") → " + ScalarText(function->expression));
	else
		item->setText(QString("%1 entries; default: %2").arg(std::get<ExpressionLookup>(value).entries.size()).arg(ScalarText(std::get<ExpressionLookup>(value).fallback)));
}

void ExpressionDefinitionsEditor::SetDefinitions(const ExpressionDefinitions& definitions)
{
	m_table->setRowCount(0);
	m_values.clear();
	for (auto it = definitions.begin(); it != definitions.end(); ++it)
		Append(it.key(), it.value());
}

ExpressionDefinitions ExpressionDefinitionsEditor::Definitions() const
{
	ExpressionDefinitions definitions;
	static const QRegularExpression identifier("^[A-Za-z_][A-Za-z_0-9]*$");
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		const auto name = m_table->item(row, 0)->text().trimmed();
		if (!identifier.match(name).hasMatch())
		{
			// 間違えたセルへ戻す。参照記法を名前として保存したり、黙って除去したりしない。
			m_table->setCurrentCell(row, 0);
			m_table->setFocus();
			throw InvalidArg(QString("Definition row %1: '%2' is not a valid name. Enter only a name such as gain, without ${...} or @. Use letters, digits and underscores; do not start with a digit.").arg(row + 1).arg(name).toStdString());
		}
		if (definitions.contains(name))
		{
			m_table->setCurrentCell(row, 0);
			m_table->setFocus();
			throw InvalidArg(QString("Definition row %1: duplicate name '%2'.").arg(row + 1).arg(name).toStdString());
		}
		const auto kind = static_cast<QComboBox*>(m_table->cellWidget(row, 1))->currentIndex();
		definitions[name] = kind < 4 ? ExpressionDefinition(ReadScalar(m_table->item(row, 2)->text(), kind)) : m_values[row];
	}
	return definitions;
}

void ExpressionDefinitionsEditor::EditDetails(int row)
{
	if (row < 0 || Kind(m_values[row]) < 4)
		return;
	const bool function = std::holds_alternative<ExpressionFunction>(m_values[row]);
	QDialog dialog(this);
	dialog.setObjectName("definitionDetails");
	dialog.setWindowTitle(m_table->item(row, 0)->text() + (function ? " — Function" : " — Lookup table"));
	QVBoxLayout layout(&dialog);
	QTableWidget entries(0, function ? 1 : 2);
	entries.setObjectName("definitionEntries");
	entries.setHorizontalHeaderLabels(function ? QStringList{ "Argument name" } : QStringList{ "Key (number)", "Value / expression" });
	entries.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
	layout.addWidget(&entries);
	RowButtons(&layout, &entries);
	QFormLayout form;
	layout.addLayout(&form);
	QLineEdit expression;
	expression.setObjectName("definitionExpression");
	form.addRow(function ? "Expression" : "Default value / expression", &expression);
	if (function)
	{
		const auto& value = std::get<ExpressionFunction>(m_values[row]);
		entries.setRowCount(value.parameters.size());
		for (int i = 0; i < value.parameters.size(); ++i)
			entries.setItem(i, 0, new QTableWidgetItem(value.parameters[i]));
		expression.setText(ScalarText(value.expression));
	}
	else
	{
		const auto& value = std::get<ExpressionLookup>(m_values[row]);
		entries.setRowCount(int(value.entries.size()));
		for (int i = 0; i < entries.rowCount(); ++i)
		{
			entries.setItem(i, 0, new QTableWidgetItem(QString::number(value.entries[i].first, 'g', 17)));
			entries.setItem(i, 1, new QTableWidgetItem(ScalarText(value.entries[i].second)));
		}
		expression.setText(ScalarText(value.fallback));
	}
	QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout.addWidget(&buttons);
	connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			try
			{
				if (function)
				{
					ExpressionFunction value;
					const auto& previous = std::get<ExpressionFunction>(m_values[row]);
					// 詳細画面を開いて閉じただけで、既存の数値定義を文字列式へ変えない。
					value.expression = ScalarText(previous.expression) == expression.text() ? previous.expression : ScalarValue(expression.text());
					static const QRegularExpression identifier("^[A-Za-z_][A-Za-z_0-9]*$");
					for (int i = 0; i < entries.rowCount(); ++i)
					{
						const auto name = entries.item(i, 0)->text().trimmed();
						if (!identifier.match(name).hasMatch() || value.parameters.contains(name))
							throw InvalidArg("Arguments must have unique identifier names.");
						value.parameters.append(name);
					}
					m_values[row] = value;
				}
				else
				{
					ExpressionLookup value;
					const auto& previous = std::get<ExpressionLookup>(m_values[row]);
					value.fallback = ScalarText(previous.fallback) == expression.text() ? previous.fallback : ScalarValue(expression.text());
					for (int i = 0; i < entries.rowCount(); ++i)
					{
						bool valid = false;
						const auto key = entries.item(i, 0)->text().toDouble(&valid);
						if (!valid || !std::isfinite(key) || std::ranges::any_of(value.entries, [&](const auto& entry)
																 {
																	 return entry.first == key;
																 }))
							throw InvalidArg("Lookup keys must be unique finite numbers.");
						const auto text = entries.item(i, 1)->text();
						const auto old = std::ranges::find_if(previous.entries, [&](const auto& entry)
							{
								return entry.first == key;
							});
						value.entries.emplace_back(key, old != previous.entries.end() && ScalarText(old->second) == text ? old->second : ScalarValue(text));
					}
					m_values[row] = value;
				}
				UpdateValue(row);
				dialog.accept();
			}
			catch (const adapt::Exception& error)
			{
				QMessageBox::warning(&dialog, "Expression definition", error.what());
			}
			catch (const std::exception& error)
			{
				QMessageBox::warning(&dialog, "Expression definition", error.what());
			}
		});
	dialog.resize(520, 360);
	dialog.exec();
}
} // namespace adapt::ive
