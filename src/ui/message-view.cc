#include "message-view.hh"

#include "../util/util.hh"

#include <giomm/file.h>
#include <giomm/fileoutputstream.h>
#include <gtkmm.h>
#include <pangomm.h>

namespace aria {

MessageView::MessageView() : Gtk::Box(Gtk::Orientation::VERTICAL), alive_() {
  alive_ = std::make_shared<int>();
  buffer_ = Gtk::TextBuffer::create();
  body_tag_ = buffer_->create_tag("body");

  set_margin_top(6);
  set_margin_bottom(6);
  set_margin_start(6);
  set_margin_end(6);
  set_spacing(6);

  // --- header block ---
  header_box_.set_orientation(Gtk::Orientation::VERTICAL);
  header_box_.set_spacing(2);
  header_box_.set_margin_start(12);
  header_box_.set_margin_end(12);
  auto make_field = [this](Gtk::Label*& l) {
    l = Gtk::make_managed<Gtk::Label>();
    l->set_halign(Gtk::Align::START);
    l->set_wrap();
    l->set_xalign(0.0);
    l->set_selectable(true);
    header_box_.append(*l);
  };
  make_field(subject_label_);
  make_field(from_label_);
  make_field(to_label_);
  make_field(cc_label_);
  make_field(date_label_);

  // --- body ---
  body_.set_buffer(buffer_);
  body_.set_editable(false);
  body_.set_cursor_visible(false);
  body_.set_wrap_mode(Gtk::WrapMode::WORD_CHAR);
  body_.set_left_margin(12);
  body_.set_right_margin(12);
  body_.set_top_margin(8);
  body_.set_bottom_margin(8);
  body_.add_css_class("message-body");
  scroll_.set_child(body_);
  scroll_.set_policy(Gtk::PolicyType::AUTOMATIC, Gtk::PolicyType::AUTOMATIC);
  scroll_.set_vexpand(true);

  // --- attachments ---
  attachments_box_.set_orientation(Gtk::Orientation::VERTICAL);
  attachments_box_.set_spacing(4);
  attachments_header_.set_text("Attachments");
  attachments_header_.set_halign(Gtk::Align::START);
  attachments_header_.add_css_class("dim-label");
  attachments_box_.append(attachments_header_);

  // --- reply / forward ---
  actions_box_.set_orientation(Gtk::Orientation::HORIZONTAL);
  actions_box_.set_spacing(8);
  actions_box_.set_halign(Gtk::Align::START);
  actions_box_.set_margin_start(12);
  reply_btn_.set_label("_Reply");
  reply_all_btn_.set_label("Reply to _all");
  forward_btn_.set_label("_Forward");
  reply_btn_.set_use_underline(true);
  reply_all_btn_.set_use_underline(true);
  forward_btn_.set_use_underline(true);
  reply_btn_.signal_clicked().connect(
      [this]() { signal_reply.emit(ReplyKind::Reply); });
  reply_all_btn_.signal_clicked().connect(
      [this]() { signal_reply.emit(ReplyKind::ReplyAll); });
  forward_btn_.signal_clicked().connect(
      [this]() { signal_reply.emit(ReplyKind::Forward); });
  actions_box_.append(reply_btn_);
  actions_box_.append(reply_all_btn_);
  actions_box_.append(forward_btn_);

  // --- empty state ---
  empty_label_.set_text("Select a message to read it.");
  empty_label_.set_halign(Gtk::Align::CENTER);
  empty_label_.set_valign(Gtk::Align::CENTER);
  empty_label_.set_vexpand(true);
  empty_label_.add_css_class("dim-label");

  append(header_box_);
  append(scroll_);
  append(attachments_box_);
  append(actions_box_);
  append(empty_label_);

  clear();
}

void MessageView::clear() {
  header_box_.set_visible(false);
  scroll_.set_visible(false);
  attachments_box_.set_visible(false);
  actions_box_.set_visible(false);
  empty_label_.set_visible(true);
  buffer_->set_text("");
  has_message_ = false;
}

void MessageView::set_show_headers(bool show) {
  show_headers_ = show;
  if (has_message_) header_box_.set_visible(show);
}

void MessageView::apply_font(const Glib::ustring& family, int size,
                              bool monospace) {
  Pango::FontDescription desc;
  if (monospace) {
    desc.set_family("Monospace");
  } else if (!family.empty()) {
    desc.set_family(family);
  }
  desc.set_size(size * Pango::SCALE);
  body_tag_->property_font_desc() = desc;
  // Re-apply so already-shown text picks up the change.
  buffer_->apply_tag(body_tag_, buffer_->begin(), buffer_->end());
}

void MessageView::set_message(std::shared_ptr<FullMessage> msg,
                              const Account& account) {
  (void)account;
  if (!msg) {
    clear();
    return;
  }

  auto set_field = [](Gtk::Label& l, const char* name, const std::string& val) {
    if (val.empty()) {
      l.set_visible(false);
      return;
    }
    l.set_markup(Glib::ustring("<b>") + name + "</b> " +
                 Glib::Markup::escape_text(Glib::ustring(val)));
    l.set_visible(true);
  };

  set_field(subject_label_, "Subject:", msg->summary.subject);
  set_field(from_label_, "From:", msg->summary.from_name.empty()
                                ? msg->summary.from_email
                                : (msg->summary.from_name + " <" +
                                   msg->summary.from_email + ">"));
  set_field(to_label_, "To:", msg->to_addrs);
  set_field(cc_label_, "Cc:", msg->cc_addrs);
  set_field(date_label_, "Date:", msg->summary.date_text);
  header_box_.set_visible(show_headers_);

  buffer_->set_text(Glib::ustring(msg->body_text));
  buffer_->apply_tag(body_tag_, buffer_->begin(), buffer_->end());
  scroll_.set_visible(true);
  has_message_ = true;

  // Rebuild the attachment list (keep the header label as first child).
  while (Gtk::Widget* c = attachments_box_.get_last_child()) {
    if (c == &attachments_header_) break;
    attachments_box_.remove(*c);
  }
  bool any = !msg->attachments.empty();
  attachments_box_.set_visible(any);
  for (const auto& a : msg->attachments) {
    auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    auto* lab = Gtk::make_managed<Gtk::Label>();
    lab->set_text(a.filename + "  (" + util::human_size(a.data.size()) + ")");
    lab->set_halign(Gtk::Align::START);
    lab->set_hexpand(true);
    auto* save = Gtk::make_managed<Gtk::Button>("Save…");
    save->set_tooltip_text("Save attachment " + a.filename);
    save->set_accessible_name("Save attachment " + a.filename);
    save->signal_clicked().connect(
        sigc::bind(sigc::mem_fun(*this, &MessageView::on_save_attachment), a));
    row->append(*lab);
    row->append(*save);
    attachments_box_.append(*row);
  }

  actions_box_.set_visible(true);
  empty_label_.set_visible(false);

  std::string ann = "Message from " +
                    (msg->summary.from_name.empty() ? msg->summary.from_email
                                                          : msg->summary.from_name) +
                    ": " + msg->summary.subject;
  announce(ann, Gtk::AccessibleAnnouncementPriority::MEDIUM);
}

void MessageView::on_save_attachment(Attachment att) {
  auto dlg = Gtk::FileDialog::create();
  dlg->set_title("Save attachment");
  dlg->set_initial_name(att.filename);

  Gtk::Window* parent = dynamic_cast<Gtk::Window*>(get_root());
  if (!parent) return;

  std::weak_ptr<void> weak(alive_);
  dlg->save(*parent, Glib::RefPtr<Gio::Cancellable>(),
            [this, weak, att, dlg](Glib::RefPtr<Gio::AsyncResult>& res) {
              auto guard = weak.lock();
              if (!guard) return;
              Glib::RefPtr<Gio::File> file;
              try {
                file = dlg->save_finish(res);
              } catch (const Glib::Error&) {
                return;  // user cancelled or the dialog failed
              }
              try {
                auto os = file->replace(Glib::ustring(), false,
                                        Gio::File::CreateFlags::REPLACE_DESTINATION);
                os->write_bytes(Glib::Bytes::create(
                    reinterpret_cast<const guint8*>(att.data.data()),
                    att.data.size()));
                os->close();
                announce("Attachment saved.",
                         Gtk::AccessibleAnnouncementPriority::MEDIUM);
              } catch (const Glib::Error& e) {
                announce("Could not save attachment: " + std::string(e.what()),
                         Gtk::AccessibleAnnouncementPriority::MEDIUM);
              }
            });
}

}  // namespace aria