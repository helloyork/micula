# Changelog

Notable changes, by release. The format is [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and the versions are [Semantic Versioning](https://semver.org/spec/v2.0.0.html) as far as a 0.x
library can be: a minor version may break.

## [Unreleased]

### Added

- Optional Android debug icon-font input through `micula.iconFont`; default APKs,
  release builds and the library AAR do not contain the private font asset.
- Android C++ application factories, lifecycle hooks and weak cross-thread UI dispatch;
  a native C++ demo and an experimental landscape AlasViewer host reuse shared pages.
- Android C++ TextBox subset backed by system text services: multiline colored/bold
  runs, UTF-16 selection mapping, copy/scroll and basic editing/commit callbacks.
- Android tablet demo displays actual Micula draw FPS, average/maximum CPU draw
  time and display refresh rate without forcing the retained tree to redraw.
- Experimental Android Canvas/text backend, Kotlin View/DSL AAR and adaptive tablet demo,
  plus portable value types and `micula::core`. Windows SDK types remain aliases on Windows.
  Android is a subset; TextBox parity and desktop menus remain incomplete, and Linux
  currently has core-only support. See `docs/portability.md` and `android/README.md`.
- Android Kotlin NavigationView pages/footer and retained selection/pane state; the tablet
  demo now follows the original settings example with card-based controls. The host clears
  editing focus and requests IME dismissal when tapping outside a field or changing pages.
- Windows supports global shortcut registration and serializable key combinations.
  Shortcut controls display editable or read-only keycaps, with a recording dialog
  that supports reset, clear, configurable modifier requirements, and conflict warnings.

- Windows menus support right-aligned anchors for toolbar buttons.
- Windows menus can use a smaller vertical work-area inset for notification area buttons.

- Dropdowns can show optional icons in the collapsed control and its option list.

- Windows form layers can clear focus when the user presses blank space inside the layer.

- Windows ImageView supports width and height decode limits, worker-thread
  decoding with `DecodeImage`, and UI-thread upload of decoded `ImagePixels`.
- Windows surfaces provide a bounded image cache and explicit path invalidation
  for refreshing replaced files or retrying failed loads.

### Fixed

- Android form layers honor `blurOnBlankPress` when blank panel space is pressed.
- Android debug icon-font generation declares its asset dependency for both packaging and Lint.
- Flyout transitions keep the frame loop awake even when the reveal is still empty. Backdrop presses dismiss a layer only after it has fully appeared, and closing a layer schedules its removal.
- Context menus and their submenus follow the owner window while it moves.
- Menu rows clear pointer hover over separators, padding, and outside the menu.
- Desktop-owned menus also clear pointer hover when the owner receives the next pointer move.
- Windows tooltips can describe disabled controls without making them interactive.

- Disabled toggle switches retain a muted accent when switched on.

- Android text indexing caches UTF-16 offsets per revision instead of rescanning
  long logs for every styled range and selection callback. Native editors are
  placed once per paint, hidden editors skip layout, and bounds reads during
  painting reuse the host's node index.
- Android animation frames follow vsync instead of adding a 16ms wait after
  drawing; delayed non-animation timers retain their requested delay.
- Android C++ TextBox adds independent `wordWrap` / `SetWordWrap`; disabling it
  preserves explicit newlines and reuses text layout across viewport width changes.
  Log samples use no wrap, resize continuously and accept live updates during
  navigation animations. The temporary animation-time text/layout freeze is removed.
  Read-only span sets are replaced together, and provisional height measurements
  are cached; unwrapped height uses line counts without a wrapped-layout query.
- Android multiline read-only text adds finger-drag inertia with touch-to-stop.
  Console box-drawing glyphs keep monospace cells across font fallback, and CRLF
  does not add a visible column; text, styles and selection indices are retained.
- Android editors now draw their background, 1-DIP translucent outline and focused
  bottom edge with Micula's Palette/Painter instead of an opaque native rectangle.
  Native editing focus and pointer hover feed the shared visual states.
- Android drop-down popup rows show their pressed fill while held without hover;
  releasing/cancelling the press clears it. Windows drawing and wheel actions are unchanged.
- Android forwards vertical pointer-wheel events to the widget under the pointer
  and its scroll containers, including Shift state. Drop-down lists reuse the original
  Windows wheel-to-select behavior, with Shift scrolling the list; no platform-specific
  drop-down wheel behavior is introduced.
- Android forwards pen/mouse hover to the shared pointer tree; SideNav press
  feedback also works without prior hover on touch devices, including Windows.
- Android icon text follows Painter's left alignment so pre-centered glyphs,
  including the navigation toggle, are not shifted a second time.
- Android uses the shared desktop design metrics again: 32-unit controls, 64-unit
  minimum cards and 36-unit navigation rows. Native fields no longer add extra height.
  An optional per-view icon font replaces the vector subset when supplied by the app.

## [0.13.0] - 2026-11-22

### Added

- ImageView displays a static file image centered at its original aspect ratio, with fixed layout dimensions and an optional decode-width limit.

- App exposes Step, WantsFrame, WaitFrame, Finish and ExitCode for integration with external event loops.

- `CardGroup` and `CardExpander` compose existing cards with coordinated corners, configurable
  gutters, clipped batch transitions and retained content, keyboard navigation and UIA support.
- `StackLayout::maxWidth` optionally centres a bounded content column. The `micula-cards` example
  demonstrates the controls and provides headless behaviour checks and Direct2D rendering.
- **`micula/icon.h`: `Icon`, and `IconShape` for an icon a page draws itself.** `Icon` is what a
  control holds in an icon slot -- 24 bytes, a pointer and a share of a count, copyable -- and a
  page with an icon of its own subclasses `IconShape` and hands it over as
  `card->icon = std::make_shared<Badge>()`. `Paint` and `Width` are asked with the `Painter` of the
  frame and with the icon format the control picked, so a shape never decides how big an icon is.
  It is the shape that is subclassed rather than `Icon` because an `Icon` is kept by value, and a
  virtual override does not survive being copied into one.
- **`Card(Icon, line, under)`**, which is the constructor the old type could not have: see Changed.
- **Icon sets: an ordered table, and an index that lives in the slot.** `glyph::Set`, and the
  families named the way Microsoft names them -- `battery`, `mobBattery`, `verticalBattery`,
  `bandBattery`, plus `align` and `speed` -- turn "one of eleven" into a table lookup instead of
  a code point plus an offset, which is the only thing that works when a ramp is drawn across
  three ranges and its last level sits *before* its first. `card->icon = glyph::battery::Levels;`
  and then `card->icon.Face(percent / 10);` An `Icon` is still 24 bytes, because the index lives
  in the one allocation a set slot makes.
- **`tools/glyphaudit.ps1`** checks `glyphs.h` against Microsoft's two published icon tables:
  every trailing name against the name for that code point, and every grouped family for members
  it might have missed.
- **`tools/glyph-names.csv`: the names, copied into the repository.** 1578 code points with the
  name each of Microsoft's tables gives them, which is the only place a name can come from -- both
  icon fonts have an empty `post` table and carry none. `glyphpicker.ps1` labels a hovered cell
  with it (`U+E733 Blocked (仅 Fluent)`, and `无字形` where the installed font has no glyph), and
  `glyphaudit.ps1 -WriteNames` regenerates the copy, failing when it no longer matches.
- **`HasFluentIcons()`, `HasGlyph()` and `MICULA_IS_WIN11`: what the running machine can draw.**
  The glyphs Segoe MDL2 Assets does not have -- the six connection-animation frames, `SpeedHigh2`,
  two of the battery "unknown" glyphs -- cannot be gated at compile time, because the font is not
  shipped with the program: a build made on Windows 11 runs on Windows 10, where the glyph is not
  there. `HasGlyph(glyph)` asks the installed font whether it draws a code point and keeps the
  answer; `MICULA_IS_WIN11` is `HasFluentIcons()` spelled short, for a page that only wants one
  fallback line. `glyph::animated` is the first family that needs it.

### Changed

- **Esc no longer closes a window.** It reaches the page's `OnCancel()`, which does nothing unless
  the page overrides it: a window that disappears because Esc was pressed in the middle of typing
  is not what a desktop program does, and most pages want Esc for something of their own. The few
  that do want it write `void OnCancel() override { Close(); }`, and `Window::Close()` is new --
  the same question the title bar's close button asks, so a page no longer posts `WM_CLOSE` to
  `hwnd` itself. A layer's Esc is unchanged, and dialogs and flyouts still close on it.
- **An icon is a type, not a string.** The constants in `glyphs.h` are `Glyph` now -- still one
  pointer, still `constexpr`, so nothing got heavier -- and nothing converts to one from a
  `const wchar_t *`. The slots that hold an icon (`Card::icon`, `Button::glyph`,
  `NavItem::glyph`, a menu row's `icon`, and the `icon` parameter of `Menu::Item` and
  `Menu::Check`) take an `Icon`, which a `Glyph` builds implicitly; a page that has to name a code
  point of its own writes `Glyph(L"\ue713")`, and `nullptr` still means "none". What this buys is
  `Card(Icon, line, under)`: with a bare pointer in the slot,
  `Card(L"Clean up", L"Every week")` is an *exact* match for the icon constructor -- the first of
  two strings landing in the icon slot -- and no arrangement of overloads can make it not be.
  `Icon g = L"\ue713"` and `menu.Item(L"Copy", L"\ue8c8")` no longer compile, on purpose.

### Fixed

- ToggleSwitch knob taps tolerate stationary and jittery pointer updates without suppressing clicks.

- SideNav rows display pressed feedback for touch input without requiring hover.

- DropDown preserves whole-row viewport capacity at both list ends and animates marker movement when scrolling is clamped.

- File-font loading compiles with both Microsoft and MinGW DirectWrite headers.
- UIA bounds follow moving clip containers, and cached Value providers report unavailable elements.
- **A text field no longer flashes light as it takes or loses the caret.** `Mix` interpolates a
  colour's channels independently, which is right for the pairs it was written for: each is one
  colour at two opacities, and cross-fading those is cross-fading an opacity. Dark mode's focused
  fill is not one of them -- the resting field is white at six percent and the focused one is
  `#1E1E1E` at seventy -- so halfway through the transition the pigment was still most of the way
  to white while the alpha had climbed to 38%, and the page showed through the result. Composited,
  that mid state is a third brighter than either end, which on a dark page reads as a flash of
  white twice per visit to the field. **`MixOver`** is the interpolation that pair wants: each end
  weighted by its own opacity, then divided back out by the alpha the blend ended with, so the
  result never leaves the range between the two ends and no backdrop has to be known.

## [0.12.0] - 2026-10-08

### Added

- **A field can be told what may go into it.** `TextBox::filter` takes a character or leaves it,
  `validate` answers what the text stands at with an `Acceptable`, `Intermediate` or `Invalid` -- the
  middle one being the state a *prefix* of something valid is in, without which an address or a
  duration can never be typed at all -- and `maxLength` says how much the field will hold, zero for
  no limit. Where WinUI's own `MaxLength` leaves pasted text alone, these apply to the keyboard, the
  clipboard and `SetText` alike: a rule that only the keyboard obeys is not a rule.
- **`TextBox::onRefused`,** told with a `Refusal` and the text that was offered, so a page can say
  why instead of leaving somebody typing into a field that silently eats keystrokes. It is called
  once per attempt -- a paste of a hundred refused characters is one thing that happened -- and when
  the validator's answer *becomes* `Invalid`, because a page wants to say it once rather than once
  per keystroke.
- **`TextBox::SetTextRaw`,** the unchecked half of `SetText`: for a page that has validated a value
  itself, or that is restoring one the field's rules would refuse again.
- **`TextBox::mode`,** a `TextMode` of `SingleLine`, `Multiline` or `RichText`. A multi-line field
  wraps its text, Enter breaks the line rather than finishing the value -- leaving the field and
  Ctrl+Enter are how a value is finished there -- and the caret, the selection and the hit test
  follow the text down its lines instead of assuming there is one. What a single-line field does with
  a line break is unchanged: it stops at the first one, which is what pasting into it has always
  done, and the rule now sits at the single door every way in goes through. `RichText` is declared
  and **not built**: it behaves as `Multiline` until somebody writes the runs, the editor and the
  toolbar that would make it mean something.
- **`TextBox::lines`** -- three by default -- and **`TextBox::maxLines`,** zero for no limit. The box
  is not measured from the text: a field that grew as somebody typed into it would move everything
  under it on every keystroke, so it is as tall as its own number of lines and the text scrolls
  inside it. A break past `maxLines`, like a character past `maxLength`, is refused and reported.
- **`Refusal::Lines`,** for the one rule a page cannot talk the field out of: its own shape.
- **A multi-line field scrolls, and has a bar of its own.** The bar is the library's `ScrollBar` -- the
  same one a page's `ScrollView` has, along the field's right-hand edge rather than in a column of its
  own -- and appears only when the text is taller than the box. The wheel scrolls it when the pointer
  is over the field and does not care where the focus is, which is the opposite of the drop-down's
  rule on purpose: there the wheel changes a value, and here it scrolls. A notch with nowhere to go is
  passed on to the page, the way `ScrollView` passes one on.
- **A field can be given a clear button.** `TextBox::showClearButton` asks for one -- off by default, and
  `clearLabel` is the word a screen reader is told. Once it is asked for, *when* it is there is WinUI's
  own rule for the delete button in its text box, whole: the field is enabled and has the focus, holds
  something, is a single line with no wrapping, and is wider than five times its font size. Pressing it
  empties the field through the same door as the keyboard, so a rule the page set still holds, and
  `onChange` hears about it. The glyph is `glyph::kClear` -- `\uE894`, the one WinUI's own text box
  draws -- and the text stops short of the button rather than running under it.
- **`TextBox::lineSpacing`,** how far apart the lines are as a multiple of one line -- 1 by default,
  which is what the font calls a line. The box grows with it, so a field of three lines at 1.5 is
  three lines of one and a half, and the caret, the selection, a click and a notch all follow, because
  every one of them takes the row height from the one function that asks the font. It means nothing to
  a single-line field: there is no spacing between one line.
- **`Font`,** a text format a page owns a share of. `Font::Make(L"Cascadia Mono", 18.0f)` makes one from
  a family name, `Font::FromFile(path, 18.0f)` makes one from a font file of the application's own
  without installing it -- the family name is read out of the file and looked up in a collection holding
  that one file -- and an empty `Font` means the library's own body font, which is what everything uses
  unless it was told otherwise. It is a handle rather than a pointer: copying it takes another share and
  the last one to go releases the format, so what a page hands over goes on living as long as the thing
  drawing with it needs it -- which is what a page that rebuilds its formats when the theme changes
  wants.
- **A field can be given a font of its own.** `TextBox::font` is a `Font` -- empty, the default, means
  the library's body font -- and `SetFont` is the setter. It is the field's *shape* like `lines` and
  `lineSpacing`: the lines are measured with it, so the box, the caret and the 5em the clear button
  follows all come from it, which is what a monospace field needs in order to be a monospace field
  rather than a body-font field with monospace text in it.
- **The keys of a field with more than one line.** Up and Down move one of the *layout's* lines and take
  the column with them: walking up through a line shorter than that column clamps the caret while it is
  there and gives the column back on the far side, instead of sliding a character leftwards for every
  line -- which is what an editor does, and the reason a caret comes back to rest between the two
  characters it was between before. Home and End are the line the caret is on, which in a field that
  wraps is the wrap and not the paragraph, and Ctrl+Home and Ctrl+End are the whole text, which is what
  the plain keys used to be. A move that would land on the line the caret is already on is not a move:
  Up at the first line and Down at the last leave the caret where it is, and both keys are taken rather
  than left to move the focus out of the field.
- **PageUp and PageDown,** a page being the whole lines on screen less one so that a line already read
  stays in view, and taking the column with them the way Up and Down do; a page that lands on the line
  the caret is already on is no move either. **A field with one
  line takes none of the four keys**: the caret of a long line jumping to its end because somebody
  brushed a key is an annoyance with nothing behind it, so the key is handed on instead.
- **`Run`, `TextBox::runs` and `TextBox::formatRuns`,** which are what a syntax highlighter needs --
  and what a search that lights up its hits, a validator that marks the part it did not like, or a log
  coloured by the level of each row needs as well. A `Run` is one run of the text -- `{at, len}` -- drawn
  with a `Font` and a colour of its own, and that is the primitive rather than the line: a line's look is
  whatever its runs add up to, so `Run` never has to know what a line is, and the wrapping, the caret,
  the hit test and the scroll stay one DirectWrite layout's answers. `formatRuns` is the engine: the
  field hands it the text and asks it to fill the runs, once per change and once more whenever `Reformat`
  says so, so an engine never has to keep the offsets across an edit -- a page that sets `runs` by hand
  owns that itself. A run that runs past the end of the text is treated as ending there rather than being
  a page's fault to avoid.
- **`TextBox::readOnly`,** which is not the same thing as `enabled = false`: typing, Backspace, Delete, a
  new line, cut and paste are refused, and the caret, the selection, Ctrl+A, Ctrl+C and the wheel are
  kept -- a disabled field is greyed out and answers none of that. It refuses the *user* rather than the
  page: `SetText`, `SetTextRaw` and `Clear` still take a value, so a field can show something that keeps
  arriving while it is being read. The clear button is not shown to a read-only field, and a client sees
  the value as read-only rather than as a value that quietly did not change. Enter finishes nothing
  there either -- a commit is a change, and a field being read has none to make -- and the IME is not
  opened for it, so there is no candidate window over a field that would refuse what it composed.
- **`TextBox::MaxScrollY`,** the furthest the text can be scrolled. It is the clamp every scroll goes
  through and the number a page needs in order to know whether the reader is at the bottom of it, so
  that following a growing text only while somebody is watching the end of it is the page's to do --
  with `scrollY` and `ScrollTo`, and with `SetTextRaw` leaving both where they were.
- **`CheckBox::readOnly`,** a box that shows a state rather than taking one. A click, Space and Enter do
  nothing to it, and a client that asks to toggle it is refused rather than answered and left alone,
  while its state is still what a screen reader reads back. **It is not `enabled = false`:** the label
  keeps its colour and only the box changes -- to the accent's own disabled pair, so it reads as set and
  not as pressable -- which is what showing a state somebody else owns needs, since a disabled box goes
  pale all over.
- **`TextBox::showAccentUnderline`,** for a field whose focus has no business lighting up its bottom
  edge: off, a focused field keeps the edge it has at rest instead of the accent line. The fill and the
  caret still say where the keyboard is, and an `Invalid` answer is still painted there, because that is
  a report rather than an emphasis.
- **A field draws its own composition, and draws it as content.** What an input method is holding used to
  be a window of the input method's own -- its own font, its own size, its own place beside the caret. It
  is laid out now with the field's own font, in the field's own layout, at the caret, so a sentence that
  outgrows the line it started on wraps onto the next one and carries what follows it down with it -- and
  the composition itself breaks between any two of its characters, because it is a run of letters being
  typed rather than a word: it fills the line it is on instead of moving down whole, which would leave the
  rest of that line empty. A field with one line pushes what follows it along and scrolls to it the way it
  scrolls to the caret, and the caret sits where the input method says it is rather than at the insertion
  point in front of the pre-edit. A dotted line runs under it, one to a line. It is drawn in an empty field
  that is showing a placeholder as well, which the placeholder used to be drawn over.
- **A selection is where a composition stands.** Typing over one is what replaces it, so the composition is
  drawn in the selection's place rather than beside it -- and the selection is neither drawn under that nor
  spent: cancelling the composition gives it back exactly as it was.
- **`Widget::OnComposition` and `Widget::CaretStyle`.** A control is handed what an input method is
  composing -- `OnComposition(preedit, caret)`, an empty string when it is over -- and answers where its
  caret's line is with `CaretStyle`, which is both what a composition is drawn against and what an input
  method is told about.
- **An input method's candidate list is placed from the line the caret is on.** The line is handed over
  through `IMR_QUERYCHARPOSITION` -- its top edge, its height, and the field's own box as the document to
  wrap inside -- so the list opens under the line being typed on rather than in the corner of the window.

### Fixed

- **`micula/card.h` and `micula/text.h` compile on their own.** Both draw through `Painter`, which they
  used without including the header that defines it, so a page that included the one it draws -- which is
  what a control header is for -- got an error about an undefined type instead.
- **Typing through an input method no longer takes the process down.** A message for a window that is not
  the application's own -- an input method's windows are created in the application's process, so their
  messages arrive in the same queue -- was taken for one of the loop's own surfaces and dispatched under
  its guard.
- **An inactive window's field is drawn as one without the keyboard.** A window somebody has alt-tabbed away
  from keeps its focused field, and that field went on being drawn with the accent line along its bottom edge
  and a blinking caret -- the caret even kept blinking in the background, half the work of a surface nobody
  is looking at. Neither is lit now, and the caret comes back showing the moment the window takes the
  keyboard again.
- **A key that moves nothing does not start the caret's period over.** A read-only field takes every typing
  key and refuses it -- deliberately, so that the window cannot use it as a mnemonic -- and the caret was
  starting over for each one, so a hand resting on the keys of a field nobody can type into set the blink
  running. What is asked now is whether the caret actually went somewhere.
- **The caret's blink is the system's period.** It was a hardcoded 530 ms -- which is what `GetCaretBlinkTime`
  answers on a default machine, so nothing looked wrong -- and somebody who had changed the caret's blink in
  Settings, including to "no blinking", was ignored. The period is asked for on every operation now, so a
  change lands on the next keystroke rather than on the next launch.
- **The caret starts its period over whenever it is operated on.** A keystroke, a click that moves it and
  taking the focus all put the caret back on screen *and* put its two periods back to zero, which is what
  Windows' own edit control does. It used to turn the caret on and leave the timer where it was, so an
  operation landing late in a period showed the caret for the few milliseconds that were left of it -- a
  keystroke 422 ms into the off half showed it for 109 ms, against a period of 531.
- **A field scrolled to its end shows the whole last line.** The text does not begin at the top of what
  it is clipped to -- a wrapped field centres its first line in one control's height -- so the limit every
  scroll is clamped to came out that inset short, and the bottom of the line, which is the descent, was
  the part that went. The caret's own scroll and the bar's extent were worked out the same way.
- **A control that is switched off is not keyboard focusable to a client.** The property was answered
  from a control's own `Focusable()` and not from whether it was enabled, so a client was told it could
  put the keyboard focus somewhere no click and no Tab reaches.
- **A check box and a switch say whether a client may change them.** Both answered with the default,
  "may not be changed", so a client asking about the one kind of control that exists in order to be
  toggled was told no. A read-only box is the case where the answer is the other way round.
- **A field re-clamps its scroll when the page sets the text.** A value the page shortened used to leave
  the field scrolled past its own last line -- showing nothing at all -- until something else happened to
  scroll it back.
- **A line break is one step.** Left and Right used to stop between the `\r` and the `\n`, which is a
  place nothing can be typed, and Backspace and Delete took away half of one and left a lone carriage
  return behind. Both halves of a break now move and go as one thing.
- **The field's own shape is changed through setters.** `SetMode`, `SetLines` and `SetLineSpacing`
  set the property and mark the tree's arrangement stale, which is what a page owes after changing any
  of the three: the box is `lines` of these, and it was the page's layout that decided how tall the
  control is. The fields are still there and still settable -- the setters are the way that cannot be
  forgotten.
- **`SetText` is subject to the field's own rules.** It used to write straight into the text, which
  made it the one door with no door -- a page could put into a field what the field would not have
  taken from anybody else. An `Invalid` answer from the validator is painted on the underline in
  `Palette::bad`, focused or not: it is a fact about the value, not about where the keyboard is.

## [0.11.2] - 2026-10-06

### Fixed

- **An unfocused text field no longer paints its selection.** The selection itself is kept -- clicking
  elsewhere must not throw away what was picked, and neither Windows' own edit control nor WinUI
  clears it -- but the highlight belongs to the focus, and it was painted whether the field had the
  focus or not. WinUI keeps two brushes for that pair, `SelectionHighlightColor` and
  `SelectionHighlightColorWhenNotFocused`, and the second one's default is transparent: what a field
  shows while it is not being worked on is the selection without the wash of accent over it, and it
  shows that wash again the moment it is focused. The caret was already the focus's, and the accent
  underline already was as well.

## [0.11.1] - 2026-10-05

### Fixed

- **A text field keeps its I-beam while the mouse is held down on it.** The cursor was set as the
  pointer moved and by nothing else, and Windows asks for it again of its own accord -- which is what
  a press is -- so the answer the field had given lasted exactly until the button went down, and the
  window class's arrow stood in for it: an I-beam for as long as the pointer was moving, an arrow the
  moment it was not. The surface now answers that question where a window and a popup both pass
  through, with the same answer `MoveTo` gives -- the widget the pointer is over, which is the capture
  while one is held. What a control asks for is unchanged: the same two hooks, and the arrow for
  everything else.

## [0.11.0] - 2026-10-05

### Added

- **`RowLayout::width`.** A row is as wide as its children make it -- as wide as the room when one of
  them asked to fill -- and that is what every row wants, so zero is what it defaults to and nothing
  changes for anyone who does not set it. A row told a width is exactly that wide and measures what is
  in it against the box instead: it is for a control whose width the layout would otherwise decide, and
  a drop-down is the one that shows why. A drop-down asks to fill, because a settings card's slot is
  what a control's width is there; in a card with no words on it there is no slot, and fill means the
  whole card, which is a picker as wide as a text field. Wrapped in a `View` with a row of the
  platform's control width inside it, it is a control at the card's right end again.

### Changed

- **A card with no words on it lays its contents out from its own left edge rather than from its
  right.** A card is the platform's settings row -- words at the left, the control at the right end of
  them -- and every control on a page ends up in one column because of it. A card with nothing to say
  has no such column: no icon, no title, no line under it and no value to read back, so there is
  nothing for a control to be packed away from and nothing to reserve, and what is left is a box of
  controls. They start at the card's left edge, on the card's own padding, and a child that asks to
  fill takes the whole card rather than the 240-DIP slot a settings row keeps its control in -- that
  slot is the column's, and this card has none. `Card()` takes no line at all now, which is what a
  page that wants one of these writes.

### Fixed

- **A disabled accent button keeps the accent's own greys rather than the standard control's.**
  It was drawn as a plain control -- `controlBg` with `textDisabled` on it -- which is what a
  *standard* button's off state looks like, so a page's one primary action went the same grey as
  everything around it and read as "this is not the accent button" rather than "this accent button
  is off". Fluent keeps two tokens for it, and neither is the disabled text colour: the fill is the
  page turned inside out rather than the accent -- 16% white in the dark theme, 22% black in the
  light -- and the label is a shade of white on it, which the light theme leaves fully opaque.
  `Palette::accentDisabled` and `Palette::accentTextDisabled` carry the pair.
- **A drop-down that is off takes no choice, from any hand.** `DropDown::enabled` is the control's --
  a page turns the picker off while it waits for what the choice it has just taken means, and turns it
  off when there is nothing to choose from yet -- and the list is a child of the flyout rather than of
  the control, so it went on taking clicks and notches while it was up, and the arrows went on stepping
  the choice while it was down. Whichever of the two was being worked, the rows went on being drawn lit
  and enabled. The list now does nothing while the control is off, and it still swallows the wheel: an
  open list covers the page, and a notch let past it would scroll what is behind. The control's own
  wheel -- the *closed* one, the only one that is ever the control's -- is the other half of the same
  rule: off, it never takes the notch, and the notch goes on to the page. The arrow keys answer like it,
  and Escape stays the control's: what is open is still its to close.
- **A button with an icon and no label is a square rather than 100 DIP wide.** `Button`'s width is its
  label plus Fluent's side padding with a 100 DIP floor, and that floor is what keeps a row of buttons
  even -- but an icon-only button has no label to pad and nothing to be even with, so it came out as one
  glyph centred in a wide empty pill. Its own `Paint` already said what it should be: as wide as the
  shape in it. It is now as wide as the page's control height, which is also its height.

## [0.10.0] - 2026-10-03

### Added

- **`PageTitle`** (`text.h`). The page's own title line, in the window's title size, with the numbers
  the examples have always used for one: a 44 DIP line and 8 DIP above it. A widget of its own rather
  than a `Heading` at another size, because the two are the two ends of a page's hierarchy -- a title
  is what everything on the page is under, a heading is what one group of it is under -- and each is
  wrong for the other's job.

### Fixed

- **The examples now say which is which.** `nav` and `settings` opened every page with a `Heading`, so
  the previous change shrank their page titles along with their headings; they open with a `PageTitle`
  now and what is under it is still a `Heading`.

## [0.9.3] - 2026-10-03

### Fixed

- **A heading is drawn at the strong body size rather than the subtitle size.** `Heading` used
  `subtitle` (20), which is a headline: it is the size a page title is set in, and it made a heading
  inside a page twice the visual weight of the card titles it was grouping -- noticeably so in
  Chinese, where the same nominal weight sets heavier than in Latin. It is now `bodyStrong` (14), the
  rung Windows Settings uses for the same job, and the band above the line and the line's own height
  are unchanged.

## [0.9.2] - 2026-10-03

### Fixed

- **A row or a button that is pressed is filled with the pressed state of the fill it already had.**
  Everything that hovers with `SubtleFillColorSecondary` -- a row of a navigation pane or of a list, a
  subtle button, a caption button -- was filled with `ControlFillColorTertiary` while it was pressed,
  which is the other ramp's step: a wash of white, laid in the light theme on a pane that is all but
  white, so a pressed row came out a shade lighter than what it was drawn over and read as having
  nothing under the pointer at all. `Palette::subtlePressed` is the missing step of the family
  (`SubtleFillColorTertiary`, two thirds of the fill above it), and a row of a pane now follows
  WinUI's own table for a navigation item: secondary under the pointer, tertiary while pressed,
  secondary for the chosen row, tertiary for the chosen row under the pointer, and secondary again
  for a press on a row that is already chosen.

## [0.9.1] - 2026-10-03

### Fixed

- **A page scrolled past a control that never stops animating runs no frames for it.** An indeterminate
  progress bar animates wherever it is, and the tree counted it wherever it was -- so a page that had
  carried one out of its view kept the window at a full frame rate while nothing in the picture changed.
  `Widget::Animating` now asks `Widget::Seen`, which is the widget's own box cut by every container that
  clips it -- the question `IsOffscreen` asks -- so a control nobody can see is not a reason to run a
  frame. The animation is only paused: scrolling back brings it into the view again and it carries on
  from where it was rather than jumping.

## [0.9.0] - 2026-10-02

### Added

- **A finger scrolls a page.** A control that is not holding the gesture stops being asked about it as
  soon as the movement starts, and the first container above it that pans -- `ScrollView` -- takes it:
  the content follows the hand instead of gliding after it, a pull past the end of the page comes a
  little way and springs back, and letting go throws it. `Widget::Pans`, `PanMove` and `PanRelease` are
  the hooks, and the container is decided once per gesture so a page inside a page does not pass the
  same hand up. The navigation pane's rows are not children -- forty rows is one control drawing forty
  rows -- so nothing in the tree could scroll them and the pane answers `Pans` itself, which gives it a
  throw of its own; the pane has no rubber band, because a rail with rows drawn past its own end is a
  rail with rows outside it.
- **Windows decides what a hand did; Android decides what a throw is worth.** Which movement was a tap
  and which was a drag is not judged here at all -- `InteractionContext` is asked, through `NInput.dll`,
  so the slop is whatever the system's own recognizer says it is, and only the question of which
  container a drag belongs to is left to the library. A machine without the recognizer falls back to the
  eight-DIP rule (`kTouchSlop`). The fling is Android's: a distance and a duration off its own constants
  -- `DECELERATION_RATE`, the two spline tensions, and the friction behind `ViewConfiguration.getScrollFriction` --
  so a throw of 1000 DIPs a second travels about 190 DIPs in about half a second and then stops, rather
  than leaving a page creeping for seconds the way a per-frame friction does.
- **A finger and a pen are answered like a mouse.** Touch and pen arrive as `WM_POINTER` messages and
  go into the same press, move and release the mouse uses -- so a drop-down opens to a tap and a slider
  drags under a finger because they were written for a pointer -- and the window answers the pointer
  messages rather than passing them on, which is what keeps Windows from also turning every touch into
  a mouse button. Only what a hand really differs in is left over: a finger has no hover and no cursor,
  eight DIPs of travel turns a tap into a drag, a second finger takes the first one's click away, and a
  gesture belongs to the hand that began it -- the mouse moving under a finger neither un-presses it nor
  drags it. A pen goes through the same path and hovers while it is in the air.
- **The tree is announced, not only the values.** `UiaRaiseStructureChangedEvent` now carries a
  child arriving, a child leaving, the same children reordered and a list whose options were replaced
  -- the four things no property can say, because they are not about a control but about whether the
  element a client is holding still means what it did. A row also has a runtime id of its own rather
  than sharing its control's, so the announcement about a row is about that row: it used to read as
  one about the whole list.
- **A change is told, not only drawn.** `UIA_PropertyChangedEventId` now carries the four things a
  screen reader follows -- what a control says, a slider's number, whether something is open, where a
  page is scrolled to -- and which of a set is chosen is told with `SelectionItem.IsSelected` on the
  row that changed, `SelectionItem.ElementSelectedEvent` for the one that arrived and
  `Selection.InvalidatedEvent` for the set it is one of. The window works it out by comparing each
  frame it draws with the frame before, so a page that changes a control by writing its own field is
  announced exactly like one that clicked it, and the table it compares against is kept whether or not
  anybody is listening -- which is why a client is told about the change that made it attach rather
  than having it swallowed, and hears nothing at all on the frame it arrives.
- **The writing half of the same thing.** A client that can read a control can now change the ones
  that allow it: `IValueProvider::SetValue` on a field, `IRangeValueProvider::SetValue` on a slider or a
  progress bar, `ISelectionItemProvider::Select` on a row of a list, a cell of a segmented control or an
  item of a navigation pane, `IExpandCollapseProvider::Expand` and `Collapse` on a drop-down or a pane,
  and `IScrollProvider::SetScrollPercent` and `Scroll` on a page. Every one of them lands on the
  control's own path -- `SetText` and the same `onChange`, `Select` and the same `onSelect`, `SetOpen`,
  the slider's own step and `onCommit` -- so a page cannot tell a screen reader from a hand, which is
  what makes writing safe to have rather than a second kind of change that has to be kept in step. A
  widget offers the half it has through `AccessibleWritable`, `AccessibleSetValue`,
  `AccessibleSetRange`, `AccessibleSelect`, `AccessibleSetExpanded` and `AccessibleSetScroll`; a control
  that cannot do what it is asked refuses in the way a client acts on (`UIA_E_NOTSUPPORTED`,
  `UIA_E_INVALIDOPERATION`) rather than accepting the call and doing nothing, and `IsReadOnly` -- the
  property and the pattern's own -- answers for the control rather than for the pattern.
- **A widget that draws a set of things is a set of things to a screen reader.** `AccessibleItems` and
  `AccessibleItem` say what a widget is made of -- the rows of an open drop-down, the cells of a
  segmented control, the items of a navigation pane -- and a client visits them one at a time as the
  children of that one element: "30 days, 4 of 6, selected". That is what WinUI's own list reports
  without the widgets a page would need to build it. A heading is an item too and is not a place a
  choice can be, which a widget says by giving it no index.
- **The read-out is complete.** `IRangeValueProvider` for a value that is a number (a slider, a
  progress bar) alongside `IValueProvider` for one that is words, `IScrollProvider` for a container
  that scrolls, `IExpandCollapseProvider` for a drop-down's list and a navigation pane,
  `ISelectionProvider` and `ISelectionItemProvider` for which of a set is chosen, and `PositionInSet`,
  `SizeOfSet` and a bounding rectangle cut by every container that clips. `IsOffscreen` is true for a
  control a scroll has taken out of the container showing it, which is what `VisibleArea` now answers
  for all of them together rather than for the nearest one.
- **`Card::Set` names the control it is given**, unless the control answers a name of its own: a switch
  with no label is named by the line it is on, and what a drop-down is set to is its value rather than
  its name -- "Move files older than, 30 days" and not a control called "30 days".
- **A `Flyout` is uncovered from the row it hangs off.** The panel's two vertical edges travel from the
  control's line outward over `motion::kFast` and back into it as the layer leaves, and the rows inside
  the panel do not move: a list is *uncovered* rather than grown, because the chosen row is on the
  control from the first frame and a panel that grew would carry it in late. One number drives it --
  the layer's own `Arrival()`, which the layer's own painting now reads as well as the paint walk's
  group opacity -- so the way in and the way out are one animation rather than a pair to keep in step.
- **`Widget::ClipBox()`**: the box a container that clips cuts its children to, in the space its own
  `rect` is in, and its own rectangle unless the container is showing only a part of itself. The paint
  walk clips the children to it and paints the widget's own drawing *outside* that clip -- the clip is a
  window onto the children, and a flyout's shadow belongs outside the reveal that is growing over it.
  `Widget::VisibleArea()` and the two hit-test walks ask it as well, so what a container is not showing
  is not room for a control to lay itself out in and not a click it can answer.
- **`glyph::kEthernet` (`E839`) and `glyph::kRemoteDevice` (`E836`).** The two ends of a connection to
  a machine somewhere else: a device with its cable plugged in, and a device being added. The font has
  no server glyph, so the second of these is the closest honest answer for "the machine at that
  address". The names are Microsoft's own -- from the icon list Windows Terminal and the WinUI Gallery
  both ship -- because the fonts have no glyph names at all (both carry an empty `post` table), and a
  code point identified by looking at a rendered sheet is a code point that is eventually the wrong
  picture.
- **`glyph::kLanguage` (`F2B7`).** `LocaleLanguage`, a globe with a letter and a character on it -- for
  the setting that decides what language a page speaks. It sits past the `E7xx` block the rest of the
  list comes from, and the only way to know Segoe MDL2 Assets has it is to draw it there: nothing marks
  the icons Fluent Icons added, which is why that check is a drawing and not a lookup.
- **`tools/glyphpicker.ps1`.** A window for choosing the icons in `glyphs.h`: it draws a page of code
  points, dims the ones the font does not have, marks the ones that only one of the two icon fonts has,
  and copies the literal of the cell that was clicked. The range is typed once, at the top, and the
  arrows beside it flip the page -- one page, or ten. Both rules about glyphs are cheap to check
  there, and one of them is worth checking: `E963` was read as "a server" by eye, and is a smartcard.
  `-SelfTest` copies a literal and reads it back; `-Shot` renders a page to a PNG without a window.
  The window has to make the process DPI aware (and, since PowerShell starts unaware, before the first
  control exists) or Windows stretches the whole thing to the real DPI and the text goes soft -- which
  is what the first version did at 150%, and what looked like a GDI scaling bug.

- **A page is a tree now, and the tree is the release.** `window.h` no longer has a flat list of
  widgets that `Layout()` clears and builds again. A `Widget` (`widget.h`) owns the widgets under it,
  its parent's layout decides where it is, and `visible` decides whether it is anywhere at all -- so a
  page that used to be torn down to change what is on screen changes it instead. Nothing has to be
  written to survive a rebuild because there is no rebuild: a half-typed field, the focused button and
  a slider mid-drag stay exactly where they were. `docs/layout.md` is the design; `examples/gallery`
  is the page written against it.
- **The layout protocol** (`layout.h`): `Sizing`/`Axis`/`Want` for what a control says about one axis
  of itself -- content, fill, or fixed -- `Room` for what it is measured against, `Spec` for the
  numbers a settings page is made of, and `Layout` for the thing that answers with an arrangement.
  Three of them ship: `StackLayout` (a column), `RowLayout` (a row), `CustomLayout` (a function).
- **`Card`** (`card.h`). The platform's settings row as a widget rather than as four rectangles every
  page works out for itself: an optional icon, a line of text, an optional line under it, an optional
  value read back from the control, and the control itself on the right -- with its own layout giving
  the control the room the text did not take.
- **`Label` and `Heading`** (`text.h`). A page's words are widgets too, which is what puts them in the
  tree that the arrangement and the screen reader both read. A heading carries the band above itself.
- **The layout debug overlay.** Compile with `-DMICULA_DEBUG_LAYOUT=1` and the window draws what the
  layouts worked out, over the page: where each widget is, where it is on its way to, the box its own
  layout places children in, and the page's clip. Off in every build that does not ask for it, and
  switchable at run time in one that does.
- **`ArrangeSubtree`** (`widget.h`), the walk the window arranges with, as a free function -- so a
  program can place a tree and read the rectangles without a window. `micula-gallery --dump` prints
  them, which is how a layout fault is found and checked without taking a screenshot.
- **`ScrollView`** (`scroll_view.h`). A box whose children do not fit is scrolled by the box, and the
  whole of it is one idea: **scrolling is arranging the children somewhere else.** They are laid out in
  a column as tall as they come out and moved up by however far the view is scrolled, so a wheel notch
  changes a number and everything downstream follows -- the glide that already exists animates it,
  because a child whose rectangle has moved is a child whose `drawn` rectangle is on its way there;
  the hit test follows it, because it reaches a widget where it *looks*; and the clip is the view,
  which is the only part of this that is about the container rather than about the children. No scroll
  offset, no second animation, and nothing inside knows it happened. Verified by arithmetic rather
  than by eye: a 480-DIP window over a 512-DIP page gives `most = 64`, `ScrollBy(40)` moves the first
  heading from 32 to -8, `ScrollBy(200)` stops at 64 and `ScrollBy(-30)` at 0.
- **`Widget::Clips()`**, and the paint walk pushes it as a clip. A container that is a window onto its
  children is what makes a page too long for the room it has readable; nothing else changes, what is
  outside the box is drawn and simply not seen, and the hit test never reaches it because a click
  outside the container is not a click on the container either. `Widget::VisibleArea()` answers with
  the nearest container that clips rather than with the page, so a control inside one is told about
  the box it is really seen through instead of one it does not have.
- `SystemWheelLines()`, because the system's own "lines per notch" is a setting more than one control
  now reads.
- **The scroll bar is the view's own.** `ScrollView` is two children rather than one: the column a page
  adds to (which is where the page's margin lives) and the bar, in that order, because children are
  painted in order and the bar is drawn over the column. `Add` on the view forwards to the column, so a
  page never has to know there are two. A new `ScrollLayout` arranges both -- the column at minus the
  offset, the bar at the right-hand edge -- and is what tells the bar what it is looking at: how much of
  the page there is, how much of it is visible, where the page has been scrolled to, and where it is
  *drawn*, which trails the target through a glide so the thumb goes with the page rather than arriving
  before it. The bar being a child is the whole of the integration: the tree paints it, hit-tests it and
  ticks it, and the wheel walks up into the view and scrolls.
- `ScrollBar::Poll()` is called from the arrangement, and `Wake()` from anything that moves the page. A
  bar that is out is being tweened and a bar that is not out yet is not animating yet, so without the
  first of those nothing would ever come out; without the second, a wheel or a keyboard scroll would
  move the page with no sign of where it went.
- **A layer goes where it says.** A layer is the tree's modal child -- it floats over a page and takes
  the input under it -- and in the flat list it was the exception that needed the most bookkeeping: its
  contents were somewhere else in that list and had to be marked as leaving with it. Its contents are
  its children now, which leaves one question for it to answer: where it goes. That is `Widget::Cover`,
  asked by the tree of every child that answered `AsLayer`, and the default answer is the whole of the
  widget it was added to -- which is what a dialog wants, since adding it to the page covers the page.
  **A layer that is not a cover overrides it**, because not every layer is one: a tip beside the pointer
  is a box the size of its own words, and it would be as wrong at the host's size as in the wrong
  place. A flyout is not one of those -- it covers the page and has to, since it takes the wheel and a
  click outside the list closes it, which means the click has to land on the layer -- so its list,
  under the field that opened it, is a child of the flyout.
- A layout never arranges a layer. The tree hands it a rectangle and the host's layout leaves it alone,
  in `Measure` as well as in `Arrange`: a column that measured one would have counted the height of a
  page, and every rectangle below it on the page would have moved down by that much -- on a page where
  nothing had changed. `PlatformSpec()` is there for the layer whose host has no layout of its own.
- **`Dialog` is ported** (`dialog.h`). Its buttons are its children and `DialogLayout` is what places
  them, so a page calls `AddButton` and stops; the panel, the footer band and the body's box are the
  dialog's own answer (`Dialog::FrameOf`) and `Paint` draws exactly those, which is what keeps a drawn
  panel and a hit-tested button from being able to disagree. `--dump` prints the three of them beside
  the buttons, because they are the only geometry on the page with no widget behind them -- and `--hit`
  asks one point twice, once with a question open, to show the click landing on the dialog instead.
- **A flyout, and the drop-down at last** (`flyout.h`, `drop_down.h`). A flyout is the layer a panel
  that hangs off a control is put in. It covers the page, and that is what keeps the wheel and the
  clicks with it rather than with the page behind -- the layer is a sibling of the page laid over it, so
  the pointer under it is the flyout's and the wheel offered to its subtree is never offered to the
  page's -- and it light-dismisses, which needs the covering: the click that misses the panel has to
  land on the layer for the layer to hear about it. Its one child is placed under the anchor, or over it
  when there is no room, or lined up with it.
- The drop-down's list is a `ScrollView`, and it is a `ScrollView` that is **only as big as its list**
  (`shrink`): a list longer than the room scrolls under the platform's own bar, and a list that fits is
  a panel the height of its rows. The rows are one widget that draws all of them -- forty countries is
  forty rows and not forty widgets -- and the panel comes to rest covering the control with the chosen
  row on it, which is what Windows 11's combo box does and what makes a choice read as a swap rather
  than a menu. Its own popup rectangle and its own bar are the tree's now: the panel is where the flyout
  puts it and the bar is the scroll view's.
- **The accent mark is the flyout's, and not the list's** -- see `Flyout::marker` -- and that is the
  whole of what a choice looks like. A list with room to spare moves the *panel* a row to bring the
  choice to the control; a mark inside the panel would move with it, and a choice would be a thing that
  slid past. Placed at the panel's own line instead, the mark is already where the panel is going and
  the options travel under it. Where the room has pinned the panel the rows cannot move at all, and the
  mark is the only thing left that can show the change: then it travels down them, on a follower that
  is the glide, so the change is seen rather than snapped.
- A notch of the wheel steps the *choice* rather than scrolling the view, because the gesture is a walk
  down a list rather than a movement of one: a wheel that moved the list 66 DIPs, as a page's does,
  would leave the chosen row somewhere other than under the control it was chosen from. Shift asks for
  the view instead. **It steps the choice only while the control has the focus**, which is WinUI 3's own
  rule -- `ComboBox::OnPointerWheelChanged` asks `HasFocus` before it touches the selection, and
  swallows the notch it used -- and the reason for it is the page behind: a wheel that changed the value
  of whatever the pointer crossed would change a setting on the way down the page, under a pointer that
  was aimed at nothing. The click that focuses the control is the gesture that says *this* one is being
  worked on, and a drop-down nobody has clicked is transparent to the wheel, so the page scrolls as it
  did before. The two mark shapes that answer a gesture with nowhere to go are back with it: the shake
  at the end of the list, and the give-way of a letter that found nothing.
- **Words are not something the pointer acts on.** `Label` and `Heading` answer `Covers() == false`, so
  a click on a line of text is a click on the page under it -- which is what keeps a click in the blank
  space beside a field taking the focus off it. `Card` is not one of these: it covers its own box and
  keeps taking the pointer, because the controls in it are its children, and a container that refused
  the pointer refuses it to everything inside it.
- `Window::tearingDown`, because a control may own a layer outside its own subtree. A page that drops a
  drop-down while its list is open has the list unlinked from its parent -- but a *tree* coming down is
  destroying that parent's vector of children as it goes, and erasing from it is a write into memory it
  no longer owns. The removal is dropped instead, since everything under the root dies either way.
- **`SideNav` is ported** (`side_nav.h`), the last control that was still written against the flat
  list. Its rows are still one widget drawing all of them -- forty rows is not forty widgets -- and what
  it has instead is a layout of its own, `NavLayout`, which answers what the pane asks a page for
  (`Reserved`: the room the state wants) and arranges the one child a pane has. That child is its bar:
  the tree paints it, hit-tests it and ticks it now, and the pane's own plumbing for it -- forwarding
  presses, moves and drags, waking it by hand, running its frames -- is gone. Its mark, its rows, its
  arrows, its refusal at the ends of the list and the whole peek/toggle business are what they were.
- **A pane that covers draws outside the box it was arranged into**, and it is the only control here
  that does. Painting is never clipped, so it is drawn over the page -- and `Covers` answers with the
  same box, so it is *reached* over the page as well, which is what a click on a pane hanging over the
  page means. The old model wrote a `z` back into the pane every frame to raise it; what stands in for
  that is order, and a page that wants the pane over its content puts the pane after it. A pane that
  pushes is never over the page, however wide it is on the way past: the page has made room for it.
- The pane's dim stops at the edge of the page it was added to rather than at the window's, because
  that is what a pane over a page is over. `VisibleArea` answers with that box in the pane's own space,
  the same question a control inside a scrolling container asks, so a pane inside something narrower
  than the window dims that and not the window.
- **And the dim is a fade, rather than a strength worked out from the pane's width.** It used to be
  `overlap / 48`: full 48 DIP into a 212-DIP move, which the pane's own 167 ms curve covers in five
  milliseconds -- so the smoke arrived in one frame and left in one, and there was nothing to see. What
  the pane's *state* can say is whether it is over the page; how strong the dim is, is a duration, and
  a surface over another surface gets the panel's, `motion::kNormal`, Decel arriving and Accel leaving.
  It is drawn while any of it is left rather than only while the pane is past the rail, because the fade
  out is longer than the last few DIPs of a retraction -- and the pane's own state is what it answers
  to, so the smoke clears as the pane leaves rather than after it has gone.
- **`NavigationView`, the shell a navigation window is** (`navigation_view.h`), and `SideNav` stays a
  control inside it: a column that selects, and says which row was chosen. What the shell adds is the
  other half of that question, which is what a row *is*. `AddPage` adds a row and the page it shows in
  one call -- a page nobody can reach is a page that is not there, and a row that leads nowhere is a
  row with nothing to show -- and a row that is not a page, a heading or a name that is only a name, is
  `AddRow`. Which page a row shows is found by walking the rows rather than counted from where the page
  was added, because a footer row counts *after* the rows above it.
- **And the page area is drawn as the layer a navigation window's content is**: the layer colour over
  the backdrop, its top-left corner rounded and its other three square, and a border inside the two
  edges that face the rest of the window -- the far ones being the window's own, where a line would
  double a boundary that is already there. It is the shell that paints it, under the page's contents
  and whichever page is up, because it is the same surface either way. `pageSurface` off is that shell
  on a flat background, which is what a window that paints its own has nothing for a layer to be over.
- **And a page that arrives is drawn arriving** (`NavigationView::transition`): the page area comes up
  from nothing as one group -- the whole page at once rather than each control on it -- while the page
  rises the last `kPageRise` DIP into place. `Fade` is the same without the distance, `None` is the
  switch in one frame, and the first page of a window's life arrives in one frame whichever it is,
  because a page being put up for the first time has nothing to arrive *from*.
- **`Widget::opacity`**, drawn by the paint walk as **one group at that opacity** rather than each
  widget in it at that opacity: a subtree faded widget by widget shows what is behind it through the
  gaps between them, and comes out darker where two of them overlap. A layer arriving or leaving is
  the same question, asked by a layer, and both are read in one place now.
- **`examples/settings` is ported**, the last page that was written against the flat widget list this
  branch replaced: the same four pages of cards and the same system folder picker, on a
  `NavigationView` with a rail that is always out -- this window has no room the page could have and
  nothing that put the pane away -- and the `--dump` the other two examples have.
- **And `examples/nav`'s pages have their own content back**: the forty-line list, the page of real
  controls, the four switches, and the backdrop picker beside the theme switch, which between them are
  what the pane is doing anything *to*.
- **Switching a page is visibility**, and that is the whole of it: every page is in the tree and
  arranged into the same box, and the one on screen is the visible one. An open drop-down, half a typed
  field and an animation in flight are all still there when their page comes back -- nothing is
  rebuilt, which is the reason a page is a page rather than a build.
- **And a page that becomes visible is arranged for the room it has now -- and placed rather than
  glided into it.** A hidden subtree is skipped by the arrangement, so a page nobody has shown is a
  page of zero-sized widgets and nothing of it can be seen at all; a page coming back is laid out for
  the room it had *then*, which after a window resize or a pane opening is not the room it has now. The
  arrangement is what fixes the first of those, and it is asked for by the switch. The second needs the
  page to be born again (`UnplaceSubtree`), because **a glide cannot carry a size**: what glides is a
  translation, so a card whose right edge has to move is the whole card sliding, filling in a gap that
  should never have been there.
- A page whose pane pushes follows the pane's *drawn* edge -- both boxes are placed, and **the page
  area's own contents are arranged again with them**, rather than left to the frame's arrangement. The
  two are not the same thing: a card that fills the room it is in is a card whose width changed with
  the room. An arrangement runs before the tick that moves the pane's width, so a page left to it is
  laid out for the width the pane had a frame ago -- a margin that breathes while the pane moves, and
  contents that never catch up at all until something else marks the tree dirty, which after a
  retraction is a row of cards stopping two hundred DIPs short of the page's corner until it is
  scrolled.
- **And that page is placed rather than glided**, for as long as the pane is moving. A widget whose
  rectangle has moved is drawn on its way there, which is what makes a card step down when something
  above it opens -- but a page following a *moving* pane is not that: the glide closes a fraction of
  the gap per frame, so a target that keeps moving leaves it permanently a few frames behind, with the
  controls on its cards pushed out of place and then bouncing back as the animation ends. The page
  tracks the pane exactly, which is what it did before there was a tree: the old page moved its cards
  by hand, one frame at a time, and glided none of them. The placement is the shell's own method, which
  the arrangement and the shell's tick both run; the pane's bar is placed the same way, its edge being
  the pane's edge.
- `examples/nav` is written against the tree: the pane's playground -- the four styles, the width, the
  scrim, the key behaviour, the pane's own button and `nav=` rows -- as switches on the page the window
  opens on, with the same state on the command line, a theme switch on the page in its footer, and a
  `--dump` that prints the shell's own rectangles rather than a screenshot.
- **`Popup`**: a top-level thing that draws and is not a window -- a menu, a tip, a flyout that has to
  be able to leave the rectangle it came from. It is a real `WS_POPUP` window with no caption and no
  client area under one, and everything above the handle is a `Surface`, so it is ticked and painted by
  the same loop as the window it opens over. It is a window and not a `Layer` because a layer is drawn
  inside its window: it cannot cross the window's edge, and a menu has to be able to exist with no
  window behind it at all, which is what a tray menu is. `Show` places it in the DIPs of the monitor it
  lands on rather than of the one it was opened from, and `activates` decides whether it takes the
  foreground -- a tip that did would blink the caption of the window it belongs to. It has the tree a
  window has (`Add`, `SetLayout`), the three things a hand does (`Surface::HandMessage`, so a menu
  answers a finger the way every control already does), and none of what a caption or an automation
  tree needs.
- **`Tips`**: a control's `tips`, shown when the pointer comes to rest on it (`tip.h`). Attached to a
  surface with one line -- `Tips tips{ *this };` in a window -- and every control under it with `tips`
  set has a tooltip: the wait is the machine's own `SPI_GETMOUSEHOVERTIME`, the box is a `Popup` of its
  own so it can cross the edge of the window, it is as big as its words and no bigger, it is flipped
  when the work area runs out, and it takes neither the foreground nor the click. It is placed under the
  control it is about and centred on it -- `Follow(TipFollow::Pointer)` puts it beside the hand instead --
  and it goes when the pointer leaves, or when the pointer's window stops being ours. A finger triggers
  no tip, because a tip waits for a pointer to rest and a finger does not rest.
- **`Menu`**: a list of things to pick, in a `Popup` of its own (`menu.h`). A widget's `contextMenu` is a
  function that fills it in, run every time it opens, so a disabled row, a tick and a list that changed are
  the page's state read at the moment it matters; a right-click opens it where the hand is, and so do the
  Menu key and Shift+F10 under the control the keyboard is on. Rows are commands, switches, separators and
  rows that hold a menu of their own; the arrows, Home/End, Enter and Esc are answered, a click on a row picks
  it, and a click anywhere else closes the menu and stops there. **It takes neither the activation nor the
  focus** -- the caption of the window it hangs off stays lit -- which is what `Surface::onInput` is for:
  the input of that window, handed to the menu first while it is up.
- **And a popup arrives rather than appearing**: a menu and a tip fade in over `motion::kFast` as one group --
  the panel, its shadow and every row together -- because a box that is simply *there* on the next frame
  reads as a drawing fault. `Popup::Arrival` is the ramp, so any popup has the same entrance, and with the
  animation switch off a popup is there at once instead of being invisible for a sixth of a second. It
  happens once per showing: a tip that is only being put somewhere else does not fade again, and asking for
  the same words in the same place does nothing at all.
- **And a rail of icons says what each one is.** A widget that draws a *set* of things has one tip per row
  and no widget per row to carry it, so a tip is asked of the point: `Widget::TipAt(x, y)` answers with
  `Widget::Tip` -- the words, the box they are about, and whether they go beside that box rather than under
  it -- and the box travels with the widget, placement and entrance included. `SideNav` answers with the row
  under the pointer, its own box and `beside`, which reads as a label against the pane's right edge instead
  of covering the icon below; and it says when the row under a *resting* pointer has changed
  (`Surface::TipChanged`), because one widget from the first icon to the last is no hover change at all, so
  moving down a rail would otherwise leave the first row's words up. Nothing is said while the labels *are*
  drawn -- `Minimal`, and the two styles that expand whenever they are open -- and the watchdog now asks what
  a tip is about as well as where the pointer is, so a pane that peeks open under a still hand stops standing
  in for the labels it has just drawn.
- **A row of a menu can hold a menu of its own.** `Menu::Sub` takes the builder of the second menu, run every
  time that menu opens, and the second is a `Menu` like the first in a `Popup` of its own -- placed beside the
  row that holds it so that the two panels **overlap** rather than standing apart, by the same amount and the
  same rule WinUI uses (`CascadingMenuHelper::OpenSubMenu`: the child's left edge 4 DIP inside the item's right
  edge, its top on the item's top) -- and a level can be nested inside a level without limit. Three ways in
  (resting on the row for as long as the platform's own menus wait, a click, the right arrow) and three ways
  back out, one level at a time (the left arrow, Esc, leaving the row) -- and picking a row anywhere in the
  chain puts the whole chain away, which is what `Menu::owner` is for: a level knows nothing about the levels
  above it.
- **A menu with more rows than room scrolls, inside the room it has.** It is measured against the work area it
  lands in, less the margin its shadow needs, and a menu that does not fit is that tall and no taller, so a
  menu longer than the screen is not a menu cut off at the bottom of it: the wheel (`SPI_GETWHEELSCROLLLINES`
  lines to a notch, as everywhere else), a finger dragging the rows, which follow the hand rather than gliding
  after it, and the arrow keys, all reach the rest of it. A finger lifted at speed **throws** the rows -- a
  careful hand does not have to lift to be precise, so a release at speed is a hand asking for distance, a slow
  one leaves the rows where they are, and a hand or a wheel put back on them catches a throw in flight. The
  arrows scroll the row they arrive on into view *and the row past it on the side they are walking towards*, so
  the choice is never the last row in sight and a long menu says which way there is more of it, while a hand
  coming to rest on a row is not a direction and drags the view nowhere. The scroll is clamped at the ends and
  nowhere else, so the end of a menu is a row wholly in view rather than half of one, and it glides through the
  frame loop rather than jumping -- `Menu::Animating` counts a glide, so a menu that has arrived and is being
  scrolled is still animating. The bar is the pane's own `ScrollBar`, drawn over the rows in the panel's padding
  4 DIP in from the edge of the menu, and a menu whose rows fit has none at all. The rows are clipped to the
  view they have, which is the one line that keeps a half-scrolled row off the padding above and below it.
- **A submenu a click opened stays open until it is put away.** Resting on a row opens one on the shell's terms and
  leaves it when the hand leaves; a *click* is an explicit choice, and the hand that made it has to travel to what
  it opened -- crossing the rows of the menu in between -- so a clicked submenu is not closed by the highlight
  moving, and while one is up a hand passing over another row that holds one does nothing at all: switching is a
  click on that row, and the way out is a click on the row the open one came from. Which is what a second click on
  it is -- it puts the submenu away rather than opening it again -- and a click on a *rested* submenu is what makes
  it strong. The menu's strong state is only ever promoted by a click, never demoted by a rest.
- **A menu answers UI Automation, and what a window answers a popup answers too.** The element a client is handed,
  the uid it resolves and the focus event it raises were `Window`'s -- and a menu is a `Popup`, a window of its own
  whose message handling never reached any of it, so a screen reader saw nothing of a menu however well the panel
  inside it described its rows. They are `Surface`'s now, a popup answers `WM_GETOBJECT` with a root of its own
  (only while a client is listening, as before), and a uid comes from the widget tree rather than from either kind
  of surface -- so a menu's rows have names without anything about a menu being written for them. Walking the
  provider from a menu's root gives the panel (`Menu`) and then its rows (`MenuItem` and `Separator`, named, with
  the item boxes and `IsOffscreen` the panel already answered).

### Changed

- **A surface is the common part of anything that draws.** `Window` is one and `Popup` is another, and
  what they share is all that is in `Surface`: the window handle, the composition surface it draws
  into, the tree, the clock, the whole input path, the hit tests, the focus and the timers. The frame
  loop therefore pumps surfaces -- `App::Add` takes a `Surface &` and `App` holds
  `std::vector<Surface *> surfaces` -- which is what lets a menu be open over a window without stopping
  it: both are ticked and painted by the same loop, on the same thread, and the window's animations go
  on running underneath. Nothing a surface can answer for itself changed; what a *window* keeps is its
  caption, its page hooks, its automation tree and the frame around its client area, which is why
  `RootBox()` -- where a tree starts -- is the one thing the two answer differently.
- **`Widget::window()` is `Widget::surface()`**, and `Window::Run()` is `Surface::Run()`: what a widget
  reaches up to is the surface its tree is on, which is a menu's as much as a window's, and a
  program with one surface to draw has the same shorthand it had with one window. A page that wants the
  window itself asks `surface()->AsWindow()`, which is null inside a menu -- only the things that are a
  window's (its backdrop, its automation tree) need it, and `ReloadTheme()` moved up to `Surface` so
  that a page switching the theme does not have to be in a window to say so.
- **`Window::ReloadTheme` and `Window::ApplyThemeToFrame` are public**, which is what the theme mode's
  own documentation already told a page to call: a palette is built when a window is made, so a
  settings page that says `Theme(...)` while the window is up has said nothing until the window is told
  to build it again. Nothing else about the two changed.
- **`Animating()` is what a widget *draws*, not where it is.** A widget being carried somewhere by its
  container is not animating anything: that is the container's animation, and it is the container's
  *layout* that reports it, through `Layout::Gliding()`. A widget that is only being moved answers no.
  Two things follow. A page scrolling under a stationary pointer costs nothing -- the view says it is
  animating and the forty controls in it say they are not -- and a control the pointer happens to be
  over lights up on the way past while the ones beside it stay quiet. And the walk down stops at a
  gliding layout instead of descending into a subtree whose answer is already known.
- The root widget is placed where it is arranged, every time. It is not a child of any layout, so
  nothing glides it -- and a `drawn` rectangle left behind by the window's old size said "something is
  moving" for the rest of the window's life, with the frame loop turning frames for a page standing
  still. The change above is what makes this matter: without it, a resized window would stop animating
  altogether instead of never stopping.
- **The wheel walks up the tree.** A notch was offered to the widget under the pointer and then to the
  top layer; it is offered to that widget and to each thing it is inside of, in its own space, which is
  what lets a control in a scrolling container turn the container. The layer is still offered it after
  the walk.
- **A window that changed size places the tree instead of gliding it.** The glide is what animates a
  layout change -- a card stepping down when something above it opens -- but a subtree *tracking* a box
  that keeps moving is not a layout change: the glide closes a fraction of the gap per frame, so the
  target runs away from it, and at the speed somebody drags a window border that is hundreds of DIPs. A
  window is being dragged by its border, every frame of it is the new size, and the arrangement that
  follows one therefore places what it arranged (`PlaceSubtree`). Every other arrangement glides as it
  did, and the navigation pane's page is placed the same way while its pane is moving, for the same
  reason.
- **Every control answers `Measure(const Room &) const` instead of being handed a rectangle**, and
  draws inside the one it was given. A button is as wide as its label, a field is as wide as the room
  it is in, a ring is as big as it says it is.
- **`Widget::ShowFocusRing()`**, so a control asking whether to draw its focus ring no longer reaches
  through `owner` into the window -- and a control in no window answers no.

### Removed

- `Window::Layout()`, `Window::PaintPage()`, `AddWidget`, `ClearWidgets`, and the flat list of widgets
  behind them. What a page used to draw in `PaintPage` is widgets now, and what its `Layout()` used to
  compute is what a layout does.
- `Widget::owner`, `persistent`, `z`, `scrolls`, `leavingWith`, and the two rectangle lists a control
  used to find its own hit test and its own clip in. The tree answers all four questions.

### Fixed

- **A drop-down's panel is as tall as the room, not as tall as the choice left it.** Its height was the
  rows above the chosen one, the chosen one, and the rows below it -- and a choice near either end of
  the list has no rows below it, so choosing the last option opened a panel one row tall with the rest
  of the list scrollable inside it. The room decides the height now, in whole rows, and the choice only
  decides where the list sits inside it; one height for the whole list is also what keeps every notch of
  a wheel landing on a row.

- **A clipping container is clipped where it is *drawn*, not a glide past it.** The clip box came from
  the widget's `drawn` rectangle, but it is pushed in the space the paint walk's transform has just put
  on -- and that space is the parent's with the widget's own glide already taken out of it, because the
  transform is what carries a widget painting at `rect` to `drawn`. The box therefore landed one glide
  further along than the thing it clipped: a list sliding under its own panel showed a whole row past
  the panel's edge, and the row at the other edge was cut through the middle of its text. Only a
  gliding `ScrollView` could show it, and the only one there is is a flyout's panel on the frames a
  choice moves -- which is exactly when a list is being read.
- **A `DropDown` opens with its chosen row on the control's line.** The room the panel is placed from
  is worked out as the page's own box in the page's space -- the same rectangle the flyout's layout is
  handed -- and the rows above and below the chosen one are as many whole rows as that room has, so the
  alignment has the first say and the panel's edges are what give way. Worked out from a room ~10 DIP
  too generous, the panel was clamped against the box's bottom edge and took the choice off the control
  by that much.
- **The panel of a `DropDown` is a whole number of rows, and its mark answers the gesture.** A panel
  cut off in the middle of a row is a row half drawn and half of the next one's business -- at the edge
  the eye is on when a list opens, and again at every clamp -- so the height is rounded down to whole
  rows. The accent mark is placed by the control rather than by an arrangement while the list under it
  is scrolled, from the column's *drawn* rectangle: an arrangement runs before the tick that moved the
  list, so a mark left to one is drawn at the scroll of the frame before, which reads as an indicator
  trailing the list it belongs to.
- **The mark of a `DropDown` is on its row whatever moved the list.** It was placed by the wheel's own
  scroll -- a flag only that gesture raised -- so a thumb dragged on the list's scroll bar left it
  standing where it was until something else happened to put it right. What the mark asks is now asked
  of the list instead: a placement speaks for the mark only while the list is where the placement left
  it.
- **A step is the same placement as opening.** Where a step used to move the view only when it had to,
  it now moves it by the row the choice moved by, so the panel stays where the choice put it and the
  rows travel under the mark. The other way round, the chosen row ends up on some other row of the
  panel, the panel has to move to put it back on the control, and near an end of the list the room
  clamps it -- which took the choice 10 DIP off the control's line with 17 rows of room to spare. One
  piece of arithmetic for both also means one place where the view a placement asks for is sent into a
  panel that can take it: the first send is clamped against the viewport the panel has *then*, and the
  panel is being placed for a height it does not have yet.
- **A tree that owes an arrangement is a window with a frame to run.** The frame loop turns only for a
  window that is moving -- something animating, or asking for one -- and the arrangement of a change
  made by the message just handled happens inside a frame. A change made while nothing was animating
  therefore waited for whatever else happened to paint: a scroll bar dragged on an open list that was
  already woken by the pointer moved the view *two seconds* later, when the bar's auto-hide timer
  happened to repaint the window.
- **A menu reads the pointer in the space its rows are drawn in.** The panel kept its rows measured from
  its own top edge while the window handed it points in the space its `rect` is measured in -- the client
  area's, which has the margin for the shadow in it -- so every move and every press was read as one
  `kMargin` (18 DIP) further up the menu than it was. That is more than half a row, so the row under the
  hand was the row above it, and below a separator it was the disabled row after the line: clicking a
  row under a line picked the row above the line, or nothing at all. The two are one space now, taken off
  in `RowAt` so that no caller can hand it the wrong one, and the rows a screen reader is offered are
  reported in it too -- an element's items are written in the space the widget's `rect` is in, so the
  panel's own origin is part of them, and every row used to be reported a margin up the menu.

- **A wheel over a menu's own window scrolls that menu.** `WM_MOUSEWHEEL` was handled only in a window's own
  message handling -- and a menu is a `Popup`, whose window never goes through that one, so a wheel over an open
  menu did nothing at all while the same wheel over the window behind it scrolled the menu through `Menus`' own
  hook. It is handled where both kinds of surface pass through now (`Surface::HandMessage`, which is also where a
  click is answered), so a popup gets a wheel as a window does; only the window has a page to hand an unclaimed
  notch on to.
- **A program ends when its main window is closed, and not before.** The app's loop ended when its list of
  surfaces was empty -- and a menu or a tip is a surface in that list which stays in it for as long as the page
  does, so a window closed after a menu had ever been opened never ended the program at all: the window goes, the
  screen is empty, and the process runs on with nothing to do. `Surface::main_window` is the first window to join
  the loop, unless the page says otherwise with `set_main_window`; a `Popup` is never it, a program with no main
  window ends with the last of its windows, and a dwell that has opened a submenu now stops itself rather than
  opening whatever a later repeat finds under the hand.

## [0.8.1] - 2026-09-29

### Changed

- **A commit is only reported when there is something to commit.** `TextBox::onCommit` fired from
  `OnBlur` whether or not the text had changed, and `Slider::onCommit` fired from `OnRelease` for a
  press on the knob that left the value exactly where it was. A page that writes a file, or marks
  itself dirty, on the strength of a commit therefore did it for the act of clicking into a field or
  touching a slider -- and a "saved" that appears because somebody clicked somewhere is worse than no
  "saved" at all. Both now follow the rule `onChange` has always kept: a notification about a change
  is not sent when nothing changed. `Widget::OnFocus` is new, and is how the field knows what it
  held when it was focused; a slider remembers whether the gesture moved the value at all.

## [0.8.0] - 2026-09-28

### Added

- **`ProgressRing`.** The indeterminate ring, to WinUI's own numbers rather than to an impression of
  them: the numbers come from the Lottie visual the control actually draws (`ProgressRingIndeterminate`
  -- an 80 unit box, a radius of 35, a stroke of 7.5, round ends, 60 fps, 120 frames, two seconds a
  cycle). A cycle is a steady 450 degrees a second and an arc that grows from a dot to half the circle
  over the first second -- its head running away from a fixed tail -- and shrinks back to a dot over
  the second, its tail catching up with a head that has stopped. It follows `ProgressBar` in every
  other respect: self-driving, and its phase read from the clock rather than counted across frames, so
  that a page laying itself out does not start the animation over. The determinate state draws a track
  and fills it from the top clockwise; `RingStyle::Subtle` is the grey ring, for a panel waiting on
  something rather than a control reporting it. The gallery draws the indeterminate one.

### Changed

- **An icon-only button centres its glyph, and has no name until it is given one.** A `Button` with a
  glyph and no label had its icon placed where a label's left edge would have been, in a box the width
  of a label; it is now measured and centred, so an icon-only button is as wide as it looks. Its
  accessible name was the label even when there was no label -- an empty name rather than no name, and
  not what `Widget::AccessibleName` asks for. It answers null now, and `Widget::accessibleName` is how
  such a button gets a name, which `AccessibleLabel()` was already set up to prefer.
- **`Painter::TextWrappedCentred`.** A paragraph centred line by line and as a block, clipped to the
  rectangle. `TextWrapped` cannot say it -- the alignment of the lines belongs to the text format, and
  the format is shared -- so an empty panel's one line of grey had nowhere to come from.
- **`glyph::kCancel`.** `ChromeClose` is the caption button's and is drawn heavier than the icons a
  page puts beside it; `Cancel` (`E711`) is the thin one, next to something like Refresh.

## [0.7.0] - 2026-09-28

### Added

- **`glyph::kCellPhone`.** The icon list gained the cell phone (`E8EA`) -- the device on the far
  end of a remote session, which is a thing a page tends to need. It is the phone Fluent Icons
  shares with Segoe MDL2 Assets; the phone-with-a-screen icons next to it are Windows 11's own and
  would draw the substitution box on the fallback, which is the rule `glyphs.h` states and now also
  says how to check.

### Changed

- **A window sets up what it needs.** `Window::Create` opens the COM apartment (WIC for the caption
  icon and `Window::Image`, and UI Automation) on the thread that makes the window, and sets
  per-monitor v2 where the process has not said anything about DPI -- which is every launch with no
  manifest. What a program used to have to do in `wWinMain` it now only has to do if it wants to: a
  program that initialises COM itself keeps its own apartment, and `EnablePerMonitorDpi()` still
  overrides a manifest. The three examples lost both calls.

## [0.6.1] - 2026-09-28

### Fixed

- **The version in an installed package was whatever CMake last configured with.**
  `micula-config-version.cmake` is written at configure time and nothing made `version.h` a
  dependency of that, so bumping the version and only running a build wrote a package file that
  still answered with the previous number: `find_package(micula 0.6 CONFIG)` against a freshly
  built 0.6.0 said 0.5.0, and a request for the new minor was refused by a package of the new minor.
  Editing `version.h` re-runs CMake now, which is the only other thing that would have.

## [0.6.0] - 2026-09-28

### Added

- **UI Automation.** A control drawn by hand is invisible to a screen reader unless the window says
  otherwise, and now it does: the window answers `WM_GETOBJECT` with a provider, the page's visible
  controls become elements of it in paint order, and a control says four things about itself --
  `AccessibleName()`, `AccessibleType()`, `AccessibleToggle()` and `AccessibleValue()`, plus `tips`,
  which is also what a client reads as the help text -- and `accessibleName`, for a page that knows
  a name the control does not. Invoke and Toggle are driven through
  `OnActivate`, so a control that works from the keyboard works from a screen reader; a focus
  change is announced; a client can ask which control is at a point on the screen. Nothing runs
  unless a client is listening, and `UIAutomationCore` is looked up at run time rather than linked,
  so a program built on this takes on no new load-time dependency and one that never meets a screen
  reader never loads it. Button, CheckBox, ToggleSwitch, DropDown, Slider, ProgressBar, TextBox and
  Segmented answer; the scroll bar and the navigation pane do not yet, per-item elements are not
  there, and values are read-only.

## [0.5.0] - 2026-09-28

### Added

- **`App`**: one message loop, as many windows as it is given, on one thread -- and `Window::Run()`
  is the shorthand for the one-window case, running the same loop. A window that did not start the
  loop is ticked and painted like any other; before this, a second window never animated at all, and
  a page on it that laid itself out in a callback would have freed the widgets under its own feet,
  because the dispatch guard was the running window's. `App::Add`, `Remove`, `Run`, `Quit`,
  `Running`, and on the window `app`, `OnClosed()`, `BeginPump`/`EndPump`. A window added to a loop
  that is already running is brought up to it there and then -- its frame clock and its caret timer
  are started, where before neither was ever started, which made every frame of every animation on
  that window a hundred milliseconds long whatever the real interval was, so an 83 ms transition was
  over before the second frame of it -- and a window destroyed while the loop goes on gives back its
  device and its fonts at that point rather than at the end of `Run()`, which only ever reached the
  windows still standing.

### Fixed

- The frame loop's fallback pacing -- the path taken where the compositor's own clock is not
  available -- read the monitor's rate once per *program* rather than once per stretch of animation,
  which is what its comment claimed and what the mark it measures the wait from assumed: from the
  second animation of the run onwards, the loop paced itself against a mark taken minutes earlier and
  drew frames as fast as the machine could, a window animating at several times its display's rate.
  The state is cleared where the loop goes idle, beside the clocks.

## [0.4.0] - 2026-09-28

### Added

- **`Dialog`.** A question with buttons on it: a title, a body, a footer of buttons on a surface of
  its own under a separator line, a border and a shadow, over the layer below it. The buttons are the
  dialog's own -- a page adds the dialog and nothing else, which is what the new `Widget::OnAdded`
  hook is for -- and `onResult` arrives with the number the page gave the button that was pressed,
  after the dialog has started leaving, so that laying the page out there cannot take the panel off
  the screen mid-fade. Esc reports `cancelResult`, `lightDismiss` stays off, and Enter presses the
  accent button unless `enterTakesPrimary` is turned off. The `nav` example has one on the Debug
  page.
- **`Painter::Shadow` got a shape and a unit.** Its last argument is the strength that lands on the
  surface rather than a per-layer alpha, and the weights now fall off quadratically, so a long shadow
  fades into what it is cast on instead of ending on a step. `StrokeRound`'s corner comes in with its
  stroke, which is the same arithmetic `Panel` already did: outer radius minus the margin is the
  inner radius, and anything else leaves the corner not quite round where the stroke meets it.
  `Palette::dialogStroke` is new -- a dialog's 1-DIP contour, heavier than a flyout's, because on
  Windows that stroke is what replaces the sharp half of a shadow.
- **`micula::Theme(ThemeMode)`** -- `Auto`, `Light` or `Dark`, the same three states the animation
  switch has. `Window::ReloadTheme` resolves through it now, so a program that has said Dark is not
  put back on the machine's answer when Windows announces that the colours changed; setting `pal` by
  hand, which is what the examples did, was exactly that. `DarkTheme()` is the resolved answer and is
  what `Create` builds the first palette from.
- The `nav` example's Settings page -- the pane's second footer row, which until now drew the "about"
  filler -- offers a theme to pick, through the switch above.

## [0.3.0] - 2026-09-28

### Added

- **Layers.** `Layer` is a control that floats over the page -- a dialog, a flyout, a menu, a tip --
  with the things a control that merely has a `z` does not have: it takes the input under it, it can
  light-dismiss, it can dim what is behind it, and it **fades in and out over `motion::kFast`** as
  one group with its smoke and the controls the page put on it. A leaving layer outlives the layout
  its dismissal causes, and so do the controls on it -- otherwise they would vanish from under a
  panel that was still on screen -- and none of them answers the pointer, the Tab ring, Enter or Esc
  while it goes. `lightDismiss` is **off by default**: a `Popup` carries `IsLightDismissEnabled` and
  a `ContentDialog` has no such property, and a question that has to be answered is not answered by
  a stray click on the dim. `Layer::Close()`, `CoverPage()`, `Body()`, `FocusRing()`,
  `DefaultButton()`, `Arrival()`. The rectangle stops at the caption bar on purpose, so dragging the
  window and the snap-layout flyout keep working with a modal open.
- **`Painter::Shadow`**, the shadow a surface over the page casts. It is the stack of rounded
  rectangles the drop-down used to build for itself, in one place and with the numbers as arguments --
  a flyout's are narrow, a dialog's are wide -- because what reads as height over a dim is the spread
  rather than the darkness.
- **`Window::DismissOthers` spares the layer that was clicked**, and a click on a layer's dim is
  handled by `Layer::OnPress` rather than by the window's "something else was clicked" broadcast --
  which cannot reach the layer it dismisses, because the layer covers the page and is itself the
  thing that was clicked.
- The `nav` example has a layer of its own on the Debug page: a panel with two controls on it, and
  a card that says how many times the button on it has been pressed without the layer going away.

## [0.2.0] - 2026-09-28

0.1.0 was the number this library was written under and was never tagged or published, so this is
its first release: what follows is what the library *is*, rather than what changed since something
else.

### Added

- **The window.** Per-monitor v2 DPI, a DirectComposition surface, and a title bar drawn by the
  library over a real one -- so dragging, double-click to maximise and the Windows 11 snap-layout
  flyout keep working without any of them being reimplemented. Mica by default, and a frame loop
  paced by the compositor clock rather than by a timer.
- **Controls.** Button, CheckBox, ToggleSwitch, Segmented, Slider, DropDown, TextBox, ProgressBar,
  ScrollBar, and the navigation pane in three styles with a footer and a scroll bar of its own.
- **Scrolling as a transform**, not a layout: a page returns `ClipRect()` and
  `ContentTransform()`, and its controls are never laid out again to scroll them.
- **Animation** from WinUI's published numbers: `motion::Track`, `Span`, `Ramp` and `Follow` for
  moving things, `Decel`, `Accel` and `InOut` for the shapes, and one switch -- `micula::Animations()`
  -- that turns all of it off. It follows the machine's "Animation effects" setting until a program
  says otherwise. Progress bars and timers are not animation and keep running.
- **Threads.** `Post` runs a callable on the window's thread, from any thread; `PostSlot` coalesces
  a worker that has more news than the window needs. Nothing in the library is synchronised: a
  control belongs to the thread that made it.
- **Text.** `Fonts`, `Painter::Text` and `TextWrapped`, an IME-aware caret, and clipboard
  copy/paste in `TextBox`.
- **A page is a `Window` subclass**: `Layout()`, `PaintPage()`, `OnTick()`, `ContentTransform()`,
  `ClipRect()`, `OnAppMessage()`, `Timer`, and a `Widget` base carrying the hooks a control of
  one's own needs.
- **The icon code points**, in `micula/glyphs.h`, named as Microsoft names them, with a fallback to
  Segoe MDL2 Assets.
- **Examples**: `nav`, a playground with every switch on a Debug page; `gallery`; `settings`.
- **Documentation** under `docs/`: the window, the controls, drawing, custom controls, and what a
  program has to provide.
