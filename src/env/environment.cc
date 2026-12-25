#include "src/env/environment.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <v8.h>

#include "src/core/convert.h"
#include "src/core/event_loop.h"
#include "src/dom/dom.h"
#include "src/net/xhr.h"

struct MessagePortState {
  v8::Global<v8::Object> self;
  MessagePortState* peer = nullptr;
  bool closed = false;
  std::vector<v8::Global<v8::Function>> listeners;
};

namespace {

struct ParsedUrl {
  std::string href;
  std::string origin;
  std::string protocol;
  std::string host;
  std::string hostname;
  std::string port;
  std::string pathname;
  std::string search;
  std::string hash;
};

ParsedUrl ParseUrl(const std::string& url) {
  ParsedUrl p;
  p.href = url;
  const size_t scheme_end = url.find("://");
  if (scheme_end == std::string::npos) {
    const size_t colon = url.find(':');
    if (colon != std::string::npos) {
      p.protocol = url.substr(0, colon + 1);
      p.pathname = url.substr(colon + 1);
    }
    p.origin = "null";
    return p;
  }
  p.protocol = url.substr(0, scheme_end + 1);
  const size_t auth_start = scheme_end + 3;
  size_t path_start = url.find_first_of("/?#", auth_start);
  const std::string authority =
      url.substr(auth_start, path_start == std::string::npos
                                 ? std::string::npos
                                 : path_start - auth_start);
  std::string host_port = authority;
  const size_t at = host_port.rfind('@');
  if (at != std::string::npos) host_port = host_port.substr(at + 1);
  const size_t colon = host_port.rfind(':');
  if (colon != std::string::npos && host_port.find(']') == std::string::npos) {
    p.hostname = host_port.substr(0, colon);
    p.port = host_port.substr(colon + 1);
  } else {
    p.hostname = host_port;
  }
  p.host = p.port.empty() ? p.hostname : p.hostname + ":" + p.port;
  const std::string rest =
      path_start == std::string::npos ? "" : url.substr(path_start);
  const size_t q = rest.find('?');
  const size_t h = rest.find('#');
  const size_t path_end =
      std::min(q == std::string::npos ? rest.size() : q,
               h == std::string::npos ? rest.size() : h);
  p.pathname = rest.substr(0, path_end);
  if (p.pathname.empty()) p.pathname = "/";
  if (q != std::string::npos) {
    const size_t hend = h == std::string::npos ? rest.size() : h;
    p.search = rest.substr(q, hend - q);
  }
  if (h != std::string::npos) p.hash = rest.substr(h);
  p.origin = p.protocol + "//" + p.host;
  return p;
}

void ApplyUrl(ContextEnv* env, const std::string& url) {
  if (url.empty()) return;
  const ParsedUrl p = ParseUrl(url);
  env->url = p.href;
  env->profile.root.Set("location.href", Json::Str(p.href));
  env->profile.root.Set("location.origin", Json::Str(p.origin));
  env->profile.root.Set("location.protocol", Json::Str(p.protocol));
  env->profile.root.Set("location.host", Json::Str(p.host));
  env->profile.root.Set("location.hostname", Json::Str(p.hostname));
  env->profile.root.Set("location.port", Json::Str(p.port));
  env->profile.root.Set("location.pathname", Json::Str(p.pathname));
  env->profile.root.Set("location.search", Json::Str(p.search));
  env->profile.root.Set("location.hash", Json::Str(p.hash));
}

v8::Local<v8::String> S(v8::Isolate* iso, const char* s) {
  return v8::String::NewFromUtf8(iso, s, v8::NewStringType::kInternalized)
      .ToLocalChecked();
}

v8::Local<v8::String> V8Str(v8::Isolate* iso, const std::string& s) {
  return v8::String::NewFromUtf8(iso, s.data(), v8::NewStringType::kNormal,
                                 static_cast<int>(s.size()))
      .ToLocalChecked();
}

std::string Trim(const std::string& value) {
  size_t begin = 0;
  while (begin < value.size() &&
         std::isspace(static_cast<unsigned char>(value[begin]))) {
    ++begin;
  }
  size_t end = value.size();
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(value[end - 1]))) {
    --end;
  }
  return value.substr(begin, end - begin);
}

void Set(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
         const char* name, v8::Local<v8::Value> value) {
  obj->Set(ctx, S(v8::Isolate::GetCurrent(), name), value).Check();
}

void SetFromProfile(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                    const Profile& profile, const char* name,
                    const char* path) {
  const Json* v = profile.Get(path);
  if (v) Set(ctx, obj, name, JsonToV8(v8::Isolate::GetCurrent(), ctx, *v));
}

v8::Local<v8::Function> Native(v8::Local<v8::Context> ctx, const char* name,
                               v8::FunctionCallback callback, int length = 0) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Function> fn =
      v8::Function::New(ctx, callback, v8::Local<v8::Value>(), length)
          .ToLocalChecked();
  fn->SetName(V8Str(iso, name));
  return fn;
}

void SetMethod(v8::Local<v8::ObjectTemplate> tpl, v8::Isolate* iso,
               const char* name, v8::FunctionCallback callback,
               int length = 0) {
  v8::Local<v8::FunctionTemplate> fn =
      v8::FunctionTemplate::New(iso, callback, v8::Local<v8::Value>(),
                                v8::Local<v8::Signature>(), length);
  fn->SetClassName(S(iso, name));
  tpl->Set(S(iso, name), fn);
}

double NowMs() {
  using namespace std::chrono;
  static const auto start = steady_clock::now();
  return duration<double>(steady_clock::now() - start).count() * 1000.0;
}

// Wall-clock milliseconds since the Unix epoch.  performance.timeOrigin must
// be an epoch timestamp (navigation start), not a process-relative counter.
double EpochMs() {
  using namespace std::chrono;
  return duration<double>(system_clock::now().time_since_epoch()).count() *
         1000.0;
}

v8::Local<v8::Private> EnvKey(v8::Isolate* iso) {
  return v8::Private::ForApi(iso, S(iso, "lengjing_engine.env"));
}

v8::Local<v8::Private> SessionKey(v8::Isolate* iso) {
  return v8::Private::ForApi(iso, S(iso, "lengjing_engine.sessionStorage"));
}

void Noop(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().SetUndefined();
}

void NoopTrue(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), true));
}

void PromptNull(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Null(info.GetIsolate()));
}

void ReturnEmptyString(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      v8::String::NewFromUtf8Literal(info.GetIsolate(), ""));
}

v8::Local<v8::Object> MakeBarProp(v8::Local<v8::Context> ctx,
                                  v8::Isolate* iso) {
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  Set(ctx, obj, "visible", v8::Boolean::New(iso, true));
  return obj;
}

v8::Local<v8::Object> MakeCustomElements(v8::Local<v8::Context> ctx,
                                         v8::Isolate* iso) {
  v8::Local<v8::Object> proto = v8::Object::New(iso);
  auto def = [&](const char* name, v8::FunctionCallback cb) {
    v8::Local<v8::Function> fn = Native(ctx, name, cb);
    proto->DefineOwnProperty(ctx, S(iso, name), fn, v8::DontEnum).Check();
  };
  def("define", [](const v8::FunctionCallbackInfo<v8::Value>&) {});
  def("get",
      [](const v8::FunctionCallbackInfo<v8::Value>& info) {
        info.GetReturnValue().Set(v8::Undefined(info.GetIsolate()));
      });
  def("whenDefined",
      [](const v8::FunctionCallbackInfo<v8::Value>& info) {
        info.GetReturnValue().Set(v8::Undefined(info.GetIsolate()));
      });
  def("upgrade", [](const v8::FunctionCallbackInfo<v8::Value>&) {});
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  obj->SetPrototype(ctx, proto).Check();
  return obj;
}

v8::Local<v8::Object> MakeExternal(v8::Local<v8::Context> ctx,
                                   v8::Isolate* iso) {
  v8::Local<v8::Object> proto = v8::Object::New(iso);
  auto def = [&](const char* name, v8::FunctionCallback cb) {
    v8::Local<v8::Function> fn = Native(ctx, name, cb);
    proto->DefineOwnProperty(ctx, S(iso, name), fn, v8::DontEnum).Check();
  };
  def("AddSearchProvider",
      [](const v8::FunctionCallbackInfo<v8::Value>&) {});
  def("IsSearchProviderInstalled",
      [](const v8::FunctionCallbackInfo<v8::Value>& info) {
        info.GetReturnValue().Set(v8::Integer::New(info.GetIsolate(), 0));
      });
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  obj->SetPrototype(ctx, proto).Check();
  return obj;
}

// ---------------------------------------------------------------------------
// Getters
// ---------------------------------------------------------------------------

bool TraceProfileEnabled() {
  static const bool enabled = []() {
    const char* value = std::getenv("LENGJING_ENGINE_TRACE_PROFILE");
    return value && value[0] != '\0' && value[0] != '0';
  }();
  return enabled;
}

void ProfilePathGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) {
    info.GetReturnValue().SetUndefined();
    return;
  }
  v8::String::Utf8Value path(iso, info.Data());
  if (TraceProfileEnabled()) {
    std::string line = "[profile] get ";
    line += *path ? *path : "?";
    line += "\n";
    std::fprintf(stderr, "%s", line.c_str());
    std::fflush(stderr);
  }
  const Json* value = env->profile.Get(*path ? *path : "");
  if (!value) {
    info.GetReturnValue().SetUndefined();
    return;
  }
  info.GetReturnValue().Set(JsonToV8(iso, ctx, *value));
}

void ProfilePathSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || info.Length() < 1) return;
  v8::String::Utf8Value path(iso, info.Data());
  const std::string key = *path ? *path : "";
  if (key.empty()) return;
  v8::Local<v8::Value> v = info[0];
  Json value;
  if (v->IsBoolean()) {
    value = Json::Bool(v->BooleanValue(iso));
  } else if (v->IsNumber()) {
    value = Json::Double(v->NumberValue(ctx).FromMaybe(0.0));
  } else if (v->IsString()) {
    v8::String::Utf8Value text(iso, v);
    value = Json::Str(*text ? *text : "");
  } else if (v->IsNull()) {
    value = Json::Null();
  } else {
    return;
  }
  env->profile.root.Set(key, value);
}

void SecureContextGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ContextEnv* env = GetEnv(info.GetIsolate());
  info.GetReturnValue().Set(
      v8::Boolean::New(info.GetIsolate(), env && env->IsSecureContext()));
}

// window.on<event> handler attribute: Chrome exposes these as accessors on the
// global object that read back the assigned listener (or null).
void WindowEventHandlerGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  v8::String::Utf8Value name(iso, info.Data());
  if (env && *name) {
    auto it = env->event_handlers.find(*name);
    if (it != env->event_handlers.end() && !it->second.IsEmpty()) {
      info.GetReturnValue().Set(it->second.Get(iso));
      return;
    }
  }
  info.GetReturnValue().Set(v8::Null(iso));
}

void WindowEventHandlerSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  v8::String::Utf8Value name(iso, info.Data());
  if (!env || !*name) return;
  if (info.Length() >= 1 && (info[0]->IsFunction() || info[0]->IsObject())) {
    env->event_handlers[std::string(*name)].Reset(iso, info[0]);
  } else {
    auto it = env->event_handlers.find(*name);
    if (it != env->event_handlers.end()) it->second.Reset();
  }
}

void AddWindowEventHandler(v8::Local<v8::Context> ctx,
                           v8::Local<v8::Object> global, const char* name) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Function> get =
      v8::Function::New(ctx, WindowEventHandlerGetter, V8Str(iso, name), 0)
          .ToLocalChecked();
  get->SetName(V8Str(iso, std::string("get ") + name));
  v8::Local<v8::Function> set =
      v8::Function::New(ctx, WindowEventHandlerSetter, V8Str(iso, name), 1)
          .ToLocalChecked();
  set->SetName(V8Str(iso, std::string("set ") + name));
  global->SetAccessorProperty(S(iso, name), get, set);
}

// Minimal constructor-shaped stubs for standard Chrome globals the baseline
// must expose (typeof === "function", native looking, no payload support).
v8::Local<v8::Function> MakeInterfaceStub(v8::Local<v8::Context> ctx,
                                          const char* name) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::FunctionTemplate> tpl = v8::FunctionTemplate::New(iso);
  tpl->SetClassName(V8Str(iso, name));
  v8::Local<v8::Function> fn = tpl->GetFunction(ctx).ToLocalChecked();
  v8::Local<v8::Value> proto;
  if (fn->Get(ctx, S(iso, "prototype")).ToLocal(&proto) && proto->IsObject()) {
    proto.As<v8::Object>()
        ->DefineOwnProperty(ctx, v8::Symbol::GetToStringTag(iso),
                            V8Str(iso, name), v8::PropertyAttribute::DontEnum)
        .Check();
  }
  return fn;
}

void AddWindowAccessor(v8::Local<v8::Context> ctx,
                       v8::Local<v8::Object> global, const char* name,
                       const std::string& path, bool with_setter) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Function> get =
      v8::Function::New(ctx, ProfilePathGetter, V8Str(iso, path), 0)
          .ToLocalChecked();
  get->SetName(V8Str(iso, std::string("get ") + name));
  v8::Local<v8::Function> set;
  if (with_setter) {
    set = v8::Function::New(ctx, ProfilePathSetter, V8Str(iso, path), 1)
              .ToLocalChecked();
    set->SetName(V8Str(iso, std::string("set ") + name));
  }
  global->SetAccessorProperty(S(iso, name), get, set);
}

void WindowValueGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(info.Data());
}

void WindowSelfGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(info.GetIsolate()->GetCurrentContext()->Global());
}

void AddWindowValueAccessor(v8::Local<v8::Context> ctx,
                            v8::Local<v8::Object> global, const char* name,
                            v8::Local<v8::Value> value) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Function> get =
      v8::Function::New(ctx, WindowValueGetter, value, 0).ToLocalChecked();
  get->SetName(V8Str(iso, std::string("get ") + name));
  global->SetAccessorProperty(S(iso, name), get);
}

void AddWindowSelfAccessor(v8::Local<v8::Context> ctx,
                           v8::Local<v8::Object> global, const char* name) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Function> get =
      v8::Function::New(ctx, WindowSelfGetter).ToLocalChecked();
  get->SetName(V8Str(iso, std::string("get ") + name));
  global->SetAccessorProperty(S(iso, name), get);
}

void DocumentCookieGetterFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  info.GetReturnValue().Set(
      V8Str(iso, env ? env->DocumentCookie() : std::string()));
}

void DocumentCookieSetterFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (env && info.Length() >= 1 && info[0]->IsString()) {
    v8::String::Utf8Value text(iso, info[0]);
    if (*text) env->SetCookie(*text, env->url);
  }
}

void AddAccessor(v8::Local<v8::Context> /*ctx*/,
                 v8::Local<v8::ObjectTemplate> tpl, const char* name,
                 const std::string& path) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::FunctionTemplate> getter =
      v8::FunctionTemplate::New(iso, ProfilePathGetter, V8Str(iso, path));
  getter->SetClassName(V8Str(iso, std::string("get ") + name));
  tpl->SetAccessorProperty(S(iso, name), getter);
}

void AddCookieAccessor(v8::Local<v8::Context> /*ctx*/,
                       v8::Local<v8::ObjectTemplate> tpl) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::FunctionTemplate> getter =
      v8::FunctionTemplate::New(iso, DocumentCookieGetterFn);
  v8::Local<v8::FunctionTemplate> setter =
      v8::FunctionTemplate::New(iso, DocumentCookieSetterFn);
  getter->SetClassName(V8Str(iso, "get cookie"));
  setter->SetClassName(V8Str(iso, "set cookie"));
  tpl->SetAccessorProperty(S(iso, "cookie"), getter, setter);
}

void DocElementInnerHTMLGetter(
    v8::Local<v8::Name>, const v8::PropertyCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  info.GetReturnValue().Set(
      V8Str(iso, env ? env->document_html : std::string()));
}

void DocElementInnerHTMLSetter(
    v8::Local<v8::Name>, v8::Local<v8::Value> value,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (env && value->IsString()) {
    v8::String::Utf8Value s(iso, value);
    env->document_html = *s ? *s : "";
  }
  info.GetReturnValue().Set(true);
}

// ---------------------------------------------------------------------------
// Element / Document
// ---------------------------------------------------------------------------

void ElementSetAttribute(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() >= 2) {
    info.This()->Set(ctx, info[0], info[1]).Check();
  }
}

void ElementGetAttribute(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() >= 1) {
    v8::Local<v8::Value> v;
    if (info.This()->Get(ctx, info[0]).ToLocal(&v) && !v->IsUndefined()) {
      info.GetReturnValue().Set(v);
      return;
    }
  }
  info.GetReturnValue().Set(v8::Null(iso));
}

void ElementAppendChild(const v8::FunctionCallbackInfo<v8::Value>& info) {
  if (info.Length() >= 1) {
    info.GetReturnValue().Set(info[0]);
  } else {
    info.GetReturnValue().Set(v8::Null(info.GetIsolate()));
  }
}

v8::Local<v8::Object> MakeElement(v8::Local<v8::Context> ctx) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::ObjectTemplate> tpl = v8::ObjectTemplate::New(iso);
  tpl->SetNativeDataProperty(S(iso, "innerHTML"), DocElementInnerHTMLGetter,
                             DocElementInnerHTMLSetter);
  v8::Local<v8::Object> el = tpl->NewInstance(ctx).ToLocalChecked();
  Set(ctx, el, "style", v8::Object::New(iso));
  Set(ctx, el, "textContent", v8::String::NewFromUtf8Literal(iso, ""));
  Set(ctx, el, "setAttribute",
      v8::Function::New(ctx, ElementSetAttribute).ToLocalChecked());
  Set(ctx, el, "getAttribute",
      v8::Function::New(ctx, ElementGetAttribute).ToLocalChecked());
  Set(ctx, el, "appendChild",
      v8::Function::New(ctx, ElementAppendChild).ToLocalChecked());
  Set(ctx, el, "addEventListener",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, el, "dispatchEvent", v8::Function::New(ctx, Noop).ToLocalChecked());
  return el;
}

void CreateElement(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  std::string tag = "DIV";
  if (info.Length() >= 1 && info[0]->IsString()) {
    v8::String::Utf8Value s(iso, info[0]);
    if (*s) tag = *s;
  }
  for (char& c : tag) c = static_cast<char>(std::toupper((unsigned char)c));
  v8::Local<v8::Object> el = MakeElement(ctx);
  Set(ctx, el, "tagName", V8Str(iso, tag));
  Set(ctx, el, "nodeName", V8Str(iso, tag));
  info.GetReturnValue().Set(el);
}

void CreateTextNode(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> node = v8::Object::New(iso);
  v8::Local<v8::Value> text = v8::String::NewFromUtf8Literal(iso, "");
  if (info.Length() >= 1) text = info[0];
  Set(ctx, node, "textContent", text);
  Set(ctx, node, "nodeType", v8::Integer::New(iso, 3));
  info.GetReturnValue().Set(node);
}

void GetElementById(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Null(info.GetIsolate()));
}

void QuerySelector(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Null(info.GetIsolate()));
}

void QuerySelectorAll(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Array::New(info.GetIsolate(), 0));
}

void DocumentWrite(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  for (int i = 0; i < info.Length(); ++i) {
    if (info[i]->IsString()) {
      v8::String::Utf8Value s(iso, info[i]);
      if (*s) env->document_html += *s;
    }
  }
}

// ---------------------------------------------------------------------------
// Timers / performance / crypto / storage
// ---------------------------------------------------------------------------

struct JsTimerCallback {
  v8::Global<v8::Function> fn;
  std::vector<v8::Global<v8::Value>> args;

  JsTimerCallback(v8::Isolate* iso, v8::Local<v8::Function> function)
      : fn(iso, function) {}
};

void CallJsTimer(v8::Isolate* iso,
                 const std::shared_ptr<JsTimerCallback>& state) {
  if (!state || state->fn.IsEmpty()) return;
  v8::HandleScope handle_scope(iso);
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  std::vector<v8::Local<v8::Value>> argv;
  argv.reserve(state->args.size());
  for (const auto& arg : state->args) argv.push_back(arg.Get(iso));
  v8::TryCatch try_catch(iso);
  (void)state->fn.Get(iso)->Call(ctx, ctx->Global(),
                                 static_cast<int>(argv.size()), argv.data());
}

void ScheduleTimer(const v8::FunctionCallbackInfo<v8::Value>& info,
                   bool repeating, double fixed_delay, bool use_info_delay) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->loop) return;
  if (info.Length() < 1 || !info[0]->IsFunction()) return;

  double delay = fixed_delay;
  if (use_info_delay && info.Length() >= 2 && info[1]->IsNumber()) {
    delay = info[1].As<v8::Number>()->Value();
  }
  auto state =
      std::make_shared<JsTimerCallback>(iso, info[0].As<v8::Function>());
  const int arg_start = use_info_delay ? 2 : 1;
  for (int i = arg_start; i < info.Length(); ++i) {
    state->args.emplace_back(iso, info[i]);
  }

  EventLoop* loop = env->loop;
  auto task = [iso, state]() { CallJsTimer(iso, state); };
  const double interval = repeating ? (delay > 0 ? delay : 1.0) : 0.0;
  const uint64_t id =
      loop->AddTimer(std::move(task), delay, repeating, interval);
  info.GetReturnValue().Set(v8::Number::New(iso, static_cast<double>(id)));
}

void SetTimeoutFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ScheduleTimer(info, false, 0.0, true);
}

void SetIntervalFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ScheduleTimer(info, true, 0.0, true);
}

void RequestAnimationFrameFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ScheduleTimer(info, false, 1000.0 / 60.0, false);
}

void RequestIdleCallbackFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ScheduleTimer(info, false, 1.0, false);
}

void ClearTimerFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->loop || info.Length() < 1 || !info[0]->IsNumber()) return;
  const double id = info[0].As<v8::Number>()->Value();
  if (id > 0) env->loop->ClearTimer(static_cast<uint64_t>(id));
}

void QueueMicrotaskFn(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (info.Length() >= 1 && info[0]->IsFunction()) {
    iso->EnqueueMicrotask(info[0].As<v8::Function>());
  }
}

std::string Base64Encode(const std::string& input) {
  static constexpr std::string_view kTable =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((input.size() + 2) / 3) * 4);
  size_t i = 0;
  while (i + 2 < input.size()) {
    const uint8_t a = static_cast<uint8_t>(input[i]);
    const uint8_t b = static_cast<uint8_t>(input[i + 1]);
    const uint8_t c = static_cast<uint8_t>(input[i + 2]);
    out.push_back(kTable.at(a >> 2));
    out.push_back(kTable.at(((a & 0x03) << 4) | (b >> 4)));
    out.push_back(kTable.at(((b & 0x0f) << 2) | (c >> 6)));
    out.push_back(kTable.at(c & 0x3f));
    i += 3;
  }
  if (i < input.size()) {
    const uint8_t a = static_cast<uint8_t>(input[i]);
    const uint8_t b =
        i + 1 < input.size() ? static_cast<uint8_t>(input[i + 1]) : 0;
    out.push_back(kTable.at(a >> 2));
    out.push_back(kTable.at(((a & 0x03) << 4) | (b >> 4)));
    out.push_back(i + 1 < input.size() ? kTable.at((b & 0x0f) << 2) : '=');
    out.push_back('=');
  }
  return out;
}

std::string Base64Decode(const std::string& input) {
  static constexpr std::string_view kTable =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  int value = 0;
  int bits = -8;
  for (char c : input) {
    if (c == '=') break;
    const size_t index = kTable.find(c);
    if (index == std::string_view::npos) continue;
    value = (value << 6) | static_cast<int>(index);
    bits += 6;
    if (bits >= 0) {
      out.push_back(static_cast<char>((value >> bits) & 0xff));
      bits -= 8;
    }
  }
  return out;
}

void Btoa(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 1) return;
  v8::Local<v8::String> text;
  if (!info[0]->ToString(ctx).ToLocal(&text)) return;
  const int length = text->Length();
  std::vector<uint8_t> bytes(static_cast<size_t>(length));
  text->WriteOneByte(iso, 0, static_cast<uint32_t>(length), bytes.data());
  const std::string input(reinterpret_cast<const char*>(bytes.data()),
                          bytes.size());
  info.GetReturnValue().Set(V8Str(iso, Base64Encode(input)));
}

void Atob(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (info.Length() < 1) return;
  v8::String::Utf8Value text(iso, info[0]);
  if (!*text) return;
  const std::string decoded = Base64Decode(*text);
  info.GetReturnValue().Set(
      v8::String::NewFromOneByte(
          iso, reinterpret_cast<const uint8_t*>(decoded.data()),
          v8::NewStringType::kNormal, static_cast<int>(decoded.size()))
          .ToLocalChecked());
}

void PerformanceNow(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  const double now = (env && env->loop) ? env->loop->Now() : NowMs();
  info.GetReturnValue().Set(v8::Number::New(iso, now));
}

void CryptoGetRandomValues(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (info.Length() < 1 || !info[0]->IsArrayBufferView()) {
    iso->ThrowException(v8::Exception::TypeError(v8::String::NewFromUtf8Literal(
        iso, "getRandomValues requires an ArrayBufferView")));
    return;
  }
  v8::Local<v8::ArrayBufferView> view = info[0].As<v8::ArrayBufferView>();
  const size_t len = view->ByteLength();
  std::shared_ptr<v8::BackingStore> bs = view->Buffer()->GetBackingStore();
  std::span<uint8_t> backing(reinterpret_cast<uint8_t*>(bs->Data()),
                             bs->ByteLength());
  std::span<uint8_t> bytes = backing.subspan(view->ByteOffset(), len);
  std::random_device rd;
  for (uint8_t& byte : bytes) byte = static_cast<uint8_t>(rd());
  info.GetReturnValue().Set(info[0]);
}

void CryptoRandomUUID(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  std::array<uint8_t, 16> b{};
  std::random_device rd;
  for (uint8_t& byte : b) byte = static_cast<uint8_t>(rd());
  b.at(6) = static_cast<uint8_t>((b.at(6) & 0x0f) | 0x40);
  b.at(8) = static_cast<uint8_t>((b.at(8) & 0x3f) | 0x80);
  static const std::string kHex = "0123456789abcdef";
  std::string out;
  out.reserve(36);
  for (size_t i = 0; i < b.size(); ++i) {
    if (i == 4 || i == 6 || i == 8 || i == 10) out.push_back('-');
    const uint8_t value = b.at(i);
    out.push_back(kHex.at(value >> 4));
    out.push_back(kHex.at(value & 0x0f));
  }
  info.GetReturnValue().Set(V8Str(iso, out));
}

