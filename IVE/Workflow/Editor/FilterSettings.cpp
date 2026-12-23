#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QVBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSignalBlocker>
#include <QPushButton>
#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <QFormLayout>
#include <QTabWidget>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <IVE/Widgets/ParameterHelp.h>

namespace adapt::ive
{
bool WorkflowEditor::EditFilter(WorkflowNode node)
{
	const auto id = node.id;
	QDialog dialog(isVisible() ? this : parentWidget());
	dialog.setWindowTitle(id + " — " + node.Type());
	auto layout = new QVBoxLayout(&dialog);
	// 直前にもFilterがある場合は、その入力のJoinに付いたrank名を表示する。
	auto upstream = node.inputs.isEmpty() ? WorkflowNode{} : m_nodes.value(node.inputs.first());
	if (upstream.Type() == "Filter" && !upstream.inputs.isEmpty())
		upstream = m_nodes.value(upstream.inputs.first());
	if (upstream.Type() == "Join")
		ShowJoinRanks(layout, upstream);
	auto tabs = new QTabWidget;
	layout->addWidget(tabs);
	auto data = new QWidget;
	auto form = new QFormLayout(data);
	tabs->addTab(data, "Data");
	auto parameters = new ExpressionDefinitionsEditor;
	auto references = new ReferenceValuesEditor(*this, id, parameters);
	auto& filter = node.Get<FilterSettings>();
	auto choices = filter.presets;
	auto presets = new QListWidget;
	presets->setObjectName("workflowFilterPresets");
	presets->setToolTip(ParameterHelp("preset"));
	for (const auto& p : choices)
		presets->addItem(p.name);
	const auto selected = presets->findItems(filter.preset, Qt::MatchExactly);
	if (!selected.isEmpty())
		presets->setCurrentItem(selected.first());
	// 定義表は別タブにあるため、縦方向の余白はプリセット一覧の表示に使う。
	presets->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	form->addRow("Condition preset", presets);
	// 一覧の選択と保存先の名前入力を分け、新しいプリセットも同じ画面で作成する。
	auto preset_name = new QLineEdit(filter.preset);
	preset_name->setObjectName("workflowFilterPresetName");
	form->addRow("Preset name", preset_name);
	auto expression = new QLineEdit(filter.expression);
	expression->setToolTip(ParameterHelp("expression"));
	expression->setObjectName("workflowFilterExpression");
	form->addRow("Expression", expression);
	parameters->setObjectName("filterDefinitions");
	tabs->addTab(references, "Expression definitions");
	parameters->SetDefinitions(filter.parameters);
	connect(presets, &QListWidget::currentRowChanged, &dialog, [&](int i)
		{
			if (i < 0)
				return;
			const auto& p = choices.at(i);
			preset_name->setText(p.name);
			expression->setText(p.expression);
			parameters->SetDefinitions(p.parameters);
		});
	auto preset_actions = new QHBoxLayout;
	form->addRow(preset_actions);
	Button("Store current settings in preset", preset_actions, [&]
		{
			Guard([&]
				{
					auto name = preset_name->text().trimmed();
					if (name.isEmpty())
						throw InvalidArg("Enter a preset name.");
					FilterPreset preset{ name, expression->text(), parameters->Definitions() };
					const auto found = presets->findItems(name, Qt::MatchExactly);
					const int i = found.isEmpty() ? -1 : presets->row(found.first());
					if (i < 0)
					{
						choices.append(preset);
						presets->addItem(name);
					}
					else
						choices[i] = preset;
					presets->setCurrentRow(i < 0 ? choices.size() - 1 : i);
				});
		});
	Button("Rename preset", preset_actions, [&]
		{
			Guard([&]
				{
					const int row = presets->currentRow();
					if (row < 0)
						return;
					const auto name = preset_name->text().trimmed();
					if (name.isEmpty() || (name != choices[row].name && !presets->findItems(name, Qt::MatchExactly).isEmpty()))
						throw InvalidArg("Enter a unique, nonempty preset name.");
					choices[row].name = name;
					presets->item(row)->setText(name);
				});
		});
	Button("Delete preset", preset_actions, [&]
		{
			const int row = presets->currentRow();
			if (row < 0)
				return;
			// 削除時に隣のプリセットを自動適用せず、編集中の式と定義は保つ。
			const QSignalBlocker block(presets);
			choices.removeAt(row);
			delete presets->takeItem(row);
			presets->setCurrentRow(-1);
			preset_name->clear();
		});

	return ConfirmSettings(dialog, node, [&]
		{
			filter.expression = expression->text();
			filter.parameters = parameters->Definitions();
			filter.presets = choices;
			filter.preset = preset_name->text().trimmed();
		},
		references);
}
} // namespace adapt::ive
