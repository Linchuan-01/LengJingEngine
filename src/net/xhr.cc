#include "src/net/xhr.h"

#include <cctype>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include <v8.h>

#include "src/core/event_loop.h"
#include "src/dom/dom.h"
#include "src/env/environment.h"
#include "src/net/net_service.h"

namespace {

v8::Local<v8::String> S(v8::Isolate* iso, const char* s) {
  return v8::String::NewFromUtf8(iso, s, v8::NewStringType::kInternalized)
      .ToLocalChecked();
}

v8::Local<v8::String> V8Str(v8::Isolate* iso, const std::string& s) {
  return v8::String::NewFromUtf8(iso, s.data(), v8::NewStringType::kNormal,
                                 static_cast<int>(s.size()))
      .ToLocalChecked();
}

void Set(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
         const char* name, v8::Local<v8::Value> value) {
  obj->Set(ctx, S(v8::Isolate::GetCurrent(), name), value).Check();
}

std::string Utf8(v8::Isolate* iso, v8::Local<v8::Value> value) {
  v8::String::Utf8Value text(iso, value);
  return *text ? *text : std::string();
}

std::string Lower(std::string value) {
  for (char& c : value) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return value;
}

v8::Local<v8::Private> XhrKey(v8::Isolate* iso) {
  return v8::Private::ForApi(iso, S(iso, "lengjing_engine.xhr"));
}

XhrState* StateFor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Value> value;
  if (!info.This()->GetPrivate(ctx, XhrKey(iso)).ToLocal(&value) ||
      !value->IsExternal()) {
    return nullptr;
  }
  return static_cast<XhrState*>(
      value.As<v8::External>()->Value(
          v8::kExternalPointerTypeTagDefault));
}

void AddMethod(v8::Local<v8::ObjectTemplate> proto, v8::Isolate* iso,
               const char* name, v8::FunctionCallback callback,
               int length = 0) {
  v8::Local<v8::FunctionTemplate> fn =
      v8::FunctionTemplate::New(iso, callback, v8::Local<v8::Value>(),
                                v8::Local<v8::Signature>(), length);
  fn->SetClassName(S(iso, name));
  proto->Set(S(iso, name), fn);
}

void AddAccessor(v8::Local<v8::ObjectTemplate> proto, v8::Isolate* iso,
                 const char* name, v8::FunctionCallback getter,
                 v8::FunctionCallback setter = nullptr,
                 v8::Local<v8::Value> data = v8::Local<v8::Value>()) {
  v8::Local<v8::FunctionTemplate> get =
      v8::FunctionTemplate::New(iso, getter, data);
  get->SetClassName(S(iso, (std::string("get ") + name).c_str()));
  v8::Local<v8::FunctionTemplate> put;
  if (setter) {
    put = v8::FunctionTemplate::New(iso, setter, data);
    put->SetClassName(S(iso, (std::string("set ") + name).c_str()));
  }
  proto->SetAccessorProperty(S(iso, name), get, put);
}

void XhrCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  auto state = std::make_unique<XhrState>();
  XhrState* raw = state.get();
  env->xhr_states.push_back(std::move(state));
  info.This()
      ->SetPrivate(ctx, XhrKey(iso),
                   v8::External::New(iso, raw,
                                     v8::kExternalPointerTypeTagDefault))
      .Check();
  info.GetReturnValue().Set(info.This());
}

void XhrOpen(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  if (!state) return;
  v8::Isolate* iso = info.GetIsolate();
  if (info.Length() >= 1) state->method = Utf8(iso, info[0]);
  if (info.Length() >= 2) state->url = Utf8(iso, info[1]);
  state->async = true;
  if (info.Length() >= 3 && info[2]->IsBoolean()) {
    state->async = info[2]->BooleanValue(iso);
  }
  state->headers.clear();
  state->body.clear();
  state->ready_state = 1;
  state->status = 0;
  state->status_text.clear();
  state->response_text.clear();
  state->response_headers.clear();
  ContextEnv* env = GetEnv(iso);
  if (env) {
    if (env->net && state->net_id != 0) env->net->Cancel(state->net_id);
    if (env->loop && state->pending_id != 0) {
      env->loop->CancelNetPending(state->pending_id);
    }
  }
  state->net_id = 0;
  state->pending_id = 0;
}

