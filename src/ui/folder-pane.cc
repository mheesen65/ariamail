#include "folder-pane.hh"

#include "a11y.hh"
#include "../util/util.hh"

#include <gtkmm.h>

namespace aria {

namespace {
// A selectable folder row carrying the account + mailbox it belongs to.
class FolderRow : public Gtk::ListBoxRow {
 public:
  std::string account_id;
  std::string mailbox;

  FolderRow(const std::string& acc, const std::string& mbox,
            const std::string& display, int unread)
      : account_id(acc), mailbox(mbox) {
    set_activatable(true);
    set_selectable(true);

    auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    auto* name = Gtk::make_managed<Gtk::Label>(display);
    name->set_halign(Gtk::Align::START);
    name->set_hexpand(true);
    name->set_ellipsize(Pango::EllipsizeMode::END);
    box->append(*name);

    if (unread > 0) {
      auto* badge = Gtk::make_managed<Gtk::Label>();
      badge->set_markup("<b>" + std::to_string(unread) + "</b>");
      badge->add_css_class("unread-badge");
      badge->set_valign(Gtk::Align::CENTER);
      box->append(*badge);
    }
    set_child(*box);

    std::string a11y = display;
    if (unread > 0) a11y += ", " + std::to_string(unread) + " unread";
    set_accessible_name(*this, a11y);
  }
};
}  // namespace

FolderPane::FolderPane() : Gtk::Box(Gtk::Orientation::VERTICAL) {
  list_.set_selection_mode(Gtk::SelectionMode::SINGLE);
  list_.signal_row_activated().connect(
      sigc::mem_fun(*this, &FolderPane::on_row_activated));
  scroll_.set_child(list_);
  scroll_.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
  append(scroll_);
  set_size_request(180, -1);

  auto* placeholder = Gtk::make_managed<Gtk::Label>("No folders yet.\nPress Ctrl+R to refresh.");
  placeholder->set_wrap();
  placeholder->set_margin(12);
  placeholder->add_css_class("dim-label");
  list_.set_placeholder(*placeholder);
}

void FolderPane::clear() {
  while (Gtk::Widget* c = list_.get_first_child()) list_.remove(*c);
}

void FolderPane::set_folders(const std::vector<RefreshResult>& results,
                             const std::vector<Account>& accounts) {
  clear();

  auto find_account = [&](const std::string& id) -> const Account* {
    for (const auto& a : accounts)
      if (a.id == id) return &a;
    return nullptr;
  };

  for (const auto& r : results) {
    const Account* a = find_account(r.account_id);
    std::string label =
        a ? (a->display_name.empty() ? a->email
                                      : a->display_name + " <" + a->email + ">")
          : r.account_id;

    auto* header = Gtk::make_managed<Gtk::ListBoxRow>();
    auto* hl = Gtk::make_managed<Gtk::Label>(label);
    hl->set_halign(Gtk::Align::START);
    hl->add_css_class("folder-header");
    header->set_child(*hl);
    header->set_selectable(false);
    header->set_activatable(false);
    list_.append(*header);

    if (!r.ok) {
      auto* er = Gtk::make_managed<Gtk::ListBoxRow>();
      auto* el = Gtk::make_managed<Gtk::Label>(
          r.error.empty() ? "Connection failed" : ("Error: " + r.error));
      el->set_halign(Gtk::Align::START);
      el->set_wrap();
      el->add_css_class("error");
      er->set_child(*el);
      er->set_selectable(false);
      er->set_activatable(false);
      list_.append(*er);
      continue;
    }

    for (const auto& f : r.folders) {
      auto* row =
          Gtk::make_managed<FolderRow>(r.account_id, f.name, f.display, f.unread);
      list_.append(*row);
    }
  }
}

void FolderPane::on_row_activated(Gtk::ListBoxRow* row) {
  auto* fr = dynamic_cast<FolderRow*>(row);
  if (fr) signal_folder_selected.emit(fr->account_id, fr->mailbox);
}

}  // namespace aria