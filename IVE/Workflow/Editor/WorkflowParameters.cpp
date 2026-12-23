#include <IVE/Workflow/Editor/WorkflowParameters.h>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <IVE/Workflow/WorkflowFields.h>
#include <IVE/Workflow/WorkflowLabels.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <QCheckBox>
#include <QListWidget>
#include <QDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QDialogButtonBox>
#include <IVE/Widgets/FileDialogs.h>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>
#include <atomic>
#include <future>

namespace adapt::ive
{
namespace
{
// 直接選択と複合画面のBrowseで、相対パスの基準とファイル選択条件を揃える。
QString ChoosePath(QWidget* parent, bool folder, const QDir& base, const QString& value, const QString& filter)
{
	const auto current = value.isEmpty() ? base.path() : base.absoluteFilePath(value);
	return folder ? OpenDirectoryDialog(parent, "Input folder", current)
				  : OpenFileDialog(parent, "Input file", current, filter);
}

class ParameterForm : public QWidget
{
	WorkflowNode m_node;
	QDir m_base;
	bool m_compact_definitions;
	QHBoxLayout* m_layout;
	QWidget* m_fields = nullptr;
	std::vector<std::function<void()>> m_reads;

	void AddValue(QFormLayout* form, const QString& path, ScalarValue& value, const QString& label = {})
	{
		if (auto boolean = std::get_if<bool>(&value))
		{
			auto edit = new QCheckBox;
			edit->setChecked(*boolean);
			edit->setObjectName(m_node.id + "/" + path);
			form->addRow(label.isEmpty() ? QString(path).replace("/", " / ") : label, edit);
			m_reads.emplace_back([edit, &value]
				{
					value = edit->isChecked();
				});
			return;
		}
		auto edit = new QLineEdit(ScalarText(value));
		edit->setObjectName(m_node.id + "/" + path);
		form->addRow(label.isEmpty() ? QString(path).replace("/", " / ") : label, edit);
		m_reads.emplace_back([this, edit, &value]
			{
				auto parsed = ParseScalarText(edit->text(), value);
				// 再実行は既存の型を保つ。整数パラメータへの小数入力を暗黙に型変更しない。
				if (m_compact_definitions && parsed.index() != value.index())
					throw InvalidArg("Enter an integer parameter value.");
				value = std::move(parsed);
			});
	}

