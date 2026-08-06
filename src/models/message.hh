#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace aria {

struct Attachment {
  std::string filename;   // decoded, for display and "save as"
  std::string mime_type;   // best-effort content type
  std::string data;        // decoded bytes (already content-transfer-decoded)
};

struct MessageSummary {
  uint32_t uid = 0;
  std::string subject;
  std::string from_name;   // display name if present, else the address
  std::string from_email;
  std::string to;          // formatted "To" line
  std::string date_text;   // pre-formatted for the list
  time_t date = 0;
  bool seen = false;
  bool flagged = false;
  bool has_attachments = false;
  std::string preview;     // first ~200 chars of the plain-text body
};

struct FullMessage {
  MessageSummary summary;
  std::string to_addrs;    // full "To" header
  std::string cc_addrs;    // full "Cc" header
  std::string reply_to;
  std::string message_id;  // for threading replies
  std::string references;  // References header, for threading
  std::string body_text;   // decoded UTF-8 plain text
  std::vector<Attachment> attachments;
};

}  // namespace aria