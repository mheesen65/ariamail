// MailService owns the account list, the keyring credential store, and a single
// worker thread. UI code calls the async methods; the work runs on the worker
// thread (blocking network I/O never touches the GTK loop), and each result is
// posted back to the default GLib main context so callbacks always run on the
// UI thread — which means they can touch widgets without locking.
//
// Account management (load/save/list) is synchronous and fast: it only touches
// a config file and the keyring, so it runs on the caller's thread under a
// short-lived lock.

#include "mail-service.hh"

#include "../util/log.hh"
#include "../util/util.hh"

#include <glib.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace aria {

namespace {

// Run a callable on the GTK main thread (the thread that owns the default
// GMainContext). Used to deliver async results back to the UI.
void post_to_main(std::function<void()> fn) {
  auto* f = new std::function<void()>(std::move(fn));
  g_main_context_invoke_full(
      g_main_context_get_default(), G_PRIORITY_DEFAULT,
      [](gpointer data) -> gboolean {
        auto* f = static_cast<std::function<void()>*>(data);
        (*f)();
        return G_SOURCE_REMOVE;
      },
      f,
      [](gpointer data) { delete static_cast<std::function<void()>*>(data); });
}

// Split a To/Cc/Bcc string (comma- or newline-separated) into bare envelope
// addresses (mailbox@host), pulling the address out of any "Name <addr>" form.
std::vector<std::string> extract_addresses(const std::string& s) {
  std::vector<std::string> out;
  auto process = [&](std::string token) {
    token = util::trim(token);
    if (token.empty()) return;
    size_t lt = token.find('<');
    size_t gt = token.find('>');
    if (lt != std::string::npos && gt != std::string::npos && gt > lt)
      token = util::trim(token.substr(lt + 1, gt - (lt + 1)));
    if (token.find('@') != std::string::npos) out.push_back(token);
  };
  std::string token;
  for (char c : s) {
    if (c == ',' || c == '\n') { process(token); token.clear(); }
    else token.push_back(c);
  }
  process(token);
  return out;
}

}  // namespace

struct MailService::Impl {
  // --- worker thread + task queue ---
  std::mutex mtx;
  std::condition_variable cv;
  bool running = false;
  std::deque<std::function<void()>> queue;
  std::thread worker;

  // --- accounts (guarded by mtx) ---
  std::vector<Account> accounts;

  void enqueue(std::function<void()> task) {
    {
      std::lock_guard<std::mutex> lock(mtx);
      queue.push_back(std::move(task));
    }
    cv.notify_one();
  }

  void loop() {
    for (;;) {
      std::function<void()> task;
      {
        std::unique_lock<std::mutex> lock(mtx);
        cv.wait(lock, [this] { return !running || !queue.empty(); });
        if (!running && queue.empty()) return;
        task = std::move(queue.front());
        queue.pop_front();
      }
      try {
        task();
      } catch (const std::exception& e) {
        ARIA_ERR("worker task threw: %s", e.what());
      } catch (...) {
        ARIA_ERR("worker task threw unknown exception");
      }
    }
  }
};

MailService::MailService() : pimpl_(std::make_unique<Impl>()) {}
MailService::~MailService() { stop(); }

void MailService::start() {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    pimpl_->accounts = load_accounts();
    if (pimpl_->running) return;
    pimpl_->running = true;
  }
  pimpl_->worker = std::thread([this] { pimpl_->loop(); });
}

void MailService::stop() {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    if (!pimpl_->running) return;
    pimpl_->running = false;
  }
  pimpl_->cv.notify_all();
  if (pimpl_->worker.joinable()) pimpl_->worker.join();
}

// --- account management (synchronous) --------------------------------------

std::vector<Account> MailService::accounts() const {
  std::lock_guard<std::mutex> lock(pimpl_->mtx);
  return pimpl_->accounts;
}