void XhrSetRequestHeader(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  if (!state || info.Length() < 2) return;
  v8::Isolate* iso = info.GetIsolate();
  const std::string name = Utf8(iso, info[0]);
  const std::string value = Utf8(iso, info[1]);
  auto it = state->headers.find(name);
  if (it == state->headers.end()) {
    state->headers[name] = value;
  } else {
    it->second += ", " + value;
  }
}

void Fire(v8::Isolate* iso, v8::Local<v8::Context> ctx,
          v8::Local<v8::Object> self, XhrState* state,
          const std::string& type) {
  auto it = state->handlers.find("on" + type);
  if (it == state->handlers.end()) it = state->handlers.find(type);
  if (it == state->handlers.end() || it->second.IsEmpty()) return;
  v8::Local<v8::Value> handler = it->second.Get(iso);
  if (!handler->IsFunction()) return;
  v8::Local<v8::Object> event = v8::Object::New(iso);
  Set(ctx, event, "type", V8Str(iso, type));
  Set(ctx, event, "target", self);
  Set(ctx, event, "currentTarget", self);
  Set(ctx, event, "isTrusted", v8::Boolean::New(iso, true));
  Set(ctx, event, "defaultPrevented", v8::Boolean::New(iso, false));
  v8::Local<v8::Value> argv[] = {event};
  v8::TryCatch try_catch(iso);
  (void)handler.As<v8::Function>()->Call(ctx, self, 1, argv);
}

void XhrSend(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  XhrState* state = StateFor(info);
  if (!env || !state || !env->dom) return;

  if (info.Length() >= 1 && !info[0]->IsUndefined() && !info[0]->IsNull()) {
    state->body = Utf8(iso, info[0]);
  }

  v8::Local<v8::Object> entry = v8::Object::New(iso);
  Set(ctx, entry, "method", V8Str(iso, state->method));
  Set(ctx, entry, "url", V8Str(iso, state->url));
  v8::Local<v8::Object> headers = v8::Object::New(iso);
  for (const auto& kv : state->headers) {
    Set(ctx, headers, kv.first.c_str(), V8Str(iso, kv.second));
  }
  Set(ctx, entry, "headers", headers);
  const std::string resolved =
      env->dom ? env->dom->ResolveUrl(env->url, state->url) : state->url;
  Set(ctx, entry, "cookieHeader", V8Str(iso, env->CookieHeader(resolved)));
  Set(ctx, entry, "body", V8Str(iso, state->body));
  Set(ctx, entry, "async", v8::Boolean::New(iso, state->async));
  Set(ctx, entry, "time",
      v8::Number::New(iso, env->loop ? env->loop->Now() : 0.0));
  env->dom->RecordNetRequest(ctx, entry);

  if (env->real_network && env->net && state->async && env->loop_ref) {
    NetRequest request;
    request.method = state->method.empty() ? "GET" : state->method;
    request.url = resolved;
    request.body = state->body;
    request.headers = state->headers;
    const std::string cookie = env->CookieHeader(resolved);
    if (!cookie.empty()) request.headers["Cookie"] = cookie;
    state->response_headers.clear();
    auto self = std::make_shared<v8::Global<v8::Object>>(iso, info.This());
    auto loop = env->loop_ref;
    auto pending_id = std::make_shared<uint64_t>(0);
    *pending_id = loop->RegisterNetPending(
        [self, state, env, resolved, pending_id](const NetResponse& response) {
          if (*pending_id == 0 || state->pending_id != *pending_id) return;
          state->status = response.status;
          state->status_text = response.status_text;
          state->response_text = response.body;
          state->response_headers = response.headers;
          const bool failed = !response.error.empty();
          for (const auto& header : response.header_lines) {
            if (Lower(header.first) == "set-cookie") {
              env->SetCookie(
                  header.second,
                  response.url.empty() ? resolved : response.url);
            }
          }
          state->pending_id = 0;
          state->net_id = 0;
          state->ready_state = 4;
          v8::Isolate* loop_iso = v8::Isolate::GetCurrent();
          v8::HandleScope handle_scope(loop_iso);
          v8::Local<v8::Context> ctx = loop_iso->GetCurrentContext();
          v8::Local<v8::Object> obj = self->Get(loop_iso);
          Fire(loop_iso, ctx, obj, state, "readystatechange");
          if (failed) {
            Fire(loop_iso, ctx, obj, state, "error");
          } else {
            Fire(loop_iso, ctx, obj, state, "load");
          }
          Fire(loop_iso, ctx, obj, state, "loadend");
        });
    state->pending_id = *pending_id;
    std::weak_ptr<EventLoop> weak_loop = loop;
    auto request_id = std::make_shared<uint64_t>(0);
    *request_id = env->net->FetchAsync(
        request, env->profile.String("navigator.userAgent"),
        env->profile.String("navigator.language"),
        [weak_loop, pending_id](NetResponse response) {
          std::shared_ptr<EventLoop> loop = weak_loop.lock();
          if (!loop) return;
          const uint64_t id = *pending_id;
          if (id == 0) return;
          std::weak_ptr<EventLoop> weak = loop;
          loop->PostTaskThreadSafe(
              [weak, id, response = std::move(response)]() mutable {
                std::shared_ptr<EventLoop> target = weak.lock();
                if (!target) return;
                target->ResolveNetPending(id, std::move(response));
              });
        });
    state->net_id = *request_id;
    if (*request_id == 0) {
      loop->CancelNetPending(*pending_id);
      state->pending_id = 0;
    }
    return;
  }

  bool failed = false;
  state->response_headers.clear();
  if (env->real_network && env->net) {
    NetRequest request;
    request.method = state->method.empty() ? "GET" : state->method;
    request.url = resolved;
    request.body = state->body;
    request.headers = state->headers;
    const std::string cookie = env->CookieHeader(resolved);
    if (!cookie.empty()) request.headers["Cookie"] = cookie;
    NetResponse response =
        env->net->Fetch(request, env->profile.String("navigator.userAgent"),
                        env->profile.String("navigator.language"));
    failed = !response.error.empty();
    state->status = response.status;
    state->status_text = response.status_text;
    state->response_text = response.body;
    state->response_headers = response.headers;
    for (const auto& header : response.header_lines) {
      if (Lower(header.first) == "set-cookie") {
        env->SetCookie(header.second,
                       response.url.empty() ? resolved : response.url);
      }
    }
  } else {
    state->status = 200;
    state->status_text = "OK";
    state->response_text.clear();
  }
  state->ready_state = 4;

  auto self = std::make_shared<v8::Global<v8::Object>>(iso, info.This());
  auto fire_all = [iso, self, state, failed]() {
    v8::Local<v8::Context> local_ctx = iso->GetCurrentContext();
    v8::Local<v8::Object> obj = self->Get(iso);
    Fire(iso, local_ctx, obj, state, "readystatechange");
    if (failed) {
      Fire(iso, local_ctx, obj, state, "error");
    } else {
      Fire(iso, local_ctx, obj, state, "load");
    }
    Fire(iso, local_ctx, obj, state, "loadend");
  };
  if (state->async && env->loop) {
    env->loop->PostTask(fire_all);
  } else {
    fire_all();
  }
}

