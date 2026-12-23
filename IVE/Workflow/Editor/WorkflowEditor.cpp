#include <IVE/Workflow/Editor/ReferenceValuesEditor.h>
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <IVE/Core/ResourcePaths.h>
#include <QUuid>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Workflow/Editor/WorkflowParameters.h>
#include <IVE/Widgets/ParameterHelp.h>
#include <IVE/Workflow/Editor/WorkflowCanvas.h>
#include <QtNodes/internal/NodeGraphicsObject.hpp>
#include <QUndoStack>
#include <QTimer>
#include <QSignalBlocker>
#include <IVE/Core/FileReaders.h>
#include <IVE/Core/Yaml.h>
#include <QComboBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <IVE/Widgets/FileDialogs.h>
#include <QLibrary>
#include <QFormLayout>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QGraphicsView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QApplication>
#include <QToolButton>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QJsonDocument>
#include <QSplitter>
#include <QSignalBlocker>
#include <QFontDatabase>

namespace adapt::ive
{
QPushButton* WorkflowEditor::Button(const QString& text, QBoxLayout* layout, const std::function<void()>& fn)
{
	auto button = new QPushButton(text);
	button->setAutoDefault(false);
	layout->addWidget(button);
	QObject::connect(button, &QPushButton::clicked, button, fn);
	return button;
}

void WorkflowEditor::ShowJoinRanks(QBoxLayout* layout, const WorkflowNode& join)
{
	QStringList ranks;
	const auto& inputs = join.inputs;
	for (qsizetype i = 0; i < inputs.size(); ++i)
		ranks << QString("r%1 = %2").arg(i).arg(inputs[i]);
	layout->addWidget(new QLabel(ranks.join("     ")));
}

WorkflowEditor::WorkflowEditor(QWidget* parent, Publish publish, WorkflowCache* cache)
	: QDialog(parent), m_cache(cache ? *cache : m_owned_cache), m_publish(std::move(publish))
{
	setWindowTitle("Workflow");
	resize(1240, 660);
	auto layout = new QVBoxLayout(this);
	auto toolbar = new QHBoxLayout;
	layout->addLayout(toolbar);
	Button("Open YAML…", toolbar, [this]
		{
			auto path = OpenFileDialog(this, "Open workflow", m_base.path(), "Workflow (*.yaml *.yml)");
			if (!path.isEmpty())
				Guard([&]
					{
						Load(path);
					});
		});
	Button("Save YAML…", toolbar, [this]
		{
			Guard([&]
				{
					Save();
				});
		});
	toolbar->addWidget(new QLabel("Workflow name"));
	m_name = new QLineEdit;
	m_name->setObjectName("workflowName");
	m_name->setPlaceholderText("Use filename when empty");
	toolbar->addWidget(m_name, 1);
	connect(m_name, &QLineEdit::textEdited, this, [this](const QString& name)
		{
			m_document_name = name;
		});
	// 入力を固定した条件比較はWorkflow Viewの実行結果から行い、Editorでは文書全体をRunする。
	// 文書全体の操作、選択ノードの操作、実行を別々の行にまとめる。
	auto node_toolbar = new QHBoxLayout;
	layout->addLayout(node_toolbar);
	auto add_node = new QToolButton(this);
	add_node->setText("Add node");
	add_node->setObjectName("addWorkflowNode");
	add_node->setPopupMode(QToolButton::InstantPopup);
	auto node_menu = new QMenu(add_node);
	for (const auto& type : WorkflowTypes())
		connect(node_menu->addAction(type), &QAction::triggered, this, [this, type]
			{
				AddAt(type, m_view->mapToScene(m_view->viewport()->rect().center()));
			});
	add_node->setMenu(node_menu);
	node_toolbar->addWidget(add_node);
	node_toolbar->addStretch();
	m_edit_node = Button("Node settings…", node_toolbar, [this]
		{
			Guard([&]
				{
					Edit();
				});
		});
	m_edit_node->setToolTip("Edit the selected node's settings");
	m_rename_node = Button("Rename node…", node_toolbar, [this]
		{
			Guard([this]
				{
					Rename();
				});
		});
	m_rename_node->setObjectName("renameWorkflowNode");
	m_delete_node = Button("Delete node", node_toolbar, [this]
		{
			Remove();
		});
	auto clear_nodes = Button("Delete all nodes", node_toolbar, [this]
		{
			if (!m_nodes.isEmpty() && QMessageBox::question(this, "Delete all nodes", "Delete every node in this document?") == QMessageBox::Yes)
			{
				m_nodes.clear();
				Rebuild();
			}
		});
	clear_nodes->setObjectName("clearWorkflowNodes");
	m_schema_timer = new QTimer(this);
	m_schema_timer->setInterval(220);
	m_schema_timer->setSingleShot(true);
	connect(m_schema_timer, &QTimer::timeout, this, &WorkflowEditor::RefreshSchemas);
	m_graph = new WorkflowGraphModel(*this);
	m_canvas = new QtNodes::BasicGraphicsScene(*m_graph, this);
	m_canvas->setNodeGeometry(std::make_unique<WorkflowNodeGeometry>(*m_graph));
	m_canvas->undoStack().setUndoLimit(1);
	m_view = new WorkflowGraphView(m_canvas, *this);
	m_view->setObjectName("workflowCanvas");
	auto split = new QSplitter(Qt::Horizontal);
	layout->addWidget(split, 1);
	split->addWidget(m_view);
	auto inspector = new QWidget;
	auto details = new QVBoxLayout(inspector);
	m_schema_title = new QLabel("Schema");
	m_schema_port = new QComboBox;
	m_schema_port->setObjectName("SchemaPort");
	m_schema_detail = new QPlainTextEdit;
	m_schema_detail->setObjectName("SchemaDetail");
	m_schema_detail->setReadOnly(true);
	m_schema_detail->setLineWrapMode(QPlainTextEdit::NoWrap);
	m_schema_detail->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	m_schema_detail->setPlaceholderText("Select a node to inspect its schema.");
	details->addWidget(m_schema_title);
	details->addWidget(m_schema_port);
	details->addWidget(m_schema_detail, 1);
	split->addWidget(inspector);
	split->setStretchFactor(0, 1);
	split->setSizes({ 900, 320 });
	connect(m_schema_port, &QComboBox::currentIndexChanged, this, [this]
		{
			m_schema_detail->setPlainText(m_schema_error.isEmpty() ? m_schemas.value(m_schema_port->currentData().toString()) : m_schema_error);
		});
	auto actions = new QHBoxLayout;
	layout->addLayout(actions);
	m_title = new QLabel("Drag an output to an input. Right-click the background to add a node.");
	m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	actions->addWidget(m_title, 1);
	Button("Fit view", actions, [this]
		{
			m_view->fitInView(m_canvas->itemsBoundingRect().adjusted(-32, -32, 32, 32), Qt::KeepAspectRatio);
		});
	m_save_output = Button("Save output…", actions, [this]
		{
			Guard([&]
				{
					Run(true);
				});
		});
	m_save_output->setToolTip("Export the data from the selected Save node");
	m_run_workflow = Button("Run workflow", actions, [this]
		{
			Guard([&]
				{
					Run(false);
					accept();
				});
		});
	m_run_workflow->setObjectName("workflowRun");
	m_run_workflow->setToolTip("Run the graph and add a Scene under its input Source. Existing results remain available for comparison.");
	connect(m_canvas, &QGraphicsScene::selectionChanged, this, [this]
		{
			Inspect();
		});
	m_saved = Document();
	Inspect();
}
WorkflowEditor::~WorkflowEditor()
{
	// Sceneの破棄でも選択変更が通知される。Inspectorの子Widgetより先に通知を止める。
	disconnect(m_canvas, nullptr, this, nullptr);
	delete m_view;
	delete m_canvas;
	delete m_graph;
}
QString WorkflowEditor::Selected() const
{
	auto selected = m_canvas->selectedItems();
	if (selected.size() == 1)
		if (auto node = dynamic_cast<QtNodes::NodeGraphicsObject*>(selected.front()))
			return m_graph->Key(node->nodeId());
	return {};
}
void WorkflowEditor::Guard(const std::function<void()>& action)
{
	try
	{
		action();
	}
	catch (const adapt::Exception& e)
	{
		auto modal = QApplication::activeModalWidget();
		QMessageBox::warning(modal ? modal : this, "Workflow", e.what());
	}
	catch (const std::exception& e)
	{
		auto modal = QApplication::activeModalWidget();
		QMessageBox::warning(modal ? modal : this, "Workflow", e.what());
	}
}
WorkflowDocument WorkflowEditor::Document() const
{
	return { m_document_id, m_document_name, m_nodes };
}
WorkflowDocument WorkflowEditor::DraftDocument(const QString& id, const WorkflowNode& replacement) const
{
	// 編集中の一ノードだけを差し替え、検証やプレビューで本体の文書を変更しない。
	auto document = Document();
	document.nodes[id] = replacement;
	return document;
}
bool WorkflowEditor::SetDocument(const WorkflowDocument& document, const QDir& base, bool prompt, const QString& file_name)
{
	if (Document() == document && m_base == base && m_file_name == file_name)
		return true;
	if (prompt && !ConfirmDiscard())
		return false;
	m_nodes = document.nodes;
	m_document_id = document.id;
	m_document_name = document.name;
	m_base = base;
	m_path.clear();
	m_file_name = file_name;
	m_saved = Document();
	m_executed.reset();
	Rebuild();
	return true;
}
bool WorkflowEditor::ConfirmDiscard()
{
	// 保存・実行した時点との比較により、その後に加えた変更だけを警告する。
	const auto document = Document();
	if (document == m_saved || (m_executed && document == m_executed->document && m_base == m_executed->base))
		return true;
	return QMessageBox::warning(this, "Workflow",
			   "Changes have not been saved or run. Discard them?",
			   QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Discard;
}
void WorkflowEditor::done(int result)
{
	if (!ConfirmDiscard())
		return;
	// 閉じた文書は保持しない。実行済みの定義は各Scene、読込済みデータは共通キャッシュが所有する。
	m_nodes.clear();
	m_document_id.clear();
	m_document_name.clear();
	m_base = QDir{};
	m_path.clear();
	m_file_name.clear();
	m_saved = Document();
	m_executed.reset();
	m_schemas.clear();
	m_schema_error.clear();
	Rebuild();
	m_schema_timer->stop();
	m_view->resetTransform();
	QDialog::done(result);
}
void WorkflowEditor::Load(const QString& filename, bool just_saved)
{
	QFile file(filename);
	if (!file.open(QIODevice::ReadOnly))
		throw InvalidArg(file.errorString().toStdString());
	auto doc = ReadWorkflow(file.readAll());
	ValidateWorkflow(doc, false);
	if (!just_saved && !ConfirmDiscard())
		return;
	// 文書の読込では実行結果を公開しない。表示中のSceneとReaderキャッシュは独立して保持する。
	m_nodes = doc.nodes;
	m_document_id = doc.id;
	m_document_name = doc.name;
	m_file_name = QFileInfo(filename).completeBaseName();
	m_path = filename;
	m_base = QFileInfo(filename).absoluteDir();
	Rebuild();
	m_saved = Document();
	m_executed.reset();
	if (!just_saved && !m_nodes.isEmpty())
	{
		m_view->fitInView(m_canvas->itemsBoundingRect().adjusted(-12, -12, 12, 12), Qt::KeepAspectRatio);
		if (m_view->transform().m11() < .75)
		{
			auto first = doc.nodes.firstKey();
			m_view->resetTransform();
			m_view->centerOn(m_canvas->nodeGraphicsObject(m_graph->Id(first)));
		}
	}
}
void WorkflowEditor::Save()
{
	const auto initial = m_path.isEmpty() || IsBundledResource(m_path, ResourceKind::Workflow)
		? QDir(UserResourceDirectory(ResourceKind::Workflow)).filePath(m_path.isEmpty() ? "workflow.yaml" : QFileInfo(m_path).fileName())
		: m_path;
	auto filename = SaveFileDialog(this, "Save workflow", initial, "Workflow (*.yaml)");
	if (filename.isEmpty())
		return;
	if (IsBundledResource(filename, ResourceKind::Workflow))
		throw InvalidArg("Bundled workflows are read-only. Save to the user workflows folder.");
	auto doc = Document();
	// 別ファイルとして保存する文書には別IDを与え、同梱元や既存の設定との衝突を避ける。
	if (m_path.isEmpty() || QFileInfo(filename).absoluteFilePath() != QFileInfo(m_path).absoluteFilePath())
		doc.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	auto base = QFileInfo(filename).absoluteDir();
	for (auto& node : doc.nodes)
	{
		if (auto reader = std::get_if<ReaderSettings>(&node.settings))
			if (QFileInfo(reader->library).fileName() != reader->library && QDir::isRelativePath(reader->library))
				reader->library = base.relativeFilePath(m_base.absoluteFilePath(reader->library));
		if (auto path = WorkflowPath(node.settings); path && !path->isEmpty() && QDir::isRelativePath(*path))
			*path = base.relativeFilePath(m_base.absoluteFilePath(*path));
	}
	QSaveFile out(filename);
	auto bytes = WriteWorkflow(doc);
	if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
		throw InvalidArg(out.errorString().toStdString());
	Load(filename, true);
}
void WorkflowEditor::Rebuild(const QString& selected)
{
	m_name->setText(m_document_name);
	m_canvas->resetDraftConnection();
	m_canvas->undoStack().clear();
	m_graph->Reset();
	for (auto id : m_graph->allNodeIds())
	{
		// プロキシの子まで含む影とデバイス座標キャッシュを避け、拡大率を変えても直接描画する。
		auto item = m_canvas->nodeGraphicsObject(id);
		item->setGraphicsEffect(nullptr);
		item->setCacheMode(QGraphicsItem::NoCache);
	}
	m_schema_timer->start();
	auto bounds = m_canvas->itemsBoundingRect();
	m_canvas->setSceneRect(bounds.adjusted(-1800, -1200, 1800, 1200));
	if (auto item = m_canvas->nodeGraphicsObject(m_graph->Id(selected)))
		item->setSelected(true);
	Inspect();
}
void WorkflowEditor::showEvent(QShowEvent* event)
{
	QDialog::showEvent(event);
	m_schema_timer->start();
}
void WorkflowEditor::RefreshSchemas()
{
	if (!isVisible())
		return;
	auto document = Document();
	m_schemas.clear();
	m_schema_error.clear();
	try
	{
		m_schemas = AnalyzeWorkflow(document, m_base, {}, &m_cache).schemas;
	}
	catch (const adapt::Exception& e)
	{
		m_schema_error = QString::fromUtf8(e.what());
	}
	catch (const std::exception& e)
	{
		m_schema_error = QString::fromUtf8(e.what());
	}
	const auto fixed_nodes = WorkflowInputNodes(document);
	for (auto it = m_nodes.cbegin(); it != m_nodes.cend(); ++it)
	{
		auto form = m_graph->nodeData(m_graph->Id(it.key()), QtNodes::NodeRole::Widget).value<QWidget*>();
		// 接続変更によってReaderへ届くようになったノードも、公開指定を編集できない表示へ更新する。
		if (auto check = form ? form->findChild<QCheckBox*>(it.key() + "/editOnRerun") : nullptr)
		{
			const bool fixed = fixed_nodes.contains(it.key());
			check->setEnabled(!fixed);
			check->setToolTip(fixed ? "This node affects Reader input and is fixed during condition reruns." : "Expose these settings when rerunning conditions on retained input data.");
		}
		auto view = form ? form->findChild<QPlainTextEdit*>("nodeSchema") : nullptr;
		if (!view)
			continue;
		QStringList parts;
		auto append_schema = [&](const WorkflowNode& source, const QString& heading, int port)
		{
			const auto name = source.Type() == "Reader" ? WorkflowOutputName(source, port) : QString{};
			const auto key = source.Type() == "Reader" ? WorkflowOutputKey(source, port) : source.id;
			const auto label = heading + (name.isEmpty() ? QString{} : " · " + name);
			parts << (m_schemas.contains(key) ? label + "\n" + m_schemas.value(key).trimmed() : label);
		};
		const auto& node = it.value();
		for (int port = 0; port < (node.Type() == "Reader" ? WorkflowOutputCount(node) : 1); ++port)
			append_schema(node, "Output · " + WorkflowOutputType(node.Type()), port);
		for (qsizetype index = 0; index < node.inputs.size(); ++index)
		{
			const auto source = m_nodes.value(node.inputs[index]);
			append_schema(source, "Input · " + source.id + " (" + WorkflowOutputType(source.Type()) + ")", WorkflowInputPort(node, index));
		}
		for (const auto& source_id : WorkflowReferenceSources(node))
		{
			const auto source = m_nodes.value(source_id);
			for (int port = 0; port < (source.Type() == "Reader" ? WorkflowOutputCount(source) : 1); ++port)
				append_schema(source, "Setting source · " + source_id, port);
		}
		auto text = parts.isEmpty() ? QString("Connect an input to see its schema.") : parts.join("\n\n");
		if (!m_schema_error.isEmpty())
			text = m_schema_error;
		if (view->toPlainText() != text)
			view->setPlainText(text);
	}
	Inspect();
}
void WorkflowEditor::Inspect()
{
	auto id = Selected();
	// 同じポートの再評価ではスクロール位置とテキスト選択を維持する。
	auto previous = m_schema_port->currentData().toString();
	QSignalBlocker block(m_schema_port);
	m_schema_port->clear();
	auto node = m_nodes.value(id);
	m_delete_node->setEnabled(!id.isEmpty());
	m_rename_node->setEnabled(!id.isEmpty());
	m_edit_node->setEnabled(!id.isEmpty() && node.Type() != "Scene");
	m_save_output->setEnabled(node.Type() == "Save");
	m_run_workflow->setEnabled(!m_nodes.isEmpty());
	auto add_port = [&](const WorkflowNode& source, const QString& heading, int port)
	{
		const auto name = source.Type() == "Reader" ? WorkflowOutputName(source, port) : QString{};
		const auto key = source.Type() == "Reader" ? WorkflowOutputKey(source, port) : source.id;
		m_schema_port->addItem(heading + (name.isEmpty() ? QString{} : " · " + name), key);
	};
	auto output = WorkflowOutputType(node.Type());
	if (!id.isEmpty() && (output == "Tree" || output == "Range" || output == "Joined" || output == "String"))
		for (int port = 0; port < (node.Type() == "Reader" ? WorkflowOutputCount(node) : 1); ++port)
			add_port(node, "Output · " + output, port);
	for (qsizetype index = 0; index < node.inputs.size(); ++index)
	{
		const auto source = m_nodes.value(node.inputs[index]);
		add_port(source, "Input · " + source.id + " (" + WorkflowOutputType(source.Type()) + ")", WorkflowInputPort(node, index));
	}
	for (const auto& key : WorkflowReferenceSources(node))
	{
		const auto source = m_nodes.value(key);
		for (int port = 0; port < (source.Type() == "Reader" ? WorkflowOutputCount(source) : 1); ++port)
			add_port(source, "Setting source · " + key, port);
	}
	auto index = m_schema_port->findData(previous);
	if (index >= 0)
		m_schema_port->setCurrentIndex(index);
	m_schema_port->setEnabled(m_schema_port->count() > 0);
	m_schema_title->setText(id.isEmpty() ? "Schema" : "Schema · " + id);
	auto text = id.isEmpty() || m_schema_error.isEmpty() ? m_schemas.value(m_schema_port->currentData().toString()) : m_schema_error;
	if (text != m_schema_detail->toPlainText())
		m_schema_detail->setPlainText(text);
	m_schema_detail->setPlaceholderText(id.isEmpty() ? "Select a node to inspect its schema." : "No schema is available for this port.");
	m_title->setText(id.isEmpty() ? "Drag an output to an input · Scroll to zoom" : id);
	m_title->setToolTip(m_title->text());
}
void WorkflowEditor::AddAt(const QString& type, QPointF pos)
{
	auto id = UniqueName(type);
	WorkflowNode node;
	node.id = id;
	node.settings = WorkflowDefaults(type);
	node.position = pos;
	m_nodes[id] = std::move(node);
	Rebuild(id);
	m_view->ensureVisible(m_canvas->nodeGraphicsObject(m_graph->Id(id)));
}
void WorkflowEditor::Remove()
{
	auto id = Selected();
	if (id.isEmpty())
		return;
	EraseNode(id);
	Rebuild();
}
void WorkflowEditor::Rename()
{
	const auto id = Selected();
	if (id.isEmpty())
		return;
	bool accepted = false;
	const auto name = QInputDialog::getText(this, "Rename node", "Node Id", QLineEdit::Normal, id, &accepted).trimmed();
	if (!accepted || name == id)
		return;
	if (name.isEmpty() || m_nodes.contains(name))
		throw InvalidArg("Enter a unique, nonempty node Id.");
	// 表示名でもあるIDを変更するときは、全入力と設定参照を同時に更新する。
	// 検証失敗時には元の文書・選択・接続をそのまま残す。
	auto document = Document();
	auto renamed = document.nodes.take(id);
	renamed.id = name;
	document.nodes.insert(name, std::move(renamed));
	for (auto& node : document.nodes)
	{
		for (auto& input : node.inputs)
			if (input == id)
				input = name;
		for (auto& input : node.reference_inputs)
			if (input == id)
				input = name;
		for (auto& calculation : node.value_calculations)
			if (calculation.source == id)
				calculation.source = name;
	}
	ValidateWorkflow(document, false);
	m_nodes = std::move(document.nodes);
	m_schemas.clear();
	Rebuild(name);
}
void WorkflowEditor::EraseNode(const QString& id)
{
	if (!m_nodes.remove(id))
		return;
	for (auto& node : m_nodes)
	{
		for (qsizetype i = node.inputs.size(); i-- > 0;)
			if (node.inputs[i] == id)
			{
				node.inputs.removeAt(i);
				if (i < node.input_ports.size())
					node.input_ports.removeAt(i);
				if (auto join = std::get_if<JoinSettings>(&node.settings))
					if (std::max<qsizetype>(0, i - 1) < join->rules.size())
						join->rules.removeAt(std::max<qsizetype>(0, i - 1));
			}
		for (auto& calculation : node.value_calculations)
			if (calculation.source == id)
				calculation.source.clear();
		node.reference_inputs.removeAll(id);
	}
}

void WorkflowEditor::RefreshCards(const QString& id)
{
	m_schema_timer->start();
	// 入力欄のシグナルやポートのマウスイベントが戻った後にWidgetを再生成する。
	QTimer::singleShot(0, this, [this, id]
		{
			if (m_nodes.contains(id))
				m_graph->RefreshForm(id);
		});
}
void WorkflowEditor::ScheduleRebuild(const QString& selected)
{
	// 設定ダイアログを閉じた直後も、Qtは呼出元のボタンやプロキシを参照している。
	// クリック処理が戻ってから再構築し、イベント配送中のWidgetを破棄しない。
	QTimer::singleShot(0, this, [this, selected]
		{
			Rebuild(selected);
		});
}
void WorkflowEditor::WireReference(const QString& source, const QString& destination, const QString& previous)
{
	const auto saved = m_nodes.value(destination);
	auto references = WorkflowReferenceSources(saved);
	auto calculations = saved.value_calculations;
	QString replaced = previous;
	if (replaced.isEmpty() && !source.isEmpty())
	{
		// 一本だけ未接続の参照元がある場合は、切断後の接続をその差し替えと扱う。
		QStringList disconnected;
		for (const auto& item : calculations)
		{
			const auto name = item.source;
			if (!name.isEmpty() && !references.contains(name) && !disconnected.contains(name))
				disconnected.append(name);
		}
		if (disconnected.size() == 1)
			replaced = disconnected.first();
	}
	if (!previous.isEmpty())
		references.removeAll(previous);
	if (!source.isEmpty())
	{
		if (!references.contains(source))
			references.append(source);
		for (auto& calculation : calculations)
		{
			if (!replaced.isEmpty() && calculation.source == replaced)
			{
				calculation.source = source;
				calculation.output.clear();
			}
		}
	}
	m_nodes[destination].reference_inputs = references;
	m_nodes[destination].value_calculations = calculations;
	ValidateWiring(destination, saved);
}
void WorkflowEditor::Wire(const QString& src, const QString& dst, int slot, int output)
{
	auto saved = m_nodes.value(dst);
	auto inputs = saved.inputs;
	QList<int> ports;
	for (qsizetype i = 0; i < inputs.size(); ++i)
		ports.append(WorkflowInputPort(saved, i));
	if (slot < 0 || slot > inputs.size())
		return;
	if (src.isEmpty())
	{
		if (slot == inputs.size())
			return;
		inputs.removeAt(slot);
		ports.removeAt(slot);
	}
	else if (slot == inputs.size())
	{
		inputs.append(src);
		ports.append(output);
	}
	else
	{
		inputs[slot] = src;
		ports[slot] = output;
	}
	m_nodes[dst].inputs = inputs;
	// 内部では入力と同数のポート番号を持つ。全て0の場合の省略は保存境界で行う。
	m_nodes[dst].input_ports = ports;
	if (saved.Type() == "Join")
	{
		auto settings = saved.settings;
		auto& rules = std::get<JoinSettings>(settings).rules;
		if (src.isEmpty() && std::max(0, slot - 1) < rules.size())
			rules.removeAt(std::max(0, slot - 1));
		const auto needed = std::max<qsizetype>(0, inputs.size() - 1);
		while (rules.size() < needed)
			rules.append(JoinRule{});
		while (rules.size() > needed)
			rules.removeLast();
		m_nodes[dst].settings = settings;
	}
	ValidateWiring(dst, saved);
	if (saved.Type() == "Join")
		RefreshCards(dst);
}
void WorkflowEditor::ValidateWiring(const QString& destination, const WorkflowNode& saved)
{
	// データ線と設定参照線のどちらも、循環や型不一致なら変更前のノードへ戻す。
	try
	{
		ValidateWorkflow(Document(), false);
	}
	catch (...)
	{
		m_nodes[destination] = saved;
		throw;
	}
	m_schema_timer->start();
}
void WorkflowEditor::RemoveStringOutput(const QString& id, int output)
{
	m_nodes[id].Get<StringFormatSettings>().outputs.removeAt(output);
	// 削除した出力だけを切断し、後ろの出力は番号を詰めても元の接続先を維持する。
	for (auto& node : m_nodes)
	{
		auto inputs = node.inputs;
		QStringList kept;
		QList<int> ports;
		for (qsizetype i = 0; i < inputs.size(); ++i)
		{
			auto port = WorkflowInputPort(node, i);
			if (inputs[i] == id && port == output)
				continue;
			if (inputs[i] == id && port > output)
				--port;
			kept.append(inputs[i]);
			ports.append(port);
		}
		node.inputs = kept;
		node.input_ports = ports;
	}
	ScheduleRebuild(id);
}
bool WorkflowEditor::Edit(const QString& node_id)
{
	auto id = node_id.isEmpty() ? Selected() : node_id;
	if (id.isEmpty())
		return false;
	auto node = m_nodes[id];
	auto type = node.Type();
	if (type == "Scene")
		return false;
	auto& settings = node.settings;
	if (type == "Draw")
		return EditDraw(id, std::get<DrawSettings>(settings));
	if (type == "Reader")
		return EditReader(id, std::get<ReaderSettings>(settings));
	if (type == "StringFormat")
		return EditString(id, std::get<StringFormatSettings>(settings));
	if (type == "Extract")
		return EditExtract(id, std::get<ExtractSettings>(settings));
	if (type == "Filter")
		return EditFilter(std::move(node));
	if (type == "Join")
		return EditJoin(std::move(node));
	if (type == "Plot")
		return EditPlot(std::move(node));
	if (type == "Canvas")
		return EditCanvas(std::move(node));
	// 残りのFilePath、FolderPath、Saveは共通のパス入力を使う。
	if (!WorkflowPath(settings))
		return false;
	QDialog dialog(isVisible() ? this : parentWidget());
	dialog.setWindowTitle(id + " — " + type);
	auto layout = new QVBoxLayout(&dialog);
	auto form = new QFormLayout;
	layout->addLayout(form);
	QLineEdit* file_filter = nullptr;
	auto filename = new QLineEdit(*WorkflowPath(settings));
	filename->setToolTip(ParameterHelp("path"));
	form->addRow(type == "Save" ? "Output file" : type == "FilePath" ? "File"
																	 : "Folder",
		filename);
	if (type == "FilePath")
	{
		file_filter = new QLineEdit(std::get<FilePathSettings>(settings).file_filter);
		form->addRow("File dialog filter", file_filter);
	}
	Button("Browse…", layout, [&]
		{
			auto path = type == "FilePath" ? OpenFileDialog(&dialog, "Input file", m_base.path(), file_filter->text())
				: type == "Save"		   ? SaveFileDialog(&dialog, "Output file", m_base.absoluteFilePath(filename->text()), "JSON (*.json)")
										   : OpenDirectoryDialog(&dialog, "Input folder", m_base.path());
			if (!path.isEmpty())
				filename->setText(m_base.relativeFilePath(path));
		});
	return ConfirmSettings(dialog, node, [&]
		{
			*WorkflowPath(node.settings) = filename->text();
			if (file_filter)
				node.Get<FilePathSettings>().file_filter = file_filter->text();
		});
}

bool WorkflowEditor::ConfirmSettings(QDialog& dialog, WorkflowNode& node, const std::function<void()>& read,
	ReferenceValuesEditor* references)
{
	// 検証が失敗しても編集中の入力を保つ。元の文書にはOKで確定した値だけを反映する。
	const auto id = node.id;
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
		{
			Guard([&]
				{
					read();
					if (references)
						references->Apply(node);
					ValidateWorkflow(DraftDocument(id, node), false);
					m_nodes[id] = node;
					if (references)
						ScheduleRebuild(id);
					else
						RefreshCards(id);
					dialog.accept();
				});
		});
	dialog.layout()->addWidget(buttons);
	dialog.resize(references ? 760 : 540, references ? 590 : 320);
	return dialog.exec() == QDialog::Accepted;
}

void WorkflowEditor::Run(bool write)
{
	auto id = Selected();
	if (write && id.isEmpty())
		throw InvalidArg("Select a node first.");
	if (write && m_nodes[id].Type() != "Save")
		throw InvalidArg("Select a Save node.");
	auto result = ExecuteWorkflow(Document(), m_base, write ? id : QString{}, &m_cache);
	if (write)
	{
		auto it = result.exports.cbegin();
		auto path = SaveFileDialog(this, "Write extracted data", it.key(), "JSON (*.json)");
		if (!path.isEmpty())
			it.value()->Save(path);
	}
	else
	{
		if (result.workflow->document.name.isEmpty() && !m_file_name.isEmpty())
			result.workflow = std::make_shared<WorkflowDefinition>(WorkflowDefinition{ result.workflow->document, m_base, {}, m_file_name });
		m_publish(result);
		m_executed = result.workflow;
		auto message = QString("Run complete · %1 drawings").arg(result.drawings.size());
		if (!result.plots.empty())
			message += QString(" · %1 plots").arg(result.plots.size());
		m_title->setText(message);
	}
}
} // namespace adapt::ive
