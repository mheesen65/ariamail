#include "composer-window.hh"

#include "../util/util.hh"

#include <giomm/file.h>
#include <gtkmm.h>

namespace aria {

ComposerWindow::ComposerWindow(Application& app, const Account& account,
                               ComposeRequest prefill)
    : Gtk::Window(), app_(app), account_(account), prefill_(std::move(prefill)),
      alive_(std::make_shared<int>()) {
  set_default_size(640, 520);
  set_title("New message");
  set_titlebar(header_);

  const std::string& subj = prefill_.subject;
  if (util::starts_with(util::to_lower(subj), "fwd:"))
    set_title("Forward");
  else if (util::starts_with(util::to_lower(subj), "re:"))
    set_title("Reply");
  else
    set_title("New message");
  header_.set_title_widget(*Gtk::make_managed<Gtk::Label>(get_title()));

  attach_btn_.set_label("_Attach");
  attach_btn_.set_use_underline(true);
  attach_btn_.set_tooltip_text("Attach a file");
  attach_btn_.set_icon_name("mail-attachment");
  attach_btn_.signal_clicked().connect(sigc::mem_fun(*this, &ComposerWindow::on_attach));

  send_btn_.set_label("_Send");
  send_btn_.set_use_underline(true);
  send_btn_.set_tooltip_text("Send (Ctrl+Enter)");
  send_btn_.add_css_class("suggested-action");
  send_btn_.signal_clicked().connect(sigc::mem_fun(*this, &ComposerWindow::on_send));
  header_.pack_start(attach_btn_);
  header_.pack_end(send_btn_);
  header_.set_show_title_buttons(true);

  auto* grid = Gtk::make_managed<Gtk::Grid>();
  grid->set_column_spacing(8);
  grid->set_row_spacing(6);
  grid->set_margin_start(10);
  grid->set_margin_end(10);
  grid->set_margin_top(10);

  int row = 0;
  auto add_field = [&](Gtk::Label& label, Gtk::Entry& entry, const char* text) {
    label.set_text_with_mnemonic(text);
    label.set_halign(Gtk::Align::START);
    label.set_mnemonic_widget(entry);
    entry.set_hexpand(true);
    grid->attach(label, 0, row, 1, 1);
    grid->attach(entry, 1, row, 1, 1);
    ++row;
  };
  add_field(to_label_, to_entry_, "_To:");
  add_field(cc_label_, cc_entry_, "_Cc:");
  add_field(subject_label_, subject_entry_, "_Subject:");

  to_entry_.set_text(prefill_.to);
  cc_entry_.set_text(prefill_.cc);
  subject_entry_.set_text(prefill_.subject);

  // Seed the body with any quoted text and the account signature so the user
  // can see the whole message while editing. The quote/threads are carried
  // separately for correct headers, but the visible text IS the body we send.
  std::string text = prefill_.body;
  if (!prefill_.quote_block.empty()) text += prefill_.quote_block;
  if (!account_.signature.empty()) text += "\n\n-- \n" + account_.signature;
  buffer_ = Gtk::TextBuffer::create();
  buffer_->set_text(Glib::ustring(text));
  buffer_->place_cursor(buffer_->begin());
  body_.set_buffer(buffer_);
  body_.set_wrap_mode(Gtk::WrapMode::WORD_CHAR);
  body_.set_top_margin(8);
  body_.set_bottom_margin(8);
  body_.set_left_margin(8);
  body_.set_right_margin(8);
  body_.set_vexpand(true);
  scroll_.set_child(body_);
  scroll_.set_policy(Gtk::PolicyType::AUTOMATIC, Gtk::PolicyType::AUTOMATIC);

  attach_box_.set_orientation(Gtk::Orientation::VERTICAL);
  attach_box_.set_spacing(4);
  attach_box_.set_margin_start(10);
  attach_box_.set_margin_end(10);
  rebuild_attach_list();

  status_.set_halign(Gtk::Align::START);
  status_.set_margin_start(10);
  status_.set_margin_top(4);
  status_.set_margin_bottom(8);
  status_.add_css_class("dim-label");

  auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL);
  box->set_spacing(8);
  box->append(*grid);
  box->append(*Gtk::make_managed<Gtk::Separator>(Gtk::Orientation::HORIZONTAL));
  box->append(scroll_);
  box->append(attach_box_);
  box->append(status_);
  set_child(*box);

