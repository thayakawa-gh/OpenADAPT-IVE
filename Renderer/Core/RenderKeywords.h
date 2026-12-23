#ifndef ADAPT_RENDERER_RENDERKEYWORDS_H
#define ADAPT_RENDERER_RENDERKEYWORDS_H

#include <cmath>
#include <format>
#include <string>
#include <tuple>

#include <OpenADAPT/ADAPT.h>
#include <Renderer/ThirdPartyExt/colorm.h>

namespace adapt
{

namespace renderer
{

enum class ColorMode
{
	RGB,
	HSV,
	OKLCH,
};
enum class RotationMode
{
	DIRECTION,
	EULER_XYZ,
	EULER_ZXZ,
	RODRIGUES,
};

// 戻り値は常に、trav(走査位置)を受け取ってTo型の値を直接返す呼び出し可能オブジェクトに揃える。
// ノードのoperator()は評価をその場で行わずRttiEvalProxy等の遅延評価用オブジェクトを返す場合があるため、
// 値の取り出し(as<Type>()等)はここで一度だけ行い、呼び出し側はas<>()の要不要を意識しなくてよいようにする。
// Glyph3D・Lineなど、OpenADAPTのノード/プレースホルダから値を取り出す全てのActorで共通に使う。
template <FieldType Type, class NP> auto AddStatType(NP&& np)
{
	using To = DFieldInfo::TagTypeToValueType<Type>;
	if constexpr (!node_or_placeholder<std::decay_t<NP>>)
	{
		// プレースホルダ・ノードではない、単なる定数(リテラル等)。全インスタンス共通の値としてラップする。
		static_assert(std::convertible_to<NP, To>,
		              "the type of the constant must be convertible to the specified FieldType.");
		To value = static_cast<To>(np);
		return [value](const auto&)
		{
			return value;
		};
	}
	else if constexpr (stat_type_node_or_placeholder<NP>)
	{
		using From = typename std::decay_t<NP>::RetType;
		static_assert(std::convertible_to<From, To>,
		              "the type of the node or placeholder must be convertible to the specified FieldType.");
		return [np = std::forward<NP>(np)](const auto& trav) mutable -> To
		{
			return static_cast<To>(np(trav));
		};
	}
	else
	{
		if (np.GetType() == Type || DFieldInfo::IsConvertibleTo(np.GetType(), Type))
		{
			return [node = eval::cast<Type>(np)](const auto& trav) mutable -> To
			{
				return node(trav).template as<Type>();
			};
		}
		else
			throw MismatchType("the type of the node or placeholder must be convertible to the specified FieldType.");
	}
}

namespace detail
{

inline std::tuple<unsigned char, unsigned char, unsigned char> HSVtoRGB(double h_, double s, double v)
{
	const float h = h_ - floor(h_);
	if (s < 0)
		s = 0;
	else if (s > 1)
		s = 1;
	if (v < 0)
		v = 0;
	else if (v > 1)
		v = 1;
	const float hue_f = h * 6.0f;
	const int hue_i = static_cast<int>(hue_f);
	const float fr = hue_f - hue_i;
	const float m = v * (1.0f - s);
	const float n = v * (1.0f - s * fr);
	const float p = v * (1.0f - s * (1.0f - fr));

	unsigned char r, g, b;

	switch (hue_i)
	{
	case 0:
		r = (unsigned char)(v * 255);
		g = (unsigned char)(p * 255);
		b = (unsigned char)(m * 255);
		break;
	case 1:
		r = (unsigned char)(n * 255);
		g = (unsigned char)(v * 255);
		b = (unsigned char)(m * 255);
		break;
	case 2:
		r = (unsigned char)(m * 255);
		g = (unsigned char)(v * 255);
		b = (unsigned char)(p * 255);
		break;
	case 3:
		r = (unsigned char)(m * 255);
		g = (unsigned char)(n * 255);
		b = (unsigned char)(v * 255);
		break;
	case 4:
		r = (unsigned char)(p * 255);
		g = (unsigned char)(m * 255);
		b = (unsigned char)(v * 255);
		break;
	default:
		r = (unsigned char)(v * 255);
		g = (unsigned char)(m * 255);
		b = (unsigned char)(n * 255);
		break;
	}

	return std::make_tuple(r, g, b);
}

template <class... Args> struct RenderVars
{
	static constexpr bool IsPerInstance = (node_or_placeholder<Args> || ...);
	template <class... Args_> RenderVars(Args_&&... args) : args(std::forward<Args_>(args)...) {}
	LayerType GetLayer() const
	{
		LayerType max_layer = -1_layer;
		std::apply(
		    [&](const auto&... values)
		    {
			    (
			        [&]
			        {
				        if constexpr (node_or_placeholder<decltype(values)>)
					        max_layer = std::max(max_layer, values.GetLayer());
			        }(),
			        ...);
		    },
		    args);
		return max_layer;
	}
	std::tuple<Args...> args;
};

#define ADAPT_DECL_RENDER_VAR_GETTER(Name, Type, Index)                                                                \
	const Type& Name() const&                                                                                          \
	{                                                                                                                  \
		return std::get<Index>(this->args);                                                                            \
	}                                                                                                                  \
	Type& Name()&                                                                                                      \
	{                                                                                                                  \
		return std::get<Index>(this->args);                                                                            \
	}                                                                                                                  \
	Type&& Name()&&                                                                                                    \
	{                                                                                                                  \
		return std::get<Index>(std::move(this->args));                                                                 \
	}

} // namespace detail

template <class X, class Y, class Z> struct PositionVars : detail::RenderVars<X, Y, Z>
{
	// 位置情報に関しては全Glyphで共通にすることを許さない。
	static_assert(node_or_placeholder<X> || node_or_placeholder<Y> || node_or_placeholder<Z>);
	template <class X_, class Y_, class Z_>
	PositionVars(X_&& x, Y_&& y, Z_&& z)
	    : detail::RenderVars<X, Y, Z>(std::forward<X_>(x), std::forward<Y_>(y), std::forward<Z_>(z))
	{
	}
	ADAPT_DECL_RENDER_VAR_GETTER(x, X, 0)
	ADAPT_DECL_RENDER_VAR_GETTER(y, Y, 1)
	ADAPT_DECL_RENDER_VAR_GETTER(z, Z, 2)
};
template <class X, class Y, class Z> PositionVars(X&&, Y&&, Z&&) -> PositionVars<X, Y, Z>;

template <class C1, class C2, class C3> struct ColorVars : detail::RenderVars<C1, C2, C3>
{
	template <class C1_, class C2_, class C3_>
	ColorVars(C1_&& c1, C2_&& c2, C3_&& c3)
	    : detail::RenderVars<C1, C2, C3>(std::forward<C1_>(c1), std::forward<C2_>(c2), std::forward<C3_>(c3))
	{
	}
	ADAPT_DECL_RENDER_VAR_GETTER(c1, C1, 0)
	ADAPT_DECL_RENDER_VAR_GETTER(c2, C2, 1)
	ADAPT_DECL_RENDER_VAR_GETTER(c3, C3, 2)
};
template <class C1, class C2, class C3> ColorVars(C1&&, C2&&, C3&&) -> ColorVars<C1, C2, C3>;

template <class SX, class SY, class SZ> struct ScaleVars : detail::RenderVars<SX, SY, SZ>
{
	static constexpr bool IsIsotropic = std::same_as<SY, EmptyClass> && std::same_as<SZ, EmptyClass>;
	template <class SX_, class SY_, class SZ_>
	ScaleVars(SX_&& sx, SY_&& sy, SZ_&& sz)
	    : detail::RenderVars<SX, SY, SZ>(std::forward<SX_>(sx), std::forward<SY_>(sy), std::forward<SZ_>(sz))
	{
	}
	template <class SX_> ScaleVars(SX_&& sx) : detail::RenderVars<SX, SY, SZ>(std::forward<SX_>(sx), SY{}, SZ{}) {}

	ADAPT_DECL_RENDER_VAR_GETTER(s1, SX, 0)
	ADAPT_DECL_RENDER_VAR_GETTER(s2, SY, 1)
	ADAPT_DECL_RENDER_VAR_GETTER(s3, SZ, 2)
};
template <class SX, class SY, class SZ> ScaleVars(SX&&, SY&&, SZ&&) -> ScaleVars<SX, SY, SZ>;
template <class SX> ScaleVars(SX&&) -> ScaleVars<SX, EmptyClass, EmptyClass>;

template <class R1, class R2, class R3> struct RotationVars : detail::RenderVars<R1, R2, R3>
{
	template <class R1_, class R2_, class R3_>
	RotationVars(R1_&& r1, R2_&& r2, R3_&& r3)
	    : detail::RenderVars<R1, R2, R3>(std::forward<R1_>(r1), std::forward<R2_>(r2), std::forward<R3_>(r3))
	{
	}

	ADAPT_DECL_RENDER_VAR_GETTER(r1, R1, 0)
	ADAPT_DECL_RENDER_VAR_GETTER(r2, R2, 1)
	ADAPT_DECL_RENDER_VAR_GETTER(r3, R3, 2)
};
template <class R1, class R2, class R3> RotationVars(R1&&, R2&&, R3&&) -> RotationVars<R1, R2, R3>;

template <class Arg>
concept position_arg = specialization_of<std::decay_t<Arg>, PositionVars>;
template <class Arg>
concept color_arg = specialization_of<std::decay_t<Arg>, ColorVars>;
template <class Arg>
concept scale_arg = specialization_of<std::decay_t<Arg>, ScaleVars>;
template <class Arg>
concept rotation_arg = specialization_of<std::decay_t<Arg>, RotationVars>;

template <class R> struct RadiusVar : detail::RenderVars<R>
{
	template <class R_> RadiusVar(R_&& r) : detail::RenderVars<R>(std::forward<R_>(r)) {}
	ADAPT_DECL_RENDER_VAR_GETTER(r, R, 0)
};
template <class R> RadiusVar(R&&) -> RadiusVar<R>;
template <class Arg>
concept radius_arg = specialization_of<std::decay_t<Arg>, RadiusVar>;

// Label2Dのラベル優先度(vtkPointSetToLabelHierarchyの"sizes"配列)用。radiusと違い、
// uniform/per-instanceを問わず常に1点ごとの配列として書き込むため、IsPerInstanceは持たない。
template <class P> struct PriorityVar : detail::RenderVars<P>
{
	template <class P_> PriorityVar(P_&& p) : detail::RenderVars<P>(std::forward<P_>(p)) {}
	ADAPT_DECL_RENDER_VAR_GETTER(p, P, 0)
};
template <class P> PriorityVar(P&&) -> PriorityVar<P>;
template <class Arg>
concept priority_arg = specialization_of<std::decay_t<Arg>, PriorityVar>;

// Label2Dのラベル文字列。フォーマット文字列(std::format/{}形式)と、そこに埋め込む値(ノード/
// プレースホルダ、文字列型・数値型どちらも可)を可変長で受け取る。値の個数は固定しない。
// 定数を埋め込みたい場合はformat文字列に直接書けばよいので、ここでは定数は受け付けない。
template <class... Vs> struct TextVars : detail::RenderVars<Vs...>
{
	static_assert((node_or_placeholder<Vs> && ...));
	template <class Fmt, class... Vs_>
	TextVars(Fmt&& fmt, Vs_&&... vs)
	    : detail::RenderVars<Vs...>(std::forward<Vs_>(vs)...), format(std::forward<Fmt>(fmt))
	{
	}

	decltype(auto) values() const&
	{
		return this->args;
	}
	decltype(auto) values() &
	{
		return this->args;
	}
	decltype(auto) values() &&
	{
		return std::move(this->args);
	}

	std::string format;
};
template <class Fmt, class... Vs>
    requires(node_or_placeholder<Vs> && ...)
TextVars(Fmt&&, Vs&&...) -> TextVars<Vs...>;
template <class Arg>
concept text_arg = specialization_of<std::decay_t<Arg>, TextVars>;

template <class Arg>
concept render_arg = derived_from_template<std::decay_t<Arg>, detail::RenderVars>;

ADAPT_DEFINE_KEYWORD_OPTION_WITH_VALUE(color_mode, ColorMode)
ADAPT_DEFINE_KEYWORD_OPTION_WITH_VALUE(rotation_mode, RotationMode)

template <class X, class Y, class Z>
    requires node_or_placeholder<X> || node_or_placeholder<Y> || node_or_placeholder<Z>
inline constexpr auto position(X&& x, Y&& y, Z&& z)
{
	return PositionVars(std::forward<X>(x), std::forward<Y>(y), std::forward<Z>(z));
}
template <class X, class Y, class Z>
    requires node_or_placeholder<X> || node_or_placeholder<Y> || node_or_placeholder<Z>
inline constexpr auto start(X&& x, Y&& y, Z&& z)
{
	return PositionVars(std::forward<X>(x), std::forward<Y>(y), std::forward<Z>(z));
}
template <class X, class Y, class Z>
    requires node_or_placeholder<X> || node_or_placeholder<Y> || node_or_placeholder<Z>
inline constexpr auto end(X&& x, Y&& y, Z&& z)
{
	return PositionVars(std::forward<X>(x), std::forward<Y>(y), std::forward<Z>(z));
}
template <class C1, class C2, class C3> inline constexpr auto color(C1&& c1, C2&& c2, C3&& c3)
{
	return ColorVars(std::forward<C1>(c1), std::forward<C2>(c2), std::forward<C3>(c3));
}
template <class X, class Y, class Z> inline constexpr auto scale(X&& x, Y&& y, Z&& z)
{
	return ScaleVars(std::forward<X>(x), std::forward<Y>(y), std::forward<Z>(z));
}
template <class All> inline constexpr auto scale(All&& all)
{
	return ScaleVars(std::forward<All>(all));
}
template <class R1, class R2, class R3> inline constexpr auto rotation(R1&& r1, R2&& r2, R3&& r3)
{
	return RotationVars(std::forward<R1>(r1), std::forward<R2>(r2), std::forward<R3>(r3));
}
template <class R> inline constexpr auto radius(R&& r)
{
	return RadiusVar(std::forward<R>(r));
}
template <class P> inline constexpr auto priority(P&& p)
{
	return PriorityVar(std::forward<P>(p));
}
template <class Fmt, class... Vs>
    requires(node_or_placeholder<Vs> && ...)
inline constexpr auto text(Fmt&& fmt, Vs&&... vs)
{
	return TextVars(std::forward<Fmt>(fmt), std::forward<Vs>(vs)...);
}

namespace detail
{

template <class Self, traversal_range Range, any_tuple F, any_tuple Options>
void ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options)
{
	self.SetData_impl(range, std::forward<F>(f), std::forward<Options>(options));
}
template <class Self, traversal_range Range, any_tuple F, any_tuple Options, color_arg ColorArg, class... Args>
void ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options, ColorArg&& color, Args&&... args)
{
	using Color = std::decay_t<ColorArg>;
	if constexpr (Color::IsPerInstance)
	{
		auto c1_ = AddStatType<FieldType::F64>(color.c1());
		auto c2_ = AddStatType<FieldType::F64>(color.c2());
		auto c3_ = AddStatType<FieldType::F64>(color.c3());
		ColorMode mode = GetKeywordArg(color_mode, ColorMode::RGB, options);
		if (mode == ColorMode::RGB)
		{
			auto func = [c1 = std::move(c1_), c2 = std::move(c2_), c3 = std::move(c3_)](const auto& trav) mutable
			{
				return std::make_tuple((unsigned char)(c1(trav) * 255), (unsigned char)(c2(trav) * 255),
				                       (unsigned char)(c3(trav) * 255));
			};
			auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
			ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
		}
		else if (mode == ColorMode::HSV)
		{
			auto func = [c1 = std::move(c1_), c2 = std::move(c2_), c3 = std::move(c3_)](const auto& trav) mutable
			{
				auto [r, g, b] = HSVtoRGB(c1(trav), c2(trav), c3(trav));
				return std::make_tuple(r, g, b);
			};
			auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
			ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
		}
		else if (mode == ColorMode::OKLCH)
		{
			auto func = [c1 = std::move(c1_), c2 = std::move(c2_), c3 = std::move(c3_)](const auto& trav) mutable
			{
				double l = std::clamp(c1(trav), 0., 1.);
				double c = std::clamp(c2(trav), 0., 1.);
				double h = c3(trav) * 360.;
				colorm::Rgb rgb(colorm::Oklch(l, c, h));
				return std::make_tuple((unsigned char)std::clamp(rgb.red(), 0., 255.),
				                       (unsigned char)std::clamp(rgb.green(), 0., 255.),
				                       (unsigned char)std::clamp(rgb.blue(), 0., 255.));
			};
			auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
			ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
		}
	}
	else
	{
		ColorMode mode = GetKeywordArg(color_mode, ColorMode::RGB, options);
		if (mode == ColorMode::RGB)
		{
			self.SetUniformColor((float)color.c1(), (float)color.c2(), (float)color.c3());
		}
		else if (mode == ColorMode::HSV)
		{
			auto [r, g, b] = HSVtoRGB(color.c1(), color.c2(), color.c3());
			self.SetUniformColor(r / 255.f, g / 255.f, b / 255.f);
		}
		else if (mode == ColorMode::OKLCH)
		{
			double l = std::clamp(color.c1(), 0., 1.);
			double c = std::clamp(color.c2(), 0., 1.);
			double h = color.c3() * 360.;
			colorm::Rgb rgb(colorm::Oklch(l, c, h));
			self.SetUniformColor((float)std::clamp(rgb.red() / 255., 0., 1.),
			                     (float)std::clamp(rgb.green() / 255., 0., 1.),
			                     (float)std::clamp(rgb.blue() / 255., 0., 1.));
		}
		auto fcat = TupleAdd(std::forward<F>(f), std::nullptr_t{});
		ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
	}
}
template <class Self, traversal_range Range, any_tuple F, any_tuple Options, rotation_arg RotationArg, class... Args>
void ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options, RotationArg&& rotation, Args&&... args)
{
	using Rotation = std::decay_t<RotationArg>;
	if constexpr (Rotation::IsPerInstance)
	{
		auto r1_ = AddStatType<FieldType::F64>(rotation.r1());
		auto r2_ = AddStatType<FieldType::F64>(rotation.r2());
		auto r3_ = AddStatType<FieldType::F64>(rotation.r3());
		auto func = [r1 = std::move(r1_), r2 = std::move(r2_), r3 = std::move(r3_)](const auto& trav) mutable
		{
			return std::make_tuple(r1(trav), r2(trav), r3(trav));
		};
		auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
		ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
	}
	else
	{
		RotationMode mode = GetKeywordArg(rotation_mode, RotationMode::DIRECTION, options);
		self.SetUniformRotation(mode, rotation.r1(), rotation.r2(), rotation.r3());
		auto fcat = TupleAdd(std::forward<F>(f), std::nullptr_t{});
		ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
	}
}
template <class Self, traversal_range Range, any_tuple F, any_tuple Options, scale_arg ScaleArg, class... Args>
void ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options, ScaleArg&& scale, Args&&... args)
{
	using Scale = std::decay_t<ScaleArg>;
	if constexpr (Scale::IsPerInstance)
	{
		if constexpr (Scale::IsIsotropic)
		{
			auto s1_ = AddStatType<FieldType::F64>(scale.s1());
			auto func = [s1 = std::move(s1_)](const auto& trav) mutable
			{
				double s = s1(trav);
				return std::make_tuple(s);
			};
			auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
			ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
		}
		else
		{
			auto s1_ = AddStatType<FieldType::F64>(scale.s1());
			auto s2_ = AddStatType<FieldType::F64>(scale.s2());
			auto s3_ = AddStatType<FieldType::F64>(scale.s3());
			auto func = [s1 = std::move(s1_), s2 = std::move(s2_), s3 = std::move(s3_)](const auto& trav) mutable
			{
				return std::make_tuple(s1(trav), s2(trav), s3(trav));
			};
			auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
			ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
		}
	}
	else
	{
		if constexpr (Scale::IsIsotropic)
			self.SetUniformScale(scale.s1());
		else
			self.SetUniformScale(scale.s1(), scale.s2(), scale.s3());
		auto fcat = TupleAdd(std::forward<F>(f), std::nullptr_t{});
		ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
	}
}
template <class Self, traversal_range Range, any_tuple F, any_tuple Options, radius_arg RadiusArg, class... Args>
void ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options, RadiusArg&& radius, Args&&... args)
{
	using Radius = std::decay_t<RadiusArg>;
	if constexpr (Radius::IsPerInstance)
	{
		auto r_ = AddStatType<FieldType::F64>(radius.r());
		auto func = [r = std::move(r_)](const auto& trav) mutable
		{
			return (float)r(trav);
		};
		auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
		ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
	}
	else
	{
		self.SetUniformRadius((float)radius.r());
		auto fcat = TupleAdd(std::forward<F>(f), std::nullptr_t{});
		ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
	}
}
template <class Self, traversal_range Range, any_tuple F, any_tuple Options, position_arg PosArg, class... Args>
void ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options, PosArg&& pos, Args&&... args)
{
	auto x_ = AddStatType<FieldType::F64>(pos.x());
	auto y_ = AddStatType<FieldType::F64>(pos.y());
	auto z_ = AddStatType<FieldType::F64>(pos.z());
	auto func = [x = std::move(x_), y = std::move(y_), z = std::move(z_)](const auto& trav) mutable
	{
		return std::make_tuple(x(trav), y(trav), z(trav));
	};
	auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
	ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
}
// priorityはradiusと違い、uniform/per-instanceで処理を分けず、常に1点ごとの値を返す関数を積む
//(Label2DのSetData_implが常に配列として書き込むため)。
template <class Self, traversal_range Range, any_tuple F, any_tuple Options, priority_arg PriorityArg, class... Args>
void ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options, PriorityArg&& priority, Args&&... args)
{
	auto p_ = AddStatType<FieldType::F64>(priority.p());
	auto func = [p = std::move(p_)](const auto& trav) mutable
	{
		return p(trav);
	};
	auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
	ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
}
// text.values内の各ノード/プレースホルダをそのままキャプチャし、走査時にnp(trav)の戻り値
//(静的型なら生の値、動的型ならevaluation_proxy。どちらもOpenADAPT/Range/Output.hで
// std::formatterが定義されている)をstd::vformatでformatへ埋め込んでラベル文字列を作る。
// OpenADAPT/Range/Output.hのWriteAsTextと同じパターンで、make_format_argsは左辺値参照を
// 要求するためMakeTemporaryTupleでいったん実体化してから渡す。フォーマット文字列は実行時に
// 決まる(std::stringの)値のため、コンパイル時検査するstd::formatではなくstd::vformatを使う。
template <class Self, traversal_range Range, any_tuple F, any_tuple Options, text_arg TextArg, class... Args>
void ProcessData_rec(Self& self, const Range& range, F&& f, Options&& options, TextArg&& text, Args&&... args)
{
	auto func = [format = std::move(text.format),
	             nps = std::move(text.values())](const auto& trav) mutable -> std::string
	{
		auto tmp = std::apply(
		    [&](auto&&... ns)
		    {
			    return MakeTemporaryTuple(ns(trav)...);
		    },
		    nps);
		return std::apply(
		    [&](auto&&... vs)
		    {
			    return std::vformat(format, std::make_format_args(vs...));
		    },
		    tmp);
	};
	auto fcat = TupleAdd(std::forward<F>(f), std::move(func));
	ProcessData_rec(self, range, std::move(fcat), std::forward<Options>(options), std::forward<Args>(args)...);
}

} // namespace detail

} // namespace renderer

} // namespace adapt

#endif
