#include "settings-window.hh"

#include "a11y.hh"
#include "../models/account.hh"
#include "../util/util.hh"

#include <gtkmm.h>

namespace aria {

namespace {
const char* kThemeKeys[] = {"system", "light", "dark"};
const char* kQuoteKeys[] = {"prefix", "none"};
}  // namespace

SettingsWindow::SettingsWindow(Application& app)
    : Gtk::ApplicationWindow(), app_(app) {
  set_title("Aria Mail — Settings");
  set_default_size(560, 640);
  set_titlebar(header_);
  header_.set_title_widget(*Gtk::make_managed<Gtk::Label>("Settings"));
  header_.set_show_title_buttons(true);

  content_.set_orientation(Gtk::Orientation::VERTICAL);
  content_.set_spacing(14);
  content_.set_margin_top(16);
  content_.set_margin_bottom(16);
  content_.set_margin_start(18);
  content_.set_margin_end(18);
  scroll_.set_child(content_);
  scroll_.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
  set_child(scroll_);

  build_accounts_section();
  build_reading_section();
  build_composing_section();
  build_mail_section();
  build_a11y_section();

  app_.signal_accounts_changed.connect(
      sigc::mem_fun(*this, &SettingsWindow::rebuild_accounts));
  rebuild_accounts();
}

Gtk::Box* SettingsWindow::add_section(const Glib::ustring& title) {
  auto* frame = Gtk::make_managed<Gtk::Frame>();
  auto* lbl = Gtk::make_managed<Gtk::Label>(
      "<b>" + Glib::Markup::escape_text(title) + "</b>");
  lbl->set_use_markup(true);
  lbl->set_halign(Gtk::Align::START);
  frame->set_label_widget(*lbl);
  auto* inner = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 10);
  inner->set_margin_top(10);
  inner->set_margin_bottom(10);
  inner->set_margin_start(14);
  inner->set_margin_end(14);
  frame->set_child(*inner);
  content_.append(*frame);
  return inner;
}

void SettingsWindow::add_switch(Gtk::Box* section, const Glib::ustring& label,
                                 const Glib::ustring& key) {
  auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
  auto* l = Gtk::make_managed<Gtk::Label>(label);
  l->set_halign(Gtk::Align::START);
  l->set_hexpand(true);
  l->set_wrap();
  auto* sw = Gtk::make_managed<Gtk::Switch>();
  sw->set_halign(Gtk::Align::END);
  sw->set_valign(Gtk::Align::CENTER);
  set_accessible_name(*sw, label);
  app_.settings()->bind(key, sw->property_active());
  row->append(*l);
  row->append(*sw);
  section->append(*row);
}

void SettingsWindow::add_spin(Gtk::Box* section, const Glib::ustring& label,
                               const Glib::ustring& key, int lo, int hi) {
  auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
  auto* l = Gtk::make_managed<Gtk::Label>(label);
  l->set_halign(Gtk::Align::START);
  l->set_hexpand(true);
  auto* sp = Gtk::make_managed<Gtk::SpinButton>();
  sp->set_range(lo, hi);
  sp->set_increments(1, 5);
  set_accessible_name(*sp, label);
  app_.settings()->bind(key, sp->property_value());
  row->append(*l);
  row->append(*sp);
  section->append(*row);
}

void SettingsWindow::add_entry(Gtk::Box* section, const Glib::ustring& label,
                                const Glib::ustring& key,
                                const Glib::ustring& placeholder) {
  auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
  auto* l = Gtk::make_managed<Gtk::Label>();
  l->set_text_with_mnemonic(label);
  l->set_halign(Gtk::Align::START);
  auto* e = Gtk::make_managed<Gtk::Entry>();
  e->set_hexpand(true);
  e->set_placeholder_text(placeholder);
  l->set_mnemonic_widget(*e);
  app_.settings()->bind(key, e->property_text());
  row->append(*l);
  row->append(*e);
  section->append(*row);
}

void SettingsWindow::build_accounts_section() {
  auto* s = add_section("Accounts");
  add_account_btn_.set_label("_Add account");
  add_account_btn_.set_use_underline(true);
  add_account_btn_.set_tooltip_text("Run the account setup wizard");
  add_account_btn_.signal_clicked().connect(
      sigc::mem_fun(app_, &Application::add_account_wizard));
  s->append(add_account_btn_);
  accounts_list_.set_selection_mode(Gtk::SelectionMode::NONE);
  s->append(accounts_list_);
}

void SettingsWindow::build_reading_section() {
  auto* s = add_section("Reading");
  add_entry(s, "Message _font:", "font-family",
            "System default (e.g. Sans)");
  add_spin(s, "Font _size:", "font-size", 8, 48);
  add_switch(s, "Use a monospace font", "use-monospace");
  add_switch(s, "Show message headers above the body", "show-headers");

  auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
  auto* l = Gtk::make_managed<Gtk::Label>();
  l->set_text_with_mnemonic("Color _scheme:");
  l->set_halign(Gtk::Align::START);
  l->set_hexpand(true);
  theme_model_ = Gtk::StringList::create({"System", "Light", "Dark"});
  theme_dd_.set_model(theme_model_);
  set_accessible_name(theme_dd_, "Color scheme");
  l->set_mnemonic_widget(theme_dd_);
  std::string t = app_.settings()->get_string("theme");
  theme_dd_.set_selected(t == "light" ? 1 : (t == "dark" ? 2 : 0));
  theme_dd_.property_selected().signal_changed().connect(
      sigc::mem_fun(*this, &SettingsWindow::on_theme_changed));
  row->append(*l);
  row->append(theme_dd_);
  s->append(*row);
}

