// IMAP client over libetpan's low-level mailimap. The transport sequence is
// plain: connect (implicit TLS, STARTTLS, or cleartext) -> login -> per-command
// operations. libetpan's STARTTLS wrapper upgrades the stream but leaves us in
// the not-authenticated state, so login follows the upgrade. libetpan is hidden
// behind the pimpl.
//
// Fetching is done with the fine-grained fetch-attribute API: UID + FLAGS +
// ENVELOPE for the folder listing (cheap, marks nothing read) and BODY.PEEK[] +
// FLAGS for a full message (PEEK so opening a message never sets \Seen — we set
// \Seen ourselves afterwards when the UI asks).

#include "imap-client.hh"

#include "../util/log.hh"
#include "../util/util.hh"
#include "mime.hh"

#include <libetpan/libetpan.h>

#include <cstring>
#include <string>
#include <vector>

namespace aria {

namespace {

// libetpan's "no error" family: 0, plus the authenticated/non-authenticated
// variants returned by select/connect. Anything else is an error code.
bool imap_ok(int r) {
  return r == MAILIMAP_NO_ERROR ||
         r == MAILIMAP_NO_ERROR_AUTHENTICATED ||
         r == MAILIMAP_NO_ERROR_NON_AUTHENTICATED;
}

std::string imap_error(int r, const char* what) {
  std::string s = "IMAP ";
  s += what;
  switch (r) {
    case MAILIMAP_ERROR_STREAM:              s += ": connection/stream error"; break;
    case MAILIMAP_ERROR_CONNECTION_REFUSED:  s += ": connection refused"; break;
    case MAILIMAP_ERROR_LOGIN:               s += ": login failed"; break;
    case MAILIMAP_ERROR_STARTTLS:            s += ": STARTTLS failed"; break;
    case MAILIMAP_ERROR_PARSE:               s += ": server response unparseable"; break;
    case MAILIMAP_ERROR_BAD_STATE:           s += ": wrong session state"; break;
    case MAILIMAP_ERROR_INVAL:               s += ": invalid argument"; break;
    case MAILIMAP_ERROR_STORE:               s += ": STORE failed"; break;
    case MAILIMAP_ERROR_UID_STORE:           s += ": UID STORE failed"; break;
    case MAILIMAP_ERROR_UID_FETCH:           s += ": UID FETCH failed"; break;
    case MAILIMAP_ERROR_APPEND:              s += ": APPEND failed"; break;
    default: s += " (code " + std::to_string(r) + ")"; break;
  }
  return s;
}

// SNI callback for implicit-TLS and STARTTLS connections: set the server name
// so the peer picks the right certificate. On Arch's GnuTLS build of libetpan
// this is the strongest verification the public API allows us to enable.
void ssl_setup(struct mailstream_ssl_context* ctx, void* data) {
  const char* host = static_cast<const char*>(data);
  if (host && ctx) mailstream_ssl_set_server_name(ctx, host);
}

std::string cstr(const char* s) { return s ? std::string(s) : std::string(); }

// RFC 2822 date string -> UTC time_t, via libetpan's own date parser so we
// inherit its tolerance for the formats servers actually emit.
time_t parse_env_date(const char* s) {
  if (!s) return 0;
  size_t len = strlen(s);
  size_t indx = 0;
  struct mailimf_date_time* dt = nullptr;
  if (mailimf_date_time_parse(s, len, &indx, &dt) != MAILIMF_NO_ERROR || !dt)
    return 0;
  time_t t = util::mktime_utc(dt->dt_day, dt->dt_month, dt->dt_year,
                              dt->dt_hour, dt->dt_min, dt->dt_sec, dt->dt_zone);
  mailimf_date_time_free(dt);
  return t;
}

// IMAP ENVELOPE address -> "Name <mailbox@host>" (RFC 2047-decoded name).
std::string fmt_imap_address(struct mailimap_address* a) {
  if (!a) return {};
  std::string name =
      a->ad_personal_name ? util::decode_encoded_words(a->ad_personal_name) : "";
  std::string mailbox = cstr(a->ad_mailbox_name);
  std::string host = cstr(a->ad_host_name);
  std::string email = mailbox;
  if (!host.empty()) email += "@" + host;
  if (name.empty()) return email;
  return name + " <" + email + ">";
}

std::string fmt_imap_addr_list(clist* lst) {
  if (!lst) return {};
  std::string out;
  for (clistiter* cur = clist_begin(lst); cur != nullptr; cur = clist_next(cur)) {
    auto* a = static_cast<mailimap_address*>(clist_content(cur));
    std::string s = fmt_imap_address(a);
    if (s.empty()) continue;
    if (!out.empty()) out += ", ";
    out += s;
  }
  return out;
}

struct Flags { bool seen = false; bool flagged = false; };

Flags read_flags(struct mailimap_msg_att_dynamic* dyn) {
  Flags f;
  if (!dyn || !dyn->att_list) return f;
  for (clistiter* cur = clist_begin(dyn->att_list); cur != nullptr;
       cur = clist_next(cur)) {
    auto* ff = static_cast<mailimap_flag_fetch*>(clist_content(cur));
    if (!ff || ff->fl_type != MAILIMAP_FLAG_FETCH_OTHER || !ff->fl_flag) continue;
    switch (ff->fl_flag->fl_type) {
      case MAILIMAP_FLAG_SEEN:    f.seen = true; break;
      case MAILIMAP_FLAG_FLAGGED: f.flagged = true; break;
      default: break;
    }
  }
  return f;
}

std::string folder_display(const std::string& name, char delim) {
  if (delim == 0) return name;
  auto p = name.rfind(delim);
  return p == std::string::npos ? name : name.substr(p + 1);
}

// Build a one-item message set used for single-UID operations.
struct mailimap_set* single_set(uint32_t uid) {
  return mailimap_set_new_single(uid);
}

}  // namespace

struct ImapClient::Impl {
  mailimap* session = nullptr;
  bool connected = false;
  std::string host;             // kept for the SSL callback's SNI pointer
  std::string selected;         // currently selected mailbox
  uint32_t selected_exists = 0; // EXISTS count of the selected mailbox
};

ImapClient::ImapClient() : pimpl_(std::make_unique<Impl>()) {}
ImapClient::~ImapClient() { disconnect(); }

std::string ImapClient::connect(const ServerConfig& cfg,
                                const std::string& password) {
  disconnect();
  pimpl_->host = cfg.host;
  pimpl_->selected.clear();
  pimpl_->selected_exists = 0;

  pimpl_->session = mailimap_new(0, nullptr);
  if (!pimpl_->session) return "IMAP: out of memory";
  mailimap_set_timeout(pimpl_->session, 60);

  int r;
  if (cfg.tls == TlsMode::Ssl) {
    r = mailimap_ssl_connect_with_callback(
        pimpl_->session, cfg.host.c_str(), static_cast<uint16_t>(cfg.port),
        ssl_setup, pimpl_->host.data());
  } else {
    // STARTTLS or cleartext: open the plain socket first.
    r = mailimap_socket_connect(pimpl_->session, cfg.host.c_str(),
                                static_cast<uint16_t>(cfg.port));
  }
  if (!imap_ok(r)) return imap_error(r, "connect");

  if (cfg.tls == TlsMode::StartTls) {
    r = mailimap_socket_starttls_with_server_name_callback(
        pimpl_->session, cfg.host.c_str(), ssl_setup, pimpl_->host.data());
    if (!imap_ok(r)) return imap_error(r, "STARTTLS");
  }

  r = mailimap_login(pimpl_->session, cfg.username.c_str(), password.c_str());
  if (!imap_ok(r)) return imap_error(r, "login");

  pimpl_->connected = true;
  return {};
}

void ImapClient::disconnect() {
  if (pimpl_ && pimpl_->session) {
    if (pimpl_->connected) mailimap_logout(pimpl_->session);
    mailimap_free(pimpl_->session);
    pimpl_->session = nullptr;
    pimpl_->connected = false;
    pimpl_->selected.clear();
    pimpl_->selected_exists = 0;
  }
}

bool ImapClient::is_connected() const { return pimpl_ && pimpl_->connected; }

std::vector<FolderInfo> ImapClient::list_folders() {
  std::vector<FolderInfo> out;
  if (!is_connected()) return out;

  clist* result = nullptr;
  int r = mailimap_list(pimpl_->session, "", "*", &result);
  if (!imap_ok(r) || !result) {
    if (result) mailimap_list_result_free(result);
    return out;
  }

  for (clistiter* cur = clist_begin(result); cur != nullptr;
       cur = clist_next(cur)) {
    auto* mb = static_cast<mailimap_mailbox_list*>(clist_content(cur));
    if (!mb || !mb->mb_name) continue;
    FolderInfo fi;
    fi.name = mb->mb_name;
    fi.display = folder_display(fi.name, mb->mb_delimiter);
    fi.unread = -1;  // filled in by STATUS below, if the server allows it
    std::string lower = fi.name;
    for (auto& c : lower) c = static_cast<char>(g_ascii_tolower(static_cast<unsigned char>(c)));
    fi.is_inbox = (lower == "inbox");
    if (mb->mb_flag && mb->mb_flag->mbf_sflag == MAILIMAP_MBX_LIST_SFLAG_NOSELECT)
      fi.no_select = true;
    out.push_back(std::move(fi));
  }
  mailimap_list_result_free(result);

  // Ask the server for an UNSEEN count per selectable folder. This is one
  // round-trip per folder; for a screen-reader user the unread counts are
  // worth it. Failures leave unread at -1 (unknown) rather than failing the
  // whole refresh.
  for (auto& fi : out) {
    if (fi.no_select) continue;
    struct mailimap_status_att_list* atts = mailimap_status_att_list_new_empty();
    if (!atts) break;
    mailimap_status_att_list_add(atts, MAILIMAP_STATUS_ATT_UNSEEN);
    struct mailimap_mailbox_data_status* st = nullptr;
    int sr = mailimap_status(pimpl_->session, fi.name.c_str(), atts, &st);
    mailimap_status_att_list_free(atts);
    if (imap_ok(sr) && st && st->st_info_list) {
      for (clistiter* c = clist_begin(st->st_info_list); c != nullptr;
           c = clist_next(c)) {
        auto* info = static_cast<mailimap_status_info*>(clist_content(c));
        if (info && info->st_att == MAILIMAP_STATUS_ATT_UNSEEN)
          fi.unread = static_cast<int>(info->st_value);
      }
    }
    if (st) mailimap_mailbox_data_status_free(st);
  }

  return out;
}

int ImapClient::select(const std::string& mailbox) {
  if (!is_connected()) return -1;
  int r = mailimap_select(pimpl_->session, mailbox.c_str());
  if (!imap_ok(r)) return -1;
  pimpl_->selected = mailbox;
  pimpl_->selected_exists = 0;
  if (pimpl_->session->imap_selection_info)
    pimpl_->selected_exists = pimpl_->session->imap_selection_info->sel_exists;
  return static_cast<int>(pimpl_->selected_exists);
}

std::vector<MessageSummary> ImapClient::fetch_summaries() {
  std::vector<MessageSummary> out;
  if (!is_connected() || pimpl_->selected.empty()) return out;
  uint32_t exists = pimpl_->selected_exists;
  if (exists == 0) return out;

  struct mailimap_set* set = mailimap_set_new_interval(1, exists);
  if (!set) return out;

  clist* atts = clist_new();
  clist_append(atts, mailimap_fetch_att_new_uid());
  clist_append(atts, mailimap_fetch_att_new_flags());
  clist_append(atts, mailimap_fetch_att_new_envelope());
  struct mailimap_fetch_type* ft = mailimap_fetch_type_new_fetch_att_list(atts);

  clist* result = nullptr;
  int r = mailimap_fetch(pimpl_->session, set, ft, &result);
  mailimap_set_free(set);
  mailimap_fetch_type_free(ft);
  if (!imap_ok(r) || !result) {
    if (result) mailimap_fetch_list_free(result);
    return out;
  }

  for (clistiter* cur = clist_begin(result); cur != nullptr;
       cur = clist_next(cur)) {
    auto* ma = static_cast<mailimap_msg_att*>(clist_content(cur));
    if (!ma || !ma->att_list) continue;
    MessageSummary s;
    bool have_uid = false;
    Flags flags;
    struct mailimap_envelope* env = nullptr;
    for (clistiter* it = clist_begin(ma->att_list); it != nullptr;
         it = clist_next(it)) {
      auto* item = static_cast<mailimap_msg_att_item*>(clist_content(it));
      if (!item) continue;
      if (item->att_type == MAILIMAP_MSG_ATT_ITEM_DYNAMIC) {
        flags = read_flags(item->att_data.att_dyn);
      } else if (item->att_type == MAILIMAP_MSG_ATT_ITEM_STATIC &&
                 item->att_data.att_static) {
        struct mailimap_msg_att_static* st = item->att_data.att_static;
        switch (st->att_type) {
          case MAILIMAP_MSG_ATT_UID:
            s.uid = st->att_data.att_uid;
            have_uid = true;
            break;
          case MAILIMAP_MSG_ATT_ENVELOPE:
            env = st->att_data.att_env;
            break;
          default:
            break;
        }
      }
    }
    if (!have_uid) continue;  // no UID means we can't address this message
    s.seen = flags.seen;
    s.flagged = flags.flagged;
    if (env) {
      s.subject = util::decode_encoded_words(cstr(env->env_subject));
      s.date = parse_env_date(env->env_date);
      s.date_text = util::format_date_short(s.date);
      if (env->env_from && env->env_from->frm_list) {
        clistiter* f = clist_begin(env->env_from->frm_list);
        if (f) {
          auto* a = static_cast<mailimap_address*>(clist_content(f));
          if (a) {
            s.from_name = a->ad_personal_name
                              ? util::decode_encoded_words(a->ad_personal_name)
                              : "";
            std::string mailbox = cstr(a->ad_mailbox_name);
            std::string host = cstr(a->ad_host_name);
            s.from_email = mailbox;
            if (!host.empty()) s.from_email += "@" + host;
            if (s.from_name.empty()) s.from_name = s.from_email;
          }
        }
      }
      if (env->env_to) s.to = fmt_imap_addr_list(env->env_to->to_list);
    }
    out.push_back(std::move(s));
  }
  mailimap_fetch_list_free(result);
  return out;
}

std::optional<FullMessage> ImapClient::fetch_full(uint32_t uid) {
  if (!is_connected() || pimpl_->selected.empty()) return std::nullopt;

  struct mailimap_set* set = single_set(uid);
  clist* atts = clist_new();
  clist_append(atts, mailimap_fetch_att_new_uid());
  clist_append(atts, mailimap_fetch_att_new_flags());
  clist_append(atts,
               mailimap_fetch_att_new_body_peek_section(mailimap_section_new(nullptr)));
  struct mailimap_fetch_type* ft = mailimap_fetch_type_new_fetch_att_list(atts);

  clist* result = nullptr;
  int r = mailimap_uid_fetch(pimpl_->session, set, ft, &result);
  mailimap_set_free(set);
  mailimap_fetch_type_free(ft);
  if (!imap_ok(r) || !result) {
    if (result) mailimap_fetch_list_free(result);
    return std::nullopt;
  }

  std::string raw;
  Flags flags;
  bool got_body = false;
  for (clistiter* cur = clist_begin(result); cur != nullptr && !got_body;
       cur = clist_next(cur)) {
    auto* ma = static_cast<mailimap_msg_att*>(clist_content(cur));
    if (!ma || !ma->att_list) continue;
    for (clistiter* it = clist_begin(ma->att_list); it != nullptr;
         it = clist_next(it)) {
      auto* item = static_cast<mailimap_msg_att_item*>(clist_content(it));
      if (!item) continue;
      if (item->att_type == MAILIMAP_MSG_ATT_ITEM_DYNAMIC) {
        flags = read_flags(item->att_data.att_dyn);
      } else if (item->att_type == MAILIMAP_MSG_ATT_ITEM_STATIC &&
                 item->att_data.att_static) {
        struct mailimap_msg_att_static* st = item->att_data.att_static;
        if (st->att_type == MAILIMAP_MSG_ATT_BODY_SECTION &&
            st->att_data.att_body_section &&
            st->att_data.att_body_section->sec_body_part) {
          raw.assign(st->att_data.att_body_section->sec_body_part,
                     st->att_data.att_body_section->sec_length);
          got_body = true;
        }
      }
    }
  }
  mailimap_fetch_list_free(result);

  if (!got_body || raw.empty()) return std::nullopt;

  FullMessage msg = parse_message(raw);
  msg.summary.uid = uid;
  msg.summary.seen = flags.seen;
  msg.summary.flagged = flags.flagged;
  return msg;
}

bool ImapClient::set_seen(uint32_t uid, bool seen) {
  return store_flag(uid, seen ? MAILIMAP_FLAG_SEEN : MAILIMAP_FLAG_SEEN, seen);
}

bool ImapClient::set_flagged(uint32_t uid, bool flagged) {
  return store_flag(uid, MAILIMAP_FLAG_FLAGGED, flagged);
}

// We need a flag-by-name store, so this is a small helper rather than two
// near-identical public methods. `add` selects +FLAGS.SILENT vs -FLAGS.SILENT.
bool ImapClient::store_flag(uint32_t uid, int flag_type, bool add) {
  if (!is_connected() || pimpl_->selected.empty()) return false;
  struct mailimap_flag_list* fl = mailimap_flag_list_new_empty();
  if (!fl) return false;
  struct mailimap_flag* f = nullptr;
  switch (flag_type) {
    case MAILIMAP_FLAG_SEEN:    f = mailimap_flag_new_seen(); break;
    case MAILIMAP_FLAG_FLAGGED: f = mailimap_flag_new_flagged(); break;
    default: break;
  }
  if (!f || mailimap_flag_list_add(fl, f) != 0) {
    if (f) mailimap_flag_free(f);
    mailimap_flag_list_free(fl);
    return false;
  }
  struct mailimap_store_att_flags* sa = add
      ? mailimap_store_att_flags_new_add_flags_silent(fl)
      : mailimap_store_att_flags_new_remove_flags_silent(fl);
  if (!sa) {
    mailimap_flag_list_free(fl);
    return false;
  }
  struct mailimap_set* set = single_set(uid);
  int r = mailimap_uid_store(pimpl_->session, set, sa);
  mailimap_set_free(set);
  mailimap_store_att_flags_free(sa);
  return imap_ok(r);
}

bool ImapClient::append(const std::string& mailbox, const std::string& raw_message) {
  if (!is_connected() || mailbox.empty()) return false;
  int r = mailimap_append_simple(pimpl_->session, mailbox.c_str(),
                                 raw_message.c_str(), raw_message.size());
  return imap_ok(r);
}

}  // namespace aria