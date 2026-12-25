#pragma once

#include "src/python/py_compat.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <v8.h>

#include "src/core/event_loop.h"
#include "src/core/runtime.h"
#include "src/env/environment.h"

class Context {
 public:
  Context(Runtime* runtime, const std::string& url);
  ~Context();

  PyObject* Eval(const std::string& source, const std::string& name,
                 bool to_py, std::string* err);

  EventLoop* loop() const { return loop_.get(); }
  void Advance(double ms);
  void Sleep(double ms);
  void Tick(double ms);
  void Drain();
  void DrainMicrotasks();
  bool Navigate(const std::string& url,
                const std::vector<std::pair<std::string, std::string>>& headers,
                int* status, std::string* final_url, std::string* err);
  bool Expose(PyObject* obj, const std::string& name, std::string* err);

  const std::string& url() const { return env_->url; }

 private:
  Runtime* runtime_ = nullptr;
  v8::Global<v8::Context> context_;
  std::unique_ptr<ContextEnv> env_;
  std::shared_ptr<EventLoop> loop_;
};