void SettingsWindow::build_composing_section() {
  auto* s = add_section("Composing");
  auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
  auto* l = Gtk::make_managed<Gtk::Label>();
  l->set_text_with_mnemonic("Reply _quoting:");
  l->set_halign(Gtk::Align::START);
  l->set_hexpand(true);
  quote_model_ = Gtk::StringList::create({"Prefix with > (recommended)",
                                          "Don't quote"});
  quote_dd_.set_model(quote_model_);
  set_accessible_name(quote_dd_, "Reply quoting style");
  l->set_mnemonic_widget(quote_dd_);
  std::string q = app_.settings()->get_string("reply-quote-style");
  quote_dd_.set_selected(q == "none" ? 1 : 0);
  quote_dd_.property_selected().signal_changed().connect(
      sigc::mem_fun(*this, &SettingsWindow::on_quote_changed));
  row->append(*l);
  row->append(quote_dd_);
  s->append(*row);
}

void SettingsWindow::build_mail_section() {
  auto* s = add_section("Mail checking");
  add_switch(s, "Check for mail on startup", "check-on-startup");

  // The auto-refresh switch is built by hand (not via add_switch) so we can
  // grey out the "every N minutes" spinner when it is off.
  auto* ar_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
  auto* ar_l = Gtk::make_managed<Gtk::Label>();
  ar_l->set_text_with_mnemonic("Check _automatically");
  ar_l->set_halign(Gtk::Align::START);
  ar_l->set_hexpand(true);
  ar_l->set_wrap();
  ar_l->set_mnemonic_widget(auto_refresh_sw_);
  auto_refresh_sw_.set_halign(Gtk::Align::END);
  set_accessible_name(auto_refresh_sw_, "Check automatically");
  app_.settings()->bind("auto-refresh", auto_refresh_sw_.property_active());
  ar_row->append(*ar_l);
  ar_row->append(auto_refresh_sw_);
  s->append(*ar_row);

  auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
  auto* l = Gtk::make_managed<Gtk::Label>();
  l->set_text_with_mnemonic("Check every _minutes:");
  l->set_halign(Gtk::Align::START);
  l->set_hexpand(true);
  interval_spin_.set_range(1, 360);
  interval_spin_.set_increments(1, 5);
  set_accessible_name(interval_spin_, "Minutes between checks");
  l->set_mnemonic_widget(interval_spin_);
  app_.settings()->bind("refresh-interval-minutes", interval_spin_.property_value());
  row->append(*l);
  row->append(interval_spin_);
  s->append(*row);

  auto_refresh_sw_.property_active().signal_changed().connect(
      sigc::mem_fun(*this, &SettingsWindow::update_interval_sensitivity));
  update_interval_sensitivity();
}

void SettingsWindow::update_interval_sensitivity() {
  interval_spin_.set_sensitive(auto_refresh_sw_.get_active());
}

void SettingsWindow::build_a11y_section() {
  auto* s = add_section("Accessibility");
  add_switch(s, "Announce new mail through the screen reader", "announce-new-mail");
  add_switch(s, "Announce status changes (refreshing, sending, errors)",
             "announce-actions");
  auto* note = Gtk::make_managed<Gtk::Label>(
      "These announcements use the standard AT-SPI live-region signal, so they "
      "are spoken by Orca and other screen readers.");
  note->set_wrap();
  note->set_xalign(0.0);
  note->add_css_class("dim-label");
  s->append(*note);
}

void SettingsWindow::rebuild_accounts() {
  while (Gtk::Widget* c = accounts_list_.get_first_child()) accounts_list_.remove(*c);
  for (const auto& a : app_.accounts()) {
    auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto* l = Gtk::make_managed<Gtk::Label>();
    l->set_text(a.display_name.empty() ? Glib::ustring(a.email)
                                          : Glib::ustring(a.display_name + " <" + a.email + ">"));
    l->set_halign(Gtk::Align::START);
    l->set_hexpand(true);
    auto* rm = Gtk::make_managed<Gtk::Button>("Remove");
    rm->set_tooltip_text("Remove this account and its stored password");
    set_accessible_name(*rm, "Remove account " + a.email);
    rm->add_css_class("destructive-action");
    std::string id = a.id;
    rm->signal_clicked().connect([this, id]() { on_remove_account(id); });
    row->append(*l);
    row->append(*rm);
    accounts_list_.append(*row);
  }
  if (app_.accounts().empty()) {
    auto* empty = Gtk::make_managed<Gtk::Label>("No accounts. Click Add account to set one up.");
    empty->add_css_class("dim-label");
    accounts_list_.append(*empty);
  }
}

void SettingsWindow::on_remove_account(const std::string& id) {
  app_.remove_account(id);
}

void SettingsWindow::on_theme_changed() {
  app_.settings()->set_string("theme", kThemeKeys[theme_dd_.get_selected()]);
}

void SettingsWindow::on_quote_changed() {
  app_.settings()->set_string("reply-quote-style",
                              kQuoteKeys[quote_dd_.get_selected()]);
}

}  // namespace aria