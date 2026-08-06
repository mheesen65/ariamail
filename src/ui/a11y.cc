#include "a11y.hh"

#include <gtkmm.h>

namespace aria {

void set_accessible_name(Gtk::Widget& widget, const Glib::ustring& name) {
  Glib::Value<Glib::ustring> value;
  value.set(name);
  widget.update_property(Gtk::Accessible::Property::LABEL, value);
}

}  // namespace aria