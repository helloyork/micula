// Micula / widgets.h
//
// The control vocabulary -- Button, CheckBox, ToggleSwitch, Segmented, Slider, TextBox,
// ProgressBar, ProgressRing -- and the things a page is built *out of* rather than filled with: the
// View a layout arranges, the Label and Heading that are its words, and the Card the platform's
// settings rows are made of.
//
// Kept small on purpose. Every control here is drawn by hand in four states, and the
// next one is not free -- it is another rest/hover/pressed/disabled quartet to get
// right in both themes, another Tab stop to wire, and another thing that can look
// subtly unlike Windows. When a page needs something this list does not have, the
// first answer is to express it with what is here; the second is a Widget subclass
// of the page's own, which is exactly what these are.
//
// SideNav is here for a different reason: it is not a control a page repeats, it is a
// piece of a *window*. Every window that has one would otherwise build it again out of
// its own constants -- which is what examples/settings did, forty lines a window of
// rows, a travelling accent bar, a hit test and a layout of its own. That work is what
// a layout is for, and is why a nav is a column with a selection in it rather than a
// control with its own idea of where things go.
//
// Every geometry number below is in DIPs and comes from Microsoft's own control
// specs (a 32-DIP control height, a 20-DIP checkbox, a 40x20 switch with a 12-DIP
// knob). They are written as literals rather than named constants where they are
// used once, because a constant named kKnobInset that appears in one expression is
// harder to check against the spec than the number itself.
//
// Each control has a header of its own -- button.h, text_box.h and so on -- and this file
// is the set of them: include it and you have every one, or include the single control a
// page draws and parse nothing else.
//
// **Every control in the library is in the list.** The one that was still written against the flat
// widget list this branch replaced -- side_nav.h, which built its rows by hand and reached into the
// window for the rectangles it put them in -- has a layout of its own now, and a page that includes
// this file has all of them.
//
// scroll_bar.h is included by scroll_view.h rather than listed here: a bar is not something a page
// puts somewhere, it is the part of a scrolling container that shows where the page is.

#pragma once

#include "window.h"
#include "popup.h"
#include "menu.h"
#include "tip.h"

#include "button.h"
#include "card.h"
#include "card_group.h"
#include "check_box.h"
#include "dialog.h"
#include "drag_controls.h"
#include "drop_down.h"
#include "image_view.h"
#include "shortcut.h"
#include "navigation_view.h"
#include "page_host.h"
#include "progress_bar.h"
#include "progress_ring.h"
#include "rich_label.h"
#include "scroll_view.h"
#include "segmented.h"
#include "tab_strip.h"
#include "side_nav.h"
#include "slider.h"
#include "text.h"
#include "text_box.h"
#include "toggle_switch.h"