void XhrAbort(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  XhrState* state = StateFor(info);
  if (!state) return;
  ContextEnv* env = GetEnv(iso);
  if (state->net_id != 0 && env && env->net) {
    env->net->Cancel(state->net_id);
  }
  if (state->pending_id != 0 && env && env->loop) {
    env->loop->CancelNetPending(state->pending_id);
  }
  state->net_id = 0;
  state->pending_id = 0;
  state->ready_state = 0;
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  Fire(iso, ctx, info.This(), state, "abort");
  Fire(iso, ctx, info.This(), state, "loadend");
}

void XhrGetResponseHeader(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  XhrState* state = StateFor(info);
  if (!state || info.Length() < 1) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  auto it = state->response_headers.find(Lower(Utf8(iso, info[0])));
  if (it == state->response_headers.end()) {
    info.GetReturnValue().Set(v8::Null(iso));
  } else {
    info.GetReturnValue().Set(V8Str(iso, it->second));
  }
}

void XhrGetAllResponseHeaders(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  XhrState* state = StateFor(info);
  std::string out;
  if (state) {
    for (const auto& kv : state->response_headers) {
      out += kv.first + ": " + kv.second + "\r\n";
    }
  }
  info.GetReturnValue().Set(V8Str(iso, out));
}

void XhrReadyStateGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  info.GetReturnValue().Set(v8::Integer::New(
      info.GetIsolate(), state ? state->ready_state : 0));
}

void XhrStatusGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  info.GetReturnValue().Set(
      v8::Integer::New(info.GetIsolate(), state ? state->status : 0));
}

void XhrStatusTextGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  XhrState* state = StateFor(info);
  info.GetReturnValue().Set(
      V8Str(iso, state ? state->status_text : std::string()));
}

void XhrResponseTextGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  XhrState* state = StateFor(info);
  info.GetReturnValue().Set(
      V8Str(iso, state ? state->response_text : std::string()));
}

void XhrResponseGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrResponseTextGetter(info);
}

void XhrResponseTypeGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  XhrState* state = StateFor(info);
  info.GetReturnValue().Set(
      V8Str(iso, state ? state->response_type : std::string()));
}

void XhrResponseTypeSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  if (state && info.Length() >= 1) {
    state->response_type = Utf8(info.GetIsolate(), info[0]);
  }
}

void XhrWithCredentialsGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  info.GetReturnValue().Set(
      v8::Boolean::New(info.GetIsolate(), state && state->with_credentials));
}

void XhrWithCredentialsSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  if (state && info.Length() >= 1) {
    state->with_credentials = info[0]->BooleanValue(info.GetIsolate());
  }
}

void XhrTimeoutGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  info.GetReturnValue().Set(
      v8::Integer::New(info.GetIsolate(), state ? state->timeout : 0));
}

void XhrTimeoutSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  XhrState* state = StateFor(info);
  if (state && info.Length() >= 1 && info[0]->IsNumber()) {
    state->timeout = static_cast<int>(info[0].As<v8::Number>()->Value());
  }
}

void XhrHandlerGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  XhrState* state = StateFor(info);
  if (!state) return;
  v8::String::Utf8Value key(iso, info.Data());
  auto it = state->handlers.find(*key ? *key : "");
  if (it == state->handlers.end() || it->second.IsEmpty()) {
    info.GetReturnValue().Set(v8::Null(iso));
  } else {
    info.GetReturnValue().Set(it->second.Get(iso));
  }
}

void XhrHandlerSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  XhrState* state = StateFor(info);
  if (!state) return;
  v8::String::Utf8Value key(iso, info.Data());
  const std::string name = *key ? *key : "";
  if (info.Length() >= 1 && info[0]->IsFunction()) {
    state->handlers[name].Reset(iso, info[0]);
  } else {
    state->handlers.erase(name);
  }
}

}  // namespace

void InstallXhr(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                v8::Local<v8::Object> global, ContextEnv* /*env*/,
                DomRuntime* /*dom*/) {
  v8::Local<v8::FunctionTemplate> xhr_tpl =
      v8::FunctionTemplate::New(iso, XhrCtor);
  xhr_tpl->SetClassName(S(iso, "XMLHttpRequest"));
  v8::Local<v8::ObjectTemplate> proto = xhr_tpl->PrototypeTemplate();
  AddMethod(proto, iso, "open", XhrOpen, 2);
  AddMethod(proto, iso, "setRequestHeader", XhrSetRequestHeader, 2);
  AddMethod(proto, iso, "send", XhrSend, 0);
  AddMethod(proto, iso, "abort", XhrAbort, 0);
  AddMethod(proto, iso, "getResponseHeader", XhrGetResponseHeader, 1);
  AddMethod(proto, iso, "getAllResponseHeaders", XhrGetAllResponseHeaders, 0);
  proto->Set(v8::Symbol::GetToStringTag(iso), V8Str(iso, "XMLHttpRequest"),
             v8::PropertyAttribute::DontEnum);
  AddAccessor(proto, iso, "readyState", XhrReadyStateGetter);
  AddAccessor(proto, iso, "status", XhrStatusGetter);
  AddAccessor(proto, iso, "statusText", XhrStatusTextGetter);
  AddAccessor(proto, iso, "responseText", XhrResponseTextGetter);
  AddAccessor(proto, iso, "response", XhrResponseGetter);
  AddAccessor(proto, iso, "responseType", XhrResponseTypeGetter,
              XhrResponseTypeSetter);
  AddAccessor(proto, iso, "withCredentials", XhrWithCredentialsGetter,
              XhrWithCredentialsSetter);
  AddAccessor(proto, iso, "timeout", XhrTimeoutGetter, XhrTimeoutSetter);
  for (const char* name :
       {"onreadystatechange", "onload", "onerror", "onabort", "onloadend"}) {
    v8::Local<v8::Value> data = V8Str(iso, name);
    AddAccessor(proto, iso, name, XhrHandlerGetter, XhrHandlerSetter, data);
  }
  Set(ctx, global, "XMLHttpRequest", xhr_tpl->GetFunction(ctx).ToLocalChecked());
}

