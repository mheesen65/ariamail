#pragma once

// A tiny shared helper for the one piece of the GTK 4 accessibility API the UI
// uses repeatedly: setting the name a screen reader announces for a widget.
// GTK 4 exposes this via the Gtk::Accessible LABEL property (there is no direct
// set_accessible_name() setter), so we wrap the Glib::Value plumbing here and
// keep the call sites readable.

#include <glibmm/ustring.h>

namespace Gtk {
class Widget;
}

namespace aria {

// Set the accessible name (the LABEL property) of @a widget to @a name.
void set_accessible_name(Gtk::Widget& widget, const Glib::ustring& name);

}  // namespace aria