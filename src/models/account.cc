#include "account.hh"

#include "../util/log.hh"
#include "../util/util.hh"

#include <cerrno>
#include <vector>

#include <glib.h>
#include <glib/gstdio.h>
#include <glibmm.h>

namespace aria {

const char* tls_mode_name(TlsMode mode) {
  switch (mode) {
    case TlsMode::None:     return "none";
    case TlsMode::StartTls: return "starttls";
    case TlsMode::Ssl:      return "ssl";
  }
  return "ssl";
}

TlsMode tls_mode_from_string(const std::string& s) {
  std::string l = util::to_lower(s);
  if (l == "none") return TlsMode::None;
  if (l == "starttls" || l == "tls") return TlsMode::StartTls;
  return TlsMode::Ssl;
}

int default_port_for_tls(TlsMode mode, bool imap) {
  if (imap) {
    return mode == TlsMode::Ssl ? 993 : 143;
  }
  return mode == TlsMode::Ssl ? 465 : (mode == TlsMode::StartTls ? 587 : 25);
}

std::string new_account_id() {
  gchar* u = g_uuid_string_random();
  std::string r(u);
  g_free(u);
  return r;
}

namespace {
std::string config_path() {
  return Glib::get_user_config_dir() + "/ariamail/accounts.conf";
}
}  // namespace

std::vector<Account> load_accounts() {
  std::vector<Account> out;
  Glib::RefPtr<Glib::KeyFile> kf = Glib::KeyFile::create();
  std::string path = config_path();
  if (!Glib::file_test(path, Glib::FileTest::EXISTS)) return out;
  try {
    kf->load_from_file(path);
  } catch (const Glib::Error& e) {
    ARIA_WARN("could not load accounts.conf: %s", e.what());
    return out;
  }

  for (const auto& g : kf->get_groups()) {
    std::string gs = g.c_str();
    if (!util::starts_with(gs, "Account:")) continue;
    try {
      Account a;
      a.id = gs.substr(std::string("Account:").size());
      a.display_name = std::string(kf->get_string(g, "display_name").c_str());
      a.email = std::string(kf->get_string(g, "email").c_str());
      a.imap.host = std::string(kf->get_string(g, "imap_host").c_str());
      a.imap.port = kf->get_integer(g, "imap_port");
      a.imap.tls = tls_mode_from_string(
          std::string(kf->get_string(g, "imap_tls").c_str()));
      a.imap.username = std::string(kf->get_string(g, "imap_username").c_str());
      a.smtp.host = std::string(kf->get_string(g, "smtp_host").c_str());
      a.smtp.port = kf->get_integer(g, "smtp_port");
      a.smtp.tls = tls_mode_from_string(
          std::string(kf->get_string(g, "smtp_tls").c_str()));
      a.smtp.username = std::string(kf->get_string(g, "smtp_username").c_str());
      a.sent_folder = kf->has_key(g, "sent_folder")
                          ? std::string(kf->get_string(g, "sent_folder").c_str())
                          : std::string();
      a.signature = kf->has_key(g, "signature")
                        ? std::string(kf->get_string(g, "signature").c_str())
                        : std::string();
      a.plain_text_only = kf->has_key(g, "plain_text_only")
                              ? kf->get_boolean(g, "plain_text_only")
                              : true;
      out.push_back(std::move(a));
    } catch (const Glib::Error& e) {
      ARIA_WARN("skipping malformed account %s: %s", gs.c_str(),
                e.what());
    }
  }
  return out;
}

bool save_accounts(const std::vector<Account>& accounts) {
  std::string path = config_path();
  std::string dir = Glib::path_get_dirname(path);
  if (g_mkdir_with_parents(dir.c_str(), 0700) != 0 && errno != EEXIST) {
    ARIA_WARN("could not create config dir %s", dir.c_str());
    return false;
  }

  Glib::RefPtr<Glib::KeyFile> kf = Glib::KeyFile::create();
  for (const auto& a : accounts) {
    Glib::ustring g = Glib::ustring("Account:") + Glib::ustring(a.id);
    kf->set_string(g, "display_name", Glib::ustring(a.display_name));
    kf->set_string(g, "email", Glib::ustring(a.email));
    kf->set_string(g, "imap_host", Glib::ustring(a.imap.host));
    kf->set_integer(g, "imap_port", a.imap.port);
    kf->set_string(g, "imap_tls", Glib::ustring(tls_mode_name(a.imap.tls)));
    kf->set_string(g, "imap_username", Glib::ustring(a.imap.username));
    kf->set_string(g, "smtp_host", Glib::ustring(a.smtp.host));
    kf->set_integer(g, "smtp_port", a.smtp.port);
    kf->set_string(g, "smtp_tls", Glib::ustring(tls_mode_name(a.smtp.tls)));
    kf->set_string(g, "smtp_username", Glib::ustring(a.smtp.username));
    kf->set_string(g, "sent_folder", Glib::ustring(a.sent_folder));
    kf->set_string(g, "signature", Glib::ustring(a.signature));
    kf->set_boolean(g, "plain_text_only", a.plain_text_only);
  }

  try {
    kf->save_to_file(path);
    return true;
  } catch (const Glib::Error& e) {
    ARIA_WARN("could not save accounts.conf: %s", e.what());
    return false;
  }
}

}  // namespace aria