bool IsSessionStorage(v8::Local<v8::Context> ctx, v8::Local<v8::Object> self) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Value> v;
  if (self->GetPrivate(ctx, SessionKey(iso)).ToLocal(&v) && v->IsBoolean()) {
    return v->BooleanValue(iso);
  }
  return false;
}

void StorageGetItem(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || info.Length() < 1 || !info[0]->IsString()) {
    info.GetReturnValue().SetNull();
    return;
  }
  v8::String::Utf8Value key(iso, info[0]);
  auto& map = IsSessionStorage(ctx, info.This()) ? env->session_storage
                                                 : env->local_storage;
  auto it = map.find(*key ? *key : "");
  if (it == map.end()) {
    info.GetReturnValue().SetNull();
    return;
  }
  info.GetReturnValue().Set(V8Str(iso, it->second));
}

void StorageSetItem(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || info.Length() < 2) return;
  v8::Local<v8::String> key;
  v8::Local<v8::String> value;
  if (!info[0]->ToString(ctx).ToLocal(&key)) return;
  if (!info[1]->ToString(ctx).ToLocal(&value)) return;
  v8::String::Utf8Value ks(iso, key);
  v8::String::Utf8Value vs(iso, value);
  auto& map = IsSessionStorage(ctx, info.This()) ? env->session_storage
                                                 : env->local_storage;
  map[*ks ? *ks : ""] = *vs ? *vs : "";
}

void StorageRemoveItem(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || info.Length() < 1 || !info[0]->IsString()) return;
  v8::String::Utf8Value key(iso, info[0]);
  auto& map = IsSessionStorage(ctx, info.This()) ? env->session_storage
                                                 : env->local_storage;
  map.erase(*key ? *key : "");
}

void StorageClear(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  auto& map = IsSessionStorage(ctx, info.This()) ? env->session_storage
                                                 : env->local_storage;
  map.clear();
}

void StorageKey(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || info.Length() < 1) return;
  auto& map = IsSessionStorage(ctx, info.This()) ? env->session_storage
                                                 : env->local_storage;
  const int index = info[0]
                        ->Int32Value(ctx)
                        .FromMaybe(0);
  if (index < 0 || static_cast<size_t>(index) >= map.size()) {
    info.GetReturnValue().SetNull();
    return;
  }
  auto it = map.begin();
  std::advance(it, index);
  info.GetReturnValue().Set(V8Str(iso, it->first));
}

void StorageLengthGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) {
    info.GetReturnValue().Set(v8::Integer::New(iso, 0));
    return;
  }
  auto& map = IsSessionStorage(ctx, info.This()) ? env->session_storage
                                                 : env->local_storage;
  info.GetReturnValue().Set(
      v8::Integer::New(iso, static_cast<int>(map.size())));
}

v8::Intercepted StorageNamedGetter(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !property->IsString()) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  auto& map = IsSessionStorage(ctx, info.Holder()) ? env->session_storage
                                                   : env->local_storage;
  auto it = map.find(*key ? *key : "");
  if (it == map.end()) return v8::Intercepted::kNo;
  info.GetReturnValue().Set(V8Str(iso, it->second));
  return v8::Intercepted::kYes;
}

v8::Intercepted StorageNamedSetter(
    v8::Local<v8::Name> property, v8::Local<v8::Value> value,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !property->IsString()) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  v8::String::Utf8Value text(iso, value);
  auto& map = IsSessionStorage(ctx, info.Holder()) ? env->session_storage
                                                   : env->local_storage;
  map[*key ? *key : ""] = *text ? *text : "";
  info.GetReturnValue().Set(v8::Boolean::New(iso, true));
  return v8::Intercepted::kYes;
}

v8::Intercepted StorageNamedQuery(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Integer>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !property->IsString()) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  auto& map = IsSessionStorage(ctx, info.Holder()) ? env->session_storage
                                                   : env->local_storage;
  if (map.find(*key ? *key : "") == map.end()) return v8::Intercepted::kNo;
  info.GetReturnValue().Set(
      v8::Integer::New(iso, static_cast<int>(v8::PropertyAttribute::None)));
  return v8::Intercepted::kYes;
}

v8::Intercepted StorageNamedDeleter(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !property->IsString()) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  auto& map = IsSessionStorage(ctx, info.Holder()) ? env->session_storage
                                                   : env->local_storage;
  map.erase(*key ? *key : "");
  info.GetReturnValue().Set(v8::Boolean::New(iso, true));
  return v8::Intercepted::kYes;
}

void StorageNamedEnumerator(const v8::PropertyCallbackInfo<v8::Array>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  auto& map = IsSessionStorage(ctx, info.Holder()) ? env->session_storage
                                                   : env->local_storage;
  v8::Local<v8::Array> keys = v8::Array::New(iso, static_cast<int>(map.size()));
  uint32_t i = 0;
  for (const auto& kv : map) {
    keys->Set(ctx, i++, V8Str(iso, kv.first)).Check();
  }
  info.GetReturnValue().Set(keys);
}

// ---------------------------------------------------------------------------
// Events / matchMedia / misc
// ---------------------------------------------------------------------------

void EventCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> self = info.This();
  std::string type;
  if (info.Length() >= 1 && info[0]->IsString()) {
    v8::String::Utf8Value s(iso, info[0]);
    if (*s) type = *s;
  }
  Set(ctx, self, "type", V8Str(iso, type));
  Set(ctx, self, "bubbles", v8::Boolean::New(iso, false));
  Set(ctx, self, "cancelable", v8::Boolean::New(iso, false));
  Set(ctx, self, "defaultPrevented", v8::Boolean::New(iso, false));
  Set(ctx, self, "isTrusted", v8::Boolean::New(iso, true));
  Set(ctx, self, "target", v8::Null(iso));
  Set(ctx, self, "currentTarget", v8::Null(iso));
  Set(ctx, self, "preventDefault",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, self, "stopPropagation",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, self, "stopImmediatePropagation",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  info.GetReturnValue().Set(self);
}

void MatchMedia(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Value> media = v8::String::NewFromUtf8Literal(iso, "");
  if (info.Length() >= 1 && info[0]->IsString()) media = info[0];
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  Set(ctx, obj, "matches", v8::Boolean::New(iso, false));
  Set(ctx, obj, "media", media);
  Set(ctx, obj, "onchange", v8::Null(iso));
  Set(ctx, obj, "addListener", v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, obj, "removeListener",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, obj, "addEventListener",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, obj, "removeEventListener",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  info.GetReturnValue().Set(obj);
}

void GetComputedStyle(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  Set(ctx, obj, "getPropertyValue",
      v8::Function::New(ctx, ReturnEmptyString).ToLocalChecked());
  info.GetReturnValue().Set(obj);
}

// ---------------------------------------------------------------------------
// Tool object
// ---------------------------------------------------------------------------

void LocationRequest(const v8::FunctionCallbackInfo<v8::Value>& info,
                     bool use_argument) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  std::string target = env->url;
  if (use_argument && info.Length() >= 1 && info[0]->IsString()) {
    v8::String::Utf8Value text(iso, info[0]);
    if (*text && **text) target = *text;
  }
  if (target.empty()) return;
  env->navigation_url = target;
  env->navigation_requested = true;
}

void LocationReload(const v8::FunctionCallbackInfo<v8::Value>& info) {
  LocationRequest(info, false);
}

void LocationAssign(const v8::FunctionCallbackInfo<v8::Value>& info) {
  LocationRequest(info, true);
}

static const char kWindowSurfaceScript[] = R"JS(
(function(){
  var defs = window.__lengjing_engine_surface_defs || [];
  var strict = !!window.__lengjing_engine_surface_delete;
  var keepEnum = {};
  var keepAll = {};
  for (var i = 0; i < defs.length; i++) {
    var n = defs[i][0], t = defs[i][1], v = defs[i][2], en = !!defs[i][3];
    keepEnum[n] = en;
    keepAll[n] = 1;
    if (n in window) {
      try { Object.defineProperty(window, n, { enumerable: en, configurable: true }); } catch(e) {}
    } else {
      try {
        var val;
        if (t === 'function') {
          val = function() {};
          try { Object.defineProperty(val, 'name', { value: n, configurable: true }); } catch(e2) {}
        } else if (t === 'object') {
          val = (v === null) ? null : {};
        } else if (t === 'string' || t === 'number' || t === 'boolean') {
          val = v;
        } else {
          val = undefined;
        }
        Object.defineProperty(window, n, { value: val, configurable: true, writable: true, enumerable: en });
      } catch(e) {}
    }
  }
  if (strict) {
    var ks = Object.keys(window);
    for (var j = 0; j < ks.length; j++) {
      var k = ks[j];
      if (k === '__lengjing__') continue;
      if (!keepEnum[k]) {
        try { delete window[k]; } catch(e) { try { Object.defineProperty(window, k, { enumerable: false, configurable: true }); } catch(e2) {} }
      }
    }
    var all = Object.getOwnPropertyNames(window);
    for (var m = 0; m < all.length; m++) {
      var k2 = all[m];
      if (k2 === '__lengjing__') continue;
      if (!keepAll[k2]) {
        try { delete window[k2]; } catch(e) { try { Object.defineProperty(window, k2, { configurable: true }); } catch(e2) {} }
      }
    }
  }
  try { Object.defineProperty(window, '__lengjing__', { enumerable: false, configurable: true }); } catch(e) {}
  try { delete window.__lengjing_engine_surface_defs; delete window.__lengjing_engine_surface_delete; } catch(e) {}
})()
)JS";

void ToolApplyWindowSurface(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  v8::Local<v8::Object> global = ctx->Global();
  if (info.Length() >= 1) {
    Set(ctx, global, "__lengjing_engine_surface_defs", info[0]);
  } else {
    Set(ctx, global, "__lengjing_engine_surface_defs", v8::Array::New(iso, 0));
  }
  Set(ctx, global, "__lengjing_engine_surface_delete",
      v8::Boolean::New(iso, info.Length() >= 2 && info[1]->BooleanValue(iso)));
  v8::TryCatch try_catch(iso);
  v8::Local<v8::Script> script;
  if (v8::Script::Compile(ctx, V8Str(iso, kWindowSurfaceScript)).ToLocal(&script)) {
    v8::Local<v8::Value> result;
    if (!script->Run(ctx).ToLocal(&result)) {
    }
  }
  info.GetReturnValue().Set(v8::Boolean::New(iso, true));
}

void ToolCookieHeader(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  info.GetReturnValue().Set(V8Str(iso, env->CookieHeader(env->url)));
}

void ToolPageNavigation(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  v8::Local<v8::Object> out = v8::Object::New(iso);
  if (env) {
    Set(ctx, out, "requested",
        v8::Boolean::New(iso, env->navigation_requested));
    Set(ctx, out, "url",
        V8Str(iso, env->navigation_requested ? env->navigation_url : env->url));
  }
  info.GetReturnValue().Set(out);
}

void ToolPageClearNavigation(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  ContextEnv* env = GetEnv(info.GetIsolate());
  if (!env) return;
  env->navigation_requested = false;
  env->navigation_url.clear();
}

void ToolPageLoad(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom || info.Length() < 1 || !info[0]->IsObject()) {
    info.GetReturnValue().Set(v8::Boolean::New(iso, false));
    return;
  }
  env->navigation_requested = false;
  env->navigation_url.clear();
  v8::Local<v8::Object> arg = info[0].As<v8::Object>();
  std::string html;
  std::string base;
  v8::Local<v8::Value> value;
  if (arg->Get(ctx, S(iso, "html")).ToLocal(&value) && value->IsString()) {
    v8::String::Utf8Value text(iso, value);
    html = *text ? *text : "";
  }
  if (arg->Get(ctx, S(iso, "baseURL")).ToLocal(&value) && value->IsString()) {
    v8::String::Utf8Value text(iso, value);
    base = *text ? *text : "";
  }
  if (base.empty()) base = env->url;
  std::map<std::string, std::string> resources;
  if (arg->Get(ctx, S(iso, "resources")).ToLocal(&value) &&
      value->IsObject()) {
    v8::Local<v8::Object> ro = value.As<v8::Object>();
    v8::Local<v8::Array> names =
        ro->GetOwnPropertyNames(ctx).ToLocalChecked();
    for (uint32_t i = 0; i < names->Length(); ++i) {
      v8::Local<v8::Value> key;
      if (!names->Get(ctx, i).ToLocal(&key)) continue;
      v8::String::Utf8Value key_text(iso, key);
      if (!*key_text) continue;
      v8::Local<v8::Value> item;
      if (!ro->Get(ctx, key).ToLocal(&item)) continue;
      std::string body;
      if (item->IsString()) {
        v8::String::Utf8Value text(iso, item);
        body = *text ? *text : "";
      } else if (item->IsObject()) {
        v8::Local<v8::Value> body_value;
        if (item.As<v8::Object>()->Get(ctx, S(iso, "body")).ToLocal(&body_value) &&
            body_value->IsString()) {
          v8::String::Utf8Value text(iso, body_value);
          body = *text ? *text : "";
        }
      }
      resources[*key_text] = body;
    }
  }
  std::vector<std::pair<std::string, std::string>> headers;
  if (arg->Get(ctx, S(iso, "headers")).ToLocal(&value) && value->IsObject()) {
    if (value->IsArray()) {
      v8::Local<v8::Array> array = value.As<v8::Array>();
      for (uint32_t i = 0; i < array->Length(); ++i) {
        v8::Local<v8::Value> pair;
        if (!array->Get(ctx, i).ToLocal(&pair)) continue;
        if (pair->IsArray()) {
          v8::Local<v8::Array> item = pair.As<v8::Array>();
          if (item->Length() < 2) continue;
          v8::Local<v8::Value> k;
          v8::Local<v8::Value> v;
          if (item->Get(ctx, 0).ToLocal(&k) && item->Get(ctx, 1).ToLocal(&v)) {
            v8::String::Utf8Value ks(iso, k);
            v8::String::Utf8Value vs(iso, v);
            headers.emplace_back(*ks ? *ks : "", *vs ? *vs : "");
          }
        } else if (pair->IsObject()) {
          v8::Local<v8::Value> k;
          v8::Local<v8::Value> v;
          if (pair.As<v8::Object>()->Get(ctx, S(iso, "name")).ToLocal(&k) &&
              pair.As<v8::Object>()->Get(ctx, S(iso, "value")).ToLocal(&v)) {
            v8::String::Utf8Value ks(iso, k);
            v8::String::Utf8Value vs(iso, v);
            headers.emplace_back(*ks ? *ks : "", *vs ? *vs : "");
          }
        }
      }
    } else {
      v8::Local<v8::Object> obj = value.As<v8::Object>();
      v8::Local<v8::Array> names =
          obj->GetOwnPropertyNames(ctx).ToLocalChecked();
      for (uint32_t i = 0; i < names->Length(); ++i) {
        v8::Local<v8::Value> key;
        if (!names->Get(ctx, i).ToLocal(&key)) continue;
        v8::Local<v8::Value> item;
        if (!obj->Get(ctx, key).ToLocal(&item)) continue;
        v8::String::Utf8Value ks(iso, key);
        v8::String::Utf8Value vs(iso, item);
        headers.emplace_back(*ks ? *ks : "", *vs ? *vs : "");
      }
    }
  }
  env->dom->Load(ctx, base, html, resources, headers);
  info.GetReturnValue().Set(v8::Boolean::New(iso, true));
}

