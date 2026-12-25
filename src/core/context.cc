#include "src/core/context.h"

#include <string>
#include <utility>
#include <vector>

#include "src/core/convert.h"
#include "src/dom/dom.h"
#include "src/net/net_service.h"

namespace {

v8::Local<v8::String> V8Str(v8::Isolate* iso, const std::string& s) {
  return v8::String::NewFromUtf8(iso, s.data(), v8::NewStringType::kNormal,
                                 static_cast<int>(s.size()))
      .ToLocalChecked();
}

std::string ExceptionText(v8::Isolate* iso, v8::TryCatch& try_catch) {
  std::string msg = "JavaScript error";
  if (try_catch.HasCaught()) {
    v8::Local<v8::Value> exc = try_catch.Exception();
    v8::String::Utf8Value text(iso, exc);
    if (*text) msg = *text;
  }
  v8::Local<v8::Message> message = try_catch.Message();
  if (!message.IsEmpty()) {
    v8::String::Utf8Value line(iso, message->Get());
    if (*line) {
      msg += " (";
      msg += *line;
      msg += ")";
    }
  }
  return msg;
}

void ExposedCallback(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  auto* callable = static_cast<PyObject*>(info.Data()
                                              .As<v8::External>()
                                              ->Value(
                                                  v8::kExternalPointerTypeTagDefault));

  PyGILState_STATE gil = PyGILState_Ensure();
  PyObject* args = PyTuple_New(info.Length());
  bool arg_error = (args == nullptr);
  for (int i = 0; i < info.Length() && !arg_error; ++i) {
    PyObject* item = V8ToPy(iso, info[i]);
    if (!item) {
      arg_error = true;
      break;
    }
    if (PyTuple_SetItem(args, i, item) != 0) {
      arg_error = true;
      break;
    }
  }

  PyObject* result = nullptr;
  if (!arg_error) result = PyObject_CallObject(callable, args);
  Py_XDECREF(args);

  if (!result) {
    PyObject* type = nullptr;
    PyObject* value = nullptr;
    PyObject* traceback = nullptr;
    PyErr_Fetch(&type, &value, &traceback);
    PyErr_NormalizeException(&type, &value, &traceback);
    std::string message = "Python exception";
    if (value) {
      PyObject* text = PyObject_Str(value);
      if (text) {
        const char* utf8 = PyUnicode_AsUTF8(text);
        if (utf8) message = utf8;
        Py_DECREF(text);
      }
    }
    Py_XDECREF(type);
    Py_XDECREF(value);
    Py_XDECREF(traceback);
    PyGILState_Release(gil);
    iso->ThrowException(v8::Exception::Error(V8Str(iso, message)));
    return;
  }

  std::string error;
  v8::Local<v8::Value> v8_result;
  const bool ok = PyToV8(iso, ctx, result, &v8_result, &error);
  Py_DECREF(result);
  PyGILState_Release(gil);

  if (!ok) {
    iso->ThrowException(v8::Exception::Error(V8Str(iso, error)));
    return;
  }
  info.GetReturnValue().Set(v8_result);
}

}  // namespace

Context::Context(Runtime* runtime, const std::string& url)
    : runtime_(runtime) {
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);

  v8::Local<v8::ObjectTemplate> global_template = v8::ObjectTemplate::New(iso);
  InstallGlobalNamedPropertyHandler(iso, global_template);
  v8::Local<v8::Context> context =
      v8::Context::New(iso, nullptr, global_template);
  context_.Reset(iso, context);

  v8::Context::Scope context_scope(context);
  env_ = std::make_unique<ContextEnv>(*runtime_->profile(), url);
  env_->tool_namespace = runtime_->tool_namespace();
  env_->net = runtime_->net_service();
  env_->real_network = runtime_->real_network();
  loop_ = std::make_shared<EventLoop>(iso, runtime_->logical_time());
  env_->loop = loop_.get();
  env_->loop_ref = loop_;
  InstallEnvironment(iso, context, runtime_->tool_namespace(), env_.get());
}

Context::~Context() {
  v8::Isolate* iso = runtime_ ? runtime_->isolate() : nullptr;
  if (iso) {
    v8::Locker locker(iso);
    v8::Isolate::Scope isolate_scope(iso);
    if (loop_) loop_->Shutdown();
    loop_.reset();
    if (!context_.IsEmpty()) context_.Reset();
    env_.reset();
    return;
  }
  loop_.reset();
  if (!context_.IsEmpty()) context_.Reset();
  env_.reset();
}

PyObject* Context::Eval(const std::string& source, const std::string& name,
                        bool /*to_py*/, std::string* err) {
  if (!runtime_ || runtime_->closed()) {
    if (err) *err = "runtime is closed";
    return nullptr;
  }
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);

  v8::Local<v8::Context> context = context_.Get(iso);
  v8::Context::Scope context_scope(context);
  v8::TryCatch try_catch(iso);

  v8::Local<v8::String> source_string;
  if (!v8::String::NewFromUtf8(iso, source.data(), v8::NewStringType::kNormal,
                               static_cast<int>(source.size()))
           .ToLocal(&source_string)) {
    if (err) *err = "failed to allocate JavaScript source";
    return nullptr;
  }

  const std::string resource = name.empty() ? "<anonymous>" : name;
  v8::Local<v8::Value> resource_name;
  if (!v8::String::NewFromUtf8(iso, resource.data(),
                               v8::NewStringType::kNormal,
                               static_cast<int>(resource.size()))
           .ToLocal(&resource_name)) {
    if (err) *err = "failed to create script origin";
    return nullptr;
  }

  v8::ScriptOrigin origin(resource_name);
  v8::Local<v8::Script> script;
  if (!v8::Script::Compile(context, source_string, &origin).ToLocal(&script)) {
    if (err) *err = ExceptionText(iso, try_catch);
    return nullptr;
  }

  v8::Local<v8::Value> result;
  PyThreadState* py_state = PyEval_SaveThread();
  const bool ran = script->Run(context).ToLocal(&result);
  PyEval_RestoreThread(py_state);

  if (!ran) {
    if (err) *err = ExceptionText(iso, try_catch);
    return nullptr;
  }

  return V8ToPy(iso, result);
}

