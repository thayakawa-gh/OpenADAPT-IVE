#include <IVE/Workflow/Workflow.h>
#include <QRegularExpression>
#include <QSet>

namespace adapt::ive
{
int WorkflowOutputCount(const WorkflowNode& node)
{
	if (node.Type() == "Reader")
		return int(node.Get<ReaderSettings>().outputs.size());
	if (node.Type() == "StringFormat")
		return int(node.Get<StringFormatSettings>().outputs.size());
	return !WorkflowOutputType(node.Type()).isEmpty();
}

QString WorkflowOutputName(const WorkflowNode& node, int port)
{
	if (node.Type() == "Reader")
		return node.Get<ReaderSettings>().outputs.value(port);
	if (node.Type() == "StringFormat")
		return node.Get<StringFormatSettings>().outputs.value(port).name;
	return {};
}
QString WorkflowOutputKey(const WorkflowNode& node, int port)
{
	// 先頭出力の既存IDを維持し、追加Treeは人間が識別できるキーで実行結果に保持する。
	// ノードIDとの衝突はValidateWorkflowで検出し、別の出力を上書きしない。
	return port == 0 ? node.id : node.id + " · " + WorkflowOutputName(node, port);
}
int WorkflowOutputIndex(const WorkflowNode& node, const QString& name)
{
	if (name.isEmpty())
		return 0;
	for (int port = 0; port < WorkflowOutputCount(node); ++port)
		if (WorkflowOutputName(node, port) == name)
			return port;
	throw InvalidArg(("Missing output " + name + " on " + node.id).toStdString());
}

int WorkflowInputPort(const WorkflowNode& node, qsizetype input)
{
	return input < node.input_ports.size() ? node.input_ports[input] : 0;
}

QString FormatWorkflowString(const QString& pattern, const ScalarParameters& parameters)
{
	// 単純な置換として評価し、ファイルパスやパラメータをコードとして実行しない。
	// {{ / }} は波括弧そのもの、{event:06} は整数のゼロ埋めを表す。
	QString result;
	for (qsizetype i = 0; i < pattern.size();)
	{
		const auto ch = pattern[i++];
		if (ch != '{' && ch != '}')
		{
			result += ch;
			continue;
		}
		if (i < pattern.size() && pattern[i] == ch)
		{
			result += ch;
			++i;
			continue;
		}
		const auto end = pattern.indexOf('}', i);
		if (ch == '}' || end < 0)
			throw InvalidArg("Unmatched brace in string template.");
		const auto token = pattern.mid(i, end - i);
		const auto parts = token.split(':');
		const auto name = parts.front();
		if (parts.size() > 2 || !parameters.contains(name))
			throw InvalidArg(("Unknown template parameter: " + name).toStdString());
		const auto value = parameters[name];
		auto text = ScalarText(value);
		if (parts.size() == 2)
		{
			static const QRegularExpression padding("^0([1-9][0-9]?)$");
			const auto match = padding.match(parts[1]);
			bool integer = false;
			const auto number = text.toLongLong(&integer);
			if (!match.hasMatch() || !integer)
				throw InvalidArg("Padding requires an integer and a format such as {event:06} (1 to 99 digits).");
			text = QString::number(number);
			const bool negative = text.startsWith('-');
			text = (negative ? "-" : "") + text.mid(negative ? 1 : 0).rightJustified(match.captured(1).toInt() - (negative ? 1 : 0), '0');
		}
		result += text;
		i = end + 1;
	}
	return result;
}
} // namespace adapt::ive
