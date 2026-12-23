#include <IVE/Core/ExpressionCatalog.h>
#include <OpenADAPT/Parser.h>
#include <QJsonArray>

namespace adapt::ive
{
namespace
{
struct Entry
{
	const char* category;
	const char* name;
	int arity;
};

// C++で呼べる関数がすべて文字列式にもあるとは限らない。Parseが使う登録表の綴りをそのまま使う。
// 表ごとにXの引数が異なる。展開後は必ず解除し、他の翻訳単位にこの対応関係を持ち込まない。
// clang-format off
constexpr Entry entries[] = {
#define X(ID, NAME) { "regular", #NAME, 1 },
	PARSER_REGULAR_FUNCS_1ARG
#undef X
#define X(ID, NAME) { "regular", #NAME, 2 },
	PARSER_REGULAR_FUNCS_2ARG
#undef X
#define X(ID, NAME) { "regular", #NAME, 3 },
	PARSER_REGULAR_FUNCS_3ARG
#undef X
#define X(ID, NAME) { "layer", #NAME, 1 },
	PARSER_LAYER_FUNCS
#undef X
#define X(ID, NAME) { "layer", #NAME, 2 },
	PARSER_LAYER_FUNCS_IF
#undef X
#define X(ID, NAME) { "field", #NAME, 1 },
	PARSER_FIELD_METHODS_1ARG
#undef X
#define X(ID, NAME) { "field", #NAME, 2 },
	PARSER_FIELD_METHODS_2ARG
#undef X
#define X(ID, NAME) { "field", #NAME, 3 },
	PARSER_FIELD_METHODS_3ARG
#undef X
#define X(ID, NAME, TARGET, ARG) { "container", #NAME, 0 },
	PARSER_CONTAINER_METHODS_0ARG_RED
#undef X
#define X(ID, NAME, TARGET, ARG) { "container", #NAME, 1 },
	PARSER_CONTAINER_METHODS_1ARG_RED
#undef X
#define X(ID, NAME) { "container", #NAME, 1 },
	PARSER_CONTAINER_METHODS_1ARG
#undef X
#define X(ID, NAME) { "container", #NAME, 2 },
	PARSER_CONTAINER_METHODS_2ARG
#undef X
#define X(ID, NAME) { "operator", #NAME, 1 },
	PARSER_UNARY_OPS
#undef X
#define X(ID, NAME, PRECEDENCE) { "operator", #NAME, 2 },
	PARSER_BINARY_OPS
#undef X
	// 登録表を通らず、パーサーが引数や参照範囲を個別に検査する構文。
	{ "field", "outer", 1 }, { "field", "o", 1 },
	{ "join", "tryjoin", 1 }, { "join", "jbpos", 1 }
};
// clang-format on
} // namespace

QJsonObject ExpressionCatalog()
{
	// 同じ名前を持つ複数の呼び方を一つにまとめる。メソッドの引数に対象フィールドは含めない。
	QJsonObject result;
	for (const auto& entry : entries)
	{
		auto group = result.value(entry.category).toObject();
		auto item = group.value(entry.name).toObject();
		auto arities = item.value("arities").toArray();
		if (!arities.contains(entry.arity))
			arities.append(entry.arity);
		item["arities"] = arities;
		group[entry.name] = item;
		result[entry.category] = group;
	}

	// 説明の有無と構文の有無は独立。未解説の関数も一覧に残し、削除済みの関数を復活させない。
	auto explain = [&](const char* category, const char* name, const char* description, const char* example)
	{
		auto group = result.value(category).toObject();
		if (!group.contains(name))
			return;
		auto item = group.value(name).toObject();
		item["description"] = QString::fromUtf8(description);
		item["example"] = example;
		group[name] = item;
		result[category] = group;
	};

	// 例ではvalueを1層の数値列とする。親へ集約する関数と、現在行を判定する関数を区別する。
	explain("layer", "exist", "条件を満たす子が一つでもある親を選ぶ。", "exist(value > 0)");
	explain("layer", "count_if", "条件を満たす子の数を親ごとに返す。", "count_if(value > 0)");
	explain("layer", "countall", "値を取得できた子を数える。値が0でも数える。", "countall(value)");
	explain("layer", "index", "最初に条件を満たす位置を0始まりで返す。該当なしは-1。", "index(value > 0)");
	explain("layer", "lastindex", "最後に条件を満たす位置を0始まりで返す。該当なしは-1。", "lastindex(value > 0)");

	// 値の集約と、第二引数でその対象を絞る条件付き集約。
	explain("layer", "sum", "子の合計値。", "sum(value)");
	explain("layer", "sum_if", "条件を満たす子の合計値。", "sum_if(value, value > 0)");
	explain("layer", "mean", "子の平均値。整数のままでは小数部を保持しない。", "mean(value * 1.0)");
	explain("layer", "mean_if", "条件を満たす子の平均値。", "mean_if(value * 1.0, value > 0)");
	explain("layer", "dev", "子の値の標準偏差。", "dev(value)");
	explain("layer", "dev_if", "条件を満たす子の値の標準偏差。", "dev_if(value, value > 0)");
	explain("layer", "greatest", "子の最大値。", "greatest(value)");
	explain("layer", "greatest_if", "条件を満たす子の最大値。", "greatest_if(value, value > 0)");
	explain("layer", "least", "子の最小値。", "least(value)");
	explain("layer", "least_if", "条件を満たす子の最小値。", "least_if(value, value > 0)");
	explain("layer", "first", "走査順で最初に取得できた値。", "first(value)");
	explain("layer", "first_if", "条件を満たす子から最初に取得できた値。", "first_if(value, value > 0)");
	explain("layer", "last", "走査順で最後に取得できた値。", "last(value)");
	explain("layer", "last_if", "条件を満たす子から最後に取得できた値。", "last_if(value, value > 0)");
	explain("layer", "isfirst_if", "現在行が条件を満たす対象の先頭か判定する。", "isfirst_if(value, value > 0)");
	explain("layer", "islast_if", "現在行が条件を満たす対象の末尾か判定する。", "islast_if(value, value > 0)");
	explain("layer", "isgreatest_if", "現在行が条件を満たす対象の最大値を与える行か判定する。", "isgreatest_if(value, value > 0)");
	explain("layer", "isleast_if", "現在行が条件を満たす対象の最小値を与える行か判定する。", "isleast_if(value, value > 0)");

	// 他言語の関数名や階層関数と混同しやすい呼び方を補足する。
	explain("regular", "if_", "条件が真なら第二引数、偽なら第三引数の値を返す。", "if_(value > 0, value * 2, value / 2)");
	explain("regular", "max", "二つの式の大きい方。兄弟間の最大値にはgreatestを使う。", "max(value, 0)");
	explain("regular", "min", "二つの式の小さい方。兄弟間の最小値にはleastを使う。", "min(value, 0)");
	explain("field", "at", "添字を指定して子の値を参照する。", "value.at(0)");
	explain("field", "outer", "階層関数の外側の行を深さで指定して参照する。", "count_if(value > value.outer(0))");
	explain("field", "o", "outerの短縮形。", "count_if(value > value.o(0))");
	explain("container", "pos", "指定層における現在行の添字。", "pos(1)");
	explain("container", "bpos", "指定層までの階層位置。", "bpos(1)");
	explain("container", "size", "指定層の要素数。引数一つなら直上の親ごとに数える。", "size(1)");
	explain("join", "tryjoin", "指定rankの結合先が見つかるか判定する。", "tryjoin(1)");
	explain("join", "jbpos", "結合したTreeの外部層に対応する各rankの位置。", "jbpos(0)");
	return result;
}
} // namespace adapt::ive
