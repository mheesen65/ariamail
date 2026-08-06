#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../models/account.hh"
#include "../models/message.hh"
#include "credential-store.hh"
#include "imap-client.hh"
#include "mime.hh"
#include "smtp-client.hh"

namespace aria {

struct RefreshResult {
  std::string account_id;
  std::vector<FolderInfo> folders;
  bool ok = false;
  std::string error;   // empty when ok == true
};

// The mail-service owns accounts, credentials, and a single worker thread.
// UI code calls the async methods; results are delivered back on the GTK main
// thread (via the default main context), so callbacks never need locking.
class MailService {
 public:
  MailService();
  ~MailService();
  MailService(const MailService&) = delete;
  MailService& operator=(const MailService&) = delete;

  void start();
  void stop();

  // --- account management (synchronous, fast) ---
  std::vector<Account> accounts() const;
  void add_account(const Account& a, const std::string& password);
  bool update_account(const Account& a, const std::string& password);
  bool remove_account(const std::string& id);

  // --- async operations (worker thread → main thread callbacks) ---

  // Wizard connectivity test. on_result gets "" on success, an error string
  // otherwise. The candidate password is NOT stored.
  void test_connection(const ServerConfig& imap, const ServerConfig& smtp,
                       const std::string& password,
                       std::function<void(const std::string&)> on_result);

  // Refresh folder lists + unread counts for every account.
  void refresh(
      std::function<void(const std::vector<RefreshResult>&)> on_done);

  // Open a folder and fetch its message summaries.
  void open_folder(
      const std::string& account_id, const std::string& mailbox,
      std::function<void(const std::vector<MessageSummary>&,
                         const std::string&)> on_done);

  // Fetch one full message.
  void fetch_message(
      const std::string& account_id, const std::string& mailbox,
      uint32_t uid,
      std::function<void(std::shared_ptr<FullMessage>,
                         const std::string&)> on_done);

  // Toggle read/unread (fire-and-forget).
  void set_seen(const std::string& account_id, const std::string& mailbox,
                uint32_t uid, bool seen);

  // Compose + send + (optionally) file into the account's Sent folder.
  void send(const Account& account, const ComposeRequest& req,
            std::function<void(const std::string&)> on_result);

  CredentialStore& credentials() { return creds_; }

 private:
  struct Impl;
  std::unique_ptr<Impl> pimpl_;
  CredentialStore creds_;
};

}  // namespace aria