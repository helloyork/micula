# Local drag and drop

A drag uses the source and targets in one Windows `Surface`. Put the application item ID in
`LocalDrag::id` and any copyable application data in `LocalDrag::data`.

## Sources

Call `Widget::ArmDrag` from `OnPress`. A release before the drag threshold follows normal
click handling. The second qualifying mouse click calls `OnDoubleClick`, whose default calls
`OnClick`. When the drag takes over, `OnPressCanceled` ends the ordinary press. Release
of the resulting drag goes through the drop callback.

Mouse drags can start with the left, middle, right, X1 or X2 button. Override
`AcceptsMouseButton` on the source widget to opt in to an additional button.
`OnPress(x, y, button)` receives the button and forwards to the existing two-argument
callback by default. A claimed right press uses the same capture path as a left press.
Unclaimed right clicks keep their context menu behavior. Only the initiating button
can release the drag.

Check `DragPosition::button` from preview or drop callbacks. Touch and pen contact
report `MouseButton::None`. Override `OnClick(MouseButton)` to handle clicks with
additional buttons if a drag never starts.

`LocalDrag::threshold` is a distance in DIPs for mouse, pen and `TouchDrag::Handle`.
Use `TouchDrag::Hold` for a stationary touch pickup. Movement before the hold has elapsed
lets normal touch scrolling take the gesture. The default, `TouchDrag::Disabled`, leaves
touch input with the control. Set `axis` and optional `bounds` to constrain the preview.

`lift` draws `visual` above the page while preserving its logical position in the tree.
With no `visual`, it uses the pressed widget. Use `paint` to draw a custom preview
or decorate a lifted widget. Use `feedback` for arrows and other indicators in the
source window. Feedback keeps its own opacity.
Use `valid` to check whether the application item still matches its state at pickup.

## Desktop previews

Set `LocalDrag::desktopOverlay` to draw the preview in a transparent desktop window.
It passes pointer input through and uses the DPI of the monitor at the preview's grab point.
As the preview resizes across monitors, the grab point stays on the same screen pixel.
Drop targets still belong to the source surface.

`previewOpacity` applies to the preview as a group. It defaults to `1.0f`, and `0.0f`
hides the preview. The preview's own colors and images keep their alpha. With the desktop overlay enabled, the preview is clipped to
`DragPosition::preview`. The preview is drawn inside the source window if the desktop
window cannot present it.

Supply `desktopFeedbackBounds` to draw `feedback` in a separate desktop overlay.
Return the full region the indicator can paint in source-window DIPs, including its
stroke and arrowheads. Leave `feedback` empty to hide the indicator.

Applications can also use `Overlay` from `micula/overlay.h` directly. Call `Present`
on the owner window's UI thread with physical screen bounds, a DPI and a draw callback.
The callback receives a Direct2D context and brush for overlay-local DIPs.

## Targets and coordinates

Override `Widget::QueryDrop` on a slot or its container. The surface queries the widget
under the pointer, then its ancestors until one returns a `LocalDrop`. Returning an empty
optional leaves the decision to an ancestor. A returned offer with an empty `commit`
shows a rejected candidate. Calculate the offer from the current application state each time.
Apply moves, swaps or inventory rules inside `commit`. The surface re-queries on release
and clears the drag before invoking the accepted callback once. Escape, lost capture and
removal of a participant cancel the drag.

`Surface::DragState()` provides the current positions and `Surface::DragSource()` provides
the source while a press is prepared or dragging. `Surface::DragTarget()` identifies the
widget providing the current candidate. Copy any values you need after dispatch.
Drag geometry uses client DIPs. Use `Surface::DrawnBox(widget)` to convert a target
widget's visible placement into that coordinate system.

| Field on `DragPosition` | Coordinates |
| --- | --- |
| `press`, `pointer` | Initial press and latest raw pointer |
| `origin`, `preview` | Initial visual bounds and current constrained visual bounds |
| `previewAnchor` | Initial grab point translated with the preview |
| `target` | Candidate ID, bounds, snap anchor and acceptance, when there is a candidate |
| `desktopPreview` | Screen pixel bounds of the last presented desktop frame, when present |

The `feedback` callback receives this geometry after the preview is presented. Draw an arrow
from the center of `origin` to the accepted `target->anchor`, or to the center of the
visible preview when the arrow is unsnapped. The final drop geometry is passed to `commit`.

## Vertical sorting

Add visible rows to `SortableStack`. A grip calls `BeginReorder(grip, row)` from
`OnPress`. Use `IndexOf` and `Move(from, to)` for arrow buttons. Update and persist
the application order through `on_move`. It runs after the logical order changes,
with the original and final indices. The preview keeps the first or last slot open when
the pointer moves past that edge. Releasing outside the list cancels the reorder.
`IsLifted` and `FrontChild` can identify the cards that need an opaque background over their neighbors.

The `micula-local-drag` example contains a pair of item grids and a sortable card
list in a scroll view. The grids let you toggle desktop previews, translucency and arrows.
