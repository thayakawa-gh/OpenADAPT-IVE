#include <QStandardPaths>
#include <IVE/Widgets/ExpressionDefinitionsEditor.h>
#include <QTableWidget>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Editor/WorkflowParameters.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <IVE/Core/FileReaders.h>
#include <IVE/Core/Yaml.h>
#include <IVE/Tests/WorkflowFile.h>
#include <IVE/Widgets/FileDialogs.h>
#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsView>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>

using namespace adapt;
using namespace adapt::ive;

namespace
{
void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}
QJsonObject Node(const WorkflowDocument& document, const QString& id)
{
	for (const auto& value : EncodeWorkflow(document)["nodes"].toArray())
		if (value.toObject()["id"] == id)
			return value.toObject();
	throw InvalidArg("Missing test node.");
}
void Write(const QString& path, const QByteArray& contents)
{
	QFile file(path);
	Check(file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size(), "Write fixture");
}
void CheckPathDialogs(QApplication& app, const QDir& base)
{
	Check(base.mkpath("selected"), "Create folder selection fixture");
	for (const auto& type : { QString("FilePath"), QString("FolderPath") })
		for (const auto operation : { WorkflowOperation::OpenFile, WorkflowOperation::Rerun })
		{
			const bool folder = type == "FolderPath";
			QSettings().setValue("Files/lastDirectory", base.absolutePath());
			const auto key = operation == WorkflowOperation::OpenFile ? "editOnOpen" : "editOnRerun";
			const auto selected = base.filePath(folder ? "selected" : "right.custom");
			QJsonObject path_settings{ { "path", folder ? "." : "left.custom" } };
			if (!folder)
				path_settings["fileFilter"] = "Custom (*.custom)";
			const QJsonObject input{ { "id", "input" }, { "type", type }, { key, true }, { "inputs", QJsonArray{} },
				{ "settings", path_settings } };
			const QJsonObject other{ { "id", "other" }, { "type", "FilePath" }, { key, true }, { "inputs", QJsonArray{} },
				{ "settings", QJsonObject{ { "path", "unchanged.custom" } } } };
			auto document = DecodeWorkflow({ { "version", 1 }, { "nodes", QJsonArray{ input, other } } });
			const auto initial = document;
			bool visited = false;
			// 選択経路外の公開ノードは数えず、その操作で編集するパスだけを対象にする。
			QTimer::singleShot(0, &app, [&]
				{
					auto modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					auto dialog = qobject_cast<QFileDialog*>(modal);
					visited = dialog && dialog->fileMode() == (folder ? QFileDialog::Directory : QFileDialog::ExistingFile) &&
						dialog->directory().absolutePath() == base.absolutePath() &&
						(folder || dialog->nameFilters().contains("Custom (*.custom)"));
					if (modal)
						modal->reject();
				});
			Check(!EditWorkflowParameters(nullptr, document, base, operation, { "input" }) && visited && document == initial,
				"Single path directly opens its file/folder dialog; cancellation preserves all settings");
			bool accepted = false;
			QTimer::singleShot(0, &app, [&]
				{
					if (auto dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget()))
					{
						dialog->selectFile(selected);
						accepted = QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
					}
				});
			Check(EditWorkflowParameters(nullptr, document, base, operation, { "input" }) && accepted,
				"Accept a directly selected file/folder for either operation");
			auto expected = Node(initial, "input");
			auto settings = expected["settings"].toObject();
			settings["path"] = selected;
			expected["settings"] = settings;
			Check(Node(document, "input") == expected && Node(document, "other") == Node(initial, "other"),
				"Direct selection changes only the exposed path");
			// 二つのパスを同時に指定する場合は、従来どおりまとめて編集する。
			QTimer::singleShot(0, &app, [&]
				{
					auto modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
					visited = modal && modal->objectName() == "workflowParameters" &&
						modal->findChild<QLineEdit*>("input/path") && modal->findChild<QLineEdit*>("other/path");
					if (modal)
						modal->reject();
				});
			Check(!EditWorkflowParameters(nullptr, document, base, operation) && visited,
				"Multiple paths retain the combined parameter dialog");
		}
}
} // namespace

