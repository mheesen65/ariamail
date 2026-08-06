#pragma once

#include <gtkmm.h>

#include "../config.hh"
#include "../core/mail-service.hh"
#include "../core/mime.hh"
#include "../models/account.hh"

namespace aria {

class MainWindow;
class SetupWizard;
class ComposerWindow;
class SettingsWindow;

// The Gtk::Application. Owns the MailService and the GSettings, and creates
// the windows. App-scoped actions (new mail, refresh, settings, about, quit)
// live here so they — and their accelerators — work from any window.
class Application : public Gtk::Application {
 public:
  static Glib::RefPtr<Application> create();

  Application();
  ~Application() override;

  MailService& service() { return service_; }
  Glib::RefPtr<Gio::Settings> settings() { return settings_; }
  std::vector<Account> accounts() { return service_.accounts(); }

  void present_main_window();
  void open_settings();
  // Open a composer for an account (default = first account) with optional
  // pre-filled request (reply / forward).
  void open_composer(const Account* account = nullptr,
                     const ComposeRequest* prefill = nullptr);

  // Account lifecycle wrappers (also notify listeners via
  // signal_accounts_changed so the folder pane and settings stay in sync).
  void add_account(const Account& a, const std::string& password);
  void update_account(const Account& a, const std::string& password);
  void remove_account(const std::string& id);
  void add_account_wizard();

  sigc::signal<void()> signal_accounts_changed;

 protected:
  void on_startup() override;
  void on_activate() override;
  void on_shutdown() override;

 private:
  void add_app_actions();
  void load_css();
  void action_new_mail();
  void action_refresh();
  void action_settings();
  void action_about();
  void action_quit();

  void on_wizard_done(const Account& account, const std::string& password);

  MailService service_;
  Glib::RefPtr<Gio::Settings> settings_;
  MainWindow* main_window_ = nullptr;
  SettingsWindow* settings_window_ = nullptr;
};

}  // namespace aria