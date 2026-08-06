#include "application.hh"

#include "composer-window.hh"
#include "main-window.hh"
#include "settings-window.hh"
#include "setup-wizard.hh"

#include "../util/log.hh"

#include <gtkmm.h>

namespace aria {

namespace {
// App-wide CSS for the custom style classes used by the UI. We use standard
// GTK named colours so it adapts to both light and dark themes, and avoid any
// hardcoded colours that would fight the system theme or hurt contrast.
constexpr const char* kAppCss =
    ".dim-label { opacity: 0.55; }"
    ".unread { font-weight: 700; }"
    ".unread-badge {"
    "  background-color: @theme_selected_bg_color;"
    "  color: @theme_selected_fg_color;"
    "  border-radius: 9999px;"
    "  padding: 1px 8px;"
    "  font-size: smaller;"
    "  font-weight: bold;"
    "}"
    ".folder-header { font-weight: 700; padding: 6px 4px 2px 4px; }"
    ".message-body { padding: 4px 2px; }";
}  // namespace

Glib::RefPtr<Application> Application::create() {
  return Glib::make_refptr_for_instance(new Application());
}

Application::Application() : Gtk::Application(kApplicationId) {
  Glib::set_application_name("Aria Mail");
}

Application::~Application() = default;

void Application::on_startup() {
  Gtk::Application::on_startup();

  settings_ = Gio::Settings::create(kSettingsSchemaId);
  add_app_actions();
  load_css();
  service_.start();
}

void Application::load_css() {
  auto provider = Gtk::CssProvider::create();
  provider->load_from_data(Glib::ustring(kAppCss));
  if (auto display = Gdk::Display::get_default()) {
    Gtk::StyleContext::add_provider_for_display(
        display, provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  }
}

void Application::add_app_actions() {
  add_action("new-mail", sigc::mem_fun(*this, &Application::action_new_mail));
  add_action("refresh", sigc::mem_fun(*this, &Application::action_refresh));
  add_action("settings", sigc::mem_fun(*this, &Application::action_settings));
  add_action("about", sigc::mem_fun(*this, &Application::action_about));
  add_action("quit", sigc::mem_fun(*this, &Application::action_quit));

  set_accels_for_action("app.new-mail", {"<Ctrl>N"});
  set_accels_for_action("app.refresh", {"<Ctrl>R"});
  set_accels_for_action("app.settings", {"<Ctrl>comma", "<Ctrl>Shift>S"});
  set_accels_for_action("app.about", {"F1"});
  set_accels_for_action("app.quit", {"<Ctrl>Q"});
}

void Application::on_activate() {
  Gtk::Application::on_activate();

  if (service_.accounts().empty()) {
    auto* wizard =
        Gtk::make_managed<SetupWizard>(*this,
            [this](const Account& a, const std::string& pw) {
              on_wizard_done(a, pw);
            });
    add_window(*wizard);
    wizard->present();
  } else {
    present_main_window();
  }
}

void Application::on_wizard_done(const Account& account,
                                 const std::string& password) {
  add_account(account, password);
  for (Gtk::Window* w : get_windows()) {
    if (dynamic_cast<SetupWizard*>(w)) w->close();
  }
  present_main_window();
}

void Application::present_main_window() {
  if (!main_window_) {
    main_window_ = Gtk::make_managed<MainWindow>(*this);
    add_window(*main_window_);
  }
  main_window_->present();
}

void Application::open_settings() {
  if (!settings_window_) {
    settings_window_ = Gtk::make_managed<SettingsWindow>(*this);
    add_window(*settings_window_);
    settings_window_->signal_hide().connect(
        [this]() { settings_window_ = nullptr; });
  }
  settings_window_->present();
}

void Application::open_composer(const Account* account,
                                const ComposeRequest* prefill) {
  auto accs = service_.accounts();
  Account a =
      account ? *account : (accs.empty() ? Account{} : accs.front());
  ComposeRequest req = prefill ? *prefill : ComposeRequest{};
  if (req.from_email.empty()) {
    req.from_email = a.email;
    req.from_name = a.display_name;
  }
  auto* w = Gtk::make_managed<ComposerWindow>(*this, a, std::move(req));
  add_window(*w);
  w->present();
}

void Application::add_account(const Account& a, const std::string& password) {
  service_.add_account(a, password);
  signal_accounts_changed.emit();
}

void Application::update_account(const Account& a, const std::string& password) {
  service_.update_account(a, password);
  signal_accounts_changed.emit();
}

void Application::remove_account(const std::string& id) {
  service_.remove_account(id);
  signal_accounts_changed.emit();
}

void Application::add_account_wizard() {
  auto* wizard =
      Gtk::make_managed<SetupWizard>(*this,
          [this](const Account& a, const std::string& pw) {
            on_wizard_done(a, pw);
          });
  add_window(*wizard);
  wizard->present();
}

void Application::action_new_mail() { open_composer(); }

void Application::action_refresh() {
  if (main_window_) main_window_->refresh();
}

void Application::action_settings() { open_settings(); }

void Application::action_about() {
  auto* dlg = Gtk::make_managed<Gtk::AboutDialog>();
  dlg->set_program_name("Aria Mail");
  dlg->set_version(kVersion);
  dlg->set_comments("Accessible, secure email client for Linux");
  dlg->set_copyright("© 2026 Aria Mail contributors");
  dlg->set_license_type(Gtk::License::LICENSE_MIT_X11);
  dlg->set_website_label("Aria Mail");
  if (auto* active = get_active_window()) {
    dlg->set_transient_for(*active);
    dlg->set_modal(true);
  }
  dlg->present();
}

void Application::action_quit() { quit(); }

void Application::on_shutdown() {
  service_.stop();
  Gtk::Application::on_shutdown();
}

}  // namespace aria