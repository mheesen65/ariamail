#pragma once

#include <gtkmm.h>

#include "../core/mail-service.hh"
#include "../models/account.hh"

namespace aria {

// Left-hand pane: an accessible list of accounts and their folders. Selecting
// a folder emits signal_folder_selected(account_id, mailbox).
class FolderPane : public Gtk::Box {
 public:
  FolderPane();

  void set_folders(const std::vector<RefreshResult>& results,
                   const std::vector<Account>& accounts);
  void clear();

  sigc::signal<void(const std::string&, const std::string&)> signal_folder_selected;

 private:
  Gtk::ScrolledWindow scroll_;
  Gtk::ListBox list_;

  void on_row_activated(Gtk::ListBoxRow* row);
};

}  // namespace aria