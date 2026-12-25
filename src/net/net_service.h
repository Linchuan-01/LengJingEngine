#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace base {
class Thread;
class WaitableEvent;
}  // namespace base

namespace net {
class URLRequest;
class URLRequestContext;
}  // namespace net

struct NetRequest {
  std::string method = "GET";
  std::string url;
  std::string body;
  std::map<std::string, std::string> headers;
};

struct NetResponse {
  int status = 0;
  std::string status_text;
  std::string body;
  std::string error;
  std::string url;
  std::map<std::string, std::string> headers;
  std::vector<std::pair<std::string, std::string>> header_lines;
  bool ok() const { return error.empty() && status > 0; }
};

// Real Chromium network stack backed by //net. Requests are executed on a
// dedicated base::Thread. Fetch() blocks for Python/navigation call sites;
// FetchAsync() delivers the response on the network thread so the caller can
// marshal it back to the JS event loop.
class NetService {
 public:
  explicit NetService(std::string proxy = std::string());
  ~NetService();

  NetService(const NetService&) = delete;
  NetService& operator=(const NetService&) = delete;

  bool ready() const { return ready_.load(std::memory_order_acquire); }

  NetResponse Fetch(const NetRequest& request, const std::string& user_agent,
                    const std::string& accept_language);
  uint64_t FetchAsync(const NetRequest& request, const std::string& user_agent,
                      const std::string& accept_language,
                      std::function<void(NetResponse)> callback);
  void Cancel(uint64_t id);

 private:
  class Delegate;
  void Init(base::WaitableEvent* done);
  void Teardown(base::WaitableEvent* done);
  static void DoFetch(NetService* self, uint64_t id, NetRequest request,
                      std::string user_agent, std::string accept_language,
                      NetResponse* out, base::WaitableEvent* done);
  void DoCancel(uint64_t id);
  void DoCancelAll();
  void TaskFinished();

  std::unique_ptr<base::Thread> thread_;
  std::unique_ptr<net::URLRequestContext> context_;
  std::string proxy_;
  std::atomic<bool> ready_{false};
  std::atomic<uint64_t> next_id_{1};
  std::map<uint64_t, net::URLRequest*> active_;
  std::mutex tasks_mutex_;
  std::condition_variable tasks_cv_;
  int tasks_inflight_ = 0;
};
