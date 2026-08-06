#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../models/account.hh"

namespace aria {

// Synchronous SMTP submission client. Blocking; call only from the
// mail-service worker thread. libetpan is hidden in the .cc.
class SmtpClient {
 public:
  SmtpClient();
  ~SmtpClient();
  SmtpClient(const SmtpClient&) = delete;
  SmtpClient& operator=(const SmtpClient&) = delete;

  // Connect, negotiate STARTTLS/implicit TLS, authenticate. Returns "" on
  // success, an error string otherwise.
  std::string connect(const ServerConfig& cfg, const std::string& password);

  // Send one raw RFC 822 message. recipients is the full envelope recipient
  // list (To + Cc + Bcc).
  std::string send(const std::string& from_email,
                   const std::vector<std::string>& recipients,
                   const std::string& raw_message);

  void disconnect();

 private:
  struct Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace aria