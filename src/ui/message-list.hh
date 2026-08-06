#pragma once

#include <gtkmm.h>

#include "../models/message.hh"

namespace aria {

// Middle pane: an accessible list of message summaries. Activating a row
// emits signal_message_activated(uid).
class MessageList : public Gtk::Box {
 public:
  MessageList();

  void set_messages(const std::vector<MessageSummary>& msgs);
  void clear();
  void mark_seen(uint32_t uid);

  sigc::signal<void(uint32_t)> signal_message_activated;

 private:
  Gtk::ScrolledWindow scroll_;
  Gtk::ListBox list_;

  void on_row_activated(Gtk::ListBoxRow* row);
};

}  // namespace aria