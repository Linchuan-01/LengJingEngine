#pragma once

#include <memory>
#include <string>

#include <v8.h>

#include "src/core/profile.h"

class Context;
class NetService;

// One Runtime owns one V8 isolate and a browser fingerprint profile.
class Runtime {
 public:
  static void GlobalInit(const std::string& data_dir);

  Runtime(std::shared_ptr<Profile> profile, std::string tool_namespace,
          bool logical_time, bool real_network = false,
          std::string proxy = std::string());
  ~Runtime();

  Context* NewContext(const std::string& url);
  void Close() { closed_ = true; }
  bool closed() const { return closed_; }

  v8::Isolate* isolate() const { return isolate_; }
  Profile* profile() const { return profile_.get(); }
  const std::string& tool_namespace() const { return tool_namespace_; }
  bool logical_time() const { return logical_time_; }
  bool real_network() const { return real_network_; }
  NetService* net_service() const { return net_.get(); }

 private:
  std::shared_ptr<Profile> profile_;
  std::string tool_namespace_;
  v8::Isolate* isolate_ = nullptr;
  std::unique_ptr<v8::ArrayBuffer::Allocator> allocator_;
  bool closed_ = false;
  bool logical_time_ = true;
  bool real_network_ = false;
  std::string proxy_;
  std::unique_ptr<NetService> net_;
};
