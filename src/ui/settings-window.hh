#pragma once

#include <gtkmm.h>

#include "application.hh"

namespace aria {

// A single, scrollable preferences window. Boolean and numeric settings bind
// directly to GSettings; the two enum-like choices (theme, quote style) are
// handled manually via the drop-downs. The accounts section lets the user add
// and remove accounts.
class SettingsWindow : public Gtk::ApplicationWindow {
 public:
  explicit SettingsWindow(Application& app);

 private:
  Application& app_;

  Gtk::HeaderBar header_;
  Gtk::ScrolledWindow scroll_;
  Gtk::Box content_;

  Gtk::ListBox accounts_list_;
  Gtk::Button add_account_btn_;

  Gtk::DropDown theme_dd_, quote_dd_;
  Glib::RefPtr<Gtk::StringList> theme_model_, quote_model_;
  Gtk::SpinButton interval_spin_;
  Gtk::Switch auto_refresh_sw_;

  Gtk::Box* add_section(const Glib::ustring& title);
  void add_switch(Gtk::Box* section, const Glib::ustring& label,
                  const Glib::ustring& key);
  void add_spin(Gtk::Box* section, const Glib::ustring& label,
                const Glib::ustring& key, int lo, int hi);
  void add_entry(Gtk::Box* section, const Glib::ustring& label,
                 const Glib::ustring& key, const Glib::ustring& placeholder);

  void build_accounts_section();
  void build_reading_section();
  void build_composing_section();
  void build_mail_section();
  void build_a11y_section();

  void rebuild_accounts();
  void on_remove_account(const std::string& id);
  void on_theme_changed();
  void on_quote_changed();
  void update_interval_sensitivity();
};

}  // namespace aria