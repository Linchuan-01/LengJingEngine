#include "src/net/net_service.h"

#include <algorithm>
#include <cctype>
#include <memory>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/synchronization/waitable_event.h"
#include "base/task/single_thread_task_runner.h"
#include "base/threading/thread.h"
#include "net/base/elements_upload_data_stream.h"
#include "net/base/io_buffer.h"
#include "net/base/load_flags.h"
#include "net/base/net_errors.h"
#include "net/base/upload_bytes_element_reader.h"
#include "net/http/http_network_session.h"
#include "net/proxy_resolution/proxy_config_service_fixed.h"
#include "net/proxy_resolution/proxy_config_with_annotation.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/url_request.h"
#include "net/url_request/url_request_context.h"
#include "net/url_request/url_request_context_builder.h"
#include "url/gurl.h"

namespace {

std::string Lower(std::string value) {
  for (char& c : value) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return value;
}

}  // namespace

class NetService::Delegate : public net::URLRequest::Delegate {
 public:
  Delegate(NetResponse* out, base::OnceClosure quit)
      : out_(out), quit_(std::move(quit)) {}

  void OnResponseStarted(net::URLRequest* request, int net_error) override {
    if (net_error != net::OK) {
      out_->error = net::ErrorToString(net_error);
      Finish();
      return;
    }
    out_->status = request->GetResponseCode();
    net::HttpResponseHeaders* headers = request->response_headers();
    if (headers) {
      out_->status_text = headers->GetStatusText();
      size_t iter = 0;
      std::string name;
      std::string value;
      while (headers->EnumerateHeaderLines(&iter, &name, &value)) {
        out_->header_lines.emplace_back(name, value);
        const std::string key = Lower(name);
        auto it = out_->headers.find(key);
        if (it == out_->headers.end()) {
          out_->headers.emplace(key, value);
        } else if (key != "set-cookie") {
          it->second += ", " + value;
        }
      }
    }
    ReadMore(request);
  }

  void OnReadCompleted(net::URLRequest* request, int bytes_read) override {
    if (bytes_read <= 0) {
      if (bytes_read < 0) out_->error = net::ErrorToString(bytes_read);
      Finish();
      return;
    }
    out_->body.append(buffer_->data(), static_cast<size_t>(bytes_read));
    ReadMore(request);
  }

 private:
  void ReadMore(net::URLRequest* request) {
    if (!buffer_) {
      buffer_ = base::MakeRefCounted<net::IOBufferWithSize>(64 * 1024);
    }
    while (true) {
      const int bytes_read = request->Read(buffer_.get(), buffer_->size());
      if (bytes_read == net::ERR_IO_PENDING) return;
      if (bytes_read < 0) {
        out_->error = net::ErrorToString(bytes_read);
        Finish();
        return;
      }
      if (bytes_read == 0) {
        Finish();
        return;
      }
      out_->body.append(buffer_->data(), static_cast<size_t>(bytes_read));
    }
  }

  void Finish() {
    if (!quit_) return;
    std::move(quit_).Run();
  }

  NetResponse* out_ = nullptr;
  scoped_refptr<net::IOBuffer> buffer_;
  base::OnceClosure quit_;
};

NetService::NetService(std::string proxy) : proxy_(std::move(proxy)) {
  thread_ = std::make_unique<base::Thread>("lengjing_engine-net");
  if (!thread_->Start()) {
    thread_.reset();
    return;
  }
  base::WaitableEvent done(base::WaitableEvent::ResetPolicy::MANUAL,
                           base::WaitableEvent::InitialState::NOT_SIGNALED);
  thread_->task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(&NetService::Init, base::Unretained(this), &done));
  done.Wait();
}

NetService::~NetService() {
  if (!thread_) return;
  thread_->task_runner()->PostTask(
      FROM_HERE, base::BindOnce(&NetService::DoCancelAll, base::Unretained(this)));
  {
    std::unique_lock<std::mutex> lock(tasks_mutex_);
    tasks_cv_.wait(lock, [this]() { return tasks_inflight_ == 0; });
  }
  base::WaitableEvent done(base::WaitableEvent::ResetPolicy::MANUAL,
                           base::WaitableEvent::InitialState::NOT_SIGNALED);
  thread_->task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(&NetService::Teardown, base::Unretained(this), &done));
  done.Wait();
  thread_->Stop();
  thread_.reset();
}

void NetService::Init(base::WaitableEvent* done) {
  net::URLRequestContextBuilder builder;
  builder.DisableHttpCache();
  net::HttpNetworkSessionParams session_params;
  session_params.enable_http2 = false;
  session_params.enable_quic = false;
  builder.set_http_network_session_params(session_params);
  if (proxy_.empty()) {
    builder.set_proxy_config_service(
        std::make_unique<net::ProxyConfigServiceFixed>(
            net::ProxyConfigWithAnnotation::CreateDirect()));
  } else {
    net::ProxyConfig config;
    config.proxy_rules().ParseFromString(proxy_);
    builder.set_proxy_config_service(
        std::make_unique<net::ProxyConfigServiceFixed>(
            net::ProxyConfigWithAnnotation(config,
                                           MISSING_TRAFFIC_ANNOTATION)));
  }
  context_ = builder.Build();
  ready_.store(context_ != nullptr, std::memory_order_release);
  done->Signal();
}

