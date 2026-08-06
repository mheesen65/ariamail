#pragma once

#include <functional>

#include <gtkmm.h>

#include "../core/mail-service.hh"
#include "../models/account.hh"

namespace aria {

class Application;

// A guided account setup using Gtk::Assistant. Common providers are
// auto-detected from the email address; both servers can be tested before the
// account is saved, and the result of each test is spoken through the screen
// reader.
class SetupWizard : public Gtk::Assistant {
 public:
  SetupWizard(Application& app,
               std::function<void(const Account&, const std::string&)> on_done);

 private:
  Application& app_;
  std::function<void(const Account&, const std::string&)> on_done_;

  Gtk::Box intro_box_;
  Gtk::Grid identity_grid_;
  Gtk::Box incoming_box_;
  Gtk::Box outgoing_box_;
  Gtk::Box summary_box_;

  Gtk::Label name_label_;
  Gtk::Entry name_entry_;
  Gtk::Label email_label_;
  Gtk::Entry email_entry_;

  Gtk::Label imap_host_label_;
  Gtk::Entry imap_host_;
  Gtk::Label imap_port_label_;
  Gtk::SpinButton imap_port_;
  Gtk::Label imap_security_label_;
  Gtk::DropDown imap_security_;
  Glib::RefPtr<Gtk::StringList> security_model_;
  Gtk::Label imap_user_label_;
  Gtk::Entry imap_user_;
  Gtk::Label imap_pass_label_;
  Gtk::Entry imap_pass_;
  Gtk::Button imap_test_;
  Gtk::Label imap_result_;

  Gtk::Label smtp_host_label_;
  Gtk::Entry smtp_host_;
  Gtk::Label smtp_port_label_;
  Gtk::SpinButton smtp_port_;
  Gtk::Label smtp_security_label_;
  Gtk::DropDown smtp_security_;
  Gtk::Label smtp_user_label_;
  Gtk::Entry smtp_user_;
  Gtk::Button smtp_test_;
  Gtk::Label smtp_result_;

  Gtk::Label summary_label_;

  // Liveness token so a slow connection test can't touch a destroyed wizard.
  std::shared_ptr<void> alive_;

  bool imap_ok_ = false;
  bool smtp_ok_ = false;

  void build_intro();
  void build_identity();
  void build_incoming();
  void build_outgoing();
  void build_summary();

  void auto_detect(const std::string& email);
  void on_email_changed();
  void on_security_changed(bool imap);
  void on_prepare(Gtk::Widget* page);
  void on_entry_changed();
  void do_test(bool imap);
  void on_apply();
  void on_cancel();

  void set_page_complete_for(Gtk::Widget& page);
  TlsMode selected_tls(const Gtk::DropDown& d) const;
  Account build_account() const;
};

}  // namespace aria