void ToolInputDispatch(const v8::FunctionCallbackInfo<v8::Value>& info,
                       bool pointer) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom || info.Length() < 1 || !info[0]->IsObject()) return;
  env->dom->DispatchInput(info[0].As<v8::Object>(), pointer);
}

void ToolDispatchMouse(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ToolInputDispatch(info, false);
}

void ToolDispatchPointer(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ToolInputDispatch(info, true);
}

void ToolSetCurrentScriptFor(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return;
  std::string source;
  std::string name;
  if (info.Length() >= 1 && info[0]->IsString()) {
    v8::String::Utf8Value text(iso, info[0]);
    source = *text ? *text : "";
  }
  if (info.Length() >= 2 && info[1]->IsString()) {
    v8::String::Utf8Value text(iso, info[1]);
    name = *text ? *text : "";
  }
  info.GetReturnValue().Set(v8::Boolean::New(
      iso, env->dom->SetCurrentScriptFor(source, name)));
}

void WrapNativeCall(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  auto* global = static_cast<v8::Global<v8::Function>*>(
      info.Data().As<v8::External>()->Value(
          v8::kExternalPointerTypeTagDefault));
  if (!global || global->IsEmpty()) return;
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  std::vector<v8::Local<v8::Value>> argv;
  argv.reserve(static_cast<size_t>(info.Length()));
  for (int i = 0; i < info.Length(); ++i) argv.push_back(info[i]);
  v8::TryCatch try_catch(iso);
  v8::Local<v8::Value> result;
  if (!global->Get(iso)
           ->Call(ctx, info.This(), static_cast<int>(argv.size()), argv.data())
           .ToLocal(&result)) {
    // A native wrapper must propagate exceptions exactly like the wrapped
    // function would; swallowing them here would silently turn `throw` into
    // `undefined`, which is observable from page scripts.
    if (!try_catch.HasTerminated()) {
      try_catch.ReThrow();
    }
    return;
  }
  if (info.IsConstructCall()) {
    info.GetReturnValue().Set(result->IsObject() ? result : info.This());
  } else {
    info.GetReturnValue().Set(result);
  }
}

void ToolWrapNative(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || info.Length() < 1 || !info[0]->IsFunction()) {
    info.GetReturnValue().Set(info.Length() >= 1 ? info[0]
                                                 : v8::Undefined(iso));
    return;
  }
  std::string name = "native";
  if (info.Length() >= 2 && info[1]->IsString()) {
    v8::String::Utf8Value text(iso, info[1]);
    if (*text) name = *text;
  }
  v8::Local<v8::Function> original = info[0].As<v8::Function>();
  int length = 0;
  v8::Local<v8::Value> length_value;
  if (original->Get(ctx, S(iso, "length")).ToLocal(&length_value) &&
      length_value->IsNumber()) {
    length = static_cast<int>(length_value->Uint32Value(ctx).FromMaybe(0));
  }
  auto global = std::make_unique<v8::Global<v8::Function>>(iso, original);
  auto* raw = global.get();
  env->wrapped.push_back(std::move(global));
  v8::Local<v8::Function> wrapper =
      v8::Function::New(ctx, WrapNativeCall,
                        v8::External::New(iso, raw,
                                          v8::kExternalPointerTypeTagDefault),
                        length)
          .ToLocalChecked();
  wrapper->SetName(V8Str(iso, name));
  info.GetReturnValue().Set(wrapper);
}

v8::Local<v8::Private> PortKey(v8::Isolate* iso) {
  return v8::Private::ForApi(iso, S(iso, "lengjing_engine.port"));
}

MessagePortState* GetPortState(v8::Local<v8::Object> obj) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Value> value;
  if (!obj->GetPrivate(ctx, PortKey(iso)).ToLocal(&value)) return nullptr;
  if (!value->IsExternal()) return nullptr;
  return static_cast<MessagePortState*>(
      value.As<v8::External>()->Value(v8::kExternalPointerTypeTagDefault));
}

void PortPostMessage(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  MessagePortState* state = GetPortState(info.This());
  ContextEnv* env = GetEnv(iso);
  if (!state || state->closed || !state->peer || !env || !env->loop) return;

  auto payload = std::make_shared<v8::Global<v8::Value>>(
      iso, info.Length() >= 1 ? info[0] : v8::Undefined(iso));
  MessagePortState* peer = state->peer;
  env->loop->PostTask([iso, peer, payload]() {
    if (!peer || peer->closed) return;
    v8::Local<v8::Context> ctx = iso->GetCurrentContext();
    v8::Local<v8::Object> peer_obj = peer->self.Get(iso);
    v8::Local<v8::Object> event = v8::Object::New(iso);
    Set(ctx, event, "type", S(iso, "message"));
    Set(ctx, event, "data", payload->Get(iso));
    Set(ctx, event, "target", peer_obj);
    Set(ctx, event, "currentTarget", peer_obj);
    Set(ctx, event, "isTrusted", v8::Boolean::New(iso, true));

    v8::TryCatch try_catch(iso);
    v8::Local<v8::Value> handler;
    if (peer_obj->Get(ctx, S(iso, "onmessage")).ToLocal(&handler) &&
        handler->IsFunction()) {
      v8::Local<v8::Value> argv[] = {event};
      (void)handler.As<v8::Function>()->Call(ctx, peer_obj, 1, argv);
    }
    for (const auto& listener : peer->listeners) {
      if (listener.IsEmpty()) continue;
      v8::Local<v8::Value> argv[] = {event};
      (void)listener.Get(iso)->Call(ctx, peer_obj, 1, argv);
    }
  });
}

void PortAddEventListener(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  MessagePortState* state = GetPortState(info.This());
  if (!state || info.Length() < 2 || !info[1]->IsFunction()) return;
  std::string type;
  if (info[0]->IsString()) {
    v8::String::Utf8Value text(iso, info[0]);
    if (*text) type = *text;
  }
  if (type != "message") return;
  state->listeners.emplace_back(iso, info[1].As<v8::Function>());
}

void PortRemoveEventListener(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  MessagePortState* state = GetPortState(info.This());
  if (!state || info.Length() < 2 || !info[1]->IsFunction()) return;
  v8::Local<v8::Function> fn = info[1].As<v8::Function>();
  for (auto it = state->listeners.begin(); it != state->listeners.end(); ++it) {
    if (!it->IsEmpty() && it->Get(iso)->StrictEquals(fn)) {
      state->listeners.erase(it);
      break;
    }
  }
}

void PortClose(const v8::FunctionCallbackInfo<v8::Value>& info) {
  MessagePortState* state = GetPortState(info.This());
  if (state) state->closed = true;
}

v8::Local<v8::Object> CreatePort(v8::Isolate* iso,
                                 v8::Local<v8::Context> ctx, ContextEnv* env) {
  auto state = std::make_unique<MessagePortState>();
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  state->self.Reset(iso, obj);
  MessagePortState* raw = state.get();
  env->ports.push_back(std::move(state));
  obj->SetPrivate(ctx, PortKey(iso),
                  v8::External::New(iso, raw,
                                    v8::kExternalPointerTypeTagDefault))
      .Check();
  Set(ctx, obj, "postMessage",
      v8::Function::New(ctx, PortPostMessage).ToLocalChecked());
  Set(ctx, obj, "start", v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, obj, "close", v8::Function::New(ctx, PortClose).ToLocalChecked());
  Set(ctx, obj, "addEventListener",
      v8::Function::New(ctx, PortAddEventListener).ToLocalChecked());
  Set(ctx, obj, "removeEventListener",
      v8::Function::New(ctx, PortRemoveEventListener).ToLocalChecked());
  Set(ctx, obj, "onmessage", v8::Null(iso));
  obj->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "MessagePort"))
      .Check();
  return obj;
}

void MessageChannelCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  v8::Local<v8::Object> port1 = CreatePort(iso, ctx, env);
  v8::Local<v8::Object> port2 = CreatePort(iso, ctx, env);
  MessagePortState* state1 = GetPortState(port1);
  MessagePortState* state2 = GetPortState(port2);
  if (state1 && state2) {
    state1->peer = state2;
    state2->peer = state1;
  }
  v8::Local<v8::Object> result = v8::Object::New(iso);
  Set(ctx, result, "port1", port1);
  Set(ctx, result, "port2", port2);
  info.GetReturnValue().Set(result);
}

double ToolMs(const v8::FunctionCallbackInfo<v8::Value>& info) {
  if (info.Length() >= 1 && info[0]->IsNumber()) {
    return info[0].As<v8::Number>()->Value();
  }
  return 0.0;
}

void ToolLoopSleep(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ContextEnv* env = GetEnv(info.GetIsolate());
  if (env && env->loop) env->loop->Sleep(ToolMs(info));
}

void ToolLoopAdvance(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ContextEnv* env = GetEnv(info.GetIsolate());
  if (env && env->loop) env->loop->Advance(ToolMs(info));
}

void ToolLoopTick(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ContextEnv* env = GetEnv(info.GetIsolate());
  if (env && env->loop) env->loop->Tick(ToolMs(info));
}

void ToolLoopDrain(const v8::FunctionCallbackInfo<v8::Value>& info) {
  ContextEnv* env = GetEnv(info.GetIsolate());
  if (env && env->loop) env->loop->Drain();
}

void ToolLoopDrainMicrotasks(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  ContextEnv* env = GetEnv(info.GetIsolate());
  if (env && env->loop) env->loop->DrainMicrotasks();
}

void LocationToString(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  const Json* href = env ? env->profile.Get("location.href") : nullptr;
  info.GetReturnValue().Set(
      V8Str(iso, href ? href->AsString() : std::string("about:blank")));
}

}  // namespace

ContextEnv::ContextEnv(const Profile& base, const std::string& url)
    : profile(base) {
  if (!url.empty()) ApplyUrl(this, url);
  date_base_ms = std::floor(EpochMs());
}

double ContextEnv::NextDateMillis() {
  if (!loop || !loop->IsLogical()) return std::floor(EpochMs());
  if (date_base_ms <= 0) date_base_ms = std::floor(EpochMs());
  date_ticks += 1;
  return date_base_ms + static_cast<double>(date_ticks);
}

ContextEnv::~ContextEnv() {
  for (PyObject* obj : exposed) Py_XDECREF(obj);
  exposed.clear();
}

void ContextEnv::SetUrl(const std::string& new_url) {
  ApplyUrl(this, new_url);
}

bool ContextEnv::IsSecureContext() const {
  if (const Json* forced = profile.Get("window.isSecureContext")) {
    return forced->AsBool(false);
  }
  if (url.empty()) return true;
  const ParsedUrl parsed = ParseUrl(url);
  if (parsed.protocol == "https:" || parsed.protocol == "wss:" ||
      parsed.protocol == "file:" || parsed.protocol == "about:" ||
      parsed.protocol == "blob:") {
    return true;
  }
  if (parsed.protocol == "http:" || parsed.protocol == "ws:") {
    const std::string& host = parsed.hostname;
    return host == "localhost" || host == "127.0.0.1" || host == "::1" ||
           host == "[::1]";
  }
  return false;
}

