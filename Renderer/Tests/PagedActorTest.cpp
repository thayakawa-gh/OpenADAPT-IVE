#include <Renderer/Core/Renderer.h>
#include <Renderer/Actor/Line.h>
#include <vtkPropCollection.h>
#include <iostream>
#include <stdexcept>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

using namespace adapt;
using namespace adapt::renderer;

void Check(bool value, const char* message)
{
	if (!value) throw std::runtime_error(message);
}

struct TrackedLine : Line
{
	inline static int destroyed = 0;
	~TrackedLine() override { ++destroyed; }
};

struct CountedLine : Line
{
	int updates = 0;
	void Modified() override
	{
		++updates;
		Line::Modified();
	}
};

int main()
{
#ifdef _MSC_VER
	// MSVCのアサートをダイアログではなくCTestの標準エラー出力で確認する。
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
	try
	{
		DTree tree;
		ADAPT_D_ADD_LAYER(tree, page, I32);
		ADAPT_D_ADD_LAYER(tree, x, F64);
		tree.VerifyStructure();
		tree.Push(int32_t(0));
		tree.Push(int32_t(1));
		tree[0].Push(0.0);
		tree[1].Push(100.0);
		ADAPT_GET_PLACEHOLDERS(tree, x);
		{
			std::unique_ptr<AbstractPagedActor> initial(MakePagedActorAt<CountedLine>(Bpos{ 1 },
				[](CountedLine*) {}, tree, 0_layer, start(x, 0., 0.), end(x + 1., 1., 1.), color(1., 0., 0.)));
			Check(initial->GetCurrentPage() == 1 && initial->GetActor()->GetXrange().first == 100.,
				"initial page uses the requested branch");
			Check(static_cast<CountedLine*>(initial->GetActor())->updates == 1, "initial geometry is built once");
		}
		auto init = [](TrackedLine* line) { line->SetLineWidth(3); };
		auto make = [&] { return MakePagedActor<TrackedLine>(init, tree, 0_layer,
			start(x, 0., 0.), end(x + 1., 1., 1.), color(1., 0., 0.)); };
		{
			Renderer renderer;
			auto window = vtkRenderWindow::New();
			window->SetOffScreenRendering(1);
			window->SetSize(100, 100);
			renderer.SetRenderWindow(window);
			auto paged = make();
			auto actor = paged->GetActor();
			auto prop = const_cast<vtkProp*>(actor->GetActor_const());
			Check(paged->GetNumOfPages() == 2, "page count");
			Check(renderer.AddPagedActor(paged) == 0, "add index");
			Check(renderer.AddPagedActor(paged) == 0, "duplicate add");
			Check(renderer.GetActors().empty() && renderer.GetPagedActors().size() == 1, "separate ownership");
			Check(renderer.GetAllActors().size() == 1, "combined actors");
			bool rejected = false;
			try { renderer.AddActor(actor); } catch (const std::invalid_argument&) { rejected = true; }
			Check(rejected, "double ownership rejected");
			renderer.SetOpacityAll(0.5f);
			renderer.SetLightingAll(false);
			paged->ShowNextPage();
			Check(paged->GetActor() == actor && actor->GetActor_const() == prop, "stable page actor");

			Check(renderer.GetRange()[0].first == 100., "page bounds");
			Check(static_cast<Line*>(actor)->GetOpacity() == 0.5f, "persistent opacity");
			Check(!static_cast<Line*>(actor)->GetLighting(), "persistent lighting");
			renderer.Render(false);
			auto axes = vtkCubeAxesActor::SafeDownCast(renderer.GetRenderer()->GetViewProps()->GetItemAsObject(0));
			Check(axes && axes->GetBounds()[0] == 100., "render updates axes");
			paged->ShowPrevPage();
			window->Render(); // Exercise the direct VTK rendering path.
			Check(axes->GetBounds()[0] == 0., "direct render updates axes");
			Check(renderer.GetRange()[0].first == 0., "previous page bounds");
			auto ordinary = new Line;
			renderer.AddActor(ordinary);
			renderer.RemoveAllActors();
			Check(renderer.GetRenderer()->HasViewProp(prop), "ordinary removal preserves paged prop");
			Check(renderer.GetRenderer()->GetViewProps()->GetNumberOfItems() == 3, "axes and legend preserved");
			paged->ShowPage(1);
			tree.Pop();
			paged->Update();
			Check(paged->GetNumOfPages() == 1 && paged->GetCurrentPage() == 0, "shrink clamps page");
			tree.Pop();
			paged->Update();
			Check(paged->GetNumOfPages() == 0, "empty update clears pages");
			Check(renderer.GetRange()[0] == std::pair<double, double>{-1., 1.}, "empty range");
			renderer.Refresh();
			tree.Push(int32_t(2));
			tree[0].Push(20.0);
			paged->Update();
			Check(paged->GetCurrentPage() == 0 && renderer.GetRange()[0].first == 20., "repopulate pages");
			renderer.ExcludePagedActor(paged);
			Check(!renderer.GetRenderer()->HasViewProp(prop) && TrackedLine::destroyed == 0, "exclude keeps ownership");
			renderer.AddPagedActor(paged);
			renderer.RemovePagedActor(std::size_t(0));
			Check(TrackedLine::destroyed == 1, "remove deletes actor once");
			auto a = make(), b = make();
			renderer.AddPagedActors({a, b});
			auto remaining = new Line;
			renderer.AddActor(remaining);
			renderer.ExcludeAllPagedActors();
			Check(renderer.GetRenderer()->HasViewProp(const_cast<vtkProp*>(remaining->GetActor_const())), "paged exclusion preserves ordinary actor");
			Check(TrackedLine::destroyed == 1, "exclude all does not delete");
			renderer.AddPagedActors({a, b});
			renderer.RemoveAllPagedActors();
			Check(TrackedLine::destroyed == 3, "remove all deletes");
			renderer.ExcludeAllActors();
			delete remaining;
			Check(renderer.GetRenderer()->GetViewProps()->GetNumberOfItems() == 2, "all operations preserve decorations");
			renderer.EnableDepthPeeling(true);
			Check(window->GetMultiSamples() == 0, "depth peeling disables multisampling");
			renderer.AddPagedActor(make());
		}
		Check(TrackedLine::destroyed == 4, "renderer destructor deletes paged actors");
		std::cout << "PagedActor regression tests passed\n";
		return 0;
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << '\n';
		return 1;
	}
}