namespace {

bool PrepareLoop(Runtime* runtime, v8::Global<v8::Context>& context) {
  return runtime && !runtime->closed() && !context.IsEmpty();
}

}  // namespace

void Context::Advance(double ms) {
  if (!PrepareLoop(runtime_, context_)) return;
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);
  v8::Local<v8::Context> context = context_.Get(iso);
  v8::Context::Scope context_scope(context);
  PyThreadState* py_state = PyEval_SaveThread();
  loop_->Advance(ms);
  PyEval_RestoreThread(py_state);
}

void Context::Sleep(double ms) {
  if (!PrepareLoop(runtime_, context_)) return;
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);
  v8::Local<v8::Context> context = context_.Get(iso);
  v8::Context::Scope context_scope(context);
  PyThreadState* py_state = PyEval_SaveThread();
  loop_->Sleep(ms);
  PyEval_RestoreThread(py_state);
}

void Context::Tick(double ms) {
  if (!PrepareLoop(runtime_, context_)) return;
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);
  v8::Local<v8::Context> context = context_.Get(iso);
  v8::Context::Scope context_scope(context);
  PyThreadState* py_state = PyEval_SaveThread();
  loop_->Tick(ms);
  PyEval_RestoreThread(py_state);
}

void Context::Drain() {
  if (!PrepareLoop(runtime_, context_)) return;
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);
  v8::Local<v8::Context> context = context_.Get(iso);
  v8::Context::Scope context_scope(context);
  PyThreadState* py_state = PyEval_SaveThread();
  loop_->Drain();
  PyEval_RestoreThread(py_state);
}

void Context::DrainMicrotasks() {
  if (!PrepareLoop(runtime_, context_)) return;
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);
  v8::Local<v8::Context> context = context_.Get(iso);
  v8::Context::Scope context_scope(context);
  loop_->DrainMicrotasks();
}

bool Context::Navigate(
    const std::string& url,
    const std::vector<std::pair<std::string, std::string>>& headers,
    int* status, std::string* final_url, std::string* err) {
  if (!runtime_ || runtime_->closed() || !env_ || !env_->net || !env_->dom) {
    if (err) *err = "real_network is not enabled for this runtime";
    return false;
  }
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);
  v8::Local<v8::Context> context = context_.Get(iso);
  v8::Context::Scope context_scope(context);

  const std::string target = env_->dom->ResolveUrl(env_->url, url);
  NetRequest request;
  request.method = "GET";
  request.url = target;
  for (const auto& header : headers) {
    request.headers[header.first] = header.second;
  }
  if (request.headers.find("Cookie") == request.headers.end()) {
    const std::string cookie = env_->CookieHeader(target);
    if (!cookie.empty()) request.headers["Cookie"] = cookie;
  }
  PyThreadState* fetch_state = PyEval_SaveThread();
  NetResponse response =
      env_->net->Fetch(request, env_->profile.String("navigator.userAgent"),
                       env_->profile.String("navigator.language"));
  PyEval_RestoreThread(fetch_state);
  if (!response.error.empty()) {
    if (err) *err = response.error;
    return false;
  }
  const std::string resolved = response.url.empty() ? target : response.url;
  env_->SetUrl(resolved);
  if (status) *status = response.status;
  if (final_url) *final_url = resolved;

  PyThreadState* py_state = PyEval_SaveThread();
  const bool loaded = env_->dom->Load(context, resolved, response.body, {},
                                      response.header_lines);
  PyEval_RestoreThread(py_state);
  if (!loaded && err) *err = "failed to load document";
  return loaded;
}

bool Context::Expose(PyObject* obj, const std::string& name,
                     std::string* err) {
  if (!obj || !env_ || !PrepareLoop(runtime_, context_)) {
    if (err) *err = "invalid context";
    return false;
  }
  v8::Isolate* iso = runtime_->isolate();
  v8::Locker locker(iso);
  v8::Isolate::Scope isolate_scope(iso);
  v8::HandleScope handle_scope(iso);
  v8::Local<v8::Context> context = context_.Get(iso);
  v8::Context::Scope context_scope(context);

  v8::Local<v8::Object> data = GetToolData(iso, context, env_->tool_namespace);
  v8::Local<v8::Value> value;
  if (PyCallable_Check(obj)) {
    Py_INCREF(obj);
    env_->exposed.push_back(obj);
    v8::Local<v8::External> external =
        v8::External::New(iso, obj, v8::kExternalPointerTypeTagDefault);
    value = v8::Function::New(context, ExposedCallback, external, 0)
                .ToLocalChecked();
  } else if (!PyToV8(iso, context, obj, &value, err)) {
    return false;
  }

  data->Set(context, V8Str(iso, name), value).Check();
  return true;
}
