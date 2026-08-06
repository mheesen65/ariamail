#include "setup-wizard.hh"

#include "application.hh"

#include "../util/log.hh"
#include "../util/util.hh"

#include <gtkmm.h>

namespace aria {

namespace {
// Index order of the security drop-down.
constexpr TlsMode kSecurityModes[] = {TlsMode::Ssl, TlsMode::StartTls,
                                      TlsMode::None};

// Index of a TlsMode in the security drop-down. The drop-down's order is
// {Ssl, StartTls, None}, which is NOT the TlsMode enum order ({None, StartTls,
// Ssl}), so a plain static_cast<int> would map Ssl -> "None". Look it up.
int index_of_tls(TlsMode m) {
  for (int i = 0; i < 3; ++i)
    if (kSecurityModes[i] == m) return i;
  return 0;
}

struct Provider {
  const char* domain;
  const char* imap_host;
  TlsMode imap_tls;
  int imap_port;
  const char* smtp_host;
  TlsMode smtp_tls;
  int smtp_port;
};

const Provider kProviders[] = {
    {"gmail.com", "imap.gmail.com", TlsMode::Ssl, 993, "smtp.gmail.com",
     TlsMode::Ssl, 465},
    {"googlemail.com", "imap.gmail.com", TlsMode::Ssl, 993, "smtp.gmail.com",
     TlsMode::Ssl, 465},
    {"outlook.com", "outlook.office365.com", TlsMode::Ssl, 993,
     "smtp.office365.com", TlsMode::StartTls, 587},
    {"hotmail.com", "outlook.office365.com", TlsMode::Ssl, 993,
     "smtp.office365.com", TlsMode::StartTls, 587},
    {"live.com", "outlook.office365.com", TlsMode::Ssl, 993,
     "smtp.office365.com", TlsMode::StartTls, 587},
    {"yahoo.com", "imap.mail.yahoo.com", TlsMode::Ssl, 993,
     "smtp.mail.yahoo.com", TlsMode::Ssl, 465},
    {"fastmail.com", "imap.fastmail.com", TlsMode::Ssl, 993,
     "smtp.fastmail.com", TlsMode::Ssl, 465},
    {"fastmail.fm", "imap.fastmail.com", TlsMode::Ssl, 993,
     "smtp.fastmail.com", TlsMode::Ssl, 465},
    {"icloud.com", "imap.mail.me.com", TlsMode::Ssl, 993, "smtp.mail.me.com",
     TlsMode::StartTls, 587},
    {"me.com", "imap.mail.me.com", TlsMode::Ssl, 993, "smtp.mail.me.com",
     TlsMode::StartTls, 587},
    {"mac.com", "imap.mail.me.com", TlsMode::Ssl, 993, "smtp.mail.me.com",
     TlsMode::StartTls, 587},
    {"zoho.com", "imap.zoho.com", TlsMode::Ssl, 993, "smtp.zoho.com",
     TlsMode::Ssl, 465},
    {"yandex.com", "imap.yandex.com", TlsMode::Ssl, 993, "smtp.yandex.com",
     TlsMode::Ssl, 465},
    {"yandex.ru", "imap.yandex.com", TlsMode::Ssl, 993, "smtp.yandex.com",
     TlsMode::Ssl, 465},
};

bool auto_config(const std::string& email, ServerConfig& imap,
                 ServerConfig& smtp) {
  auto at = email.find('@');
  if (at == std::string::npos) return false;
  std::string domain = util::to_lower(email.substr(at + 1));
  for (const auto& p : kProviders) {
    if (domain == p.domain) {
      imap.host = p.imap_host;
      imap.port = p.imap_port;
      imap.tls = p.imap_tls;
      imap.username = email;
      smtp.host = p.smtp_host;
      smtp.port = p.smtp_port;
      smtp.tls = p.smtp_tls;
      smtp.username = email;
      return true;
    }
  }
  return false;
}
}  // namespace

SetupWizard::SetupWizard(Application& app,
                         std::function<void(const Account&, const std::string&)> on_done)
    : Gtk::Assistant(), app_(app), on_done_(std::move(on_done)), alive_() {
  alive_ = std::make_shared<int>();  // liveness token for async tests
  set_title("Set up Aria Mail");
  set_default_size(520, 420);
  set_modal(false);

  security_model_ = Gtk::StringList::create({"SSL/TLS", "STARTTLS", "None"});
  imap_security_.set_model(security_model_);
  smtp_security_.set_model(security_model_);
  imap_security_.set_selected(0);
  smtp_security_.set_selected(0);
  imap_port_.set_range(1, 65535);
  imap_port_.set_increments(1, 10);
  imap_port_.set_value(993);
  smtp_port_.set_range(1, 65535);
  smtp_port_.set_increments(1, 10);
  smtp_port_.set_value(465);
  imap_pass_.set_visibility(false);
  imap_pass_.set_input_purpose(Gtk::InputPurpose::PASSWORD);

  build_intro();
  build_identity();
  build_incoming();
  build_outgoing();
  build_summary();

  signal_prepare().connect(sigc::mem_fun(*this, &SetupWizard::on_prepare));
  signal_apply().connect(sigc::mem_fun(*this, &SetupWizard::on_apply));
  signal_cancel().connect(sigc::mem_fun(*this, &SetupWizard::on_cancel));

  email_entry_.signal_changed().connect(
      sigc::mem_fun(*this, &SetupWizard::on_email_changed));
  imap_security_.property_selected().signal_changed().connect(
      sigc::bind(sigc::mem_fun(*this, &SetupWizard::on_security_changed), true));
  smtp_security_.property_selected().signal_changed().connect(
      sigc::bind(sigc::mem_fun(*this, &SetupWizard::on_security_changed), false));

  auto mark = [this]() { on_entry_changed(); };
  for (Gtk::Entry* e : {&name_entry_, &email_entry_, &imap_host_, &imap_user_,
                        &imap_pass_, &smtp_host_, &smtp_user_}) {
    e->signal_changed().connect(mark);
  }

  imap_test_.set_label("_Test connection");
  imap_test_.set_use_underline(true);
  imap_test_.signal_clicked().connect(sigc::bind(sigc::mem_fun(*this, &SetupWizard::do_test), true));
  smtp_test_.set_label("_Test connection");
  smtp_test_.set_use_underline(true);
  smtp_test_.signal_clicked().connect(sigc::bind(sigc::mem_fun(*this, &SetupWizard::do_test), false));

  set_page_complete(intro_box_, true);
  on_entry_changed();
}

void SetupWizard::build_intro() {
  intro_box_.set_orientation(Gtk::Orientation::VERTICAL);
  intro_box_.set_spacing(12);
  intro_box_.set_margin_top(18);
  intro_box_.set_margin_bottom(18);
  intro_box_.set_margin_start(24);
  intro_box_.set_margin_end(24);

  Gtk::Label* title = Gtk::make_managed<Gtk::Label>();
  title->set_markup("<span size='large' weight='bold'>Welcome to Aria Mail</span>");
  title->set_halign(Gtk::Align::START);
  title->set_wrap();
  intro_box_.append(*title);

  Gtk::Label* body = Gtk::make_managed<Gtk::Label>();
  body->set_text(
      "Aria Mail is an accessible, secure email client. This wizard sets up "
      "your account. You will need your email address and password; the mail "
      "servers are detected automatically for common providers.");
  body->set_halign(Gtk::Align::START);
  body->set_wrap();
  body->set_xalign(0.0);
  intro_box_.append(*body);

  Gtk::Label* secure = Gtk::make_managed<Gtk::Label>();
  secure->set_text(
      "Your password is stored only in the system keyring, never on disk. "
      "All connections are encrypted with TLS and certificates are verified.");
  secure->set_halign(Gtk::Align::START);
  secure->set_wrap();
  secure->set_xalign(0.0);
  intro_box_.append(*secure);

  append_page(intro_box_);
  set_page_type(intro_box_, Gtk::AssistantPage::Type::INTRO);
  set_page_title(intro_box_, "Welcome");
}

void SetupWizard::build_identity() {
  identity_grid_.set_column_spacing(12);
  identity_grid_.set_row_spacing(10);
  identity_grid_.set_margin_top(18);
  identity_grid_.set_margin_bottom(18);
  identity_grid_.set_margin_start(24);
  identity_grid_.set_margin_end(24);

  name_label_.set_text_with_mnemonic("Your _name:");
  name_label_.set_halign(Gtk::Align::START);
  name_label_.set_mnemonic_widget(name_entry_);
  name_entry_.set_placeholder_text("Matthew");
  name_entry_.set_hexpand(true);
  identity_grid_.attach(name_label_, 0, 0, 1, 1);
  identity_grid_.attach(name_entry_, 1, 0, 1, 1);

  email_label_.set_text_with_mnemonic("_Email address:");
  email_label_.set_halign(Gtk::Align::START);
  email_label_.set_mnemonic_widget(email_entry_);
  email_entry_.set_placeholder_text("you@example.com");
  email_entry_.set_hexpand(true);
  identity_grid_.attach(email_label_, 0, 1, 1, 1);
  identity_grid_.attach(email_entry_, 1, 1, 1, 1);

  append_page(identity_grid_);
  set_page_type(identity_grid_, Gtk::AssistantPage::Type::CONTENT);
  set_page_title(identity_grid_, "Your identity");
}

void SetupWizard::build_incoming() {
  incoming_box_.set_orientation(Gtk::Orientation::VERTICAL);
  incoming_box_.set_spacing(10);
  incoming_box_.set_margin_top(18);
  incoming_box_.set_margin_bottom(18);
  incoming_box_.set_margin_start(24);
  incoming_box_.set_margin_end(24);

  Gtk::Grid* g = Gtk::make_managed<Gtk::Grid>();
  g->set_column_spacing(12);
  g->set_row_spacing(10);

  imap_host_label_.set_text_with_mnemonic("IMAP _server:");
  imap_host_label_.set_mnemonic_widget(imap_host_);
  imap_host_.set_placeholder_text("imap.example.com");
  imap_host_.set_hexpand(true);
  g->attach(imap_host_label_, 0, 0, 1, 1);
  g->attach(imap_host_, 1, 0, 1, 1);

  imap_port_label_.set_text_with_mnemonic("_Port:");
  imap_port_label_.set_mnemonic_widget(imap_port_);
  g->attach(imap_port_label_, 0, 1, 1, 1);
  g->attach(imap_port_, 1, 1, 1, 1);

  imap_security_label_.set_text_with_mnemonic("Se_curity:");
  imap_security_label_.set_mnemonic_widget(imap_security_);
  g->attach(imap_security_label_, 0, 2, 1, 1);
  g->attach(imap_security_, 1, 2, 1, 1);

  imap_user_label_.set_text_with_mnemonic("_Username:");
  imap_user_label_.set_mnemonic_widget(imap_user_);
  imap_user_.set_placeholder_text("you@example.com");
  g->attach(imap_user_label_, 0, 3, 1, 1);
  g->attach(imap_user_, 1, 3, 1, 1);

  imap_pass_label_.set_text_with_mnemonic("Pass_word:");
  imap_pass_label_.set_mnemonic_widget(imap_pass_);
  imap_pass_.set_placeholder_text("Your email password");
  g->attach(imap_pass_label_, 0, 4, 1, 1);
  g->attach(imap_pass_, 1, 4, 1, 1);

  incoming_box_.append(*g);

  Gtk::Box* tb = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
  tb->append(imap_test_);
  imap_result_.set_text("");
  imap_result_.set_wrap();
  imap_result_.set_xalign(0.0);
  imap_result_.set_hexpand(true);
  tb->append(imap_result_);
  incoming_box_.append(*tb);

  Gtk::Label* hint = Gtk::make_managed<Gtk::Label>();
  hint->set_text("Most providers use your full email address as the username.");
  hint->set_xalign(0.0);
  hint->set_wrap();
  hint->add_css_class("dim-label");
  incoming_box_.append(*hint);

  append_page(incoming_box_);
  set_page_type(incoming_box_, Gtk::AssistantPage::Type::CONTENT);
  set_page_title(incoming_box_, "Incoming mail (IMAP)");
}

void SetupWizard::build_outgoing() {
  outgoing_box_.set_orientation(Gtk::Orientation::VERTICAL);
  outgoing_box_.set_spacing(10);
  outgoing_box_.set_margin_top(18);
  outgoing_box_.set_margin_bottom(18);
  outgoing_box_.set_margin_start(24);
  outgoing_box_.set_margin_end(24);

  Gtk::Grid* g = Gtk::make_managed<Gtk::Grid>();
  g->set_column_spacing(12);
  g->set_row_spacing(10);

  smtp_host_label_.set_text_with_mnemonic("SMTP _server:");
  smtp_host_label_.set_mnemonic_widget(smtp_host_);
  smtp_host_.set_placeholder_text("smtp.example.com");
  smtp_host_.set_hexpand(true);
  g->attach(smtp_host_label_, 0, 0, 1, 1);
  g->attach(smtp_host_, 1, 0, 1, 1);

  smtp_port_label_.set_text_with_mnemonic("_Port:");
  smtp_port_label_.set_mnemonic_widget(smtp_port_);
  g->attach(smtp_port_label_, 0, 1, 1, 1);
  g->attach(smtp_port_, 1, 1, 1, 1);

  smtp_security_label_.set_text_with_mnemonic("Se_curity:");
  smtp_security_label_.set_mnemonic_widget(smtp_security_);
  g->attach(smtp_security_label_, 0, 2, 1, 1);
  g->attach(smtp_security_, 1, 2, 1, 1);

  smtp_user_label_.set_text_with_mnemonic("_Username:");
  smtp_user_label_.set_mnemonic_widget(smtp_user_);
  smtp_user_.set_placeholder_text("you@example.com");
  g->attach(smtp_user_label_, 0, 3, 1, 1);
  g->attach(smtp_user_, 1, 3, 1, 1);

  outgoing_box_.append(*g);

  Gtk::Box* tb = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
  tb->append(smtp_test_);
  smtp_result_.set_text("");
  smtp_result_.set_wrap();
  smtp_result_.set_xalign(0.0);
  smtp_result_.set_hexpand(true);
  tb->append(smtp_result_);
  outgoing_box_.append(*tb);

  Gtk::Label* hint = Gtk::make_managed<Gtk::Label>();
  hint->set_text(
      "Outgoing mail uses the same password as incoming mail. The username is "
      "usually your full email address.");
  hint->set_xalign(0.0);
  hint->set_wrap();
  hint->add_css_class("dim-label");
  outgoing_box_.append(*hint);

  append_page(outgoing_box_);
  set_page_type(outgoing_box_, Gtk::AssistantPage::Type::CONTENT);
  set_page_title(outgoing_box_, "Outgoing mail (SMTP)");
}

void SetupWizard::build_summary() {
  summary_box_.set_orientation(Gtk::Orientation::VERTICAL);
  summary_box_.set_spacing(12);
  summary_box_.set_margin_top(24);
  summary_box_.set_margin_bottom(24);
  summary_box_.set_margin_start(24);
  summary_box_.set_margin_end(24);

  summary_label_.set_wrap();
  summary_label_.set_xalign(0.0);
  summary_label_.set_text("Review your settings and click Apply to finish.");
  summary_box_.append(summary_label_);

  append_page(summary_box_);
  set_page_type(summary_box_, Gtk::AssistantPage::Type::CONFIRM);
  set_page_title(summary_box_, "Review");
  set_page_complete(summary_box_, true);
}

void SetupWizard::on_email_changed() {
  // Pre-fill the username fields with the address as the user types it.
  std::string email = email_entry_.get_text();
  if (imap_user_.get_text().empty()) imap_user_.set_text(email);
  if (smtp_user_.get_text().empty()) smtp_user_.set_text(email);
}

void SetupWizard::on_security_changed(bool imap) {
  Gtk::DropDown& d = imap ? imap_security_ : smtp_security_;
  Gtk::SpinButton& p = imap ? imap_port_ : smtp_port_;
  TlsMode m = kSecurityModes[d.get_selected()];
  p.set_value(default_port_for_tls(m, imap));
}

void SetupWizard::on_prepare(Gtk::Widget* page) {
  std::string email = email_entry_.get_text();
  if ((page == &incoming_box_ || page == &outgoing_box_) && !email.empty()) {
    if (imap_host_.get_text().empty() && smtp_host_.get_text().empty()) {
      auto_detect(email);
    }
  }
  if (page == &summary_box_) {
    Account a = build_account();
    std::string s = "Name: " + a.display_name + "\nEmail: " + a.email +
                    "\nIMAP: " + a.imap.host + ":" + std::to_string(a.imap.port) +
                    " (" + tls_mode_name(a.imap.tls) + ")\nSMTP: " +
                    a.smtp.host + ":" + std::to_string(a.smtp.port) + " (" +
                    tls_mode_name(a.smtp.tls) + ")\n\nClick Apply to save the account.";
    summary_label_.set_text(s);
  }
}

void SetupWizard::auto_detect(const std::string& email) {
  ServerConfig ic, sc;
  if (auto_config(email, ic, sc)) {
    imap_host_.set_text(ic.host);
    imap_port_.set_value(ic.port);
    imap_security_.set_selected(index_of_tls(ic.tls));
    imap_user_.set_text(ic.username);
    smtp_host_.set_text(sc.host);
    smtp_port_.set_value(sc.port);
    smtp_security_.set_selected(index_of_tls(sc.tls));
    smtp_user_.set_text(sc.username);
  }
}

void SetupWizard::on_entry_changed() {
  bool ident_ok = !name_entry_.get_text().empty() && !email_entry_.get_text().empty();
  bool imap_ok = !imap_host_.get_text().empty() && !imap_user_.get_text().empty() &&
                 !imap_pass_.get_text().empty();
  bool smtp_ok = !smtp_host_.get_text().empty() && !smtp_user_.get_text().empty();
  set_page_complete(identity_grid_, ident_ok);
  set_page_complete(incoming_box_, imap_ok);
  set_page_complete(outgoing_box_, smtp_ok);
}

void SetupWizard::do_test(bool imap) {
  ServerConfig icfg, scfg;
  icfg.host = imap_host_.get_text();
  icfg.port = imap_port_.get_value_as_int();
  icfg.tls = kSecurityModes[imap_security_.get_selected()];
  icfg.username = imap_user_.get_text();
  scfg.host = smtp_host_.get_text();
  scfg.port = smtp_port_.get_value_as_int();
  scfg.tls = kSecurityModes[smtp_security_.get_selected()];
  scfg.username = smtp_user_.get_text();
  std::string pw = imap_pass_.get_text();

  Gtk::Label* result = imap ? &imap_result_ : &smtp_result_;
  Gtk::Button* btn = imap ? &imap_test_ : &smtp_test_;
  result->set_text("Testing connection…");
  btn->set_sensitive(false);

  std::weak_ptr<void> weak(alive_);
  app_.service().test_connection(
      icfg, scfg, pw, [this, weak, result, btn](const std::string& r) {
        auto guard = weak.lock();
        if (!guard) return;  // wizard was destroyed while testing
        btn->set_sensitive(true);
        if (r.empty()) {
          result->set_text("Connection successful.");
          result->announce("Connection test successful.",
                           Gtk::Accessible::AnnouncementPriority::MEDIUM);
        } else {
          result->set_text("Connection failed: " + r);
          result->announce("Connection test failed.",
                           Gtk::Accessible::AnnouncementPriority::MEDIUM);
        }
      });
}

void SetupWizard::on_apply() {
  std::string pw = imap_pass_.get_text();
  Account a = build_account();
  if (on_done_) on_done_(a, pw);
}

void SetupWizard::on_cancel() { hide(); }

TlsMode SetupWizard::selected_tls(const Gtk::DropDown& d) const {
  return kSecurityModes[d.get_selected()];
}

Account SetupWizard::build_account() const {
  Account a;
  a.id = new_account_id();
  a.display_name = name_entry_.get_text();
  a.email = email_entry_.get_text();
  a.imap.host = imap_host_.get_text();
  a.imap.port = imap_port_.get_value_as_int();
  a.imap.tls = kSecurityModes[imap_security_.get_selected()];
  a.imap.username = imap_user_.get_text();
  a.smtp.host = smtp_host_.get_text();
  a.smtp.port = smtp_port_.get_value_as_int();
  a.smtp.tls = kSecurityModes[smtp_security_.get_selected()];
  a.smtp.username = smtp_user_.get_text();
  a.sent_folder = "Sent";
  a.plain_text_only = true;
  return a;
}

}  // namespace aria