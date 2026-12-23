#include <OpenADAPT/ADAPT.h>
#include <Renderer/Actor/Delaunay2D.h>
#include <Renderer/Actor/Glyph3D.h>
#include <Renderer/Actor/Label2D.h>
#include <Renderer/Actor/Line.h>
#include <Renderer/Core/Renderer.h>
#include <Renderer/Interactor/Silhouette.h>

using namespace adapt;
using namespace adapt::renderer;

DTree GenerateTestTree()
{
	//格子状に規則正しく配置し、各属性を軸ごとの単調な勾配にすることで、
	//バグによる並び・色・向きの乱れを一目で発見できるようにする。
	constexpr int32_t N = 10; //1軸あたりの点数(合計N^3個)
	constexpr double spacing = 900.0;
	constexpr double dir_len = 400.0;
	constexpr double wid_min = 30.0;
	constexpr double wid_max = 100.0;

	DTree tree;
	ADAPT_D_ADD_LAYER(tree, x, F64, y, F64, z, F64, dirx, F64, diry, F64, dirz, F64, wid, F64, light, F64);
	tree.VerifyStructure();
	for (int32_t ix = 0; ix < N; ++ix)
	{
		for (int32_t iy = 0; iy < N; ++iy)
		{
			for (int32_t iz = 0; iz < N; ++iz)
			{
				double x = (ix - (N - 1) * 0.5) * spacing;
				double y = (iy - (N - 1) * 0.5) * spacing;
				double z = (iz - (N - 1) * 0.5) * spacing;

				//中心から放射状(ハリネズミ状)に方向を向ける。向きが揃っていない点があればすぐ気付ける。
				double norm = sqrt(x * x + y * y + z * z);
				double dirx = x / norm * dir_len;
				double diry = y / norm * dir_len;
				double dirz = z / norm * dir_len;

				//明るさはx方向、太さはy方向に単調増加させ、勾配の乱れをそのまま異常として視認できるようにする。
				double light = ix / double(N - 1);
				double wid = wid_min + (wid_max - wid_min) * (iy / double(N - 1));

				tree.Push(x, y, z, dirx, diry, dirz, wid, light);
			}
		}
	}
	return tree;
}

