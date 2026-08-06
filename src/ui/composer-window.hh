#pragma once

#include <gtkmm.h>

#include "../core/mime.hh"
#include "../models/account.hh"
#include "application.hh"

namespace aria {

// A compose window for new mail, replies, and forwards. The pre-fill
// (recipients, subject, quoted text, threading headers) comes in through the
// constructor; the user types the body and sends.
class ComposerWindow : public Gtk::Window {
 public:
  ComposerWindow(Application& app, const Account& account, ComposeRequest prefill);

 private:
  Application& app_;
  Account account_;
  ComposeRequest prefill_;   // carries quote block + threading headers

  Gtk::HeaderBar header_;
  Gtk::Button send_btn_, attach_btn_;

  Gtk::Label to_label_, cc_label_, subject_label_;
  Gtk::Entry to_entry_, cc_entry_, subject_entry_;
  Gtk::ScrolledWindow scroll_;
  Gtk::TextView body_;
  Glib::RefPtr<Gtk::TextBuffer> buffer_;
  Gtk::Box attach_box_;
  Gtk::Label status_;

  std::vector<std::string> attachments_;
  std::shared_ptr<void> alive_;

  void on_attach();
  void on_send();
  void rebuild_attach_list();
  void set_busy(bool busy, const Glib::ustring& status);
  void announce(const Glib::ustring& msg);
  ComposeRequest build_request() const;
};

}  // namespace aria