void NetService::Teardown(base::WaitableEvent* done) {
  ready_.store(false, std::memory_order_release);
  context_.reset();
  done->Signal();
}

NetResponse NetService::Fetch(const NetRequest& request,
                              const std::string& user_agent,
                              const std::string& accept_language) {
  NetResponse result;
  if (!ready_.load(std::memory_order_acquire) || !thread_) {
    result.error = "network service is not available";
    return result;
  }
  base::WaitableEvent done(base::WaitableEvent::ResetPolicy::MANUAL,
                           base::WaitableEvent::InitialState::NOT_SIGNALED);
  thread_->task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(&NetService::DoFetch, base::Unretained(this), 0, request,
                     user_agent, accept_language, &result, &done));
  done.Wait();
  return result;
}

uint64_t NetService::FetchAsync(const NetRequest& request,
                                const std::string& user_agent,
                                const std::string& accept_language,
                                std::function<void(NetResponse)> callback) {
  if (!ready_.load(std::memory_order_acquire) || !thread_) {
    NetResponse error;
    error.error = "network service is not available";
    if (callback) callback(std::move(error));
    return 0;
  }
  const uint64_t id = next_id_.fetch_add(1, std::memory_order_relaxed);
  auto out = std::make_shared<NetResponse>();
  auto cb = std::make_shared<std::function<void(NetResponse)>>(
      std::move(callback));
  {
    std::lock_guard<std::mutex> lock(tasks_mutex_);
    ++tasks_inflight_;
  }
  thread_->task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](NetService* self, uint64_t request_id, NetRequest req,
             std::string ua, std::string lang,
             std::shared_ptr<NetResponse> result,
             std::shared_ptr<std::function<void(NetResponse)>> done_cb) {
            NetService::DoFetch(self, request_id, std::move(req),
                                std::move(ua), std::move(lang), result.get(),
                                nullptr);
            if (done_cb && *done_cb) (*done_cb)(std::move(*result));
            self->TaskFinished();
          },
          base::Unretained(this), id, request, user_agent, accept_language,
          out, cb));
  return id;
}

void NetService::Cancel(uint64_t id) {
  if (!thread_ || id == 0) return;
  thread_->task_runner()->PostTask(
      FROM_HERE, base::BindOnce(&NetService::DoCancel, base::Unretained(this),
                                id));
}

void NetService::DoCancel(uint64_t id) {
  auto it = active_.find(id);
  if (it != active_.end()) it->second->Cancel();
}

void NetService::DoCancelAll() {
  for (auto& entry : active_) entry.second->Cancel();
}

void NetService::TaskFinished() {
  std::lock_guard<std::mutex> lock(tasks_mutex_);
  --tasks_inflight_;
  if (tasks_inflight_ == 0) tasks_cv_.notify_all();
}

void NetService::DoFetch(NetService* self, uint64_t id, NetRequest request,
                         std::string user_agent, std::string accept_language,
                         NetResponse* out, base::WaitableEvent* done) {
  if (!self->context_) {
    out->error = "network context is not initialized";
    if (done) done->Signal();
    return;
  }
  const GURL url(request.url);
  if (!url.is_valid()) {
    out->error = "invalid URL";
    if (done) done->Signal();
    return;
  }

  base::RunLoop run_loop(base::RunLoop::Type::kNestableTasksAllowed);
  Delegate delegate(out, run_loop.QuitClosure());
  std::unique_ptr<net::URLRequest> url_request =
      self->context_->CreateRequest(url, net::DEFAULT_PRIORITY, &delegate,
                                    MISSING_TRAFFIC_ANNOTATION,
                                    net::handles::kInvalidNetworkHandle);
  if (!url_request) {
    out->error = "failed to create URLRequest";
    if (done) done->Signal();
    return;
  }

  if (!request.method.empty()) url_request->set_method(request.method);
  for (const auto& header : request.headers) {
    url_request->SetExtraRequestHeaderByName(header.first, header.second,
                                             true);
  }
  if (!user_agent.empty()) {
    url_request->SetExtraRequestHeaderByName("User-Agent", user_agent, true);
  }
  if (!accept_language.empty()) {
    url_request->SetExtraRequestHeaderByName("Accept-Language",
                                             accept_language, true);
  }
  if (!request.body.empty() || request.method == "POST" ||
      request.method == "PUT" || request.method == "PATCH") {
    auto reader = std::make_unique<net::UploadBytesElementReader>(
        base::as_byte_span(request.body));
    url_request->set_upload(
        net::ElementsUploadDataStream::CreateWithReader(std::move(reader)));
  }
  // The JS cookie jar remains the source of truth in M4. Disable //net's
  // cookie mutation so Set-Cookie is applied by ContextEnv after the response.
  url_request->set_disallow_credentials();
  url_request->SetLoadFlags(url_request->load_flags() |
                            net::LOAD_DO_NOT_SAVE_COOKIES);
  if (id != 0) self->active_[id] = url_request.get();
  url_request->Start();
  run_loop.Run();
  if (id != 0) self->active_.erase(id);
  out->url = url_request->url().spec();
  if (done) done->Signal();
}








