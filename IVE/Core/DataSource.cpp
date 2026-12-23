#include <IVE/Core/DataSource.h>
#include <IVE/Core/FileReaders.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <cmath>
#include <format>
#include <map>
#include <limits>

namespace adapt::ive
{

std::shared_ptr<DataSource> DataSource::Load(const QString& path, std::function<bool()> cancelled,
	const QString& reader_id)
{
	return ReadWithPlugin(ResolveFileReader(DiscoverFileReaders(), reader_id), path, std::move(cancelled));
}
bool DataSource::IsInternalField(std::string_view name) const
{
	return std::ranges::find(input_positions, name) != input_positions.end();
}
std::vector<SourcePosition> DataSource::InputRows(const Bpos& position) const
{
	std::vector<SourcePosition> rows;
	rows.reserve(input_sources.size());
	VisitInputRows(position, [&](const auto& source, const Bpos& original)
		{
			rows.push_back({ source, original });
			return true;
		});
	return rows;
}
std::vector<SourcePosition> DataSource::OriginalRows(const Bpos& position) const
{
	std::vector<SourcePosition> rows;
	auto visit = [&](auto&& self, const DataSource& data, const Bpos& pos) -> void
	{
		data.VisitInputRows(pos, [&](const auto& source, const Bpos& original)
			{
				// 集約結果は元の親枝へ対応する。失われた子の行番号を推測して補わない。
				// -1層は各入力の最上位要素を指し、中間Extractがあればさらにその入力へ遡る。
				if (source->input_sources.empty())
				{
					if (std::ranges::none_of(rows, [&](const auto& row) { return row.source == source && row.position == original; }))
						rows.push_back({ source, original });
				}
				else
					self(self, *source, original);
				return true;
			});
	};
	visit(visit, *this, position);
	return rows;
}

std::vector<Bpos> DataSource::PositionsIn(const DataSource& target, const Bpos& position) const
{
	std::vector<Bpos> positions;
	VisitPositionsIn(target, position, [&](const Bpos& row)
		{
			if (std::ranges::find(positions, row) == positions.end())
				positions.push_back(row);
			return true;
		});
	return positions;
}

std::vector<std::pair<std::string, FieldType>> DataSource::Fields(LayerType layer) const
{
	auto fields = tree.GetFieldInfosIn(layer);
	std::erase_if(fields, [&](const auto& field)
		{
			return IsInternalField(field.first);
		});
	return fields;
}

QJsonObject DataSource::RowValues(DTree::ConstElementRef branch, LayerType layer, const QStringList& fields) const
{
	QJsonObject values;
	for (const auto& field : tree.GetPlaceholdersIn(layer))
	{
		// 来歴の内部フィールドはRaw Value Viewと同様に公開しない。
		const auto key = tree.GetFieldName(field);
		if (IsInternalField(key))
			continue;
		const auto name = QString::fromStdString(std::string(key));
		if (!fields.isEmpty() && !fields.contains(name))
			continue;
		const auto value = branch[field];
		// I64はdoubleを経由させない。JSON数値で表せない非有限値も欠損と区別する。
		switch (field.GetType())
		{
		case FieldType::I08:
			values[name] = value.i08();
			break;
		case FieldType::I16:
			values[name] = value.i16();
			break;
		case FieldType::I32:
			values[name] = value.i32();
			break;
		case FieldType::I64:
			values[name] = qint64(value.i64());
			break;
		case FieldType::F32:
		case FieldType::F64:
		{
			const double number = field.GetType() == FieldType::F32 ? value.f32() : value.f64();
			if (std::isfinite(number))
				values[name] = number;
			else if (std::isnan(number))
				values[name] = "NaN";
			else
				values[name] = number < 0 ? "-Infinity" : "Infinity";
			break;
		}
		case FieldType::Str:
			values[name] = QString::fromStdString(value.str());
			break;
		default:
			throw InvalidArg("Unsupported JSON field type.");
		}
	}
	for (const auto& name : fields)
		if (!values.contains(name))
			throw InvalidArg("No field at the requested layer: " + name.toStdString());
	return values;
}

namespace
{
// 選択枝だけを構築する。親も選択された場合は、その下を元の順序ですべて残す。
struct Branch
{
	bool keep = false;
	std::map<BindexType, Branch> children;
	size_t order = std::numeric_limits<size_t>::max();
};

QByteArray ExportTree(const DataSource& source, const Branch* selected)
{
	// tree/1では最上層から順に型を記録する。空配列でも子の型情報を失わない。
	QJsonArray layers;
	for (LayerType layer = -1; layer <= source.tree.GetMaxLayer(); ++layer)
	{
		QJsonArray fields;
		for (const auto& [name, type] : source.Fields(layer))
			fields.append(QJsonObject{ { "name", QString::fromStdString(name) },
				{ "type", QString::fromStdString(DFieldInfo::GetTagTypeString(type)) } });
		layers.append(fields);
	}

	auto visit = [&](auto&& self, DTree::ConstElementRef row, LayerType layer, const Branch* selection) -> QJsonObject
	{
		auto object = source.RowValues(row, layer);
		if (layer == source.tree.GetMaxLayer())
			return object;
		QJsonArray children;
		if (!selection || selection->keep)
		{
			for (BindexType i = 0; i < row.GetSize(); ++i)
				children.append(self(self, row.GetBranch(i), layer + 1, nullptr));
		}
		else
		{
			// 同じ親を共有する選択をまとめ、画面のソート順で最初に現れた枝を先に出力する。
			std::vector<BindexType> indices;
			for (const auto& [index, child] : selection->children)
				indices.push_back(index);
			std::ranges::sort(indices, {}, [&](BindexType i)
				{
					return selection->children.at(i).order;
				});
			for (auto i : indices)
				children.append(self(self, row.GetBranch(i), layer + 1, &selection->children.at(i)));
		}
		object["$children"] = children;
		return object;
	};
	return QJsonDocument(QJsonObject{ { "$ive", "tree/1" }, { "layers", layers },
		{ "data", visit(visit, source.tree.GetTopElement(), -1, selected) } }).toJson();
}
} // namespace

QByteArray DataSource::ToJson() const
{
	return ExportTree(*this, nullptr);
}

void DataSource::Save(const QString& path) const
{
	// 書き込みに失敗した場合は元のファイルを残す。
	const auto bytes = ToJson();
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
		throw InvalidArg(file.errorString().toStdString());
}

QByteArray DataSource::ExtractJson(const std::vector<Bpos>& positions) const
{
	Branch selected;
	size_t order = 0;
	for (const auto& pos : positions)
	{
		if (pos.GetLayer() < 0 || pos.GetLayer() > tree.GetMaxLayer())
			throw InvalidArg("Invalid extraction layer.");
		(void)tree.GetBranch(pos); // 選択範囲外の行も含め、指定位置は先に検証する。
		auto* branch = &selected;
		for (LayerType layer = 0; layer <= pos.GetLayer(); ++layer)
		{
			branch = &branch->children[pos[layer]];
			branch->order = std::min(branch->order, order);
		}
		branch->keep = true;
		++order;
	}
	return ExportTree(*this, &selected);
}

QString PositionText(const Bpos& position)
{
	QStringList parts;
	for (LayerType layer = 0; layer <= position.GetLayer(); ++layer)
		parts.append(QString::number(position[layer]));
	return "[" + parts.join(", ") + "]";
}

QString FieldText(const DTree& tree, const Bpos& position, LayerType layer, size_t field)
{
	const auto& ph = tree.GetPlaceholdersIn(layer).at(field);
	const auto branch = layer == -1 ? DTree::ConstElementRef(tree.GetTopElement()) : tree.GetBranch(position, layer);
	return QString::fromStdString(std::format("{}", branch[ph]));
}
} // namespace adapt::ive
