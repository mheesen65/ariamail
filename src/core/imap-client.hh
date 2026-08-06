#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../models/account.hh"
#include "../models/message.hh"

namespace aria {

struct FolderInfo {
  std::string name;     // mailbox name, e.g. "INBOX", "Sent", "Archive/2025"
  std::string display;  // pretty label (final path component)
  int unread = -1;      // UNSEEN count from STATUS, or -1 if unknown
  bool is_inbox = false;
  bool no_select = false;
};

// Synchronous IMAP client. All methods are blocking and must be called from a
// single thread (the mail-service worker thread). libetpan is hidden in the
// .cc so the rest of the codebase never sees its types.
class ImapClient {
 public:
  ImapClient();
  ~ImapClient();
  ImapClient(const ImapClient&) = delete;
  ImapClient& operator=(const ImapClient&) = delete;

  // Connect + login. Returns an empty string on success, a human-readable
  // error otherwise.
  std::string connect(const ServerConfig& cfg, const std::string& password);
  void disconnect();
  bool is_connected() const;

  std::vector<FolderInfo> list_folders();
  // Select a mailbox; returns the message count, or -1 on failure.
  int select(const std::string& mailbox);

  // Summaries for the currently selected mailbox (UIDs are stable per
  // mailbox; we fetch with PEEK so nothing is marked read just by listing).
  std::vector<MessageSummary> fetch_summaries();
  std::optional<FullMessage> fetch_full(uint32_t uid);

  bool set_seen(uint32_t uid, bool seen);
  bool set_flagged(uint32_t uid, bool flagged);

  // Append a raw RFC 822 message to a mailbox (used to file Sent mail).
  bool append(const std::string& mailbox, const std::string& raw_message);

 private:
  // Apply +FLAGS/-FLAGS.SILENT for a single UID. flag_type is a libetpan
  // MAILIMAP_FLAG_* constant passed as int so the header never sees libetpan.
  bool store_flag(uint32_t uid, int flag_type, bool add);

  struct Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace aria