int main(int argc, char* argv[])
{
	DTree tree = GenerateTestTree();
	ADAPT_GET_PLACEHOLDERS(tree, x, y, z, dirx, diry, dirz, wid, light);

	Renderer renderer;
	InteractorStyle* inter = InteractorStyle::New();
	renderer.SetInteractorStyle(inter);
	renderer.SetBackground(0, 0, 0);

	int32_t test = 2;// 0:cylinder, 1:line, 2:tube, 3:delaunay2d, 4:label2d, 5:remove/getsingle, 6:removeall
	bool enable_silhouette = false;
	Polygon* poly = nullptr;
	if (test == 0)
	{
		//cylinder
		auto len = sqrt(square(dirx) + square(diry) + square(dirz));
		auto wid = 4 * sqrt(light % 10000) + 5;
		auto hue = z / 5000.;
		DTree e = tree | ADAPT_EXTRACT(x, y, z, dirx, diry, dirz, len, wid, hue, light);
		ADAPT_GET_PLACEHOLDERS_PF(e, e_, x, y, z, ax, ay, len, wid, hue, light);
		Cylinder* glyph = new Cylinder(1);
		glyph->SetData(e.GetRange(0_layer), position(e_x, e_y, e_z), scale(e_wid, e_len, e_wid),
					   rotation(e_ax, e_ay, 1.), color(e_light, 0.2, e_hue),
					   color_mode = ColorMode::OKLCH);

		renderer.AddActor(glyph);

		poly = glyph;
	}
	else if (test == 1)
	{
		//line
		auto xs = x - dirx * 0.5;
		auto ys = y - diry * 0.5;
		auto zs = z - dirz * 0.5;
		auto xe = x + dirx * 0.5;
		auto ye = y + diry * 0.5;
		auto ze = z + dirz * 0.5;
		auto hue = z / 5000.;
		DTree e = tree | ADAPT_EXTRACT(xs, ys, zs, xe, ye, ze, hue, light);
		ADAPT_GET_PLACEHOLDERS_PF(e, e_, xs, ys, zs, xe, ye, ze, hue, light);
		Line* line = new Line();
		line->SetData(e.GetRange(0_layer), start(e_xs, e_ys, e_zs), end(e_xe, e_ye, e_ze),
					  color(e_light, 0.2, e_hue),
					  color_mode = ColorMode::OKLCH);

		renderer.AddActor(line);
		poly = line;
	}
	else if (test == 2)
	{
		//tube
		auto xs = x - dirx * 0.5;
		auto ys = y - diry * 0.5;
		auto zs = z - dirz * 0.5;
		auto xe = x + dirx * 0.5;
		auto ye = y + diry * 0.5;
		auto ze = z + dirz * 0.5;
		auto hue = z / 5000.;
		DTree e = tree | ADAPT_EXTRACT(xs, ys, zs, xe, ye, ze, wid, hue, light);
		ADAPT_GET_PLACEHOLDERS_PF(e, e_, xs, ys, zs, xe, ye, ze, wid, hue, light);
		Tube* tube = new Tube();
		tube->SetData(e.GetRange(0_layer), start(e_xs, e_ys, e_zs), end(e_xe, e_ye, e_ze),
					  radius(e_wid), color(e_light, 0.2, e_hue),
					  color_mode = ColorMode::OKLCH);

		renderer.AddActor(tube);

		poly = tube;
	}
	else if (test == 3)
	{
		//delaunay2d
		auto hue = z / 5000.;
		DTree e = tree | ADAPT_EXTRACT(x, y, z, hue, light);
		ADAPT_GET_PLACEHOLDERS_PF(e, e_, x, y, z, hue, light);
		Delaunay2D* delaunay = new Delaunay2D();
		delaunay->SetData(e.GetRange(0_layer), position(e_x, e_y, e_z), color(e_light, 0.2, e_hue),
						  color_mode = ColorMode::OKLCH);

		renderer.AddActor(delaunay);

		poly = delaunay;
	}
	else if (test == 4)
	{
		//label2d
		DTree e = tree | ADAPT_EXTRACT(x, y, z, light, wid);
		ADAPT_GET_PLACEHOLDERS_PF(e, e_, x, y, z, light, wid);
		Label2D* label = new Label2D();
		label->SetData(e.GetRange(0_layer), position(e_x, e_y, e_z),
					   text("light={} wid={}", e_light, e_wid),
					   priority(e_wid));

		renderer.AddActor(label);
	}
	else if (test == 5)
	{
		//Glyph3D::RemoveObject/RemoveObjects/GetSingleObjectの動作確認。
		auto len = sqrt(square(dirx) + square(diry) + square(dirz));
		auto hue = z / 5000.;
		DTree e = tree | ADAPT_EXTRACT(x, y, z, dirx, diry, dirz, len, wid, hue, light);
		ADAPT_GET_PLACEHOLDERS_PF(e, e_, x, y, z, dirx, diry, dirz, len, wid, hue, light);
		Cylinder* glyph = new Cylinder(1);
		glyph->SetData(e.GetRange(0_layer), position(e_x, e_y, e_z), scale(e_wid, e_len, e_wid),
					   rotation(e_dirx, e_diry, e_dirz), color(e_light, 0.2, e_hue),
					   color_mode = ColorMode::OKLCH);

		//id=100を複製し6倍のスケールでハイライト表示しつつ、元の集合からは取り除く。
		AbstractActor* single = glyph->GetSingleObject(100);
		//glyph->RemoveObject(100);
		if (single)
		{
			static_cast<Cylinder*>(single)->SetUniformScale(25., 1000., 25.);
			static_cast<Cylinder*>(single)->SetUniformColor(1.f, 0.f, 0.f);
			renderer.AddActor(single);
		}
		glyph->RemoveObject(100);
		//まとまった範囲(id=200~249、既にid=100を除いた後の番号)をRemoveObjectsで一括削除する。
		std::vector<vtkIdType> ids;
		for (vtkIdType i = 200; i < 250; ++i) ids.push_back(i);
		glyph->RemoveObjects(ids);

		renderer.AddActor(glyph);
		poly = glyph;
	}
	else if (test == 6)
	{
		//RemoveAllObjectsの動作確認。SetData直後に全消去し、何も描画されないことを確認する。
		auto len = sqrt(square(dirx) + square(diry) + square(dirz));
		auto hue = z / 5000.;
		DTree e = tree | ADAPT_EXTRACT(x, y, z, dirx, diry, dirz, len, wid, hue, light);
		ADAPT_GET_PLACEHOLDERS_PF(e, e_, x, y, z, dirx, diry, dirz, len, wid, hue, light);
		Cylinder* glyph = new Cylinder(1);
		glyph->SetData(e.GetRange(0_layer), position(e_x, e_y, e_z), scale(e_wid, e_len, e_wid),
					   rotation(e_dirx, e_diry, e_dirz), color(e_light, 0.2, e_hue),
					   color_mode = ColorMode::OKLCH);
		glyph->RemoveAllObjects();
		renderer.AddActor(glyph);
		poly = glyph;

		//Delaunay2D/Label2DでもRemoveAllObjectsがクラッシュしないことを確認する(描画結果は目視しない)。
		DTree e2 = tree | ADAPT_EXTRACT(x, y, z, hue, light);
		ADAPT_GET_PLACEHOLDERS_PF(e2, e2_, x, y, z, hue, light);
		Delaunay2D* delaunay = new Delaunay2D();
		delaunay->SetData(e2.GetRange(0_layer), position(e2_x, e2_y, e2_z), color(e2_light, 0.2, e2_hue),
						   color_mode = ColorMode::OKLCH);
		delaunay->RemoveAllObjects();
		renderer.AddActor(delaunay);

		DTree e3 = tree | ADAPT_EXTRACT(x, y, z, light, wid);
		ADAPT_GET_PLACEHOLDERS_PF(e3, e3_, x, y, z, light, wid);
		Label2D* label = new Label2D();
		label->SetData(e3.GetRange(0_layer), position(e3_x, e3_y, e3_z),
					   text("light={} wid={}", e3_light, e3_wid), priority(e3_wid));
		label->RemoveAllObjects();
		renderer.AddActor(label);
	}
	if (enable_silhouette)
	{
		Silhouette silhouette(poly);
		silhouette.SetColor(1., 1., 1.);
		silhouette.SetLineWidth(2.);
		renderer.AddActor(std::move(silhouette));
	}
	renderer.Render();
}
