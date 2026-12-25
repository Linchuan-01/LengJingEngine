#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <v8.h>

#include "src/core/profile.h"

class EventLoop;
class DomRuntime;
class NetService;
struct MessagePortState;
struct XhrState;

struct CookieEntry {
  std::string value;
  std::string path = "/";
  std::string domain;
  double expires = -1;
  bool secure = false;
  bool http_only = false;
};

struct ContextEnv {
  Profile profile;
  std::string document_html;
  std::string last_script_error;
  std::string url;
  std::string navigation_url;
  bool navigation_requested = false;
  std::string tool_namespace;
  std::map<std::string, std::string> local_storage;
  std::map<std::string, std::string> session_storage;
  std::map<std::string, CookieEntry> cookies;
  std::vector<std::string> cookie_order;
  EventLoop* loop = nullptr;
  std::shared_ptr<EventLoop> loop_ref;
  DomRuntime* dom = nullptr;
  NetService* net = nullptr;
  bool real_network = false;
  std::vector<PyObject*> exposed;
  std::vector<std::unique_ptr<v8::Global<v8::Function>>> wrapped;
  std::vector<std::unique_ptr<MessagePortState>> ports;
  std::vector<std::unique_ptr<XhrState>> xhr_states;
  // window.on<event> handler values (window event handler attributes).
  std::map<std::string, v8::Global<v8::Value>> event_handlers;
  // Logical-mode wall clock: Date.now()/new Date() advance 1ms per read (iv8
  // logical semantics), otherwise fast pages look like automation to timing
  // probes (e.g. Ruishu checks elapsed < 3ms).
  double date_base_ms = 0;
  int64_t date_ticks = 0;
  std::unique_ptr<v8::Global<v8::Function>> real_date;
  double NextDateMillis();

  void SetUrl(const std::string& url);
  bool IsSecureContext() const;
  void SetCookie(const std::string& header, const std::string& page_url);
  std::string CookieHeader(const std::string& page_url) const;
  std::string DocumentCookie() const;

  ContextEnv(const Profile& base, const std::string& url);
  ContextEnv(const ContextEnv&) = delete;
  ContextEnv& operator=(const ContextEnv&) = delete;
  ContextEnv(ContextEnv&&) = delete;
  ContextEnv& operator=(ContextEnv&&) = delete;
  ~ContextEnv();
};

ContextEnv* GetEnv(v8::Isolate* iso);

v8::Local<v8::Object> GetToolData(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                                 const std::string& tool_namespace);

void InstallEnvironment(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                        const std::string& tool_namespace, ContextEnv* env);

void InstallGlobalNamedPropertyHandler(
    v8::Isolate* iso, v8::Local<v8::ObjectTemplate> global_template);

