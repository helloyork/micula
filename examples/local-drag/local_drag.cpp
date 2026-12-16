#include <micula/micula.h>

#include <array>

using namespace micula;

namespace {

PointF Center(RectF box) {
    return {(box.left + box.right) * 0.5f, (box.top + box.bottom) * 0.5f};
}

void CenteredLabel(const Painter &p, const std::wstring &text, RectF box, ColorF color) {
    const float width = p.MeasureWidth(text, p.font->body);
    box.left += (std::max)(0.0f, (Width(box) - width) * 0.5f);
    p.Text(text, box, p.font->body, color);
}

enum class DropKind { Move, Swap, Reject };

ColorF DropColor(const Palette &palette, DropKind kind) {
    switch (kind) {
    case DropKind::Move: return palette.accent;
    case DropKind::Swap: return palette.textPrimary;
    case DropKind::Reject: return Rgb(palette.dark ? 0xFF99A4 : 0xB42338);
    }
    return palette.textPrimary;
}

void DrawArrow(const Painter &p, PointF start, PointF end, std::optional<DropKind> kind) {
    const float length = std::hypot(end.x - start.x, end.y - start.y);
    const auto color = kind ? DropColor(*p.pal, *kind) : p.pal->textSecondary;
    if (kind == DropKind::Reject) {
        p.Line(start.x, start.y, end.x, end.y, color, 2);
        p.Line(end.x - 5, end.y - 5, end.x + 5, end.y + 5, color, 2);
        p.Line(end.x - 5, end.y + 5, end.x + 5, end.y - 5, color, 2);
        return;
    }
    if (length <= 12) return;
    const float dx = (end.x - start.x) / length, dy = (end.y - start.y) / length;
    const auto head = [&](PointF tip, float x, float y) {
        p.Line(tip.x, tip.y, tip.x - x * 10 + y * 5, tip.y - y * 10 - x * 5, color, 2);
        p.Line(tip.x, tip.y, tip.x - x * 10 - y * 5, tip.y - y * 10 + x * 5, color, 2);
    };
    p.Line(start.x, start.y, end.x, end.y, color, 2);
    head(end, dx, dy);
    if (kind == DropKind::Swap) head(start, -dx, -dy);
}

struct Item {
    unsigned id;
    std::wstring name;
};

struct Inventory {
    struct Slot {
        std::optional<Item> item;
        bool locked{};

        DropKind DropFeedback() const {
            if (locked) return DropKind::Reject;
            return item ? DropKind::Swap : DropKind::Move;
        }
    };
    std::array<Slot, 8> slots;
    bool desktopPreview = true;
    bool translucentPreview = true;
    bool showArrows = true;
};

struct ItemDrag {
    Inventory *inventory;
    std::size_t from;
};

struct SlotView : Widget {
    Inventory &inventory;
    std::size_t index;
    Label &status;

    SlotView(Inventory &model, std::size_t at, Label &message)
        : inventory(model), index(at), status(message) {
        accessibleName = L"Slot " + std::to_wstring(index + 1);
    }

    void OnClick() override { status.SetText(L"Clicked " + accessibleName); }
    void OnDoubleClick() override { status.SetText(L"Double-clicked " + accessibleName); }
    bool AcceptsMouseButton(MouseButton button) const override {
        return button == MouseButton::Middle || Widget::AcceptsMouseButton(button);
    }

    static void PaintItem(const Painter &p, RectF box, const std::wstring &name, bool opaqueFill = false) {
        auto fill = Mix(p.pal->windowBg, p.pal->controlBgPressed, 0.7f);
        if (opaqueFill) fill.a = 1.0f;
        p.FillRound(box, 6, fill);
        p.StrokeRound(box, 6, p.pal->textSecondary);
        CenteredLabel(p, name, box, p.pal->textPrimary);
    }

    PointF ArrowEnd(const DragPosition &at) const {
        if (at.target && at.target->accepted) return at.target->anchor;
        if (at.desktopPreview) {
            const auto &box = *at.desktopPreview;
            POINT origin{};
            if (ClientToScreen(surface()->hwnd, &origin)) {
                const float scale = surface()->scale();
                return {(box.left + (box.right - box.left) * 0.5f - origin.x) / scale,
                        (box.top + (box.bottom - box.top) * 0.5f - origin.y) / scale};
            }
        }
        return Center(at.preview);
    }

