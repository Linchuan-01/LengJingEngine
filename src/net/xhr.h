#pragma once

#include <cstdint>
#include <map>
#include <string>

#include <v8.h>

struct ContextEnv;
class DomRuntime;

struct XhrState {
  std::string method;
  std::string url;
  std::string body;
  std::map<std::string, std::string> headers;
  bool async = true;
  int ready_state = 0;
  int status = 0;
  uint64_t net_id = 0;
  uint64_t pending_id = 0;
  std::string status_text;
  std::string response_text;
  std::string response_type;
  std::map<std::string, std::string> response_headers;
  bool with_credentials = false;
  int timeout = 0;
  std::map<std::string, v8::Global<v8::Value>> handlers;
};

void InstallXhr(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                v8::Local<v8::Object> global, ContextEnv* env,
                DomRuntime* dom);
