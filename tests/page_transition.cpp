#include <micula/navigation_view.h>

#include <cstdio>
#include <cstdlib>

using namespace micula;

static void Check(bool condition, const char *message) {
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
}

struct Page : View {
    bool Focusable() const override { return true; }
};

int main() {
    Animations(true);
    Surface surface;
    surface.content = std::make_unique<View>();
    auto *root = surface.content.get();
    root->host = &surface;
    root->rect = Rect(0, 0, 600, 400);
    auto *host = root->Add(new PageHost());
    host->rect = Rect(40, 30, 400, 240);
    auto *settings = host->AddPage(new Page());
    auto *advanced = host->AddPage(new Page());
    auto *other = host->AddPage(new Page());
    const auto arrange = [&] { ArrangeSubtree(root, surface.fonts); };

    Check(host->Show(settings), "first page must be accepted");
    arrange();
    Check(host->Clips() && !host->Animating() && surface.HitTest(50, 40) == settings,
          "first page is immediately visible and interactive");
    surface.SetFocusTo(settings);
    host->Show(advanced);
    arrange();
    Check(host->Current() == advanced && !settings->visible && !surface.focused,
          "outgoing page must leave input and focus immediately");
    Check(advanced->VisualBounds().left == 400.0f && advanced->rect.left == 0.0f,
          "right slide must start outside the viewport before the first tick");
    Check(surface.HitTest(50, 40) == host && surface.HitTest(450, 40) == nullptr,
          "no outgoing hit and no incoming hit outside the viewport");
    Check(!host->Show(advanced) && host->Animating(), "reselecting must keep the transition");
    host->Tick(0.16f);
    const auto shifted = advanced->VisualBounds();
    const float x = host->rect.left + shifted.left + 10.0f;
    Check(shifted.left > 0.0f && shifted.left < 200.0f && surface.HitTest(x, 40) == advanced,
          "hit testing must follow the visible incoming page");
    Check(std::fabs(surface.LocalPoint(advanced, x, 40).x - 10.0f) < 0.01f,
          "pointer coordinates must include the presentation offset");

    host->Show(other, PageTransition::Slide, { 1.0f, -1.0f });
    arrange();
    const auto diagonal = other->VisualBounds();
    Check(diagonal.left == 240.0f && diagonal.top == -240.0f && !advanced->visible,
          "diagonal switches must preserve their angle in a rectangular viewport");
    host->Remove(advanced);
    host->Tick(0.35f);
    Check(!host->Animating() && SameRect(other->rect, other->VisualBounds()),
          "an interrupted transition must settle after the departing page is removed");

    host->opacity = 0.75f;
    host->Show(settings, PageTransition::Entrance);
    arrange();
    Check(settings->VisualBounds().top == kPageRise && host->PaintOpacity() == 0.0f,
          "legacy entrance starts with a short rise and a transparent page");
    Animations(false);
    host->Tick(0.0f);
    Check(!host->Animating() && host->PaintOpacity() == 0.75f &&
          SameRect(settings->rect, settings->VisualBounds()), "reduced motion must finish the effect");
    host->Show(other, PageTransition::Slide, PageHost::FromLeft);
    arrange();
    Check(!host->Animating() && SameRect(other->rect, other->VisualBounds()),
          "reduced motion must also skip new slides");

    Animations(true);
    NavigationView nav;
    nav.rect = Rect(0, 0, 600, 400);
    nav.transition = NavigationView::Transition::Slide;
    auto *home = nav.AddPage({ {}, L"Home" }, new Page());
    auto *footer = nav.AddFooter({ {}, L"Footer" }, new Page());
    auto *detail = nav.AddPage({ {}, L"Details" }, new Page());
    ArrangeSubtree(&nav, surface.fonts);
    Check(nav.children.size() == 2 && nav.content->parent == &nav && nav.pane->parent == &nav &&
          home->parent == nav.content && detail->parent == nav.content && footer->parent == nav.content,
          "page host and sidebar are siblings, and pages are direct children of the host");
    Check(nav.content->Clips() && !nav.content->Animating(), "navigation clips its page at rest");
    Check(nav.Select(2) && nav.content->Current() == footer, "footer must follow the main rows");
    ArrangeSubtree(&nav, surface.fonts);
    Check(footer->VisualBounds().top > footer->rect.top, "later rows enter from below");
    Check(nav.Select(1) && nav.content->Current() == detail, "pane must select the main row");
    ArrangeSubtree(&nav, surface.fonts);
    Check(detail->VisualBounds().top < detail->rect.top && !home->visible,
          "earlier rows enter from above");

    std::puts("PASS: retained pages, horizontal and diagonal slides, pane order, input and reduced motion");
}
