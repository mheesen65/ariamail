#pragma once

#include <memory>

#include <gtkmm.h>

#include "../core/mail-service.hh"
#include "../models/message.hh"
#include "application.hh"
#include "folder-pane.hh"
#include "message-list.hh"
#include "message-view.hh"

namespace aria {

// The main 3-pane window: folders | message list | message view. It owns no
// network state — everything goes through Application::service() and results
// arrive back here on the main thread.
class MainWindow : public Gtk::ApplicationWindow {
 public:
  explicit MainWindow(Application& app);
  void refresh();

 private:
  Application& app_;

  Gtk::HeaderBar header_;
  Gtk::Box title_box_;
  Gtk::Spinner spinner_;
  Gtk::Label status_;
  Gtk::Button new_btn_, refresh_btn_;
  Gtk::MenuButton menu_btn_;
  Glib::RefPtr<Gio::Menu> menu_;

  Gtk::Paned outer_, inner_;
  FolderPane folder_pane_;
  MessageList message_list_;
  MessageView message_view_;

  // Liveness token for async callbacks that outlive a user action.
  std::shared_ptr<void> alive_;

  std::string current_account_id_;
  std::string current_mailbox_;
  uint32_t current_uid_ = 0;
  std::shared_ptr<FullMessage> current_msg_;
  Account current_account_;

  void build_header();
  void build_body();
  void build_menu();

  void do_refresh(bool announce);
  void on_folder_selected(const std::string& account_id,
                           const std::string& mailbox);
  void on_message_activated(uint32_t uid);
  void on_reply(ReplyKind kind);
  void on_accounts_changed();
  void apply_preferences();
  void set_busy(bool busy, const Glib::ustring& status);
  void announce(const Glib::ustring& msg);
  void restore_geometry();
  void save_geometry();
};

}  // namespace aria