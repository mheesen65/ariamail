#pragma once

#include <string>
#include <vector>

#include "../models/account.hh"
#include "../models/message.hh"

namespace aria {

// A request to compose an outgoing message. The composer fills this in; the
// mail service turns it into a full RFC 822 message via compose_message().
struct ComposeRequest {
  std::string from_name;
  std::string from_email;

  std::string to;   // newline- or comma-separated addresses
  std::string cc;
  std::string bcc;

  std::string subject;
  std::string body;   // plain-text body, already typed by the user

  std::vector<std::string> attachments;   // local file paths

  // Quoted material for replies/forwards (the "----- Original Message -----"
  // block). Empty for brand-new messages.
  std::string quote_block;
  std::string in_reply_to;   // Message-ID being replied to, for threading
  std::string references;
};

// Parse raw RFC 822 message bytes into a FullMessage with a decoded UTF-8 body
// and content-transfer-decoded attachments.
FullMessage parse_message(const std::string& raw);

// Compose an RFC 822 message (with attachments) ready to send via SMTP.
std::string compose_message(const Account& from, const ComposeRequest& req);

}  // namespace aria