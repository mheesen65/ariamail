#pragma once

#include <optional>
#include <string>

namespace aria {

// Wraps libsecret (GNOME Keyring). The account id is the lookup attribute, so
// credentials are never written to disk in plaintext — only to the keyring,
// which is encrypted at rest by the desktop's secret service.
class CredentialStore {
public:
  bool store(const std::string& account_id, const std::string& password);
  std::optional<std::string> load(const std::string& account_id);
  bool clear(const std::string& account_id);
};

}  // namespace aria