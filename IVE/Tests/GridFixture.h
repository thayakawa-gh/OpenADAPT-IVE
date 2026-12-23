#ifndef ADAPT_IVE_TESTS_GRIDFIXTURE_H
#define ADAPT_IVE_TESTS_GRIDFIXTURE_H
#include <IVE/Core/DataSource.h>
#include <QDir>

namespace adapt::ive::test
{
// 格子寸法と間隔は最上層から参照する。各層の添字が画素値にどう反映されたかを逆算できるようにする。
inline QString MakeGridFixture(const QString& directory)
{
	DataSource source;
	auto& tree = source.tree;
	using enum FieldType;
	tree.SetTopLayer({ { "width", I32 }, { "height", I32 }, { "slices", I32 },
		{ "spacing_x", F64 }, { "spacing_y", F64 }, { "spacing_z", F64 },
		{ "origin_x", F64 }, { "origin_y", F64 }, { "origin_z", F64 }, { "intensity_max", F64 } });
	tree.AddLayer({ { "z_index", I32 } });
	tree.AddLayer({ { "y_index", I32 } });
	tree.AddLayer({ { "intensity", F64 } });
	tree.VerifyStructure();
	tree.SetTopFields(6, 4, 6, .5, .5, 2., 1., 2., 3., 65535.);
	for (int z = 0; z < 6; ++z)
	{
		tree.Push(z);
		for (int y = 0; y < 4; ++y)
		{
			tree[z].Push(y);
			for (int x = 0; x < 6; ++x)
				tree[z][y].Push(40000. + 1000 * z + 10 * y + x);
		}
	}
	source.SetNativeSchema();
	const auto path = QDir(directory).filePath("grid.json");
	source.Save(path);
	return path;
}
} // namespace adapt::ive::test
#endif
