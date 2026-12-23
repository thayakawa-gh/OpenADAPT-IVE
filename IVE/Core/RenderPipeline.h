#ifndef ADAPT_IVE_CORE_RENDERPIPELINE_H
#define ADAPT_IVE_CORE_RENDERPIPELINE_H

#include <IVE/Core/ExpressionDefinitions.h>
#include <IVE/Core/DataSource.h>
#include <Renderer/Actor/Actor.h>
#include <Renderer/Actor/PagedActor.h>
#include <Renderer/Core/RenderKeywords.h>
#include <array>
#include <optional>
#include <QSet>
#include <QJsonObject>

namespace adapt::ive
{

enum class Shape
{
	Sphere,
	Cube,
	Arrow,
	Cylinder,
	Plane,
	Line,
	Tube,
	Delaunay,
	Label,
	Volume
};

// データの式と描画方法。WorkflowのDrawとAnchorの描画で共有する。
struct RenderMapping
{
	Shape shape = Shape::Sphere;
	int cylinder_axis = 1;
	LayerType layer = 0;
	LayerType page_layer = -1;
	std::string filter = "1";
	std::array<std::string, 3> position = { "0", "0", "0" };
	std::array<std::string, 3> scale = { "1", "1", "1" };
	std::array<std::string, 3> direction = { "0", "1", "0" };
	std::array<std::string, 3> end = { "0", "0", "1" };
	std::array<std::string, 3> color = { "0.25", "0.7", "1" };
	std::string radius = "1";
	std::string label = "\"label\"";
	std::string label_format = "{}";
	renderer::ColorMode color_mode = renderer::ColorMode::RGB;
	renderer::RotationMode rotation_mode = renderer::RotationMode::DIRECTION;
	ExpressionDefinitions variables;
	std::string priority = "1";
	std::string alpha = "1";
	QString description;
	std::vector<std::string> sort;
	bool descending = false;
	std::vector<std::string> information;
	QString information_format;
	bool gpu = false;
	bool operator==(const RenderMapping&) const = default;
};

struct RenderSpec : RenderMapping
{
	QJsonObject properties;
	// 格子定義は解決済みの数値。コンテナからの設定値取得はWorkflowが担当する。
	std::array<double, 3> volume_dimensions{ 2, 2, 2 };
	std::array<double, 3> volume_spacing{ 1, 1, 1 };
	std::array<double, 3> volume_origin{ 0, 0, 0 };
	bool operator==(const RenderSpec&) const = default;
};

struct RenderResult
{
	// PagedActorが借用するDTreeを、Actorの破棄が済むまで保持する。
	std::shared_ptr<const DataSource> paged_source;
	std::unique_ptr<renderer::AbstractActor> actor;
	std::unique_ptr<renderer::AbstractPagedActor> paged_actor;
	renderer::AbstractActor* Actor() const
	{
		return paged_actor ? paged_actor->GetActor() : actor.get();
	}
	// フィルタ後にSetDataへ渡した順序を保ち、Pickの番号をBposへ戻す。
	std::vector<Bpos> positions;
};

// 単一検索では前回の一致を含めず、未検索なら走査方向に応じて先頭または末尾から探す。
enum class FindMode
{
	Next,
	Previous,
	All
};

class RenderPlan
{
public:
	RenderPlan(std::shared_ptr<const DataSource> source, RenderSpec spec);
	RenderResult Build(size_t page = 0, const QSet<QString>& excluded = {}) const;
	std::vector<Bpos> Rows(std::optional<size_t> page = {}, const QSet<QString>& excluded = {},
		const std::string& condition = "1", const std::optional<Bpos>& branch = {}) const;
	std::optional<Bpos> FindNext(const std::string& condition, const QSet<QString>& excluded,
		const std::optional<Bpos>& after = {}, LayerType advance_layer = -1, bool backward = false) const;
	std::vector<Bpos> FindRows(const DataSource& input, const std::string& condition, const QSet<QString>& excluded,
		FindMode mode = FindMode::All, const std::optional<Bpos>& after = {}, LayerType advance_layer = -1) const;
	const DataSource& Source() const
	{
		return *m_source;
	}
	std::shared_ptr<const DataSource> SharedSource() const
	{
		return m_source;
	}
	const RenderSpec& Spec() const
	{
		return m_spec;
	}
	void SetProperties(QJsonObject properties)
	{
		m_spec.properties = std::move(properties);
	}
	size_t PageCount() const
	{
		if (m_event_pages)
			return m_event_pages->size();
		return m_spec.page_layer < 0 ? 1 : m_pages.size();
	}
	const Bpos& PagePosition(size_t page) const
	{
		if (m_event_pages)
			return m_event_pages->at(page);
		return m_page_entries.at(m_pages.at(page)).position;
	}
	// Scene内の共通イベント順。欠測を-1層の位置で表現する。
	void SetEventPages(std::vector<Bpos> pages) { m_event_pages = std::move(pages); }
	// 抽出時の集計を再利用し、削除対象だけを差し引く。Build/Rowsにも同じexcludedを渡す。
	void UpdateIndex(const QSet<QString>& excluded);
	size_t PageIndex(const Bpos& position) const;
	// UpdateIndexに渡した除外行を反映した件数。行位置の列挙やソートは行わない。
	size_t PageRowCount(size_t page) const;
	const std::vector<size_t>& EntryCounts() const { return m_entry_counts; }
	QString Information(const Bpos& position) const;

private:
	using Node = eval::RttiFuncNode<DTree>;
	Node ParseSearchCondition(const std::string& condition) const;
	std::shared_ptr<const DataSource> m_source;
	RenderSpec m_spec;
	struct PageEntry
	{
		Bpos position;
		size_t size = 0;
	};
	std::vector<PageEntry> m_page_entries;
	std::vector<size_t> m_pages, m_page_sizes;
	std::optional<std::vector<Bpos>> m_event_pages;
	std::vector<size_t> m_extracted_counts, m_entry_counts;
	void BuildIndex();
	Node m_filter;
	std::vector<Node> m_position, m_scale, m_direction, m_end, m_color;
	std::vector<Node> m_information;
	std::optional<Node> m_radius, m_label, m_priority, m_alpha;
};

void SetRenderShape(RenderSpec& spec, Shape shape);
// UIで保持する文字列は走査開始時だけ解釈し、内側ループでは数値の枝位置を比較する。
std::vector<Bpos> ExcludedPositions(const QSet<QString>& excluded, LayerType layer);
QJsonObject SpecToJson(const RenderSpec& spec);
RenderSpec SpecFromJson(const QJsonObject& object);
std::string ExpandVariables(const std::string& expression, const ExpressionDefinitions& variables);
void ApplyProperties(renderer::AbstractActor& actor, const QJsonObject& properties);
void CopyProperties(const renderer::AbstractActor& source, renderer::AbstractActor& target);
} // namespace adapt::ive

#endif
