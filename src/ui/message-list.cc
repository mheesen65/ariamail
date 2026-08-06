#include "message-list.hh"

#include "a11y.hh"
#include <gtkmm.h>

namespace aria {

namespace {
class MessageRow : public Gtk::ListBoxRow {
 public:
  uint32_t uid = 0;
  MessageSummary summary;

  Gtk::Label* subject_label = nullptr;
  Gtk::Label* from_label = nullptr;

  explicit MessageRow(const MessageSummary& m) : uid(m.uid), summary(m) {
    set_activatable(true);
    set_selectable(true);

    auto* top = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    subject_label = Gtk::make_managed<Gtk::Label>(
        m.subject.empty() ? Glib::ustring("(no subject)") : Glib::ustring(m.subject));
    subject_label->set_halign(Gtk::Align::START);
    subject_label->set_hexpand(true);
    subject_label->set_ellipsize(Pango::EllipsizeMode::END);
    top->append(*subject_label);

    auto* date = Gtk::make_managed<Gtk::Label>(m.date_text);
    date->set_halign(Gtk::Align::END);
    date->add_css_class("dim-label");
    top->append(*date);

    auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
    box->set_margin_top(4);
    box->set_margin_bottom(4);
    box->set_margin_start(8);
    box->set_margin_end(8);
    box->append(*top);

    from_label = Gtk::make_managed<Gtk::Label>(
        m.from_name.empty() ? Glib::ustring(m.from_email)
                              : Glib::ustring(m.from_name));
    from_label->set_halign(Gtk::Align::START);
    from_label->set_ellipsize(Pango::EllipsizeMode::END);
    from_label->add_css_class("dim-label");
    box->append(*from_label);

    if (m.has_attachments) {
      auto* att = Gtk::make_managed<Gtk::Image>("mail-attachment");
      att->set_tooltip_text("Has attachment");
      top->append(*att);
    }

    set_child(*box);
    apply_seen();
    set_accessible_name(*this, build_a11y());
  }

  void apply_seen() {
    if (summary.seen)
      subject_label->remove_css_class("unread");
    else
      subject_label->add_css_class("unread");
  }

  std::string build_a11y() const {
    std::string r;
    if (!summary.seen) r += "Unread. ";
    r += "From " + (summary.from_name.empty() ? summary.from_email
                                                 : summary.from_name);
    r += ", " + (summary.subject.empty() ? "no subject" : summary.subject);
    if (!summary.date_text.empty()) r += ", " + summary.date_text;
    if (summary.has_attachments) r += ", has attachment";
    return r;
  }
};
}  // namespace

MessageList::MessageList() : Gtk::Box(Gtk::Orientation::VERTICAL) {
  list_.set_selection_mode(Gtk::SelectionMode::SINGLE);
  list_.signal_row_activated().connect(
      sigc::mem_fun(*this, &MessageList::on_row_activated));
  scroll_.set_child(list_);
  scroll_.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
  append(scroll_);
  set_size_request(280, -1);

  auto* placeholder = Gtk::make_managed<Gtk::Label>("No message selected.");
  placeholder->set_margin(12);
  placeholder->add_css_class("dim-label");
  list_.set_placeholder(*placeholder);
}

void MessageList::clear() {
  while (Gtk::Widget* c = list_.get_first_child()) list_.remove(*c);
}

void MessageList::set_messages(const std::vector<MessageSummary>& msgs) {
  clear();
  for (const auto& m : msgs) {
    auto* row = Gtk::make_managed<MessageRow>(m);
    list_.append(*row);
  }
}

void MessageList::mark_seen(uint32_t uid) {
  for (Gtk::Widget* c = list_.get_first_child(); c; c = c->get_next_sibling()) {
    auto* row = dynamic_cast<MessageRow*>(c);
    if (row && row->uid == uid) {
      row->summary.seen = true;
      row->apply_seen();
      set_accessible_name(*row, row->build_a11y());
      break;
    }
  }
}

void MessageList::on_row_activated(Gtk::ListBoxRow* row) {
  auto* mr = dynamic_cast<MessageRow*>(row);
  if (mr) signal_message_activated.emit(mr->uid);
}

}  // namespace aria