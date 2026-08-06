#include "credential-store.hh"

#include "../util/log.hh"

#include <libsecret/secret.h>

namespace aria {

namespace {
// One schema for the whole app. The "account" attribute uniquely identifies a
// stored password; flags=0 means a lookup must match both the schema name and
// every supplied attribute, so credentials can never collide across accounts.
SecretSchema* schema() {
  static SecretSchema* s = secret_schema_new(
      "org.ariamail.Password", SECRET_SCHEMA_NONE,
      "account", SECRET_SCHEMA_ATTRIBUTE_STRING,
      nullptr);
  return s;
}
}  // namespace

bool CredentialStore::store(const std::string& account_id,
                            const std::string& password) {
  GError* err = nullptr;
  gboolean ok = secret_password_store_sync(
      schema(), nullptr, "Aria Mail account", password.c_str(), nullptr, &err,
      "account", account_id.c_str(), nullptr);
  if (!ok) {
    ARIA_WARN("keyring store failed: %s", err ? err->message : "unknown");
    if (err) g_error_free(err);
    return false;
  }
  return true;
}

std::optional<std::string> CredentialStore::load(const std::string& account_id) {
  GError* err = nullptr;
  gchar* pw = secret_password_lookup_sync(schema(), nullptr, &err,
                                          "account", account_id.c_str(),
                                          nullptr);
  if (err) {
    ARIA_WARN("keyring lookup failed: %s", err->message);
    g_error_free(err);
    return std::nullopt;
  }
  if (!pw) return std::nullopt;
  std::string r(pw);
  secret_password_free(pw);
  return r;
}

bool CredentialStore::clear(const std::string& account_id) {
  GError* err = nullptr;
  gboolean ok = secret_password_clear_sync(schema(), nullptr, &err,
                                           "account", account_id.c_str(),
                                           nullptr);
  if (!ok) {
    if (err) g_error_free(err);
    return false;
  }
  return true;
}

}  // namespace aria