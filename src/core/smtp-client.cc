// SMTP submission via libetpan's low-level mailsmtp. The transport sequence is
// RFC 5321 with the RFC 3207 STARTTLS re-EHLO handled correctly (libetpan's
// starttls wrapper upgrades the stream but does NOT re-issue EHLO, so we do).
// libetpan is hidden behind the pimpl so the rest of the codebase never sees
// its types.

#include "smtp-client.hh"

#include "../util/log.hh"

#include <libetpan/libetpan.h>

#include <cstring>
#include <string>
#include <vector>

namespace aria {

namespace {

// SSL context callback: libetpan gives us the chance to tweak the TLS context
// before the handshake. We use it to set SNI (Server Name Indication) so the
// server presents the right certificate. On Arch, libetpan is built with
// GnuTLS and does not expose CA-trust configuration through its public API,
// so this is the strongest verification we can enable from here.
void ssl_setup(struct mailstream_ssl_context* ctx, void* data) {
  // data is pimpl_->host.data() (a writable char* in C++17); libetpan's setter
  // takes char* (C API, no const), so we keep it as char* here.
  char* host = static_cast<char*>(data);
  if (host && ctx) mailstream_ssl_set_server_name(ctx, host);
}

std::string smtp_err(int code, const char* what) {
  std::string s = "SMTP ";
  s += what;
  s += ": ";
  s += mailsmtp_strerror(code);
  return s;
}

}  // namespace

struct SmtpClient::Impl {
  mailsmtp* session = nullptr;
  bool connected = false;
  std::string host;  // kept alive for the SSL callback's SNI pointer
};

SmtpClient::SmtpClient() : pimpl_(std::make_unique<Impl>()) {}
SmtpClient::~SmtpClient() { disconnect(); }

std::string SmtpClient::connect(const ServerConfig& cfg,
                                const std::string& password) {
  disconnect();
  pimpl_->host = cfg.host;

  pimpl_->session = mailsmtp_new(0, nullptr);
  if (!pimpl_->session) return "SMTP: out of memory";
  mailsmtp_set_timeout(pimpl_->session, 60);

  int r;
  if (cfg.tls == TlsMode::Ssl) {
    // Implicit TLS (port 465). The callback variant lets us set SNI.
    r = mailsmtp_ssl_connect_with_callback(
        pimpl_->session, cfg.host.c_str(),
        static_cast<uint16_t>(cfg.port), ssl_setup,
        pimpl_->host.data());
  } else {
    // Cleartext connect (port 587 for STARTTLS, 25 for plain). EHLO and an
    // optional STARTTLS upgrade follow.
    r = mailsmtp_socket_connect(pimpl_->session, cfg.host.c_str(),
                               static_cast<uint16_t>(cfg.port));
  }
  if (r != MAILSMTP_NO_ERROR) return smtp_err(r, "connect");

  // EHLO discovers capabilities (and primes mailsmtp_auth, which refuses to
  // run before capabilities have been read).
  r = mailesmtp_ehlo(pimpl_->session);
  if (r != MAILSMTP_NO_ERROR) return smtp_err(r, "greeting");

  if (cfg.tls == TlsMode::StartTls) {
    r = mailsmtp_socket_starttls_with_callback(pimpl_->session, ssl_setup,
                                                pimpl_->host.data());
    if (r != MAILSMTP_NO_ERROR) return smtp_err(r, "STARTTLS");
    // RFC 3207: the server's pre-TLS capabilities are void; re-EHLO to learn
    // what (if anything) is advertised over the secure channel.
    r = mailesmtp_ehlo(pimpl_->session);
    if (r != MAILSMTP_NO_ERROR) return smtp_err(r, "EHLO (after TLS)");
  }

  // Authenticate whenever we have credentials. A server that does not need
  // auth (e.g. a local relay on a "none" link) returns AUTH_NOT_SUPPORTED,
  // which we tolerate; anything else is a real failure.
  if (!cfg.username.empty() && !password.empty()) {
    r = mailsmtp_auth(pimpl_->session, cfg.username.c_str(), password.c_str());
    if (r != MAILSMTP_NO_ERROR && r != MAILSMTP_ERROR_AUTH_NOT_SUPPORTED)
      return smtp_err(r, "authentication");
  }

  pimpl_->connected = true;
  return {};
}

std::string SmtpClient::send(const std::string& from_email,
                              const std::vector<std::string>& recipients,
                              const std::string& raw_message) {
  if (!pimpl_ || !pimpl_->connected || !pimpl_->session)
    return "SMTP: not connected";
  if (recipients.empty()) return "SMTP: no recipients";

  clist* addrs = smtp_address_list_new();
  if (!addrs) return "SMTP: out of memory";
  for (const std::string& r : recipients) {
    if (r.empty()) continue;
    if (smtp_address_list_add(addrs, strdup(r.c_str())) != 0) {
      smtp_address_list_free(addrs);
      return "SMTP: out of memory";
    }
  }
  if (clist_count(addrs) == 0) {
    smtp_address_list_free(addrs);
    return "SMTP: no recipients";
  }

  int r = mailsmtp_send(pimpl_->session, from_email.c_str(), addrs,
                        raw_message.c_str(), raw_message.size());
  smtp_address_list_free(addrs);
  if (r != MAILSMTP_NO_ERROR) {
    pimpl_->connected = false;  // session is in an error state; drop it
    return smtp_err(r, "send");
  }
  return {};
}

void SmtpClient::disconnect() {
  if (pimpl_ && pimpl_->session) {
    if (pimpl_->connected) mailsmtp_quit(pimpl_->session);
    mailsmtp_free(pimpl_->session);
    pimpl_->session = nullptr;
    pimpl_->connected = false;
  }
}

}  // namespace aria