	// 各入力欄は具体的な値を参照する。ラベルを分解して文書を再探索しない。
	template <class T>
	void AddValue(QFormLayout* form, const QString& path, T& value)
	{
		if constexpr (std::is_same_v<T, ExpressionDefinitions>)
		{
			if (m_compact_definitions)
			{
				// 条件比較では既存のパラメータ値だけを変更する。名前や関数・参照表の
				// 構造はWorkflow Editorで定義し、この画面には表編集の操作を持ち込まない。
				for (auto it = value.begin(); it != value.end(); ++it)
					if (auto scalar = std::get_if<ScalarValue>(&it.value()))
						AddValue(form, path + "/" + it.key(), *scalar, it.key());
				return;
			}
			auto editor = new ExpressionDefinitionsEditor;
			editor->setObjectName(m_node.id + "/" + path);
			editor->SetDefinitions(value);
			form->addRow("Expression definitions", editor);
			m_reads.emplace_back([editor, &value]
				{
					value = editor->Definitions();
				});
		}
		else if constexpr (std::is_same_v<T, SettingReference>)
			return;
		else if constexpr (std::is_same_v<T, ScalarParameters>)
		{
			for (auto it = value.begin(); it != value.end(); ++it)
				AddValue(form, path + "/" + it.key(), it.value(), it.key());
		}
		else if constexpr (requires { std::variant_size<T>::value; })
			std::visit([&](auto& item)
				{
					AddValue(form, path, item);
				},
				value);
		else if constexpr (requires { value.keys(); })
		{
			for (auto it = value.begin(); it != value.end(); ++it)
				AddValue(form, path + "/" + it.key(), it.value());
		}
		else if constexpr (!std::is_same_v<T, QString> && !std::is_same_v<T, std::string> && requires { value.begin(); })
		{
			for (qsizetype i = 0; i < qsizetype(value.size()); ++i)
				AddValue(form, path + "/" + QString::number(i), value[i]);
		}
		else if constexpr (std::is_same_v<T, bool>)
		{
			auto edit = new QCheckBox;
			edit->setChecked(value);
			edit->setObjectName(m_node.id + "/" + path);
			form->addRow(QString(path).replace("/", " / "), edit);
			m_reads.emplace_back([edit, &value]
				{
					value = edit->isChecked();
				});
		}
		else
		{
			QString initial;
			if constexpr (std::is_same_v<T, QString>)
				initial = value;
			else if constexpr (std::is_same_v<T, std::string>)
				initial = QString::fromStdString(value);
			else if constexpr (std::is_enum_v<T> || std::is_integral_v<T>)
				initial = QString::number(qint64(value));
			else
				initial = QString::number(value, 'g', 17);
			auto edit = new QLineEdit(initial);
			edit->setObjectName(m_node.id + "/" + path);
			m_reads.emplace_back([edit, &value]
				{
					if constexpr (std::is_same_v<T, QString>)
						value = edit->text();
					else if constexpr (std::is_same_v<T, std::string>)
						value = edit->text().toStdString();
					else
					{
						bool valid = false;
						if constexpr (std::is_enum_v<T> || std::is_integral_v<T>)
						{
							const auto number = edit->text().toLongLong(&valid);
							using IntegerType = typename std::conditional_t<std::is_enum_v<T>, std::underlying_type<T>, std::type_identity<T>>::type;
							if (!valid || !std::in_range<IntegerType>(number))
								throw InvalidArg("Enter an integer parameter value.");
							value = T(number);
						}
						else
						{
							const auto number = edit->text().toDouble(&valid);
							if (!valid || !std::isfinite(number))
								throw InvalidArg("Enter a finite numeric parameter value.");
							value = number;
						}
					}
				});
			const auto type = m_node.Type();
			const auto label = QString(path).replace("/", " / ");
			if (path == "path" && (type == "FilePath" || type == "FolderPath"))
			{
				auto row = new QHBoxLayout;
				row->addWidget(edit);
				auto browse = new QPushButton("Browse…");
				row->addWidget(browse);
				connect(browse, &QPushButton::clicked, this, [this, edit, type]
					{
						const auto filter = type == "FilePath" ? m_node.Get<FilePathSettings>().file_filter : QString{};
						const auto selected = ChoosePath(this, type == "FolderPath", m_base, edit->text(), filter);
						if (!selected.isEmpty())
							edit->setText(selected);
					});
				form->addRow(label, row);
			}
			else
				form->addRow(label, edit);
		}
	}
	void Refresh()
	{
		m_reads.clear();
		delete m_fields;
		m_fields = new QWidget;
		m_layout->addWidget(m_fields, 1, Qt::AlignTop);
		auto form = new QFormLayout(m_fields);
		form->setContentsMargins(0, 0, 0, 0);
		VisitWorkflowParameters(m_node.settings, [&](const QString& name, auto& value)
			{
				AddValue(form, name, value);
			});
		SetWorkflowLabelWidths(form);
	}

public:
	ParameterForm(const WorkflowNode& node, const QDir& base, bool compact_definitions)
		: m_node(node), m_base(base), m_compact_definitions(compact_definitions)
	{
		m_layout = new QHBoxLayout(this);
		m_layout->setContentsMargins(0, 0, 0, 0);
		m_layout->setAlignment(Qt::AlignTop);
		if (const auto filter = std::get_if<FilterSettings>(&m_node.settings); filter && !filter->presets.isEmpty())
		{
			auto choice = new QListWidget;
			choice->setObjectName(node.id + "/preset");
			for (const auto& preset : filter->presets)
				choice->addItem(preset.name);
			const auto selected = choice->findItems(filter->preset, Qt::MatchExactly);
			if (!selected.isEmpty())
				choice->setCurrentItem(selected.first());
			choice->setMaximumWidth(190);
			choice->setFixedHeight(choice->sizeHintForRow(0) * std::clamp(choice->count(), 3, 6) + 2 * choice->frameWidth());
			m_layout->addWidget(choice, 0, Qt::AlignTop);
			connect(choice, &QListWidget::currentRowChanged, this, [this](int index)
				{
					if (index < 0)
						return;
					auto& filter = m_node.Get<FilterSettings>();
					const auto preset = filter.presets[index];
					filter.preset = preset.name;
					filter.expression = preset.expression;
					filter.parameters = preset.parameters;
					Refresh();
				});
		}
		Refresh();
	}
	WorkflowSettings Read()
	{
		for (const auto& read : m_reads)
			read();
		return m_node.settings;
	}
};
} // namespace

bool EditWorkflowParameters(QWidget* parent, WorkflowDocument& document, const QDir& base,
	WorkflowOperation operation, const QSet<QString>& scope)
{
	QStringList exposed;
	const auto fixed_nodes = operation == WorkflowOperation::Rerun ? WorkflowInputNodes(document) : QSet<QString>{};
	for (const auto& node : document.nodes)
		if ((operation == WorkflowOperation::OpenFile ? node.edit_on_open : node.edit_on_rerun) &&
			!fixed_nodes.contains(node.id) && (scope.isEmpty() || scope.contains(node.id)))
			exposed.append(node.id);
	if (exposed.isEmpty())
		return true;
	if (exposed.size() == 1)
	{
		auto& node = document.nodes[exposed.front()];
		const auto type = node.Type();
		if (type == "FilePath" || type == "FolderPath")
		{
			// パスだけなら中間画面を挟まない。キャンセル時には元の文書を保持する。
			const auto filter = type == "FilePath" ? node.Get<FilePathSettings>().file_filter : QString{};
			const auto selected = ChoosePath(parent, type == "FolderPath", base, *WorkflowPath(node.settings), filter);
			if (selected.isEmpty())
				return false;
			*WorkflowPath(node.settings) = selected;
			return true;
		}
	}
	QDialog dialog(parent);
	dialog.setObjectName("workflowParameters");
	dialog.setWindowTitle(operation == WorkflowOperation::OpenFile ? "Open data — parameters" : "Rerun with conditions — parameters");
	auto layout = new QVBoxLayout(&dialog);
	if (operation == WorkflowOperation::Rerun)
	{
		auto explanation = new QLabel("Input data is fixed to the selected run. Settings that affect Readers are excluded.");
		explanation->setWordWrap(true);
		layout->addWidget(explanation);
	}
	auto scroll = new QScrollArea(&dialog);
	scroll->setWidgetResizable(true);
	auto content = new QWidget(scroll);
	auto fields = new QVBoxLayout(content);
	QMap<QString, ParameterForm*> forms;
	for (const auto& id : exposed)
	{
		const auto& node = document.nodes[id];
		auto group = new QGroupBox(id + " — " + node.Type());
		auto group_layout = new QVBoxLayout(group);
		auto form = new ParameterForm(node, base, operation == WorkflowOperation::Rerun);
		group_layout->addWidget(form);
		fields->addWidget(group);
		forms[id] = form;
	}
	fields->addStretch();
	scroll->setWidget(content);
	layout->addWidget(scroll);
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout->addWidget(buttons);
	auto candidate = document;
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			try
			{
				for (auto it = forms.begin(); it != forms.end(); ++it)
					candidate.nodes[it.key()].settings = it.value()->Read();
				ValidateWorkflow(candidate, false);
				dialog.accept();
			}
			catch (const adapt::Exception& error)
			{
				QMessageBox::warning(&dialog, "Invalid parameter", error.what());
			}
			catch (const std::exception& error)
			{
				QMessageBox::warning(&dialog, "Invalid parameter", error.what());
			}
		});
	dialog.resize(650, 520);
	if (dialog.exec() != QDialog::Accepted)
		return false;
	document = std::move(candidate);
	return true;
}

