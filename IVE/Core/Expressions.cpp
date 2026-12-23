#include <IVE/Core/RenderPipeline.h>
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace adapt::ive
{

namespace
{
bool Quoted(const QString& input, qsizetype position)
{
	QChar quote;
	bool escape = false;
	for (qsizetype i = 0; i < position; ++i)
	{
		auto c = input[i];
		if (!quote.isNull())
		{
			if (escape)
				escape = false;
			else if (c == '\\')
				escape = true;
			else if (c == quote)
				quote = QChar();
		}
		else if (c == '"' || c == '\'')
			quote = c;
	}
	return !quote.isNull();
}

QString Expand(QString input, const ExpressionDefinitions& variables, QSet<QString> active)
{
	if (active.size() > 64)
		throw InvalidArg("Expression expansion is too deep.");
	// 式の展開は解析前に一度だけ行い、描画の行ループへ文字列処理を持ち込まない。
	static const QRegularExpression calls(R"(@([A-Za-z_][A-Za-z_0-9]*)\s*\()");
	qsizetype offset = 0;
	while (true)
	{
		auto match = calls.match(input, offset);
		if (!match.hasMatch())
			break;
		if (Quoted(input, match.capturedStart()))
		{
			offset = match.capturedEnd();
			continue;
		}
		auto name = match.captured(1);
		const auto token = "@" + name;
		if (active.contains(token))
			throw InvalidArg("Recursive expression function: " + name.toStdString());
		if (!variables.contains(name) || std::holds_alternative<ScalarValue>(variables[name]))
			throw InvalidArg("Undefined expression function / lookup: " + name.toStdString());
		int depth = 1;
		QChar quote;
		bool escape = false;
		qsizetype start = match.capturedEnd(), end = start;
		QStringList args;
		for (; end < input.size(); ++end)
		{
			auto c = input[end];
			if (!quote.isNull())
			{
				if (escape)
					escape = false;
				else if (c == '\\')
					escape = true;
				else if (c == quote)
					quote = QChar();
				continue;
			}
			if (c == '"' || c == '\'')
			{
				quote = c;
				continue;
			}
			if (c == '(')
				++depth;
			if (c == ')' && --depth == 0)
			{
				if (end > start || !args.isEmpty())
					args.append(input.mid(start, end - start).trimmed());
				break;
			}
			if (c == ',' && depth == 1)
			{
				args.append(input.mid(start, end - start).trimmed());
				start = end + 1;
			}
		}
		if (depth != 0)
			throw InvalidArg("Unclosed expression function: " + name.toStdString());
		for (auto& arg : args)
			arg = Expand(arg, variables, active);
		const auto definition = variables[name];
		auto nested = active;
		nested.insert(token);
		QString replacement;
		if (const auto lookup = std::get_if<ExpressionLookup>(&definition))
		{
			if (args.size() != 1)
				throw InvalidArg("Lookup requires one key.");
			std::vector<std::pair<double, QString>> entries;
			for (const auto& [key, value] : lookup->entries)
			{
				if (!std::isfinite(key))
					throw InvalidArg("Lookup keys must be finite numbers.");
				entries.emplace_back(key, ScalarExpression(value));
			}
			std::sort(entries.begin(), entries.end());
			for (size_t i = 1; i < entries.size(); ++i)
				if (entries[i - 1].first == entries[i].first)
					throw InvalidArg("Duplicate lookup key.");
			auto fallback = ScalarExpression(lookup->fallback);
			auto tree = [&](auto&& self, size_t first, size_t last) -> QString
			{
				if (first == last)
					return fallback;
				auto mid = first + (last - first) / 2;
				const auto key = ScalarExpression(entries[mid].first), arg = "(" + args[0] + ")";
				// 現在のParser_DTreeでは3引数関数の第2・第3引数に関数ノードが必要。
				// 定数も関数ノードに包んで渡す。
				// +0 keeps numeric types and uses that supported dispatch path.
				return "if_(" + arg + "==" + key + ",((" + entries[mid].second + ")+0),if_(" + arg + "<" + key + ",((" +
					self(self, first, mid) + ")+0),((" + self(self, mid + 1, last) + ")+0)))";
			};
			replacement = Expand(tree(tree, 0, entries.size()), variables, nested);
		}
		else
		{
			const auto& function = std::get<ExpressionFunction>(definition);
			const auto& params = function.parameters;
			if (params.size() != args.size())
				throw InvalidArg("Wrong argument count for " + name.toStdString());
			auto local = variables;
			for (qsizetype i = 0; i < params.size(); ++i)
				local[params[i]] = ScalarValue(args[i]);
			replacement = Expand(ScalarExpression(function.expression), local, nested);
		}
		replacement = "(" + replacement + ")";
		input.replace(match.capturedStart(), end - match.capturedStart() + 1, replacement);
		offset = match.capturedStart() + replacement.size();
		if (input.size() > 1048576)
			throw InvalidArg("Expanded expression is too large.");
	}
	static const QRegularExpression names(R"(\$\{([A-Za-z_][A-Za-z_0-9]*)\})");
	offset = 0;
	while (true)
	{
		auto match = names.match(input, offset);
		if (!match.hasMatch())
			break;
		if (Quoted(input, match.capturedStart()))
		{
			offset = match.capturedEnd();
			continue;
		}
		auto name = match.captured(1);
		if (!variables.contains(name))
			throw InvalidArg("Undefined variable: " + name.toStdString());
		if (active.contains(name))
			throw InvalidArg("Cyclic variable: " + name.toStdString());
		auto nested = active;
		nested.insert(name);
		const auto definition = variables[name];
		const auto scalar = std::get_if<ScalarValue>(&definition);
		if (!scalar)
			throw InvalidArg("Expected a scalar variable: " + name.toStdString());
		auto replacement = "(" + Expand(ScalarExpression(*scalar), variables, nested) + ")";
		input.replace(match.capturedStart(), match.capturedLength(), replacement);
		offset = match.capturedStart() + replacement.size();
		if (input.size() > 1048576)
			throw InvalidArg("Expanded expression is too large.");
	}
	return input;
}
} // namespace
std::string ExpandVariables(const std::string& expression, const ExpressionDefinitions& variables)
{
	if (variables.isEmpty() && expression.find('@') == std::string::npos && expression.find("${") == std::string::npos)
		return expression;
	return Expand(QString::fromStdString(expression), variables, {}).toStdString();
}
} // namespace adapt::ive
