#include "main-window.hh"

#include "a11y.hh"
#include "composer-window.hh"

#include "../util/util.hh"

#include <gtkmm.h>

namespace aria {

namespace {
// Build the "On <date>, <from> wrote:" quote block, each line prefixed "> ".
std::string make_quote(const FullMessage& m) {
  std::string who = m.summary.from_name.empty() ? m.summary.from_email
                                                  : m.summary.from_name;
  std::string q = "On " + m.summary.date_text + ", " + who + " wrote:\n";
  const std::string& body = m.body_text;
  size_t pos = 0;
  while (pos <= body.size()) {
    size_t nl = body.find('\n', pos);
    std::string line = (nl == std::string::npos) ? body.substr(pos)
                                                  : body.substr(pos, nl - pos);
    q += "> " + line + "\n";
    if (nl == std::string::npos) break;
    pos = nl + 1;
  }
  return q;
}
}  // namespace

MainWindow::MainWindow(Application& app)
    : Gtk::ApplicationWindow(), app_(app), alive_(std::make_shared<int>()) {
  set_title("Aria Mail");
  set_default_size(app_.settings()->get_int("window-width") ?: 1100,
                  app_.settings()->get_int("window-height") ?: 760);
  if (app_.settings()->get_boolean("maximized")) maximize();

  build_header();
  build_body();

  folder_pane_.signal_folder_selected.connect(
      sigc::mem_fun(*this, &MainWindow::on_folder_selected));
  message_list_.signal_message_activated.connect(
      sigc::mem_fun(*this, &MainWindow::on_message_activated));
  message_view_.signal_reply.connect(sigc::mem_fun(*this, &MainWindow::on_reply));
  app_.signal_accounts_changed.connect(
      sigc::mem_fun(*this, &MainWindow::on_accounts_changed));

  app_.settings()->signal_changed().connect(
      sigc::hide(sigc::mem_fun(*this, &MainWindow::apply_preferences)));
  apply_preferences();

  signal_map().connect([this]() {
    restore_geometry();
    if (!app_.accounts().empty()) do_refresh(true);
  });
  signal_close_request().connect([this]() {
    save_geometry();
    return false;
  }, false);
}

void MainWindow::build_header() {
  set_titlebar(header_);

  new_btn_.set_icon_name("mail-message-new");
  new_btn_.set_tooltip_text("New mail (Ctrl+N)");
  set_accessible_name(new_btn_, "New mail");
  new_btn_.set_action_name("app.new-mail");

  refresh_btn_.set_icon_name("view-refresh");
  refresh_btn_.set_tooltip_text("Refresh (Ctrl+R)");
  set_accessible_name(refresh_btn_, "Refresh mail");
  refresh_btn_.set_action_name("app.refresh");

  build_menu();
  menu_btn_.set_icon_name("open-menu-symbolic");
  menu_btn_.set_tooltip_text("Menu");
  set_accessible_name(menu_btn_, "Menu");
  menu_btn_.set_menu_model(menu_);

  header_.pack_start(new_btn_);
  header_.pack_start(refresh_btn_);
  header_.pack_end(menu_btn_);
  header_.set_show_title_buttons(true);

  title_box_.set_orientation(Gtk::Orientation::HORIZONTAL);
  title_box_.set_spacing(8);
  title_box_.append(spinner_);
  status_.set_text("Aria Mail");
  title_box_.append(status_);
  header_.set_title_widget(title_box_);
}

void MainWindow::build_menu() {
  menu_ = Gio::Menu::create();
  menu_->append("Settings", "app.settings");
  menu_->append("About Aria Mail", "app.about");
  menu_->append("Quit", "app.quit");
}

void MainWindow::build_body() {
  outer_.set_orientation(Gtk::Orientation::HORIZONTAL);
  outer_.set_start_child(folder_pane_);

  inner_.set_orientation(Gtk::Orientation::HORIZONTAL);
  inner_.set_start_child(message_list_);
  inner_.set_end_child(message_view_);
  message_view_.set_hexpand(true);

  outer_.set_end_child(inner_);
  set_child(outer_);
}

void MainWindow::restore_geometry() {
  int fp = app_.settings()->get_int("folder-pane-width");
  int mp = app_.settings()->get_int("message-pane-width");
  if (fp > 0) outer_.set_position(fp);
  if (mp > 0) inner_.set_position(mp);
}

void MainWindow::save_geometry() {
  app_.settings()->set_int("window-width", get_width());
  app_.settings()->set_int("window-height", get_height());
  app_.settings()->set_boolean("maximized", is_maximized());
  if (outer_.get_position() > 0)
    app_.settings()->set_int("folder-pane-width", outer_.get_position());
  if (inner_.get_position() > 0)
    app_.settings()->set_int("message-pane-width", inner_.get_position());
}

void MainWindow::refresh() { do_refresh(true); }

void MainWindow::do_refresh(bool announce) {
  set_busy(true, "Checking mail…");
  std::weak_ptr<void> weak(alive_);
  app_.service().refresh([this, weak, announce](
                             const std::vector<RefreshResult>& results) {
    auto guard = weak.lock();
    if (!guard) return;
    folder_pane_.set_folders(results, app_.accounts());
    set_busy(false, "Aria Mail");
    if (announce) {
      int ok = 0, folders = 0;
      for (const auto& r : results)
        if (r.ok) { ++ok; folders += static_cast<int>(r.folders.size()); }
      if (ok == 0 && !results.empty())
        this->announce("Mail check failed.");
      else
        this->announce("Mail checked. " + std::to_string(folders) + " folders.");
    }
  });
}

void MainWindow::on_folder_selected(const std::string& account_id,
                                      const std::string& mailbox) {
  current_account_id_ = account_id;
  current_mailbox_ = mailbox;
  current_msg_.reset();
  message_view_.clear();
  for (const auto& a : app_.accounts())
    if (a.id == account_id) current_account_ = a;

  set_busy(true, "Opening folder…");
  std::weak_ptr<void> weak(alive_);
  app_.service().open_folder(
      account_id, mailbox,
      [this, weak](const std::vector<MessageSummary>& msgs,
                    const std::string& err) {
        auto guard = weak.lock();
        if (!guard) return;
        set_busy(false, "Aria Mail");
        if (!err.empty()) {
          announce("Could not open folder: " + err);
          message_list_.clear();
          return;
        }
        message_list_.set_messages(msgs);
        announce(std::to_string(msgs.size()) + " messages.");
      });
}

void MainWindow::on_message_activated(uint32_t uid) {
  current_uid_ = uid;
  set_busy(true, "Loading message…");
  std::weak_ptr<void> weak(alive_);
  app_.service().fetch_message(
      current_account_id_, current_mailbox_, uid,
      [this, weak](std::shared_ptr<FullMessage> msg, const std::string& err) {
        auto guard = weak.lock();
        if (!guard) return;
        set_busy(false, "Aria Mail");
        if (!msg || !err.empty()) {
          announce("Could not load message: " + err);
          return;
        }
        current_msg_ = msg;
        message_view_.set_message(msg, current_account_);
        // Mark read on open (fire-and-forget).
        app_.service().set_seen(current_account_id_, current_mailbox_,
                                 current_uid_, true);
        message_list_.mark_seen(current_uid_);
      });
}

void MainWindow::on_reply(ReplyKind kind) {
  if (!current_msg_) return;
  ComposeRequest req;
  req.from_name = current_account_.display_name;
  req.from_email = current_account_.email;

  const auto& m = *current_msg_;
  if (kind == ReplyKind::Forward) {
    req.subject =
        util::starts_with(util::to_lower(m.summary.subject), "fwd:")
            ? m.summary.subject
            : ("Fwd: " + m.summary.subject);
    req.to = "";
    req.quote_block =
        "\n\n----- Forwarded message -----\nFrom: " +
        (m.summary.from_name.empty() ? m.summary.from_email
                                       : m.summary.from_name + " <" +
                                             m.summary.from_email + ">") +
        "\nSubject: " + m.summary.subject + "\nDate: " + m.summary.date_text +
        "\n\n" + m.body_text;
  } else {
    req.subject =
        util::starts_with(util::to_lower(m.summary.subject), "re:")
            ? m.summary.subject
            : ("Re: " + m.summary.subject);
    req.to = m.reply_to.empty()
                 ? m.summary.from_email
                 : m.reply_to;
    if (kind == ReplyKind::ReplyAll) {
      // Cc the original To/Cc but drop our own address.
      std::string cc = m.to_addrs;
      if (!m.cc_addrs.empty()) {
        if (!cc.empty()) cc += ", ";
        cc += m.cc_addrs;
      }
      // crude removal of our own address from the Cc list
      if (!current_account_.email.empty()) {
        size_t p = util::to_lower(cc).find(util::to_lower(current_account_.email));
        if (p != std::string::npos) cc.erase(p, current_account_.email.size());
      }
      req.cc = util::trim(cc);
    }
    if (app_.settings()->get_string("reply-quote-style") == "prefix")
      req.quote_block = "\n\n" + make_quote(m);
    req.in_reply_to = m.message_id;
  }
  app_.open_composer(&current_account_, &req);
}

void MainWindow::on_accounts_changed() { do_refresh(false); }

void MainWindow::apply_preferences() {
  auto s = app_.settings();
  message_view_.apply_font(s->get_string("font-family"), s->get_int("font-size"),
                             s->get_boolean("use-monospace"));
  message_view_.set_show_headers(s->get_boolean("show-headers"));
  std::string theme = s->get_string("theme");
  Gtk::Settings::get_default()->property_gtk_application_prefer_dark_theme() =
      (theme == "dark");
}

void MainWindow::set_busy(bool busy, const Glib::ustring& status) {
  status_.set_text(status);
  if (busy)
    spinner_.start();
  else
    spinner_.stop();
}

void MainWindow::announce(const Glib::ustring& msg) {
  if (!app_.settings()->get_boolean("announce-actions")) return;
  status_.announce(msg, Gtk::Accessible::AnnouncementPriority::MEDIUM);
}

}  // namespace aria