WorkflowResult ExecuteWorkflowInteractive(QWidget* parent, const WorkflowDocument& document, const QDir& base,
	WorkflowCache& cache, const WorkflowSources* fixed_inputs)
{
	std::atomic_bool cancelled = false;
	auto future = std::async(std::launch::async, [&]
		{
			return ExecuteWorkflow(document, base, {}, &cache, [&]
				{
					return cancelled.load();
				},
				fixed_inputs);
		});
	if (future.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready)
	{
		QDialog progress(parent);
		progress.setWindowTitle("Running workflow");
		progress.setWindowModality(Qt::ApplicationModal);
		auto layout = new QVBoxLayout(&progress);
		auto label = new QLabel("Running workflow…");
		layout->addWidget(label);
		auto bar = new QProgressBar;
		bar->setRange(0, 0);
		layout->addWidget(bar);
		auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
		layout->addWidget(buttons);
		QObject::connect(buttons, &QDialogButtonBox::rejected, &progress, [&]
			{
				cancelled = true;
				label->setText("Cancelling workflow…");
				buttons->setEnabled(false);
			});
		QObject::connect(&progress, &QDialog::rejected, &progress, [&]
			{
				cancelled = true;
			});
		QTimer timer;
		QObject::connect(&timer, &QTimer::timeout, &progress, [&]
			{
				if (future.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready)
					progress.accept();
			});
		timer.start(30);
		progress.exec();
	}
	// DLLの処理が戻るまで所有者とキャッシュを保持し、キャンセルした結果は公開しない。
	auto result = future.get();
	if (cancelled)
		throw InvalidArg("Workflow cancelled.");
	return result;
}

std::optional<WorkflowResult> OpenFileWorkflow(QWidget* parent, const FileWorkflow& workflow,
	const QString& path, WorkflowCache& cache, bool draw, bool prompt)
{
	auto document = workflow.document;
	if (!path.isEmpty())
	{
		QStringList paths;
		for (const auto& node : document.nodes)
			if (node.Type() == "FilePath" && node.edit_on_open)
				paths.append(node.id);
		if (paths.isEmpty())
			throw InvalidArg("This workflow has no FilePath exposed to OpenFile.");
		const auto input = paths.size() == 1 ? paths.first() : QInputDialog::getItem(parent, "Open data", "Input for this file", paths, 0, false);
		if (input.isEmpty())
			return std::nullopt;
		document.nodes[input].Get<FilePathSettings>().path = QFileInfo(path).absoluteFilePath();
	}
	if (prompt && !EditWorkflowParameters(parent, document, workflow.base, WorkflowOperation::OpenFile))
		return std::nullopt;
	auto result = ExecuteWorkflowInteractive(parent, document, workflow.base, cache);
	if (document.name.isEmpty())
		result.workflow = std::make_shared<WorkflowDefinition>(WorkflowDefinition{ document, workflow.base, {}, workflow.name });
	if (!draw)
	{
		// 読込のみの実行では、Plotも描画せずGnuplotを起動しない。
		result.drawings.clear();
		result.plots.clear();
	}
	return result;
}
} // namespace adapt::ive
