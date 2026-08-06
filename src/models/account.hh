#pragma once

#include <string>
#include <vector>

namespace aria {

// How a server connection is secured. "Ssl" = implicit TLS on a dedicated
// port (IMAP 993 / SMTP 465). "StartTls" = cleartext, then STARTTLS upgrade
// (IMAP 143 / SMTP 587). "None" is offered for completeness but the wizard
// warns against it and certificate verification still applies where possible.
enum class TlsMode { None, StartTls, Ssl };

const char* tls_mode_name(TlsMode mode);
TlsMode tls_mode_from_string(const std::string& s);

// Default port for the given transport + protocol. Used to auto-fill the
// wizard when the security mode changes.
int default_port_for_tls(TlsMode mode, bool imap);

// Generate a fresh random account id (UUID-style).
std::string new_account_id();

struct ServerConfig {
  std::string host;
  int port = 0;
  TlsMode tls = TlsMode::Ssl;
  std::string username;
};

struct Account {
  std::string id;             // stable; also the keyring key
  std::string display_name;   // "Matthew"
  std::string email;          // "matthew@example.com"
  ServerConfig imap;
  ServerConfig smtp;

  std::string sent_folder;    // mailbox to append sent messages to (may be empty)
  std::string signature;      // appended to composed messages
  bool plain_text_only = true;
};

// Persistence (GKeyFile under ~/.config/ariamail/accounts.conf). Passwords are
// NOT stored here — only in the keyring.
std::vector<Account> load_accounts();
bool save_accounts(const std::vector<Account>& accounts);

}  // namespace aria