// Parses a cookie `Expires` attribute (RFC 6265 cookie-date).  Returns Unix
// epoch seconds, or -1 when the date is invalid.  Accepts the RFC 1123 form
// used by `document.cookie` ("Wdy, 06 Dec 2026 05:11:32 GMT") plus the three
// legacy formats mandated by the RFC.
double ParseCookieExpires(const std::string& raw) {
  static const char* kMonths[] = {"jan", "feb", "mar", "apr", "may", "jun",
                                  "jul", "aug", "sep", "oct", "nov", "dec"};
  int hour = -1, minute = -1, second = -1, day = -1, month = -1, year = -1;
  std::vector<std::string> time_parts;
  std::vector<std::string> date_parts;
  std::string token;
  for (size_t i = 0; i <= raw.size(); ++i) {
    const char c = i < raw.size() ? raw[i] : ' ';
    const bool word = std::isalnum(static_cast<unsigned char>(c)) || c == '-' ||
                      c == ':';
    if (word) {
      token.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
      continue;
    }
    if (token.empty()) continue;
    if (token.find(':') != std::string::npos) {
      time_parts.push_back(token);
    } else if (std::isdigit(static_cast<unsigned char>(token[0])) &&
               token.size() <= 4) {
      long v = 0;
      bool valid = token.size() <= 4;
      for (char ch : token) {
        if (!std::isdigit(static_cast<unsigned char>(ch))) { valid = false; break; }
        v = v * 10 + (ch - '0');
      }
      if (valid) {
        if (v <= 31) {
          date_parts.push_back(token);
        } else {
          year = static_cast<int>(v);
        }
      }
    } else {
      int m = 0;
      for (const std::string_view mon : kMonths) {
        if (token.rfind(mon.data(), 0) == 0) { month = m + 1; break; }
        ++m;
      }
    }
    token.clear();
  }
  if (!time_parts.empty()) {
    std::string t = time_parts.front();
    int idx = 0;
    std::string cur;
    for (size_t i = 0; i <= t.size(); ++i) {
      const char c = i < t.size() ? t[i] : ':';
      if (c == ':') {
        const int v = std::atoi(cur.c_str());
        if (idx == 0) {
          hour = v;
        } else if (idx == 1) {
          minute = v;
        } else if (idx == 2) {
          second = v;
        }
        ++idx;
        cur.clear();
      } else {
        cur.push_back(c);
      }
    }
  }
  if (!date_parts.empty()) day = std::atoi(date_parts.front().c_str());
  if (year >= 0 && year < 100) year += year >= 70 ? 1900 : 2000;
  if (day < 1 || day > 31 || month < 1 || year < 1601 || hour < 0 ||
      hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
    return -1;
  }
  std::tm tm = {};
  tm.tm_year = year - 1900;
  tm.tm_mon = month - 1;
  tm.tm_mday = day;
  tm.tm_hour = hour;
  tm.tm_min = minute;
  tm.tm_sec = second;
  tm.tm_isdst = 0;
  const time_t epoch = _mkgmtime(&tm);
  return epoch == static_cast<time_t>(-1) ? -1 : static_cast<double>(epoch);
}

void ContextEnv::SetCookie(const std::string& header, const std::string& page_url) {
  std::string rest = header;
  const size_t semi = rest.find(';');
  const std::string pair = Trim(rest.substr(0, semi));
  rest = semi == std::string::npos ? "" : rest.substr(semi + 1);
  const size_t eq = pair.find('=');
  if (eq == std::string::npos) return;
  const std::string name = Trim(pair.substr(0, eq));
  const std::string value = Trim(pair.substr(eq + 1));
  if (name.empty()) return;

  CookieEntry entry;
  entry.value = value;
  const ParsedUrl parsed = ParseUrl(page_url);
  entry.domain = parsed.hostname;
  std::string path = parsed.pathname.empty() ? "/" : parsed.pathname;
  const size_t slash = path.find_last_of('/');
  if (slash != std::string::npos && slash > 0) path = path.substr(0, slash);
  entry.path = path.empty() ? "/" : path;

  bool remove = false;
  while (!rest.empty()) {
    const size_t next = rest.find(';');
    const std::string attr = Trim(rest.substr(0, next));
    rest = next == std::string::npos ? "" : rest.substr(next + 1);
    const size_t aeq = attr.find('=');
    std::string aname = Trim(attr.substr(0, aeq));
    const std::string aval =
        aeq == std::string::npos ? "" : Trim(attr.substr(aeq + 1));
    for (char& c : aname) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (aname == "path" && !aval.empty()) {
      entry.path = aval;
    } else if (aname == "domain" && !aval.empty()) {
      entry.domain = aval[0] == '.' ? aval.substr(1) : aval;
    } else if (aname == "secure") {
      entry.secure = true;
    } else if (aname == "httponly") {
      entry.http_only = true;
    } else if (aname == "max-age") {
      long seconds = 0;
      for (char c : aval) {
        if (c < '0' || c > '9') break;
        seconds = seconds * 10 + (c - '0');
      }
      if (seconds <= 0) {
        remove = true;
      } else {
        entry.expires = static_cast<double>(std::time(nullptr) + seconds);
      }
    } else if (aname == "expires") {
      const double when = ParseCookieExpires(aval);
      // An unparsable date makes the cookie a session cookie (RFC 6265 5.2.1);
      // a date in the past deletes it.
      if (when >= 0) {
        if (when <= static_cast<double>(std::time(nullptr))) {
          remove = true;
        } else {
          entry.expires = when;
        }
      }
    }
  }
  if (remove) {
    cookies.erase(name);
    cookie_order.erase(
        std::remove(cookie_order.begin(), cookie_order.end(), name),
        cookie_order.end());
    return;
  }
  if (cookies.find(name) == cookies.end()) cookie_order.push_back(name);
  cookies[name] = entry;
}

bool IsSecureScheme(const std::string& url) {
  const ParsedUrl parsed = ParseUrl(url);
  return parsed.protocol == "https:" || parsed.protocol == "wss:" ||
         parsed.protocol == "file:" || parsed.protocol == "about:" ||
         parsed.protocol == "blob:";
}

std::string ContextEnv::CookieHeader(const std::string& page_url) const {
  const ParsedUrl parsed = ParseUrl(page_url);
  const double now = static_cast<double>(std::time(nullptr));
  std::string out;
  for (const auto& name : cookie_order) {
    auto found = cookies.find(name);
    if (found == cookies.end()) continue;
    const CookieEntry& entry = found->second;
    if (entry.expires >= 0 && now > entry.expires) continue;
    if (entry.secure && !IsSecureScheme(page_url)) continue;
    if (!entry.domain.empty() && !parsed.hostname.empty()) {
      const bool match =
          parsed.hostname == entry.domain ||
          (parsed.hostname.size() > entry.domain.size() &&
           parsed.hostname.compare(parsed.hostname.size() - entry.domain.size(),
                                   entry.domain.size(), entry.domain) == 0);
      if (!match) continue;
    }
    if (!entry.path.empty() && !parsed.pathname.empty() &&
        parsed.pathname.rfind(entry.path, 0) != 0) {
      continue;
    }
    if (!out.empty()) out += "; ";
    out += name + "=" + entry.value;
  }
  return out;
}

std::string ContextEnv::DocumentCookie() const {
  const double now = static_cast<double>(std::time(nullptr));
  std::string out;
  for (const auto& name : cookie_order) {
    auto found = cookies.find(name);
    if (found == cookies.end()) continue;
    const CookieEntry& entry = found->second;
    if (entry.http_only) continue;
    if (entry.expires >= 0 && now > entry.expires) continue;
    if (entry.secure && !IsSecureScheme(url)) continue;
    if (!out.empty()) out += "; ";
    out += name + "=" + entry.value;
  }
  return out;
}

v8::Local<v8::Object> GetToolData(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                                 const std::string& tool_namespace) {
  v8::Local<v8::Value> tool_value;
  if (!ctx->Global()->Get(ctx, V8Str(iso, tool_namespace)).ToLocal(&tool_value) ||
      !tool_value->IsObject()) {
    return v8::Object::New(iso);
  }
  v8::Local<v8::Value> data_value;
  if (!tool_value.As<v8::Object>()
           ->Get(ctx, S(iso, "data"))
           .ToLocal(&data_value) ||
      !data_value->IsObject()) {
    return v8::Object::New(iso);
  }
  return data_value.As<v8::Object>();
}

ContextEnv* GetEnv(v8::Isolate* iso) {
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (ctx.IsEmpty()) return nullptr;
  v8::Local<v8::Value> v;
  if (!ctx->Global()->GetPrivate(ctx, EnvKey(iso)).ToLocal(&v)) return nullptr;
  if (!v->IsExternal()) return nullptr;
  return static_cast<ContextEnv*>(
      v.As<v8::External>()->Value(v8::kExternalPointerTypeTagDefault));
}

// Logical-mode Date: every Date construction / Date.now() advances the wall
// clock by 1ms, matching iv8's logical time. With system time V8's intrinsic
// Date is kept.
void LogicalDateNow(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  const double now = env ? env->NextDateMillis() : EpochMs();
  info.GetReturnValue().Set(v8::Number::New(iso, now));
}

void LogicalDateCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  if (!info.IsConstructCall()) {
    v8::Local<v8::Value> date;
    if (!v8::Date::New(ctx, env->NextDateMillis()).ToLocal(&date)) return;
    v8::Local<v8::String> text;
    if (date->ToString(ctx).ToLocal(&text)) info.GetReturnValue().Set(text);
    return;
  }
  if (info.Length() == 0) {
    v8::Local<v8::Value> now_date;
    if (v8::Date::New(ctx, env->NextDateMillis()).ToLocal(&now_date)) {
      info.GetReturnValue().Set(now_date);
    }
    return;
  }
  if (env->real_date && !env->real_date->IsEmpty()) {
    std::vector<v8::Local<v8::Value>> argv;
    argv.reserve(static_cast<size_t>(info.Length()));
    for (int i = 0; i < info.Length(); ++i) argv.push_back(info[i]);
    v8::Local<v8::Object> instance;
    if (env->real_date->Get(iso)
            ->NewInstance(ctx, static_cast<int>(argv.size()), argv.data())
            .ToLocal(&instance)) {
      info.GetReturnValue().Set(instance);
    }
  }
}

void InstallLogicalDate(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                        v8::Local<v8::Object> global, ContextEnv* env) {
  if (!env->loop || !env->loop->IsLogical()) return;
  v8::Local<v8::Value> date_value;
  if (!global->Get(ctx, S(iso, "Date")).ToLocal(&date_value) ||
      !date_value->IsFunction()) {
    return;
  }
  v8::Local<v8::Function> real = date_value.As<v8::Function>();
  v8::Local<v8::Value> proto_value;
  if (!real->Get(ctx, S(iso, "prototype")).ToLocal(&proto_value) ||
      !proto_value->IsObject()) {
    return;
  }
  env->real_date = std::make_unique<v8::Global<v8::Function>>(iso, real);
  v8::Local<v8::Function> ctor =
      v8::Function::New(ctx, LogicalDateCtor,
                        v8::External::New(iso, env,
                                          v8::kExternalPointerTypeTagDefault),
                        7)
          .ToLocalChecked();
  ctor->SetName(V8Str(iso, "Date"));
  (void)ctor->Set(ctx, S(iso, "prototype"), proto_value);
  v8::Local<v8::Value> parse_value;
  if (real->Get(ctx, S(iso, "parse")).ToLocal(&parse_value)) {
    (void)ctor->Set(ctx, S(iso, "parse"), parse_value);
  }
  v8::Local<v8::Value> utc_value;
  if (real->Get(ctx, S(iso, "UTC")).ToLocal(&utc_value)) {
    (void)ctor->Set(ctx, S(iso, "UTC"), utc_value);
  }
  v8::Local<v8::Function> now =
      v8::Function::New(ctx, LogicalDateNow,
                        v8::External::New(iso, env,
                                          v8::kExternalPointerTypeTagDefault),
                        0)
          .ToLocalChecked();
  now->SetName(V8Str(iso, "now"));
  (void)ctor->Set(ctx, S(iso, "now"), now);
  v8::Local<v8::Object> proto = proto_value.As<v8::Object>();
  (void)proto->DefineOwnProperty(ctx, S(iso, "constructor"), ctor,
                                 static_cast<v8::PropertyAttribute>(
                                     v8::DontEnum));
  (void)global->Set(ctx, S(iso, "Date"), ctor);
}

// Native methods in Chrome are plain functions without an own `prototype`
// property (only constructors expose one). v8::Function::New always creates a
// prototype, which is observable from page scripts (e.g. prompt.prototype).
// This helper rebuilds a function from a FunctionTemplate with the prototype
// removed while forwarding calls to the original.
void ForwardNativeMethod(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (!info.Data()->IsExternal()) return;
  auto* original_global = static_cast<v8::Global<v8::Function>*>(
      info.Data().As<v8::External>()->Value(
          v8::kExternalPointerTypeTagDefault));
  if (!original_global || original_global->IsEmpty()) return;
  v8::Local<v8::Function> original = original_global->Get(iso);
  std::vector<v8::Local<v8::Value>> argv;
  argv.reserve(static_cast<size_t>(info.Length()));
  for (int i = 0; i < info.Length(); ++i) argv.push_back(info[i]);
  v8::TryCatch try_catch(iso);
  v8::Local<v8::Value> result;
  bool ok = false;
  if (info.IsConstructCall()) {
    v8::Local<v8::Object> instance;
    ok = original
             ->NewInstance(ctx, static_cast<int>(argv.size()), argv.data())
             .ToLocal(&instance);
    if (ok) result = instance;
  } else {
    ok = original
             ->Call(ctx, info.This(), static_cast<int>(argv.size()),
                    argv.data())
             .ToLocal(&result);
  }
  if (try_catch.HasCaught()) {
    if (!try_catch.HasTerminated()) try_catch.ReThrow();
    return;
  }
  if (ok) info.GetReturnValue().Set(result);
}