void MailService::add_account(const Account& a, const std::string& password) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    pimpl_->accounts.push_back(a);
    save_accounts(pimpl_->accounts);
  }
  creds_.store(a.id, password);
}

bool MailService::update_account(const Account& a, const std::string& password) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    for (auto& acc : pimpl_->accounts) {
      if (acc.id == a.id) {
        acc = a;
        save_accounts(pimpl_->accounts);
        if (!password.empty()) creds_.store(a.id, password);
        return true;
      }
    }
  }
  return false;
}

bool MailService::remove_account(const std::string& id) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    auto it = std::remove_if(pimpl_->accounts.begin(), pimpl_->accounts.end(),
                            [&](const Account& a) { return a.id == id; });
    if (it == pimpl_->accounts.end()) return false;
    pimpl_->accounts.erase(it, pimpl_->accounts.end());
    save_accounts(pimpl_->accounts);
  }
  creds_.clear(id);
  return true;
}

// --- async operations (worker thread -> main thread) ------------------------

void MailService::test_connection(const ServerConfig& imap,
                                  const ServerConfig& smtp,
                                  const std::string& password,
                                  std::function<void(const std::string&)> on_result) {
  ServerConfig icfg = imap, scfg = smtp;
  std::string pw = password;
  pimpl_->enqueue([icfg, scfg, pw, on_result]() {
    std::string err;
    ImapClient ic;
    std::string ie = ic.connect(icfg, pw);
    if (!ie.empty()) {
      err = "IMAP: " + ie;
    } else {
      ic.disconnect();
      SmtpClient sc;
      std::string se = sc.connect(scfg, pw);
      if (!se.empty()) err = "SMTP: " + se;
      sc.disconnect();
    }
    post_to_main([on_result, err]() { on_result(err); });
  });
}

void MailService::refresh(
    std::function<void(const std::vector<RefreshResult>&)> on_done) {
  // Snapshot the account list so a concurrent edit doesn't corrupt the run.
  std::vector<Account> accounts;
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    accounts = pimpl_->accounts;
  }
  pimpl_->enqueue([accounts, on_done]() {
    std::vector<RefreshResult> results;
    for (const auto& a : accounts) {
      RefreshResult rr;
      rr.account_id = a.id;
      // CredentialStore is a stateless wrapper over the keyring, so a temporary
      // here is equivalent to using the service's own creds_ member.
      auto pw = CredentialStore{}.load(a.id);
      if (!pw) {
        rr.ok = false;
        rr.error = "No stored password for this account";
        results.push_back(std::move(rr));
        continue;
      }
      ImapClient ic;
      std::string err = ic.connect(a.imap, *pw);
      if (!err.empty()) {
        rr.ok = false;
        rr.error = err;
        results.push_back(std::move(rr));
        continue;
      }
      rr.folders = ic.list_folders();
      rr.ok = true;
      ic.disconnect();
      results.push_back(std::move(rr));
    }
    post_to_main([on_done, results]() { on_done(results); });
  });
}

void MailService::open_folder(
    const std::string& account_id, const std::string& mailbox,
    std::function<void(const std::vector<MessageSummary>&, const std::string&)> on_done) {
  std::vector<Account> accounts;
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    accounts = pimpl_->accounts;
  }
  pimpl_->enqueue([accounts, account_id, mailbox, on_done]() {
    const Account* a = nullptr;
    for (const auto& acc : accounts)
      if (acc.id == account_id) { a = &acc; break; }
    if (!a) {
      post_to_main([on_done]() { on_done({}, "Account not found"); });
      return;
    }
    auto pw = CredentialStore{}.load(a->id);
    if (!pw) {
      post_to_main([on_done]() { on_done({}, "No stored password"); });
      return;
    }
    ImapClient ic;
    std::string err = ic.connect(a->imap, *pw);
    if (err.empty()) {
      if (ic.select(mailbox) < 0)
        err = "Could not open folder";
    }
    std::vector<MessageSummary> msgs;
    if (err.empty()) msgs = ic.fetch_summaries();
    ic.disconnect();
    std::string e = std::move(err);
    post_to_main([on_done, msgs, e]() { on_done(msgs, e); });
  });
}