    void OnPress(float, float) override {
        const auto &slot = inventory.slots[index];
        if (!slot.item || slot.locked) return;
        LocalDrag drag;
        drag.id = slot.item->id;
        drag.data = ItemDrag{&inventory, index};
        drag.touch = TouchDrag::Hold;
        drag.desktopOverlay = inventory.desktopPreview;
        drag.previewOpacity = inventory.translucentPreview ? 0.5f : 1.0f;
        drag.valid = [this, id = drag.id] {
            const auto &item = inventory.slots[index].item;
            return item && item->id == id && !inventory.slots[index].locked;
        };
        drag.paint = [name = slot.item->name](const Painter &p, const DragPosition &at) {
            PaintItem(p, at.preview, name, true);
        };
        if (inventory.showArrows) {
            drag.feedback = [this](const Painter &p, const DragPosition &at) {
                std::optional<DropKind> kind;
                if (at.target && at.target->id < inventory.slots.size())
                    kind = at.target->accepted ? inventory.slots[at.target->id].DropFeedback() : DropKind::Reject;
                DrawArrow(p, Center(at.origin), ArrowEnd(at), kind);
            };
            drag.desktopFeedbackBounds = [this](const DragPosition &at) {
                const auto start = Center(at.origin), end = ArrowEnd(at);
                constexpr float margin = 12.0f;
                return RectF{(std::min)(start.x, end.x) - margin, (std::min)(start.y, end.y) - margin,
                             (std::max)(start.x, end.x) + margin, (std::max)(start.y, end.y) + margin};
            };
        }
        ArmDrag(std::move(drag));
    }

    std::optional<LocalDrop> QueryDrop(const LocalDrag &drag, const DragPosition &) override {
        const auto *item = std::any_cast<ItemDrag>(&drag.data);
        if (!item || item->inventory != &inventory || item->from == index) return {};
        const auto box = surface()->DrawnBox(this);
        LocalDrop offer{index, box, Center(box), {}};
        if (!inventory.slots[index].locked) {
            offer.commit = [this, from = item->from](const auto &, const auto &) {
                const bool swap = inventory.slots[index].item.has_value();
                std::swap(inventory.slots[from].item, inventory.slots[index].item);
                status.SetText(swap ? L"Swapped items" : L"Moved item");
            };
        }
        return offer;
    }

    void Paint(const Painter &p) override {
        const auto *drag = surface()->DragSource();
        const auto *at = surface()->DragState();
        const auto *itemDrag = drag ? std::any_cast<ItemDrag>(&drag->data) : nullptr;
        const auto &slot = inventory.slots[index];
        const bool active = itemDrag && itemDrag->inventory == &inventory && at->phase == DragPhase::Dragging;
        p.FillRound(rect, 6, pressed ? p.pal->controlBgPressed : p.pal->cardBg);
        if (slot.item && (!active || itemDrag->from != index)) PaintItem(p, rect, slot.item->name);
        if (slot.locked)
            CenteredLabel(p, L"Locked", rect, p.pal->textSecondary);
        if (active && surface()->DragTarget() == this) {
            p.StrokeRound(rect, 6, DropColor(*p.pal, slot.DropFeedback()), 2);
        } else {
            p.StrokeRound(rect, 6, p.pal->cardStroke);
        }
    }
};

struct SortCard : Card {
    using Card::Card;
    Button *up{}, *down{};

    ColorF Background(const Palette &palette) const override {
        const auto &list = *static_cast<SortableStack *>(parent);
        if (!list.IsLifted(*this) && list.FrontChild() != this) return Card::Background(palette);
        const auto fill = Card::Background(palette);
        auto solid = Mix(palette.windowBg, fill, fill.a);
        solid.a = 1;
        return solid;
    }
};

struct Grip : Widget {
    micula::Want Measure(const Room &room) const override {
        return {Axis::Fixed(24), Axis::Fixed(room.spec->controlH)};
    }
    Grip() { accessibleName = L"Drag to reorder"; }
    void OnPress(float, float) override {
        auto &card = *parent->parent;
        static_cast<SortableStack *>(card.parent)->BeginReorder(*this, card);
    }
    void Paint(const Painter &p) override {
        const Glyph grip(L"\uE76F");
        auto bounds = rect;
        bounds.left += (Width(rect) - p.MeasureWidth(grip, p.font->icon)) * 0.5f;
        p.Text(grip, bounds, p.font->icon, p.pal->textSecondary);
    }
};

struct Demo : Window {
    Inventory inventory;
    const wchar_t *ClassName() const override { return L"MiculaLocalDrag"; }
    const wchar_t *Title() const override { return L"Micula – App drag and drop"; }