  to_entry_.grab_focus();
  if (!prefill_.to.empty()) body_.grab_focus();
}

void ComposerWindow::on_attach() {
  auto dlg = Gtk::FileDialog::create();
  dlg->set_title("Attach files");
  dlg->set_select_multiple(true);
  std::weak_ptr<void> weak(alive_);
  dlg->open_multiple(*this, Glib::RefPtr<Gio::Cancellable>(),
                     [this, weak, dlg](Glib::RefPtr<Gio::AsyncResult>& res) {
                       auto guard = weak.lock();
                       if (!guard) return;
                       Glib::RefPtr<Gio::ListModel> list;
                       try {
                         list = dlg->open_multiple_finish(res);
                       } catch (const Glib::Error&) {
                         return;
                       }
                       if (!list) return;
                       for (guint i = 0; i < list->get_n_items(); ++i) {
                         auto file = std::dynamic_pointer_cast<Gio::File>(list->get_item(i));
                         if (file) attachments_.push_back(file->get_path());
                       }
                       rebuild_attach_list();
                       announce(std::to_string(list->get_n_items()) +
                                " files attached.");
                     });
}

void ComposerWindow::rebuild_attach_list() {
  while (Gtk::Widget* c = attach_box_.get_first_child()) attach_box_.remove(*c);
  if (attachments_.empty()) {
    attach_box_.set_visible(false);
    return;
  }
  attach_box_.set_visible(true);
  auto* header = Gtk::make_managed<Gtk::Label>("Attachments");
  header->set_halign(Gtk::Align::START);
  header->add_css_class("dim-label");
  attach_box_.append(*header);
  for (size_t i = 0; i < attachments_.size(); ++i) {
    auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto* lab = Gtk::make_managed<Gtk::Label>(Glib::path_get_basename(attachments_[i]));
    lab->set_halign(Gtk::Align::START);
    lab->set_hexpand(true);
    auto* rm = Gtk::make_managed<Gtk::Button>("Remove");
    rm->set_tooltip_text("Remove " + Glib::path_get_basename(attachments_[i]));
    rm->set_accessible_name("Remove attachment " + Glib::path_get_basename(attachments_[i]));
    auto idx = i;
    rm->signal_clicked().connect([this, idx]() {
      if (idx < attachments_.size()) attachments_.erase(attachments_.begin() + idx);
      rebuild_attach_list();
    });
    row->append(*lab);
    row->append(*rm);
    attach_box_.append(*row);
  }
}

ComposeRequest ComposerWindow::build_request() const {
  ComposeRequest r;
  r.from_name = account_.display_name;
  r.from_email = account_.email;
  r.to = to_entry_.get_text();
  r.cc = cc_entry_.get_text();
  r.subject = subject_entry_.get_text();
  r.body = buffer_->get_text();
  r.attachments = attachments_;
  r.in_reply_to = prefill_.in_reply_to;
  r.references = prefill_.references;
  r.quote_block.clear();  // already folded into the visible body
  return r;
}

void ComposerWindow::on_send() {
  std::string to = util::trim(to_entry_.get_text());
  if (to.empty()) {
    announce("Please enter a recipient.");
    to_entry_.grab_focus();
    return;
  }
  ComposeRequest req = build_request();
  set_busy(true, "Sending…");
  send_btn_.set_sensitive(false);
  std::weak_ptr<void> weak(alive_);
  app_.service().send(account_, req, [this, weak](const std::string& err) {
    auto guard = weak.lock();
    if (!guard) return;
    send_btn_.set_sensitive(true);
    set_busy(false, "");
    if (err.empty()) {
      announce("Message sent.");
      close();
    } else {
      status_.set_text("Send failed: " + err);
      status_.remove_css_class("dim-label");
      announce("Send failed: " + err);
    }
  });
}

void ComposerWindow::set_busy(bool busy, const Glib::ustring& status) {
  (void)busy;
  if (status.empty())
    status_.set_text("");
  else
    status_.set_text(status);
}

void ComposerWindow::announce(const Glib::ustring& msg) {
  if (!app_.settings()->get_boolean("announce-actions")) return;
  status_.announce(msg, Gtk::AccessibleAnnouncementPriority::MEDIUM);
}

}  // namespace aria