v8::Local<v8::Function> MakePlainNative(v8::Local<v8::Context> ctx,
                                        ContextEnv* env,
                                        v8::Local<v8::Function> original,
                                        const std::string& name, int length) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  auto wrapped = std::make_unique<v8::Global<v8::Function>>(iso, original);
  auto* raw = wrapped.get();
  env->wrapped.push_back(std::move(wrapped));
  v8::Local<v8::FunctionTemplate> tpl = v8::FunctionTemplate::New(
      iso, ForwardNativeMethod,
      v8::External::New(iso, raw, v8::kExternalPointerTypeTagDefault),
      v8::Local<v8::Signature>(), length);
  tpl->RemovePrototype();
  v8::Local<v8::Function> fn = tpl->GetFunction(ctx).ToLocalChecked();
  fn->SetName(V8Str(iso, name));
  return fn;
}

void ToolNativeMethod(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || info.Length() < 1 || !info[0]->IsFunction()) {
    info.GetReturnValue().Set(info.Length() >= 1 ? info[0]
                                                 : v8::Undefined(iso));
    return;
  }
  v8::Local<v8::Function> original = info[0].As<v8::Function>();
  std::string name;
  if (info.Length() >= 2 && info[1]->IsString()) {
    v8::String::Utf8Value text(iso, info[1]);
    if (*text) name = *text;
  }
  if (name.empty()) {
    v8::Local<v8::Value> nv;
    if (original->Get(ctx, S(iso, "name")).ToLocal(&nv) && nv->IsString()) {
      v8::String::Utf8Value text(iso, nv);
      if (*text) name = *text;
    }
  }
  int length = 0;
  v8::Local<v8::Value> lv;
  if (info.Length() >= 3 && info[2]->IsNumber()) {
    length = static_cast<int>(info[2]->Uint32Value(ctx).FromMaybe(0));
  } else if (original->Get(ctx, S(iso, "length")).ToLocal(&lv) &&
             lv->IsNumber()) {
    length = static_cast<int>(lv->Uint32Value(ctx).FromMaybe(0));
  }
  info.GetReturnValue().Set(MakePlainNative(ctx, env, original, name, length));
}

// Chrome exposes WebIDL operations / global functions without an own
// `prototype`. Strip it from lowercase-named global functions (constructors are
// capitalized; a few webkit* aliases are excluded explicitly).
void StripMethodPrototypes(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                           v8::Local<v8::Object> global, ContextEnv* env) {
  static const char* kKeepConstructors[] = {
      "webkitURL", "webkitAudioContext", "webkitOfflineAudioContext",
      "webkitMediaStream", "webkitRTCPeerConnection", "webkitSpeechRecognition",
      "webkitSpeechGrammar", "webkitMediaRecorder", "webkitMediaSource"};
  v8::Local<v8::Array> names = global->GetOwnPropertyNames(ctx).ToLocalChecked();
  for (uint32_t i = 0; i < names->Length(); ++i) {
    v8::Local<v8::Value> key;
    if (!names->Get(ctx, i).ToLocal(&key) || !key->IsString()) continue;
    v8::String::Utf8Value key_text(iso, key);
    if (!*key_text) continue;
    std::string name = *key_text;
    if (name.empty()) continue;
    if (name[0] < 'a' || name[0] > 'z') continue;
    bool keep = false;
    for (const char* k : kKeepConstructors) {
      if (name == k) {
        keep = true;
        break;
      }
    }
    if (keep) continue;
    v8::Local<v8::Value> value;
    if (!global->Get(ctx, key).ToLocal(&value) || !value->IsFunction()) {
      continue;
    }
    v8::Local<v8::Function> fn = value.As<v8::Function>();
    v8::Local<v8::Value> proto;
    if (!fn->Get(ctx, S(iso, "prototype")).ToLocal(&proto) ||
        !proto->IsObject()) {
      continue;
    }
    int length = 0;
    v8::Local<v8::Value> lv;
    if (fn->Get(ctx, S(iso, "length")).ToLocal(&lv) && lv->IsNumber()) {
      length = static_cast<int>(lv->Uint32Value(ctx).FromMaybe(0));
    }
    v8::Local<v8::Function> wrapper =
        MakePlainNative(ctx, env, fn, name, length);
    (void)global->Set(ctx, key, wrapper);
  }
}

v8::Intercepted GlobalNamedGetter(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (!property->IsString()) return v8::Intercepted::kNo;
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  if (!*key) return v8::Intercepted::kNo;
  v8::Local<v8::Value> value = env->dom->LookupWindowNamedProperty(*key);
  if (value.IsEmpty() || value->IsUndefined()) {
    return v8::Intercepted::kNo;
  }
  info.GetReturnValue().Set(value);
  return v8::Intercepted::kYes;
}

v8::Intercepted GlobalNamedQuery(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Integer>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (!property->IsString()) return v8::Intercepted::kNo;
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  if (!*key) return v8::Intercepted::kNo;
  v8::Local<v8::Value> value = env->dom->LookupWindowNamedProperty(*key);
  if (value.IsEmpty() || value->IsUndefined()) {
    return v8::Intercepted::kNo;
  }
  info.GetReturnValue().Set(v8::Integer::New(
      iso, static_cast<int>(v8::PropertyAttribute::DontEnum)));
  return v8::Intercepted::kYes;
}

v8::Intercepted GlobalNamedSetter(
    v8::Local<v8::Name> property, v8::Local<v8::Value> value,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  return v8::Intercepted::kNo;
}

v8::Intercepted GlobalNamedDeleter(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  return v8::Intercepted::kNo;
}

void GlobalNamedEnumerator(const v8::PropertyCallbackInfo<v8::Array>& info) {
  info.GetReturnValue().Set(v8::Array::New(info.GetIsolate(), 0));
}

void InstallGlobalNamedPropertyHandler(
    v8::Isolate* iso, v8::Local<v8::ObjectTemplate> global_template) {
  global_template->SetHandler(v8::NamedPropertyHandlerConfiguration(
      GlobalNamedGetter, GlobalNamedSetter, GlobalNamedQuery,
      GlobalNamedDeleter, GlobalNamedEnumerator, v8::Local<v8::Value>(),
      v8::PropertyHandlerFlags::kOnlyInterceptStrings));
}

#include "src/env/compat_shims.inc"

void InstallCompatShims(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                        ContextEnv* env) {
  if (!env) return;
  std::string ns = env->tool_namespace;
  std::string lit = "\"";
  for (char c : ns) {
    if (c == '\\' || c == '"') lit += '\\';
    lit += c;
  }
  lit += "\"";
  std::string script_text = kCompatBootstrap;
  const std::string marker = "__LENGJING_ENGINE_TOOL_LITERAL__";
  const size_t pos = script_text.find(marker);
  if (pos != std::string::npos) {
    script_text.replace(pos, marker.size(), lit);
  }
  v8::TryCatch tc(iso);
  v8::Local<v8::Script> script;
  if (v8::Script::Compile(ctx, V8Str(iso, script_text)).ToLocal(&script)) {
    v8::Local<v8::Value> result;
    (void)script->Run(ctx).ToLocal(&result);
  }
}

