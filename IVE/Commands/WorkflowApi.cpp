#include <IVE/Commands/WorkflowApi.h>
#include <IVE/Workflow/WorkflowSerialization.h>
#include <IVE/Application/MainWindow.h>
#include <limits>

namespace adapt::ive
{
namespace
{
WorkflowDocument RequestDocument(const QJsonObject& request)
{
	const auto yaml = request.value("workflow_yaml").toString();
	if (yaml.trimmed().isEmpty())
		throw InvalidArg("Provide a complete workflow in workflow_yaml.");
	auto document = ReadWorkflow(yaml.toUtf8());
	if (document.nodes.isEmpty())
		throw InvalidArg("The workflow has no nodes.");
	return document;
}
} // namespace

QJsonObject WorkflowSpecification()
{
	// 入力型やJoinの上限はビルドした本体から取得する。設定名もEditorのYAML出力に揃える。
	QJsonObject nodes;
	for (const auto& type : WorkflowTypes())
	{
		const auto maximum = WorkflowMaxInputs(type);
		WorkflowNode node;
		node.settings = WorkflowDefaults(type);
		const auto settings = EncodeWorkflowSettings(node.settings);
		nodes[type] = QJsonObject{ { "input_types", QJsonArray::fromStringList(WorkflowInputTypes(type)) },
			{ "reference_input", WorkflowHasReferenceInput(node) }, { "reference_output", WorkflowHasReferenceOutput(node) },
			{ "max_inputs", maximum == std::numeric_limits<int>::max() ? QJsonValue::Null : QJsonValue(maximum) },
			{ "output_type", WorkflowOutputType(type) }, { "initial_settings_yaml", QString::fromUtf8(WriteYaml(settings)) } };
	}
	return nodes;
}

QJsonObject CheckWorkflowRequest(const QJsonObject& request)
{
	// EditorのSchema取得は固定構造を持たないReaderで実ファイルを開く。ここではDLLも入力も開かない。
	const auto document = RequestDocument(request);
	ValidateWorkflow(document, true);
	QStringList readers, drawings;
	const auto plots = WorkflowPlotOutputs(document);
	for (const auto& node : document.nodes)
	{
		if (node.Type() == "Reader")
			readers.append(node.id);
		if (node.Type() == "Draw")
			drawings.append(node.id);
	}
	return { { "valid", true }, { "scope", "structure" }, { "name", document.name }, { "node_count", document.nodes.size() },
		{ "readers", QJsonArray::fromStringList(readers) }, { "drawings", QJsonArray::fromStringList(drawings) },
		{ "plots", QJsonArray::fromStringList(plots) } };
}

QJsonObject RunWorkflowRequest(MainWindow& window, const QJsonObject& request)
{
	// 通常はYAMLファイルのある場所を起点とする。未保存の文書では送信元に同じ基準を指定させる。
	const QDir base(request.value("base_directory").toString());
	if (!base.isAbsolute() || !base.exists())
		throw InvalidArg("Specify an existing absolute base_directory for the workflow.");
	return window.RunWorkflow(RequestDocument(request), base);
}
} // namespace adapt::ive