int main(int argc, char** argv)
{
	QApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	// OSのネイティブ画面を操作せず、同じQFileDialogの選択・確定経路を検証する。
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	try
	{
		QTemporaryDir directory;
		QCoreApplication::setOrganizationName("OpenADAPT-IVE-tests");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
		const QDir base(directory.path());
		// 拡張子やDLL名から形式を推測できない入力を二つ用意する。
		const auto reader = ResolveFileReader(DiscoverFileReaders(), "IVEFixture");
		// 共有ライブラリの拡張子は保ったまま、Workflowから相対パスで指定する。
		const auto library = "UserInput." + QFileInfo(reader.library).suffix();
		Check(QFile::copy(reader.library, base.filePath(library)), "Copy renamed plugin");
		Write(base.filePath("left.custom"), R"([{"value":1}])");
		Write(base.filePath("right.custom"), R"([{"value":2}])");
		CheckPathDialogs(app, base);
		// 別の操作・別の基準フォルダでも、直前に開いた場所を復元する。
		QTemporaryDir elsewhere;
		QSettings().setValue("Files/lastDirectory", base.absolutePath());
		bool restored_directory = false;
		QTimer::singleShot(0, &app, [&]
			{
				auto dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
				restored_directory = dialog && dialog->directory().absolutePath() == base.absolutePath();
				if (dialog)
					dialog->reject();
			});
		Check(OpenFileDialog(nullptr, "Open workflow", elsewhere.path(), "Workflow (*.yaml)").isEmpty() && restored_directory,
			"File dialogs restore the last directory across operations");
		Check(QSettings().value("Files/lastDirectory").toString() == base.absolutePath() &&
				FileDialogLocation(elsewhere.filePath("output.yaml"), true) == base.filePath("output.yaml"),
			"Cancellation preserves the directory; saving keeps the requested filename");
		auto document = ReadWorkflow(QByteArray(R"(
Version: 1
Id: custom
Name: Custom inputs
Nodes:
  - Id: left_path
    Type: FilePath
    Inputs: []
    EditOnOpen: true
    Settings: {Path: left.custom, FileFilter: 'Custom (*.custom)'}
  - Id: right_path
    Type: FilePath
    Inputs: []
    Settings: {Path: right.custom}
  - Id: left
    Type: Reader
    Inputs: [left_path]
    Settings: {Reader: './%READER%'}
  - Id: right
    Type: Reader
    Inputs: [right_path]
    Settings: {Reader: './%READER%'}
  - Id: options
    Type: StringFormat
    Inputs: []
    EditOnOpen: true
    EditOnRerun: true
    Settings:
      Parameters: {event: 12, label: '0012', enabled: true}
      Outputs: [{Name: text, Format: '{label}_{event:04}'}]
  - Id: filter
    Type: Filter
    Inputs: [left]
    EditOnRerun: true
    Settings: {Expression: 'rows_value >= ${cut}', Parameters: {cut: 0}}
  - Id: values
    Type: Extract
    Inputs: [filter]
    Settings: {Columns: [{Name: value, Expression: rows_value}]}
  - Id: output
    Type: Save
    Inputs: [values]
    Settings: {Path: left-output.json}
)").replace("%READER%", library.toUtf8()));
		Check(ReadWorkflow(WriteWorkflow(document)) == document, "Exposure flags and parameter types survive YAML round trip");
		const auto initial = document;
		// 公開指定がなければ、入力画面を開かず既定値をそのまま使う。
		auto defaults = document;
		for (auto& node : defaults.nodes)
			node.edit_on_open = false;
		const auto saved_defaults = defaults;
		Check(EditWorkflowParameters(nullptr, defaults, base, WorkflowOperation::OpenFile) && defaults == saved_defaults,
			"Unexposed defaults need no parameter dialog");
		bool visited = false;
		QTimer::singleShot(0, &app, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				if (!dialog)
					return;
				visited = dialog->findChild<QLineEdit*>("left_path/path") &&
					!dialog->findChild<QLineEdit*>("right_path/path") && !dialog->findChild<QLineEdit*>("filter/expression");
				dialog->findChild<QLineEdit*>("options/parameters/label")->setText("cancelled");
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel)->click();
			});
		Check(!EditWorkflowParameters(nullptr, document, base, WorkflowOperation::OpenFile) && visited && document == initial,
			"Cancel preserves the complete workflow, including unexposed defaults");
		QTimer::singleShot(0, &app, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				dialog->findChild<QLineEdit*>("options/parameters/event")->setText("23");
				dialog->findChild<QLineEdit*>("options/parameters/label")->setText("0007");
				dialog->findChild<QCheckBox*>("options/parameters/enabled")->setChecked(false);
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		Check(EditWorkflowParameters(nullptr, document, base, WorkflowOperation::OpenFile), "Accept OpenFile parameters");
		const auto parameters = Node(document, "options")["settings"].toObject()["parameters"].toObject();
		Check(parameters["event"].toInt() == 23 && parameters["label"].toString() == "0007" && !parameters["enabled"].toBool(),
			"Numeric, string and Boolean parameter types are preserved");
		Check(Node(document, "right_path") == Node(initial, "right_path"), "Unexposed input keeps its default");
		auto expected_options = Node(initial, "options");
		auto expected_settings = expected_options["settings"].toObject();
		expected_settings["parameters"] = parameters;
		expected_options["settings"] = expected_settings;
		Check(Node(document, "options") == expected_options, "Reading optional settings does not add empty keys");
		// 値だけの入力欄でも、Cancel時はプリセットを含む文書全体を保つ。
		auto& filter_settings = document.nodes["filter"].Get<FilterSettings>();
		filter_settings.preset = "All";
		filter_settings.presets = {
			{ "All", "rows_value >= ${cut}", { { "cut", ScalarValue(qint64(0)) } } },
			{ "Positive", "rows_value >= ${cut}", { { "cut", ScalarValue(qint64(1)) } } }
		};
		const auto before_rerun = document;
		QTimer::singleShot(0, &app, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				auto cut = dialog->findChild<QLineEdit*>("filter/parameters/cut");
				visited = cut && cut->text() == "0" && !dialog->findChild<QTableWidget*>();
				if (cut)
					cut->setText("88");
				auto presets = dialog->findChild<QListWidget*>("filter/preset");
				visited = visited && presets && presets->count() == 2 && presets->currentRow() == 0;
				if (presets)
					presets->setCurrentRow(1);
				cut = dialog->findChild<QLineEdit*>("filter/parameters/cut");
				visited = visited && cut && cut->text() == "1";
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel)->click();
			});
		Check(!EditWorkflowParameters(nullptr, document, base, WorkflowOperation::Rerun) && visited && document == before_rerun,
			"Compact parameter edits preserve the workflow on cancellation");
		QTimer::singleShot(0, &app, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				auto presets = dialog->findChild<QListWidget*>("filter/preset");
				visited = !dialog->findChild<QLineEdit*>("left_path/path") && presets && presets->currentRow() == 0;
				if (presets)
					presets->setCurrentRow(1);
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		Check(EditWorkflowParameters(nullptr, document, base, WorkflowOperation::Rerun) && visited, "Condition rerun has an independent exposure selection");
		Check(document.nodes["filter"].Get<FilterSettings>().preset == "Positive" &&
				std::get<ScalarValue>(document.nodes["filter"].Get<FilterSettings>().parameters["cut"]) == ScalarValue(qint64(1)),
			"Preset list selection restores the condition and its typed parameters");
		// 関数・参照表は構造を変えず、スカラーだけが簡潔な入力欄に現れる。
		auto definitions_document = document;
		auto& definitions = definitions_document.nodes["filter"].Get<FilterSettings>().parameters;
		definitions["enabled"] = ScalarValue(true);
		definitions["scale"] = ScalarValue(1.5);
		definitions["formula"] = ScalarValue(QString("rows_value + 1"));
		definitions["square"] = ExpressionFunction{ { "x" }, QString("${x} * ${x}") };
		definitions["lookup"] = ExpressionLookup{ { { 0., ScalarValue(qint64(1)) } }, QString("0") };
		const auto original_definitions = definitions;
		QTimer::singleShot(0, &app, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				visited = !dialog->findChild<QTableWidget*>() && !dialog->findChild<QLineEdit*>("filter/parameters/square") &&
					!dialog->findChild<QLineEdit*>("filter/parameters/lookup");
				dialog->findChild<QCheckBox*>("filter/parameters/enabled")->setChecked(false);
				dialog->findChild<QLineEdit*>("filter/parameters/scale")->setText("2.5");
				dialog->findChild<QLineEdit*>("filter/parameters/formula")->setText("rows_value + 2");
				const auto review = qEnvironmentVariable("IVE_UI_REVIEW_DIRECTORY");
				if (!review.isEmpty())
					dialog->grab().save(QDir(review).filePath("rerun-parameters.png"));
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		Check(EditWorkflowParameters(nullptr, definitions_document, base, WorkflowOperation::Rerun) && visited,
			"Rerun exposes only scalar definition values");
		const auto edited_definitions = definitions_document.nodes["filter"].Get<FilterSettings>().parameters;
		Check(edited_definitions["square"] == original_definitions["square"] && edited_definitions["lookup"] == original_definitions["lookup"] &&
				std::get<ScalarValue>(edited_definitions["enabled"]) == ScalarValue(false) &&
				std::get<ScalarValue>(edited_definitions["scale"]) == ScalarValue(2.5) &&
				std::get<ScalarValue>(edited_definitions["formula"]) == ScalarValue(QString("rows_value + 2")),
			"Compact edits preserve definition structure and scalar types");
		Write(base.filePath("custom.yaml"), WriteWorkflow(document));
		const auto workflows = FileWorkflows(base);
		Check(workflows.size() == 1, "Discover a workflow without a reader manifest or a designated input node");
		WorkflowResult published;
		WorkflowCache cache;
		WorkflowEditor editor(nullptr, [&](const auto& result)
			{
				published = result;
			},
			&cache);
		// 通常のOpenFileで読み込んだ後、結果からEditorを開く操作を再現する。
		auto open = [&](const FileWorkflow& file)
		{
			auto result = OpenFileWorkflow(nullptr, file, {}, cache, true, false);
			if (!result)
				return false;
			published = std::move(*result);
			const auto& definition = *published.workflow;
			return editor.SetDocument(definition.document, definition.base, false, definition.file_name);
		};
		Check(open(workflows.first()), "Open a multiple-input workflow");
		Check(published.origins["left"].size() == 1 && published.origins["right"].size() == 1 && published.drawings.empty(),
			"Both custom inputs are loaded without an inferred drawing");
		Check(published.strings["options"].first() == "0007_0023", "String parameters reach execution");
		const auto original_left = published.origins["left"]["left"], original_right = published.origins["right"]["right"];
		const auto first_workflow = published.workflow;
		// ノードのWidgetは通常の子Widgetではなく、グラフのProxyWidgetが所有する。
		auto view = editor.findChild<QGraphicsView*>("workflowCanvas");
		auto scene = static_cast<QtNodes::BasicGraphicsScene*>(view->scene());
		auto& model = static_cast<WorkflowGraphModel&>(scene->graphModel());
		auto controls = model.nodeData(model.Id("options"), QtNodes::NodeRole::Widget).value<QWidget*>();
		auto check = controls->findChild<QCheckBox*>("options/editOnOpen");
		Check(check && check->isChecked(), "Node card exposes its OpenFile flag");
		check->setChecked(false);
		Check(!Node(editor.Document(), "options")["editOnOpen"].toBool() && Node(editor.Document(), "options")["editOnRerun"].toBool(),
			"Editor checkboxes independently update the saved node attributes");
		// 入力への公開指定が旧YAMLに残っていても、条件再実行では編集させない。
		controls = model.nodeData(model.Id("left_path"), QtNodes::NodeRole::Widget).value<QWidget*>();
		Check(!controls->findChild<QCheckBox*>("left_path/editOnRerun")->isEnabled(), "Reader input exposure is disabled");
		WorkflowSources fixed_inputs{ { "left", original_left }, { "right", original_right } };
		WorkflowCache rerun_cache;
		auto rerun_document = editor.Document();
		rerun_document.nodes["left_path"].edit_on_rerun = true;
		rerun_document.nodes["left"].edit_on_rerun = true;
		QTimer::singleShot(0, &app, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				visited = !dialog->findChild<QLineEdit*>("left_path/path") && !dialog->findChild<QLineEdit*>("left/reader");
				dialog->findChild<QLineEdit*>("options/parameters/event")->setText("24");
				dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
			});
		Check(EditWorkflowParameters(nullptr, rerun_document, base, WorkflowOperation::Rerun) && visited,
			"Reader inputs are excluded even when their exposure flag is set");
		published = ExecuteWorkflowInteractive(nullptr, rerun_document, base, rerun_cache, &fixed_inputs);
		Check(published.strings["options"].first() == "0007_0024" && published.origins["right"]["right"] == original_right,
			"Processing strings remain editable without reloading fixed inputs");
		// OpenFileでIDが振り直されても、両方の入力実体を共有する。
		Check(open(workflows.first()), "Reopen one workflow document");
		Check(published.origins["left"]["left"] == original_left &&
				published.origins["right"]["right"] == original_right,
			"OpenFile shares all retained inputs");
		// グラフの寿命と入力の寿命を分け、ノード削除・YAML切替後にも共有を保つ。
		Check(model.deleteNode(model.Id("left")), "Delete a shared Reader node");
		QTimer discard;
		QObject::connect(&discard, &QTimer::timeout, &editor, []
			{
				if (auto dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
					dialog->button(QMessageBox::Discard)->click();
			});
		discard.start(10);
		test::OpenWorkflowFile(editor, base.filePath("custom.yaml"));
		discard.stop();
		Check(editor.Document() == workflows.first().document, "Replace the current graph from YAML");
		Check(open(workflows.first()) &&
				published.origins["left"]["left"] == original_left && editor.Document().nodes.size() == document.nodes.size(),
			"Loaded input survives node deletion and document replacement");
		// 公開値の違いだけでは枝を増やさない。非公開の定義を変更した場合は区別する。
		auto changed = workflows.first();
		changed.document.nodes["filter"].Get<FilterSettings>().parameters["cut"] = ScalarValue(qint64(0));
		changed.document.nodes["left_path"].Get<FilePathSettings>().path = base.filePath("right.custom");
		Check(open(changed) && editor.Document().nodes.size() == document.nodes.size(),
			"Exposed Condition rerun values do not create another workflow branch");
		editor.SetDocument(first_workflow->document, first_workflow->base, false);
		bool restored_input = false;
		QTimer::singleShot(0, &app, [&]
			{
				auto dialog = QApplication::activeModalWidget();
				if (dialog)
				{
					restored_input = dialog->findChild<QLineEdit*>("filter/parameters/cut")->text() == "1";
					dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
				}
			});
		rerun_document = editor.Document();
		Check(EditWorkflowParameters(nullptr, rerun_document, base, WorkflowOperation::Rerun, { "filter" }) && restored_input &&
				ExecuteWorkflowInteractive(nullptr, rerun_document, base, rerun_cache, &fixed_inputs).origins["filter"]["left"] == original_left,
			"Applying a filter to an earlier run restores its input file and public parameters");
		Check(open(changed) && editor.Document().nodes.size() == document.nodes.size(),
			"Opening another definition replaces the editor document without merging graphs");
		// 読込元が更新・削除されても、条件比較は初回の実体だけを使う。DLLも再探索しない。
		Write(base.filePath("left.custom"), "changed input");
		Check(QFile::remove(base.filePath("right.custom")), "Remove original input fixture");
		Check(QFile::remove(base.filePath(library)), "Remove reader fixture");
		const auto fixed_result = ExecuteWorkflowInteractive(nullptr, first_workflow->document, base, rerun_cache, &fixed_inputs);
		Check(fixed_result.origins["left"]["left"] == original_left && fixed_result.origins["right"]["right"] == original_right,
			"Input files and DLL changes cannot affect a fixed-input rerun");
		auto missing_input = fixed_inputs;
		missing_input.remove("right");
		bool rejected = false;
		try
		{
			ExecuteWorkflow(first_workflow->document, base, {}, &rerun_cache, {}, &missing_input);
		}
		catch (const adapt::Exception&)
		{
			rejected = true;
		}
		Check(rejected, "Missing retained inputs must fail instead of reading new data");
		std::cout << "Workflow parameter tests passed\n";
		return 0;
	}
	catch (const adapt::Exception& error)
	{
		std::cerr << error.what() << '\n';
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
	}
	return 1;
}