void InstallEnvironment(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                        const std::string& tool_namespace, ContextEnv* env) {
  env->tool_namespace = tool_namespace;
  v8::Local<v8::Object> global = ctx->Global();
  global
      ->SetPrivate(ctx, EnvKey(iso),
                   v8::External::New(iso, env,
                                     v8::kExternalPointerTypeTagDefault))
      .Check();
  global->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "Window"))
      .Check();

  AddWindowSelfAccessor(ctx, global, "window");
  AddWindowSelfAccessor(ctx, global, "self");
  AddWindowAccessor(ctx, global, "name", "window.name", true);
  Set(ctx, global, "customElements", MakeCustomElements(ctx, iso));
  AddWindowAccessor(ctx, global, "status", "window.status", true);
  AddWindowAccessor(ctx, global, "closed", "window.closed", false);
  AddWindowSelfAccessor(ctx, global, "top");
  AddWindowSelfAccessor(ctx, global, "parent");
  AddWindowSelfAccessor(ctx, global, "frames");
  AddWindowValueAccessor(ctx, global, "length", v8::Integer::New(iso, 0));
  Set(ctx, global, "globalThis", global);
  AddWindowValueAccessor(ctx, global, "opener", v8::Null(iso));
  AddWindowValueAccessor(ctx, global, "frameElement", v8::Null(iso));
  Set(ctx, global, "locationbar", MakeBarProp(ctx, iso));
  Set(ctx, global, "menubar", MakeBarProp(ctx, iso));
  Set(ctx, global, "personalbar", MakeBarProp(ctx, iso));
  Set(ctx, global, "scrollbars", MakeBarProp(ctx, iso));
  Set(ctx, global, "statusbar", MakeBarProp(ctx, iso));
  Set(ctx, global, "toolbar", MakeBarProp(ctx, iso));
  Set(ctx, global, "external", MakeExternal(ctx, iso));
  Set(ctx, global, "chrome", v8::Object::New(iso));

  AddWindowAccessor(ctx, global, "innerWidth", "window.innerWidth", true);
  AddWindowAccessor(ctx, global, "innerHeight", "window.innerHeight", true);
  AddWindowAccessor(ctx, global, "outerWidth", "window.outerWidth", true);
  AddWindowAccessor(ctx, global, "outerHeight", "window.outerHeight", true);
  AddWindowAccessor(ctx, global, "screenX", "window.screenX", true);
  AddWindowAccessor(ctx, global, "screenY", "window.screenY", true);
  AddWindowAccessor(ctx, global, "screenLeft", "window.screenX", true);
  AddWindowAccessor(ctx, global, "screenTop", "window.screenY", true);
  AddWindowAccessor(ctx, global, "scrollX", "window.scrollX", true);
  AddWindowAccessor(ctx, global, "scrollY", "window.scrollY", true);
  AddWindowAccessor(ctx, global, "pageXOffset", "window.scrollX", true);
  AddWindowAccessor(ctx, global, "pageYOffset", "window.scrollY", true);
  AddWindowAccessor(ctx, global, "devicePixelRatio", "window.devicePixelRatio",
                    true);
  {
    v8::Local<v8::Function> secure =
        v8::Function::New(ctx, SecureContextGetter).ToLocalChecked();
    secure->SetName(V8Str(iso, "get isSecureContext"));
    global->SetAccessorProperty(S(iso, "isSecureContext"), secure);
  }
  AddWindowAccessor(ctx, global, "crossOriginIsolated",
                    "window.crossOriginIsolated", false);
  // V8 exposes SharedArrayBuffer unconditionally; Chromium only exposes it to
  // cross-origin-isolated documents.  Hide it to match the profile.
  if (!env->profile.Boolean("window.crossOriginIsolated", false)) {
    global->Set(ctx, S(iso, "SharedArrayBuffer"), v8::Undefined(iso)).Check();
  }
  AddWindowAccessor(ctx, global, "originAgentCluster",
                    "window.originAgentCluster", false);

  // Navigator
  v8::Local<v8::FunctionTemplate> nav_tpl = v8::FunctionTemplate::New(iso);
  nav_tpl->SetClassName(S(iso, "Navigator"));
  v8::Local<v8::ObjectTemplate> nav_proto = nav_tpl->PrototypeTemplate();
  for (const char* name :
       {"userAgent", "appVersion", "platform", "vendor", "vendorSub",
        "product", "productSub", "appName", "appCodeName", "language",
        "languages", "hardwareConcurrency", "deviceMemory", "maxTouchPoints",
        "webdriver", "onLine", "cookieEnabled", "pdfViewerEnabled",
        "doNotTrack", "plugins", "mimeTypes", "userAgentData", "connection"}) {
    AddAccessor(ctx, nav_proto, name, std::string("navigator.") + name);
  }
  nav_proto->Set(v8::Symbol::GetToStringTag(iso), V8Str(iso, "Navigator"),
                 v8::PropertyAttribute::DontEnum);
  v8::Local<v8::Function> nav_ctor =
      nav_tpl->GetFunction(ctx).ToLocalChecked();
  v8::Local<v8::Object> navigator = nav_ctor->NewInstance(ctx).ToLocalChecked();
  global->DefineOwnProperty(ctx, V8Str(iso, "Navigator"), nav_ctor,
                            v8::PropertyAttribute::DontEnum)
      .Check();
  AddWindowValueAccessor(ctx, global, "navigator", navigator);

  // Screen
  v8::Local<v8::FunctionTemplate> screen_ctor_tpl =
      v8::FunctionTemplate::New(iso);
  screen_ctor_tpl->SetClassName(S(iso, "Screen"));
  v8::Local<v8::ObjectTemplate> screen_proto =
      screen_ctor_tpl->PrototypeTemplate();
  for (const char* name :
       {"width", "height", "availWidth", "availHeight", "availLeft", "availTop",
        "colorDepth", "pixelDepth", "isExtended", "orientation"}) {
    AddAccessor(ctx, screen_proto, name, std::string("screen.") + name);
  }
  screen_proto->Set(v8::Symbol::GetToStringTag(iso), V8Str(iso, "Screen"),
                    v8::PropertyAttribute::DontEnum);
  v8::Local<v8::Object> screen = screen_ctor_tpl->GetFunction(ctx)
                                     .ToLocalChecked()
                                     ->NewInstance(ctx)
                                     .ToLocalChecked();
  global->DefineOwnProperty(ctx, V8Str(iso, "Screen"),
                            screen_ctor_tpl->GetFunction(ctx).ToLocalChecked(),
                            v8::PropertyAttribute::DontEnum)
      .Check();
  AddWindowValueAccessor(ctx, global, "screen", screen);

  // Location
  v8::Local<v8::FunctionTemplate> loc_ctor_tpl = v8::FunctionTemplate::New(iso);
  loc_ctor_tpl->SetClassName(S(iso, "Location"));
  v8::Local<v8::ObjectTemplate> loc_proto = loc_ctor_tpl->PrototypeTemplate();
  for (const char* name : {"href", "origin", "protocol", "host", "hostname",
                           "port", "pathname", "search", "hash"}) {
    AddAccessor(ctx, loc_proto, name, std::string("location.") + name);
  }
  loc_proto->Set(v8::Symbol::GetToStringTag(iso), V8Str(iso, "Location"),
                 v8::PropertyAttribute::DontEnum);
  SetMethod(loc_proto, iso, "toString", LocationToString);
  SetMethod(loc_proto, iso, "assign", LocationAssign);
  SetMethod(loc_proto, iso, "replace", LocationAssign);
  SetMethod(loc_proto, iso, "reload", LocationReload);
  v8::Local<v8::Object> location = loc_ctor_tpl->GetFunction(ctx)
                                       .ToLocalChecked()
                                       ->NewInstance(ctx)
                                       .ToLocalChecked();
  global->DefineOwnProperty(ctx, V8Str(iso, "Location"),
                            loc_ctor_tpl->GetFunction(ctx).ToLocalChecked(),
                            v8::PropertyAttribute::DontEnum)
      .Check();
  AddWindowValueAccessor(ctx, global, "location", location);

  // Document
  v8::Local<v8::FunctionTemplate> doc_ctor_tpl = v8::FunctionTemplate::New(iso);
  doc_ctor_tpl->SetClassName(S(iso, "Document"));
  v8::Local<v8::ObjectTemplate> doc_proto = doc_ctor_tpl->PrototypeTemplate();
  AddCookieAccessor(ctx, doc_proto);
  for (const char* name : {"URL", "documentURI", "readyState", "title",
                           "domain", "referrer", "visibilityState", "dir",
                           "designMode", "wasDiscarded", "prerendering",
                           "lastModified", "characterSet", "charset",
                           "contentType"}) {
    const std::string path =
        (std::string(name) == "URL" || std::string(name) == "documentURI")
            ? "location.href"
            : std::string("document.") + name;
    AddAccessor(ctx, doc_proto, name, path);
  }
  doc_proto->Set(v8::Symbol::GetToStringTag(iso), V8Str(iso, "Document"),
                 v8::PropertyAttribute::DontEnum);
  SetMethod(doc_proto, iso, "createElement", CreateElement, 1);
  SetMethod(doc_proto, iso, "createTextNode", CreateTextNode, 1);
  SetMethod(doc_proto, iso, "getElementById", GetElementById, 1);
  SetMethod(doc_proto, iso, "querySelector", QuerySelector, 1);
  SetMethod(doc_proto, iso, "querySelectorAll", QuerySelectorAll, 1);
  SetMethod(doc_proto, iso, "write", DocumentWrite, 1);
  SetMethod(doc_proto, iso, "writeln", DocumentWrite, 1);
  SetMethod(doc_proto, iso, "addEventListener", Noop, 2);
  SetMethod(doc_proto, iso, "removeEventListener", Noop, 2);
  SetMethod(doc_proto, iso, "dispatchEvent", NoopTrue, 1);
  v8::Local<v8::Object> document = doc_ctor_tpl->GetFunction(ctx)
                                       .ToLocalChecked()
                                       ->NewInstance(ctx)
                                       .ToLocalChecked();
  v8::Local<v8::Object> documentElement = MakeElement(ctx);
  Set(ctx, documentElement, "tagName", v8::String::NewFromUtf8Literal(iso, "HTML"));
  Set(ctx, documentElement, "nodeName", v8::String::NewFromUtf8Literal(iso, "HTML"));
  v8::Local<v8::Object> body = MakeElement(ctx);
  Set(ctx, body, "tagName", v8::String::NewFromUtf8Literal(iso, "BODY"));
  Set(ctx, body, "nodeName", v8::String::NewFromUtf8Literal(iso, "BODY"));
  v8::Local<v8::Object> head = MakeElement(ctx);
  Set(ctx, head, "tagName", v8::String::NewFromUtf8Literal(iso, "HEAD"));
  Set(ctx, head, "nodeName", v8::String::NewFromUtf8Literal(iso, "HEAD"));
  Set(ctx, document, "documentElement", documentElement);
  Set(ctx, document, "body", body);
  Set(ctx, document, "head", head);
  Set(ctx, global, "document", document);

  // History
  v8::Local<v8::Object> history = v8::Object::New(iso);
  history->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "History"))
      .Check();
  Set(ctx, history, "length", v8::Integer::New(iso, 1));
  Set(ctx, history, "state", v8::Null(iso));
  Set(ctx, history, "scrollRestoration",
      v8::String::NewFromUtf8Literal(iso, "auto"));
  Set(ctx, history, "pushState",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, history, "replaceState",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, history, "back", v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, history, "forward", v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, history, "go", v8::Function::New(ctx, Noop).ToLocalChecked());
  AddWindowValueAccessor(ctx, global, "history", history);

  // Performance
  v8::Local<v8::Object> performance = v8::Object::New(iso);
  performance
      ->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "Performance"))
      .Check();
  Set(ctx, performance, "now",
      v8::Function::New(ctx, PerformanceNow).ToLocalChecked());
  Set(ctx, performance, "timeOrigin", v8::Number::New(iso, EpochMs()));
  Set(ctx, performance, "mark",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, performance, "measure",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, performance, "clearMarks",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, performance, "clearMeasures",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  v8::Local<v8::Object> memory = v8::Object::New(iso);
  Set(ctx, memory, "usedJSHeapSize", v8::Number::New(iso, 5765120.0));
  Set(ctx, memory, "totalJSHeapSize", v8::Number::New(iso, 6991872.0));
  Set(ctx, memory, "jsHeapSizeLimit", v8::Number::New(iso, 4294705152.0));
  Set(ctx, performance, "memory", memory);
  AddWindowValueAccessor(ctx, global, "performance", performance);

  // Crypto
  v8::Local<v8::Object> crypto = v8::Object::New(iso);
  crypto->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "Crypto"))
      .Check();
  Set(ctx, crypto, "getRandomValues",
      v8::Function::New(ctx, CryptoGetRandomValues).ToLocalChecked());
  Set(ctx, crypto, "randomUUID",
      v8::Function::New(ctx, CryptoRandomUUID).ToLocalChecked());
  AddWindowValueAccessor(ctx, global, "crypto", crypto);

  // Storage (Chrome Storage named-property interface)
  v8::Local<v8::FunctionTemplate> storage_tpl =
      v8::FunctionTemplate::New(iso);
  storage_tpl->SetClassName(S(iso, "Storage"));
  v8::Local<v8::ObjectTemplate> storage_proto =
      storage_tpl->PrototypeTemplate();
  SetMethod(storage_proto, iso, "getItem", StorageGetItem, 1);
  SetMethod(storage_proto, iso, "setItem", StorageSetItem, 2);
  SetMethod(storage_proto, iso, "removeItem", StorageRemoveItem, 1);
  SetMethod(storage_proto, iso, "clear", StorageClear, 0);
  SetMethod(storage_proto, iso, "key", StorageKey, 1);
  {
    v8::Local<v8::FunctionTemplate> length_getter =
        v8::FunctionTemplate::New(iso, StorageLengthGetter);
    length_getter->SetClassName(V8Str(iso, "get length"));
    storage_proto->SetAccessorProperty(S(iso, "length"), length_getter);
  }
  storage_proto->Set(v8::Symbol::GetToStringTag(iso), V8Str(iso, "Storage"),
                     v8::PropertyAttribute::DontEnum);
  v8::Local<v8::ObjectTemplate> storage_instance =
      storage_tpl->InstanceTemplate();
  storage_instance->SetHandler(v8::NamedPropertyHandlerConfiguration(
      StorageNamedGetter, StorageNamedSetter, StorageNamedQuery,
      StorageNamedDeleter, StorageNamedEnumerator, v8::Local<v8::Value>(),
      v8::PropertyHandlerFlags::kOnlyInterceptStrings));
  auto make_storage = [&](bool session) {
    v8::Local<v8::Object> o =
        storage_instance->NewInstance(ctx).ToLocalChecked();
    o->SetPrivate(ctx, SessionKey(iso), v8::Boolean::New(iso, session))
        .Check();
    return o;
  };
  AddWindowValueAccessor(ctx, global, "localStorage", make_storage(false));
  AddWindowValueAccessor(ctx, global, "sessionStorage", make_storage(true));
  Set(ctx, global, "Storage",
      storage_tpl->GetFunction(ctx).ToLocalChecked());

  // Console
  v8::Local<v8::Object> console = v8::Object::New(iso);
  for (const char* name :
       {"log", "info", "warn", "error", "debug", "trace", "dir", "table",
        "group", "groupCollapsed", "groupEnd", "time", "timeEnd", "count",
        "assert", "clear"}) {
    Set(ctx, console, name, Native(ctx, name, Noop));
  }
  Set(ctx, global, "console", console);

  // Timers / microtasks
  Set(ctx, global, "setTimeout", Native(ctx, "setTimeout", SetTimeoutFn));
  Set(ctx, global, "prompt", Native(ctx, "prompt", PromptNull));
  Set(ctx, global, "setInterval", Native(ctx, "setInterval", SetIntervalFn));
  Set(ctx, global, "requestAnimationFrame",
      Native(ctx, "requestAnimationFrame", RequestAnimationFrameFn));
  Set(ctx, global, "requestIdleCallback",
      Native(ctx, "requestIdleCallback", RequestIdleCallbackFn));
  Set(ctx, global, "clearTimeout", Native(ctx, "clearTimeout", ClearTimerFn));
  Set(ctx, global, "clearInterval",
      Native(ctx, "clearInterval", ClearTimerFn));
  Set(ctx, global, "cancelAnimationFrame",
      Native(ctx, "cancelAnimationFrame", ClearTimerFn));
  Set(ctx, global, "cancelIdleCallback",
      Native(ctx, "cancelIdleCallback", ClearTimerFn));
  Set(ctx, global, "queueMicrotask",
      Native(ctx, "queueMicrotask", QueueMicrotaskFn));
  Set(ctx, global, "btoa", Native(ctx, "btoa", Btoa, 1));
  Set(ctx, global, "atob", Native(ctx, "atob", Atob, 1));

  // Event handler attributes (window.onabort ... window.onwheel), like Chrome.
  for (const char* name :
       {"onabort", "onafterprint", "onanimationcancel", "onanimationend",
        "onanimationiteration", "onanimationstart", "onappinstalled",
        "onauxclick", "onbeforeinput", "onbeforeinstallprompt",
        "onbeforematch", "onbeforeprint", "onbeforetoggle", "onbeforeunload",
        "onbeforexrselect", "onblur", "oncancel", "oncanplay",
        "oncanplaythrough", "onchange", "onclick", "onclose",
        "oncontentvisibilityautostatechange", "oncontextlost", "oncontextmenu",
        "oncontextrestored", "oncuechange", "ondblclick", "ondevicemotion",
        "ondeviceorientation", "ondeviceorientationabsolute", "ondrag",
        "ondragend", "ondragenter", "ondragleave", "ondragover", "ondragstart",
        "ondrop", "ondurationchange", "onemptied", "onended", "onerror",
        "onfocus", "onformdata", "ongotpointercapture", "onhashchange",
        "oninput", "oninvalid", "onkeydown", "onkeypress", "onkeyup",
        "onlanguagechange", "onload", "onloadeddata", "onloadedmetadata",
        "onloadstart", "onlostpointercapture", "onmessage", "onmessageerror",
        "onmousedown", "onmouseenter", "onmouseleave", "onmousemove",
        "onmouseout", "onmouseover", "onmouseup", "onmousewheel", "onoffline",
        "ononline", "onpagehide", "onpagereveal", "onpageshow", "onpageswap",
        "onpause", "onplay", "onplaying", "onpointercancel", "onpointerdown",
        "onpointerenter", "onpointerleave", "onpointermove", "onpointerout",
        "onpointerover", "onpointerrawupdate", "onpointerup", "onpopstate",
        "onprogress", "onratechange", "onrejectionhandled", "onreset",
        "onresize", "onscroll", "onscrollend", "onsearch",
        "onsecuritypolicyviolation", "onseeked", "onseeking", "onselect",
        "onselectionchange", "onselectstart", "onslotchange", "onstalled",
        "onstorage", "onsubmit", "onsuspend", "ontimeupdate", "ontoggle",
        "ontransitioncancel", "ontransitionend", "ontransitionrun",
        "ontransitionstart", "onunhandledrejection", "onunload",
        "onvolumechange", "onwaiting", "onwebkitanimationend",
        "onwebkitanimationiteration", "onwebkitanimationstart",
        "onwebkittransitionend", "onwheel"}) {
    AddWindowEventHandler(ctx, global, name);
  }

  // FileSystem constants and a few standard globals Chrome keeps on window.
  {
    auto readonly = [&](const char* name, v8::Local<v8::Value> value) {
      global
          ->DefineOwnProperty(ctx, S(iso, name), value,
                              v8::PropertyAttribute::DontEnum)
          .Check();
    };
    readonly("TEMPORARY", v8::Integer::New(iso, 0));
    readonly("PERSISTENT", v8::Integer::New(iso, 1));
    readonly("reportError", Native(ctx, "reportError", Noop, 1));
    readonly("CompressionStream",
             MakeInterfaceStub(ctx, "CompressionStream"));
    readonly("DecompressionStream",
             MakeInterfaceStub(ctx, "DecompressionStream"));
    readonly("TextEncoderStream",
             MakeInterfaceStub(ctx, "TextEncoderStream"));
    readonly("TextDecoderStream",
             MakeInterfaceStub(ctx, "TextDecoderStream"));
  }

  // Window methods
  Set(ctx, global, "open", Native(ctx, "open", Noop, 0));
  Set(ctx, global, "close", Native(ctx, "close", Noop, 0));
  Set(ctx, global, "focus", Native(ctx, "focus", Noop, 0));
  Set(ctx, global, "blur", Native(ctx, "blur", Noop, 0));
  Set(ctx, global, "scrollTo", Native(ctx, "scrollTo", Noop, 0));
  Set(ctx, global, "scrollBy", Native(ctx, "scrollBy", Noop, 0));
  Set(ctx, global, "postMessage", Native(ctx, "postMessage", Noop, 1));
  Set(ctx, global, "matchMedia", Native(ctx, "matchMedia", MatchMedia, 1));
  Set(ctx, global, "getComputedStyle",
      Native(ctx, "getComputedStyle", GetComputedStyle, 1));

  // Event constructor
  v8::Local<v8::FunctionTemplate> event_tpl =
      v8::FunctionTemplate::New(iso, EventCtor);
  event_tpl->SetClassName(S(iso, "Event"));
  Set(ctx, global, "Event", event_tpl->GetFunction(ctx).ToLocalChecked());

  // MessageChannel
  v8::Local<v8::FunctionTemplate> message_channel_tpl =
      v8::FunctionTemplate::New(iso, MessageChannelCtor);
  message_channel_tpl->SetClassName(S(iso, "MessageChannel"));
  Set(ctx, global, "MessageChannel",
      message_channel_tpl->GetFunction(ctx).ToLocalChecked());

  // chrome object
  v8::Local<v8::Object> chrome = v8::Object::New(iso);
  v8::Local<v8::Object> load_times = v8::Object::New(iso);
  SetFromProfile(ctx, load_times, env->profile, "navigationType",
                 "chrome.loadTimes.navigationType");
  SetFromProfile(ctx, load_times, env->profile, "npnNegotiatedProtocol",
                 "chrome.loadTimes.npnNegotiatedProtocol");
  SetFromProfile(ctx, load_times, env->profile, "connectionInfo",
                 "chrome.loadTimes.connectionInfo");
  SetFromProfile(ctx, load_times, env->profile, "wasFetchedViaSpdy",
                 "chrome.loadTimes.wasFetchedViaSpdy");
  SetFromProfile(ctx, load_times, env->profile, "wasNpnNegotiated",
                 "chrome.loadTimes.wasNpnNegotiated");
  SetFromProfile(ctx, load_times, env->profile,
                 "wasAlternateProtocolAvailable",
                 "chrome.loadTimes.wasAlternateProtocolAvailable");
  SetFromProfile(ctx, load_times, env->profile, "requestTime",
                 "chrome.loadTimes.requestTime");
  SetFromProfile(ctx, load_times, env->profile, "startLoadTime",
                 "chrome.loadTimes.startLoadTime");
  SetFromProfile(ctx, load_times, env->profile, "commitLoadTime",
                 "chrome.loadTimes.commitLoadTime");
  SetFromProfile(ctx, load_times, env->profile, "finishLoadTime",
                 "chrome.loadTimes.finishLoadTime");
  SetFromProfile(ctx, load_times, env->profile, "finishDocumentLoadTime",
                 "chrome.loadTimes.finishDocumentLoadTime");
  SetFromProfile(ctx, load_times, env->profile, "finishDocumentLoadTime",
                 "chrome.loadTimes.finishDocumentLoadTime");
  v8::Local<v8::Value> value;
  for (const char* key :
       {"requestTime", "startLoadTime", "commitLoadTime",
        "finishDocumentLoadTime", "finishLoadTime", "firstPaintTime",
        "firstPaintAfterLoadTime"}) {
    if (load_times->Get(ctx, S(iso, key)).ToLocal(&value) &&
        value->IsUndefined()) {
      Set(ctx, load_times, key, v8::Number::New(iso, 0.0));
    }
  }
  if (load_times->Get(ctx, S(iso, "navigationType")).ToLocal(&value) &&
      value->IsUndefined()) {
    Set(ctx, load_times, "navigationType", V8Str(iso, "navigate"));
  }
  if (load_times->Get(ctx, S(iso, "npnNegotiatedProtocol")).ToLocal(&value) &&
      value->IsUndefined()) {
    Set(ctx, load_times, "npnNegotiatedProtocol", V8Str(iso, "h2"));
  }
  if (load_times->Get(ctx, S(iso, "connectionInfo")).ToLocal(&value) &&
      value->IsUndefined()) {
    Set(ctx, load_times, "connectionInfo", V8Str(iso, "h2"));
  }
  v8::Local<v8::Object> csi = v8::Object::New(iso);
  SetFromProfile(ctx, csi, env->profile, "startE", "chrome.csi.startE");
  SetFromProfile(ctx, csi, env->profile, "onloadT", "chrome.csi.onloadT");
  SetFromProfile(ctx, csi, env->profile, "pageT", "chrome.csi.pageT");
  const double origin_ms = EpochMs();
  Set(ctx, load_times, "requestTime",
      v8::Number::New(iso, origin_ms / 1000.0));
  Set(ctx, load_times, "startLoadTime",
      v8::Number::New(iso, origin_ms / 1000.0));
  Set(ctx, load_times, "commitLoadTime",
      v8::Number::New(iso, origin_ms / 1000.0 + 0.001));
  Set(ctx, load_times, "finishDocumentLoadTime",
      v8::Number::New(iso, origin_ms / 1000.0 + 0.004));
  Set(ctx, load_times, "finishLoadTime",
      v8::Number::New(iso, origin_ms / 1000.0 + 0.004));
  Set(ctx, load_times, "firstPaintTime",
      v8::Number::New(iso, origin_ms / 1000.0 + 0.002));
  Set(ctx, load_times, "firstPaintAfterLoadTime", v8::Number::New(iso, 0.0));
  Set(ctx, csi, "startE", v8::Number::New(iso, origin_ms));
  Set(ctx, csi, "onloadT", v8::Number::New(iso, origin_ms + 3.0));
  Set(ctx, csi, "pageT", v8::Number::New(iso, 3.0));
  Set(ctx, csi, "tran", v8::Number::New(iso, 15.0));
  auto make_returner = [&](v8::Local<v8::Object> value, const char* name) {
    v8::Local<v8::Function> fn =
        v8::Function::New(
            ctx,
            [](const v8::FunctionCallbackInfo<v8::Value>& info) {
              info.GetReturnValue().Set(info.Data());
            },
            value)
            .ToLocalChecked();
    fn->SetName(V8Str(iso, name));
    return fn;
  };
  Set(ctx, chrome, "loadTimes", make_returner(load_times, "loadTimes"));
  Set(ctx, chrome, "csi", make_returner(csi, "csi"));
  v8::Local<v8::Object> runtime = v8::Object::New(iso);
  Set(ctx, runtime, "id", V8Str(iso, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
  Set(ctx, runtime, "connect",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, runtime, "sendMessage",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  v8::Local<v8::Object> on_message = v8::Object::New(iso);
  Set(ctx, on_message, "addListener",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, runtime, "onMessage", on_message);
  v8::Local<v8::Object> app = v8::Object::New(iso);
  Set(ctx, app, "isInstalled", v8::Boolean::New(iso, false));
  Set(ctx, app, "installState", v8::Null(iso));
  Set(ctx, app, "runningState", v8::Null(iso));
  Set(ctx, app, "getIsInstalled",
      v8::Function::New(ctx, [](const v8::FunctionCallbackInfo<v8::Value>& info) {
        info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), false));
      }).ToLocalChecked());
  Set(ctx, app, "getDetails",
      v8::Function::New(ctx, [](const v8::FunctionCallbackInfo<v8::Value>& info) {
        info.GetReturnValue().SetNull();
      }).ToLocalChecked());
  v8::Local<v8::Object> install_state = v8::Object::New(iso);
  Set(ctx, install_state, "DISABLED", V8Str(iso, "disabled"));
  Set(ctx, install_state, "INSTALLED", V8Str(iso, "installed"));
  Set(ctx, install_state, "NOT_INSTALLED", V8Str(iso, "not_installed"));
  Set(ctx, app, "InstallState", install_state);
  v8::Local<v8::Object> running_state = v8::Object::New(iso);
  Set(ctx, running_state, "CANNOT_RUN", V8Str(iso, "cannot_run"));
  Set(ctx, running_state, "READY_TO_RUN", V8Str(iso, "ready_to_run"));
  Set(ctx, running_state, "RUNNING", V8Str(iso, "running"));
  Set(ctx, app, "RunningState", running_state);
  Set(ctx, chrome, "app", app);
  Set(ctx, global, "chrome", chrome);

  // Window own-property surface that anti-bot shape probes look for.  Chrome
  // exposes these event-handler slots and constructors directly on the global
  // object; probes use window.hasOwnProperty(name) to fingerprint the browser.
  Set(ctx, global, "onmessage", v8::Null(iso));
  Set(ctx, global, "onerror", v8::Null(iso));
  Set(ctx, global, "webkitRequestFileSystem",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  auto add_window_ctor = [&](const char* name) {
    v8::Local<v8::FunctionTemplate> tpl = v8::FunctionTemplate::New(iso);
    tpl->SetClassName(S(iso, name));
    Set(ctx, global, name, tpl->GetFunction(ctx).ToLocalChecked());
  };
  for (const char* name :
       {"SourceBuffer", "OffscreenCanvasRenderingContext2D",
        "ScreenOrientation", "SpeechSynthesisUtterance", "MediaEncryptedEvent",
        "PerformancePaintTiming"}) {
    add_window_ctor(name);
  }

  // Tool object
  v8::Local<v8::Object> tool = v8::Object::New(iso);
  Set(ctx, tool, "data", v8::Object::New(iso));
  v8::Local<v8::Object> net_log = v8::Object::New(iso);
  Set(ctx, net_log, "entries", v8::Array::New(iso, 0));
  Set(ctx, tool, "netLog", net_log);
  v8::Local<v8::Object> event_loop = v8::Object::New(iso);
  Set(ctx, event_loop, "sleep",
      v8::Function::New(ctx, ToolLoopSleep).ToLocalChecked());
  Set(ctx, event_loop, "advance",
      v8::Function::New(ctx, ToolLoopAdvance).ToLocalChecked());
  Set(ctx, event_loop, "tick",
      v8::Function::New(ctx, ToolLoopTick).ToLocalChecked());
  Set(ctx, event_loop, "drain",
      v8::Function::New(ctx, ToolLoopDrain).ToLocalChecked());
  Set(ctx, event_loop, "drainMicrotasks",
      v8::Function::New(ctx, ToolLoopDrainMicrotasks).ToLocalChecked());
  Set(ctx, event_loop, "drainTimers",
      v8::Function::New(ctx, ToolLoopDrain).ToLocalChecked());
  Set(ctx, event_loop, "setAutoAdvanceStep",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, event_loop, "setDateAdvanceStep",
      v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, tool, "eventLoop", event_loop);
  v8::Local<v8::Object> page = v8::Object::New(iso);
  Set(ctx, page, "load",
      v8::Function::New(ctx, ToolPageLoad).ToLocalChecked());
  Set(ctx, page, "navigation",
      v8::Function::New(ctx, ToolPageNavigation).ToLocalChecked());
  Set(ctx, page, "clearNavigation",
      v8::Function::New(ctx, ToolPageClearNavigation).ToLocalChecked());
  Set(ctx, tool, "page", page);
  Set(ctx, tool, "cookieHeader",
      v8::Function::New(ctx, ToolCookieHeader).ToLocalChecked());
  Set(ctx, tool, "applyWindowSurface",
      v8::Function::New(ctx, ToolApplyWindowSurface).ToLocalChecked());
  v8::Local<v8::Object> input = v8::Object::New(iso);
  Set(ctx, input, "dispatchMouseEvent",
      v8::Function::New(ctx, ToolDispatchMouse).ToLocalChecked());
  Set(ctx, input, "dispatchPointerEvent",
      v8::Function::New(ctx, ToolDispatchPointer).ToLocalChecked());
  Set(ctx, tool, "input", input);
  Set(ctx, tool, "setCurrentScriptFor",
      v8::Function::New(ctx, ToolSetCurrentScriptFor).ToLocalChecked());
  Set(ctx, tool, "wrapNative",
      v8::Function::New(ctx, ToolWrapNative).ToLocalChecked());
  Set(ctx, tool, "nativeMethod",
      v8::Function::New(ctx, ToolNativeMethod).ToLocalChecked());
  Set(ctx, tool, "help", v8::Function::New(ctx, Noop).ToLocalChecked());
  Set(ctx, global, tool_namespace.c_str(), tool);

  // Real DOM, events, page.load and XHR recorder replace the M1 stubs.
  DomRuntime::Install(iso, ctx, env);

  // Logical time: Date.now()/new Date() advance 1ms per read like iv8.
  InstallLogicalDate(iso, ctx, global, env);

  // Align native method shape with Chrome: no own `prototype` on operations.
  StripMethodPrototypes(iso, ctx, global, env);

  // Browser compatibility shims: missing Web APIs, CSSStyleDeclaration,
  // getComputedStyle, and real iframe contentWindow behavior.
  InstallCompatShims(iso, ctx, env);
}
