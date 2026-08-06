#pragma once

#include <memory>

#include <gtkmm.h>

#include "../core/mime.hh"
#include "../models/account.hh"
#include "../models/message.hh"

namespace aria {

enum class ReplyKind { Reply, ReplyAll, Forward };

// Right-hand pane: shows one decoded message. The body is plain text (HTML,
// if any, is stripped upstream), which is both the most secure choice (no web
// engine, no remote content) and the most screen-reader friendly.
class MessageView : public Gtk::Box {
 public:
  MessageView();

  void set_message(std::shared_ptr<FullMessage> msg, const Account& account);
  void clear();

  // Apply the user's reading font preference (family may be empty for the
  // system default; monospace forces a fixed-width family).
  void apply_font(const Glib::ustring& family, int size, bool monospace);

  // Show or hide the From/To/Subject/Date header block above the body. The
  // setting is applied immediately and remembered for the next set_message().
  void set_show_headers(bool show);

  sigc::signal<void(ReplyKind)> signal_reply;

 private:
  Gtk::Box header_box_;
  Gtk::Label from_label_, to_label_, cc_label_, subject_label_, date_label_;
  Gtk::ScrolledWindow scroll_;
  Gtk::TextView body_;
  Glib::RefPtr<Gtk::TextBuffer> buffer_;
  Glib::RefPtr<Gtk::TextTag> body_tag_;
  Gtk::Box attachments_box_;
  Gtk::Label attachments_header_;
  Gtk::Box actions_box_;
  Gtk::Button reply_btn_, reply_all_btn_, forward_btn_;
  Gtk::Label empty_label_;

  std::shared_ptr<void> alive_;
  bool show_headers_ = true;
  bool has_message_ = false;

  void on_save_attachment(Attachment att);
};

}  // namespace aria