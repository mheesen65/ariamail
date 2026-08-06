// MIME parsing and composition. We hand the raw RFC 822 bytes to libetpan's
// mailmime parser for structure + headers, then walk the part tree ourselves
// to extract a plain-text body and content-transfer-decoded attachments.
// Composition is hand-rolled: it is a tiny, fixed structure (one text part plus
// optional base64'd attachments) and rolling it ourselves keeps the surface
// we depend on from libetpan small and predictable.

#define _GNU_SOURCE 1  // timegm()

#include "mime.hh"

#include "../config.hh"
#include "../util/log.hh"
#include "../util/util.hh"

#include <libetpan/libetpan.h>

#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include <glib.h>

namespace aria {
namespace {

// ---------------------------------------------------------------------------
// Address formatting. libetpan gives us parsed structures; we reformat them
// into the human-readable strings the UI wants.
// ---------------------------------------------------------------------------

std::string cstr(const char* s) { return s ? std::string(s) : std::string(); }

std::string fmt_mailbox(struct mailimf_mailbox* mb) {
  if (!mb) return {};
  std::string name = mb->mb_display_name ? util::decode_encoded_words(mb->mb_display_name) : "";
  std::string addr = cstr(mb->mb_addr_spec);
  if (name.empty()) return addr;
  return name + " <" + addr + ">";
}

std::string fmt_mailbox_list(struct mailimf_mailbox_list* mbl) {
  if (!mbl || !mbl->mb_list) return {};
  std::string out;
  for (clistiter* cur = clist_begin(mbl->mb_list); cur != nullptr;
       cur = clist_next(cur)) {
    auto* mb = static_cast<mailimf_mailbox*>(clist_content(cur));
    std::string s = fmt_mailbox(mb);
    if (s.empty()) continue;
    if (!out.empty()) out += ", ";
    out += s;
  }
  return out;
}

std::string fmt_address_list(struct mailimf_address_list* al) {
  if (!al || !al->ad_list) return {};
  std::string out;
  for (clistiter* cur = clist_begin(al->ad_list); cur != nullptr;
       cur = clist_next(cur)) {
    auto* a = static_cast<mailimf_address*>(clist_content(cur));
    if (!a) continue;
    if (a->ad_type == MAILIMF_ADDRESS_MAILBOX) {
      std::string s = fmt_mailbox(a->ad_data.ad_mailbox);
      if (!s.empty()) { if (!out.empty()) out += ", "; out += s; }
    } else if (a->ad_type == MAILIMF_ADDRESS_GROUP && a->ad_data.ad_group) {
      // A named group: expand its mailboxes (drop the group label so the
      // result stays a valid comma-separated address list).
      std::string s = fmt_mailbox_list(a->ad_data.ad_group->grp_mb_list);
      if (!s.empty()) { if (!out.empty()) out += ", "; out += s; }
    }
  }
  return out;
}

std::string fmt_msgid_list(clist* lst) {
  if (!lst) return {};
  std::string out;
  for (clistiter* cur = clist_begin(lst); cur != nullptr; cur = clist_next(cur)) {
    auto* id = static_cast<char*>(clist_content(cur));
    if (!id) continue;
    if (!out.empty()) out += " ";
    out += id;
  }
  return out;
}

// ---------------------------------------------------------------------------
// Content-type / disposition helpers. We walk the parameter lists ourselves
// (rather than the libetpan _get helpers) so we never have to second-guess
// whether a returned pointer is owned.
// ---------------------------------------------------------------------------

std::string lower(std::string s) {
  for (auto& c : s) c = static_cast<char>(g_ascii_tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string param_value(struct mailmime_content* ct, const char* name) {
  if (!ct || !ct->ct_parameters) return {};
  for (clistiter* cur = clist_begin(ct->ct_parameters); cur != nullptr;
       cur = clist_next(cur)) {
    auto* p = static_cast<mailmime_parameter*>(clist_content(cur));
    if (p && p->pa_name && g_ascii_strcasecmp(p->pa_name, name) == 0)
      return cstr(p->pa_value);
  }
  return {};
}

// "text" / "image" / "multipart" / "message" / ...
std::string type_name(struct mailmime_content* ct) {
  if (!ct || !ct->ct_type) return {};
  if (ct->ct_type->tp_type == MAILMIME_TYPE_DISCRETE_TYPE && ct->ct_type->tp_data.tp_discrete_type) {
    switch (ct->ct_type->tp_data.tp_discrete_type->dt_type) {
      case MAILMIME_DISCRETE_TYPE_TEXT:        return "text";
      case MAILMIME_DISCRETE_TYPE_IMAGE:       return "image";
      case MAILMIME_DISCRETE_TYPE_AUDIO:        return "audio";
      case MAILMIME_DISCRETE_TYPE_VIDEO:        return "video";
      case MAILMIME_DISCRETE_TYPE_APPLICATION:  return "application";
      default: return "x-unknown";
    }
  } else if (ct->ct_type->tp_type == MAILMIME_TYPE_COMPOSITE_TYPE && ct->ct_type->tp_data.tp_composite_type) {
    switch (ct->ct_type->tp_data.tp_composite_type->ct_type) {
      case MAILMIME_COMPOSITE_TYPE_MULTIPART: return "multipart";
      case MAILMIME_COMPOSITE_TYPE_MESSAGE:   return "message";
      default: return "x-unknown";
    }
  }
  return {};
}

std::string subtype_name(struct mailmime_content* ct) {
  return ct && ct->ct_subtype ? lower(cstr(ct->ct_subtype)) : std::string();
}

std::string content_type_string(struct mailmime_content* ct) {
  std::string t = type_name(ct), s = subtype_name(ct);
  if (t.empty() || s.empty()) return "application/octet-stream";
  return t + "/" + s;
}

// Returns "attachment" / "inline" / "".
std::string disposition_type(struct mailmime* mime) {
  if (!mime || !mime->mm_mime_fields) return {};
  for (clistiter* cur = clist_begin(mime->mm_mime_fields->fld_list);
       cur != nullptr; cur = clist_next(cur)) {
    auto* f = static_cast<mailmime_field*>(clist_content(cur));
    if (f && f->fld_type == MAILMIME_FIELD_DISPOSITION && f->fld_data.fld_disposition &&
        f->fld_data.fld_disposition->dsp_type) {
      switch (f->fld_data.fld_disposition->dsp_type->dsp_type) {
        case MAILMIME_DISPOSITION_TYPE_INLINE:     return "inline";
        case MAILMIME_DISPOSITION_TYPE_ATTACHMENT: return "attachment";
        default: return {};
      }
    }
  }
  return {};
}

std::string disposition_filename(struct mailmime* mime) {
  if (!mime || !mime->mm_mime_fields) return {};
  for (clistiter* cur = clist_begin(mime->mm_mime_fields->fld_list);
       cur != nullptr; cur = clist_next(cur)) {
    auto* f = static_cast<mailmime_field*>(clist_content(cur));
    if (f && f->fld_type == MAILMIME_FIELD_DISPOSITION && f->fld_data.fld_disposition &&
        f->fld_data.fld_disposition->dsp_parms) {
      for (clistiter* p = clist_begin(f->fld_data.fld_disposition->dsp_parms);
           p != nullptr; p = clist_next(p)) {
        auto* parm = static_cast<mailmime_disposition_parm*>(clist_content(p));
        if (parm && parm->pa_type == MAILMIME_DISPOSITION_PARM_FILENAME && parm->pa_data.pa_filename)
          return util::decode_encoded_words(parm->pa_data.pa_filename);
      }
    }
  }
  return {};
}

// Decode one single part's body bytes per its Content-Transfer-Encoding.
std::string decode_part_body(struct mailmime_data* body) {
  if (!body || body->dt_type != MAILMIME_DATA_TEXT) return {};
  const char* data = body->dt_data.dt_text.dt_data;
  size_t len = body->dt_data.dt_text.dt_length;
  if (!data || len == 0) return {};

  // dt_encoded == 0 means already decoded (e.g. after a partial parse). 1
  // means still transfer-encoded, which is the mailmime_parse case.
  if (body->dt_encoded == 0) return std::string(data, len);

  size_t indx = 0;
  char* out = nullptr;
  size_t out_len = 0;
  int r = mailmime_part_parse(data, len, &indx, body->dt_encoding, &out, &out_len);
  if (r != MAILIMF_NO_ERROR || !out) return std::string(data, len);
  std::string result(out, out_len);
  mailmime_decoded_part_free(out);
  return result;
}

// ---------------------------------------------------------------------------
// Body walker. Collects the preferred plain-text body (text/plain), an HTML
// fallback (text/html), and any attachments.
// ---------------------------------------------------------------------------

struct BodyCollector {
  std::string text;
  std::string html;
  bool has_text = false;
  bool has_html = false;
  std::vector<Attachment> attachments;

  void walk(struct mailmime* mime) {
    if (!mime) return;
    switch (mime->mm_type) {
      case MAILMIME_MESSAGE:
        if (mime->mm_data.mm_message.mm_msg_mime) {
          walk(mime->mm_data.mm_message.mm_msg_mime);
        } else if (mime->mm_body) {
          extract(mime);
        }
        break;
      case MAILMIME_MULTIPLE:
        if (mime->mm_data.mm_multipart.mm_mp_list) {
          for (clistiter* cur = clist_begin(mime->mm_data.mm_multipart.mm_mp_list);
               cur != nullptr; cur = clist_next(cur))
            walk(static_cast<mailmime*>(clist_content(cur)));
        }
        break;
      case MAILMIME_SINGLE:
        extract(mime);
        break;
    }
  }

  void extract(struct mailmime* mime) {
    std::string main_type = type_name(mime->mm_content_type);
    std::string sub = subtype_name(mime->mm_content_type);
    std::string disp = disposition_type(mime);
    std::string filename = disposition_filename(mime);
    if (filename.empty()) filename = util::decode_encoded_words(param_value(mime->mm_content_type, "name"));

    std::string raw = decode_part_body(mime->mm_body);

    bool is_attachment = (disp == "attachment") || !filename.empty() ||
                         (main_type != "text");
    bool is_plain = (main_type == "text" && sub == "plain");
    bool is_html = (main_type == "text" && sub == "html");

    if (!is_attachment && is_plain && !has_text) {
      std::string charset = param_value(mime->mm_content_type, "charset");
      text = util::to_utf8(raw, charset);
      has_text = true;
      return;
    }
    if (!is_attachment && is_html && !has_html) {
      std::string charset = param_value(mime->mm_content_type, "charset");
      html = util::to_utf8(raw, charset);
      has_html = true;
      return;
    }
    if (raw.empty()) return;  // nothing to attach

    Attachment a;
    a.filename = filename.empty() ? "untitled" : filename;
    a.mime_type = content_type_string(mime->mm_content_type);
    a.data = raw;
    attachments.push_back(std::move(a));
  }
};

std::string make_preview(const std::string& body) {
  std::string out;
  for (char c : body) {
    if (c == '\r' || c == '\n' || c == '\t') c = ' ';
    out.push_back(c);
    if (out.size() >= 200) break;
  }
  // collapse runs of spaces
  std::string final;
  final.reserve(out.size());
  bool sp = false;
  for (char c : out) {
    if (c == ' ') { if (!sp) { final.push_back(' '); sp = true; } }
    else { final.push_back(c); sp = false; }
  }
  return util::trim(final);
}

}  // namespace

// ===========================================================================
// parse_message
// ===========================================================================

FullMessage parse_message(const std::string& raw) {
  FullMessage msg;
  if (raw.empty()) return msg;

  size_t indx = 0;
  struct mailmime* mime = nullptr;
  if (mailmime_parse(raw.data(), raw.size(), &indx, &mime) != MAILIMF_NO_ERROR ||
      !mime) {
    // Could not parse structure; surface the raw bytes as the body so the
    // user at least sees something rather than a blank view.
    msg.body_text = util::ensure_valid_utf8(raw);
    msg.summary.preview = make_preview(msg.body_text);
    return msg;
  }

  // Headers live on the top-level MESSAGE node. If the parse returned a
  // non-message (e.g. a bare part), there are no envelope headers to read.
  struct mailimf_fields* fields = nullptr;
  if (mime->mm_type == MAILMIME_MESSAGE) fields = mime->mm_data.mm_message.mm_fields;

  if (fields) {
    for (clistiter* cur = clist_begin(fields->fld_list); cur != nullptr;
         cur = clist_next(cur)) {
      auto* f = static_cast<mailimf_field*>(clist_content(cur));
      if (!f) continue;
      switch (f->fld_type) {
        case MAILIMF_FIELD_SUBJECT:
          if (f->fld_data.fld_subject)
            msg.summary.subject = util::decode_encoded_words(f->fld_data.fld_subject->sbj_value);
          break;
        case MAILIMF_FIELD_FROM:
          if (f->fld_data.fld_from && f->fld_data.fld_from->frm_mb_list) {
            clistiter* it = clist_begin(f->fld_data.fld_from->frm_mb_list->mb_list);
            if (it) {
              auto* mb = static_cast<mailimf_mailbox*>(clist_content(it));
              if (mb) {
                msg.summary.from_name =
                    mb->mb_display_name ? util::decode_encoded_words(mb->mb_display_name) : "";
                msg.summary.from_email = cstr(mb->mb_addr_spec);
                if (msg.summary.from_name.empty())
                  msg.summary.from_name = msg.summary.from_email;
              }
            }
          }
          break;
        case MAILIMF_FIELD_TO:
          if (f->fld_data.fld_to) {
            msg.summary.to = fmt_address_list(f->fld_data.fld_to->to_addr_list);
            msg.to_addrs = msg.summary.to;
          }
          break;
        case MAILIMF_FIELD_CC:
          if (f->fld_data.fld_cc)
            msg.cc_addrs = fmt_address_list(f->fld_data.fld_cc->cc_addr_list);
          break;
        case MAILIMF_FIELD_REPLY_TO:
          if (f->fld_data.fld_reply_to)
            msg.reply_to = fmt_address_list(
                f->fld_data.fld_reply_to->rt_addr_list);
          break;
        case MAILIMF_FIELD_MESSAGE_ID:
          if (f->fld_data.fld_message_id)
            msg.message_id = cstr(f->fld_data.fld_message_id->mid_value);
          break;
        case MAILIMF_FIELD_IN_REPLY_TO:
          if (f->fld_data.fld_in_reply_to)
            // kept for completeness; references is enough for threading
            break;
        case MAILIMF_FIELD_REFERENCES:
          if (f->fld_data.fld_references)
            msg.references = fmt_msgid_list(f->fld_data.fld_references->mid_list);
          break;
        case MAILIMF_FIELD_ORIG_DATE:
          if (f->fld_data.fld_orig_date && f->fld_data.fld_orig_date->dt_date_time) {
            struct mailimf_date_time* dt = f->fld_data.fld_orig_date->dt_date_time;
            msg.summary.date = util::mktime_utc(
                dt->dt_day, dt->dt_month, dt->dt_year, dt->dt_hour, dt->dt_min,
                dt->dt_sec, dt->dt_zone);
            msg.summary.date_text = util::format_date_short(msg.summary.date);
          }
          break;
        default:
          break;
      }
    }
  }

  // Walk the body tree.
  BodyCollector bc;
  if (mime->mm_type == MAILMIME_MESSAGE && mime->mm_data.mm_message.mm_msg_mime)
    bc.walk(mime->mm_data.mm_message.mm_msg_mime);
  else
    bc.walk(mime);

  if (bc.has_text) {
    msg.body_text = bc.text;
  } else if (bc.has_html) {
    msg.body_text = util::html_to_text(bc.html);
  }
  msg.attachments = std::move(bc.attachments);
  msg.summary.has_attachments = !msg.attachments.empty();
  msg.summary.preview = make_preview(msg.body_text);

  mailmime_free(mime);
  return msg;
}

// ===========================================================================
// compose_message
// ===========================================================================

namespace {

bool is_ascii(const std::string& s) {
  for (unsigned char c : s) if (c >= 128) return false;
  return true;
}

// Wrap a single line at ~78 columns with CRLF continuation (soft fold).
std::string fold_header(const std::string& name, const std::string& value) {
  std::string line = name + ": " + value;
  if (line.size() <= 78) return line + "\r\n";
  // Fold: keep the first segment, then break on spaces inserting CRLF + space.
  std::string out;
  size_t i = 0, n = line.size();
  size_t col = 0;
  while (i < n) {
    // find next space to break at, no further than 78 from col
    size_t best = std::string::npos;
    for (size_t j = i; j < n && (j - i) + col <= 78; ++j)
      if (line[j] == ' ') best = j;
    if (best == std::string::npos) { out.append(line, i, std::string::npos); break; }
    out.append(line, i, best - i);
    out += "\r\n ";
    i = best + 1;
    col = 1;
  }
  return out + "\r\n";
}

// RFC 2047 B-encode a string if it contains non-ASCII bytes.
std::string encode_if_needed(const std::string& s) {
  if (is_ascii(s)) return s;
  gchar* b64 = g_base64_encode(reinterpret_cast<const guchar*>(s.data()), s.size());
  std::string b(b64);
  g_free(b64);
  // Split into <=60-char chunks (multiples of 4 keep each word independently
  // decodable) so each encoded word stays under the 76-char limit.
  std::string out;
  for (size_t i = 0; i < b.size(); i += 60) {
    if (i) out += " ";
    out += "=?UTF-8?B?" + b.substr(i, 60) + "?=";
  }
  return out;
}

// Parse a comma/newline-separated address list. Each entry may be
// "Name <addr>" or "addr". Returns formatted "Name <addr>, ..." with RFC 2047
// encoded display names where needed.
std::string format_outgoing_addresses(const std::string& s) {
  std::string out;
  size_t i = 0;
  auto flush = [&](std::string token) {
    token = util::trim(token);
    if (token.empty()) return;
    std::string name, addr;
    size_t lt = token.find('<');
    size_t gt = token.find('>');
    if (lt != std::string::npos && gt != std::string::npos && gt > lt) {
      name = util::trim(token.substr(0, lt));
      addr = token.substr(lt + 1, gt - (lt + 1));
    } else {
      addr = token;
    }
    std::string formatted;
    if (!name.empty()) formatted = encode_if_needed(name) + " <" + addr + ">";
    else formatted = addr;
    if (!out.empty()) out += ", ";
    out += formatted;
  };
  std::string token;
  for (char c : s) {
    if (c == ',' || c == '\n') { flush(token); token.clear(); }
    else token.push_back(c);
  }
  flush(token);
  return out;
}

std::string base64_wrap(const std::string& bytes) {
  gchar* b64 = g_base64_encode(reinterpret_cast<const guchar*>(bytes.data()), bytes.size());
  std::string b(b64);
  g_free(b64);
  std::string out;
  for (size_t i = 0; i < b.size(); i += 76) {
    out.append(b, i, 76);
    out += "\r\n";
  }
  return out;
}

// Best-effort MIME type from a file extension.
std::string mime_for_path(const std::string& path) {
  auto dot = path.find_last_of('.');
  if (dot == std::string::npos) return "application/octet-stream";
  std::string ext = lower(path.substr(dot + 1));
  if (ext == "txt")  return "text/plain";
  if (ext == "pdf")  return "application/pdf";
  if (ext == "png")  return "image/png";
  if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
  if (ext == "gif")  return "image/gif";
  if (ext == "html" || ext == "htm") return "text/html";
  if (ext == "csv")  return "text/csv";
  if (ext == "zip")  return "application/zip";
  if (ext == "doc")  return "application/msword";
  if (ext == "docx") return "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
  if (ext == "xls")  return "application/vnd.ms-excel";
  if (ext == "xlsx") return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
  return "application/octet-stream";
}

std::string rfc2822_date() {
  time_t now = time(nullptr);
  std::tm* g = gmtime(&now);
  char buf[64];
  strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S +0000", g);
  return buf;
}

std::string message_id_domain(const std::string& from_email) {
  auto at = from_email.find('@');
  if (at != std::string::npos) return from_email.substr(at + 1);
  return "ariamail.local";
}

// Read a file fully into a string. Returns empty on failure (and the caller
// skips the attachment).
bool read_file(const std::string& path, std::string& out) {
  FILE* fp = fopen(path.c_str(), "rb");
  if (!fp) return false;
  char buf[8192];
  size_t r;
  while ((r = fread(buf, 1, sizeof(buf), fp)) > 0) out.append(buf, r);
  bool ok = ferror(fp) == 0;
  fclose(fp);
  return ok && !out.empty();
}

std::string basename(const std::string& path) {
  auto p = path.find_last_of('/');
  return p == std::string::npos ? path : path.substr(p + 1);
}

}  // namespace

std::string compose_message(const Account& from, const ComposeRequest& req) {
  std::string msg;

  // The composer folds the signature and any quote block into the visible body
  // the user edits, so req.body already contains everything we should send.
  std::string body = req.body;
  // Normalise line endings to CRLF for the wire.
  {
    std::string tmp;
    tmp.reserve(body.size());
    for (size_t i = 0; i < body.size(); ++i) {
      char c = body[i];
      if (c == '\r') { if (i + 1 < body.size() && body[i + 1] == '\n') { tmp += "\r\n"; ++i; } else tmp += "\r\n"; }
      else if (c == '\n') tmp += "\r\n";
      else tmp.push_back(c);
    }
    body = std::move(tmp);
  }
  if (!body.empty() && body.back() != '\n') body += "\r\n";

  std::string from_header = encode_if_needed(from.display_name) + " <" + from.email + ">";
  std::string to_header = format_outgoing_addresses(req.to);
  std::string cc_header = format_outgoing_addresses(req.cc);
  std::string bcc_header = format_outgoing_addresses(req.bcc);

  msg += fold_header("Date", rfc2822_date());
  msg += fold_header("From", from_header);
  if (!to_header.empty())   msg += fold_header("To", to_header);
  if (!cc_header.empty())   msg += fold_header("Cc", cc_header);
  // Bcc is included in the header set for our own copy/Sent folder but carries
  // no recipient info the SMTP envelope doesn't already have.
  if (!bcc_header.empty())  msg += fold_header("Bcc", bcc_header);
  msg += fold_header("Subject", encode_if_needed(req.subject));
  msg += fold_header("Message-ID",
                     "<" + std::string(g_uuid_string_random()) + "@" +
                         message_id_domain(from.email) + ">");
  msg += fold_header("MIME-Version", "1.0");
  msg += fold_header("User-Agent", "Aria Mail/" + std::string(kVersion));
  if (!req.in_reply_to.empty()) msg += fold_header("In-Reply-To", req.in_reply_to);
  if (!req.references.empty())   msg += fold_header("References", req.references);

  // Read attachments up front so we know whether to build multipart.
  struct Loaded { std::string filename, mime; std::string bytes; };
  std::vector<Loaded> attachments;
  for (const std::string& path : req.attachments) {
    Loaded a;
    a.filename = basename(path);
    a.mime = mime_for_path(path);
    if (!read_file(path, a.bytes)) {
      ARIA_WARN("could not read attachment %s, skipping", path.c_str());
      continue;
    }
    attachments.push_back(std::move(a));
  }

  bool body_is_ascii = is_ascii(body);

  if (attachments.empty()) {
    // Single text/plain part.
    std::string cte = body_is_ascii ? "7bit" : "base64";
    msg += fold_header("Content-Type",
                       "text/plain; charset=UTF-8; format=flowed");
    msg += fold_header("Content-Transfer-Encoding", cte);
    msg += "\r\n";
    if (body_is_ascii) {
      msg += body;
    } else {
      msg += base64_wrap(body);
    }
  } else {
    // multipart/mixed: body first, then each attachment.
    std::string boundary = "----=_AriaMail_" + std::string(g_uuid_string_random());
    msg += fold_header("Content-Type", "multipart/mixed; boundary=\"" + boundary + "\"");
    msg += "\r\n";
    msg += "This is a multi-part message in MIME format.\r\n\r\n";

    // Text part.
    std::string cte = body_is_ascii ? "7bit" : "base64";
    msg += "--" + boundary + "\r\n";
    msg += fold_header("Content-Type", "text/plain; charset=UTF-8; format=flowed");
    msg += fold_header("Content-Transfer-Encoding", cte);
    msg += "\r\n";
    if (body_is_ascii) msg += body;
    else msg += base64_wrap(body);
    if (msg.back() != '\n') msg += "\r\n";
    msg += "\r\n";

    for (const auto& a : attachments) {
      msg += "--" + boundary + "\r\n";
      msg += fold_header("Content-Type", a.mime + "; name=\"" + a.filename + "\"");
      msg += fold_header("Content-Transfer-Encoding", "base64");
      msg += fold_header("Content-Disposition",
                         "attachment; filename=\"" + a.filename + "\"");
      msg += "\r\n";
      msg += base64_wrap(a.bytes);
      msg += "\r\n";
    }
    msg += "--" + boundary + "--\r\n";
  }

  return msg;
}

}  // namespace aria