void MailService::fetch_message(
    const std::string& account_id, const std::string& mailbox, uint32_t uid,
    std::function<void(std::shared_ptr<FullMessage>, const std::string&)> on_done) {
  std::vector<Account> accounts;
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    accounts = pimpl_->accounts;
  }
  pimpl_->enqueue([accounts, account_id, mailbox, uid, on_done]() {
    const Account* a = nullptr;
    for (const auto& acc : accounts)
      if (acc.id == account_id) { a = &acc; break; }
    if (!a) {
      post_to_main([on_done]() { on_done(nullptr, "Account not found"); });
      return;
    }
    auto pw = CredentialStore{}.load(a->id);
    if (!pw) {
      post_to_main([on_done]() { on_done(nullptr, "No stored password"); });
      return;
    }
    ImapClient ic;
    std::string err = ic.connect(a->imap, *pw);
    if (err.empty()) {
      if (ic.select(mailbox) < 0) err = "Could not open folder";
    }
    std::shared_ptr<FullMessage> msg;
    if (err.empty()) {
      auto full = ic.fetch_full(uid);
      if (full) msg = std::make_shared<FullMessage>(std::move(*full));
      else err = "Could not fetch message";
    }
    ic.disconnect();
    std::string e = std::move(err);
    post_to_main([on_done, msg, e]() { on_done(msg, e); });
  });
}

void MailService::set_seen(const std::string& account_id,
                           const std::string& mailbox, uint32_t uid, bool seen) {
  std::vector<Account> accounts;
  {
    std::lock_guard<std::mutex> lock(pimpl_->mtx);
    accounts = pimpl_->accounts;
  }
  // Fire-and-forget: no callback.
  pimpl_->enqueue([accounts, account_id, mailbox, uid, seen]() {
    const Account* a = nullptr;
    for (const auto& acc : accounts)
      if (acc.id == account_id) { a = &acc; break; }
    if (!a) return;
    auto pw = CredentialStore{}.load(a->id);
    if (!pw) return;
    ImapClient ic;
    if (ic.connect(a->imap, *pw).empty() && ic.select(mailbox) >= 0)
      ic.set_seen(uid, seen);
    ic.disconnect();
  });
}

void MailService::send(const Account& account, const ComposeRequest& req,
                       std::function<void(const std::string&)> on_result) {
  Account a = account;
  ComposeRequest r = req;
  pimpl_->enqueue([a, r, on_result]() {
    auto pw = CredentialStore{}.load(a.id);
    if (!pw) {
      post_to_main([on_result]() { on_result("No stored password"); });
      return;
    }
    std::string raw = compose_message(a, r);

    std::vector<std::string> recipients;
    for (auto& addr : extract_addresses(r.to)) recipients.push_back(addr);
    for (auto& addr : extract_addresses(r.cc)) recipients.push_back(addr);
    for (auto& addr : extract_addresses(r.bcc)) recipients.push_back(addr);

    SmtpClient sc;
    std::string err = sc.connect(a.smtp, *pw);
    if (err.empty()) {
      err = sc.send(a.email, recipients, raw);
      sc.disconnect();
    }
    // File a copy into the account's Sent folder (best-effort: a failure here
    // does not fail the send, which already succeeded over SMTP).
    if (err.empty() && !a.sent_folder.empty()) {
      ImapClient ic;
      if (ic.connect(a.imap, *pw).empty()) {
        if (!ic.append(a.sent_folder, raw))
          ARIA_WARN("could not append to Sent folder %s", a.sent_folder.c_str());
        ic.disconnect();
      } else {
        ARIA_WARN("could not connect to IMAP to file Sent mail");
      }
    }
    std::string e = std::move(err);
    post_to_main([on_result, e]() { on_result(e); });
  });
}

}  // namespace aria