    void Build() {
        auto *root = EnsureContent();
        auto *stack = new StackLayout();
        stack->padX = 0;
        root->SetLayout(stack);
        auto *page = root->Add(new ScrollView());
        page->Add(new PageTitle(L"Drag and drop"));
        auto *status = page->Add(new Label(L"Drag with the left or middle button. Touch and hold to pick up an item."));
        auto *previewOptions = page->Add(new View());
        previewOptions->SetLayout(new RowLayout());
        previewOptions->Add(new ToggleSwitch(L"Desktop preview", inventory.desktopPreview,
            [this](bool on) { inventory.desktopPreview = on; }));
        previewOptions->Add(new ToggleSwitch(L"Translucent preview", inventory.translucentPreview,
            [this](bool on) { inventory.translucentPreview = on; }));
        previewOptions->Add(new ToggleSwitch(L"Show arrows", inventory.showArrows,
            [this](bool on) { inventory.showArrows = on; }));
        inventory.slots[0].item = Item{1, L"Sword"};
        inventory.slots[2].item = Item{2, L"Shield"};
        inventory.slots[4].item = Item{3, L"Potion"};
        inventory.slots[7].locked = true;
        auto *grids = page->Add(new View());
        grids->SetLayout(new RowLayout());
        for (std::size_t group = 0; group < 2; ++group) {
            auto *column = grids->Add(new View());
            auto *layout = new StackLayout();
            layout->padX = 0;
            column->SetLayout(layout);
            column->Add(new Heading(group ? L"Inventory" : L"Container"));
            auto *grid = column->Add(new View());
            auto *cells = new CustomLayout([](auto *host, const auto &, const auto &box) {
                const float cell = Width(box) * 0.5f;
                for (std::size_t i = 0; i < host->children.size(); ++i)
                    host->children[i]->rect = Rect(box.left + cell * (i % 2), box.top + 56 * (i / 2), cell - 6, 50);
            });
            cells->measure = {Axis::Fixed(218), Axis::Fixed(112)};
            grid->SetLayout(cells);
            for (std::size_t i = 0; i < 4; ++i) grid->Add(new SlotView(inventory, group * 4 + i, *status));
        }
        page->Add(new Heading(L"Card order"));
        page->Add(new ToggleSwitch(L"Animations", Animations(), [](bool on) { Animations(on); }));
        auto *rows = page->Add(new SortableStack());
        const auto updateArrows = [rows] {
            for (std::size_t i = 0; i < rows->children.size(); ++i) {
                auto &card = static_cast<SortCard &>(*rows->children[i]);
                card.up->enabled = i > 0;
                card.down->enabled = i + 1 < rows->children.size();
            }
        };
        for (const auto *name : {L"English", L"Japanese", L"Chinese", L"Korean", L"French", L"German"}) {
            auto *row = rows->Add(new SortCard(name, L""));
            auto *actions = row->Set(new View());
            actions->SetLayout(new RowLayout());
            const auto addArrow = [&](bool up) {
                auto *button = actions->Add(new Button(L"", ButtonStyle::Subtle, [rows, row, up] {
                    const auto from = rows->IndexOf(row);
                    if (!up || from) rows->Move(from, up ? from - 1 : from + 1);
                }));
                button->glyph = Glyph(up ? L"\uE74A" : L"\uE74B");
                button->accessibleName = up ? L"Move up" : L"Move down";
                return button;
            };
            row->up = addArrow(true);
            row->down = addArrow(false);
            actions->Add(new Grip());
        }
        updateArrows();
        rows->on_move = [updateArrows](std::size_t, std::size_t) { updateArrows(); };
    }
};

}  // namespace

int wmain() {
    Demo demo;
    demo.Build();
    return demo.Create(650, 730, true, nullptr) ? demo.Run() : 1;
}
