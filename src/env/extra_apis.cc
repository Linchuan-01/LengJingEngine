#include "src/env/extra_apis.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <v8.h>

#include "src/core/convert.h"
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

// Defines an own data property, bypassing a getter-only accessor on the
// prototype (navigator uses those for a few profile fields).
void SetOwn(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
            const char* name, v8::Local<v8::Value> value) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::String> key = S(iso, name);
  v8::Maybe<bool> created = obj->CreateDataProperty(ctx, key, value);
  if (created.IsNothing() || !created.FromJust()) {
    (void)obj->Set(ctx, key, value);
  }
}

v8::Local<v8::Value> Get(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                         const char* name) {
  v8::Local<v8::Value> value;
  if (!obj->Get(ctx, S(v8::Isolate::GetCurrent(), name)).ToLocal(&value)) {
    return v8::Undefined(v8::Isolate::GetCurrent());
  }
  return value;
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

v8::Local<v8::Function> Native(v8::Local<v8::Context> ctx,
                               const std::string& name,
                               v8::FunctionCallback callback, int length = 0) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Function> fn =
      v8::Function::New(ctx, callback, v8::Local<v8::Value>(), length)
          .ToLocalChecked();
  fn->SetName(V8Str(iso, name));
  return fn;
}

void AttachMethod(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                  const char* name, v8::FunctionCallback callback,
                  int length = 0) {
  Set(ctx, obj, name, Native(ctx, name, callback, length));
}

v8::Local<v8::Promise> Resolved(v8::Local<v8::Context> ctx,
                                v8::Local<v8::Value> value) {
  v8::Local<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(ctx).ToLocalChecked();
  resolver->Resolve(ctx, value).Check();
  return resolver->GetPromise();
}

v8::Local<v8::Promise> Rejected(v8::Local<v8::Context> ctx,
                                const std::string& message) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(ctx).ToLocalChecked();
  resolver->Reject(ctx, v8::Exception::Error(V8Str(iso, message))).Check();
  return resolver->GetPromise();
}

std::string DecodeComponent(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    const char c = input[i];
    if (c == '+') {
      out.push_back(' ');
    } else if (c == '%' && i + 2 < input.size()) {
      const auto hex = [](char v) -> int {
        if (v >= '0' && v <= '9') return v - '0';
        if (v >= 'a' && v <= 'f') return 10 + (v - 'a');
        if (v >= 'A' && v <= 'F') return 10 + (v - 'A');
        return -1;
      };
      const int hi = hex(input[i + 1]);
      const int lo = hex(input[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
      } else {
        out.push_back(c);
      }
    } else {
      out.push_back(c);
    }
  }
  return out;
}

std::string EncodeComponent(const std::string& input) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  for (char c : input) {
    const unsigned char u = static_cast<unsigned char>(c);
    if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') ||
        (u >= '0' && u <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '!' || c == '~' || c == '*' || c == '\'' || c == '(' || c == ')') {
      out.push_back(c);
    } else if (c == ' ') {
      out.push_back('+');
    } else {
      out.push_back('%');
      out.push_back(kHex[(u >> 4) & 0x0f]);
      out.push_back(kHex[u & 0x0f]);
    }
  }
  return out;
}

struct UrlParts {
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

UrlParts ParseUrl(const std::string& url) {
  UrlParts p;
  p.href = url;
  const size_t scheme_end = url.find("://");
  if (scheme_end == std::string::npos) {
    const size_t colon = url.find(':');
    if (colon != std::string::npos) {
      p.protocol = url.substr(0, colon + 1);
      p.pathname = url.substr(colon + 1);
    } else {
      p.pathname = url;
    }
    if (p.pathname.empty()) p.pathname = "/";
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

std::string ResolveUrl(const std::string& base, const std::string& relative) {
  if (relative.empty()) return base;
  if (relative.find("://") != std::string::npos ||
      relative.rfind("data:", 0) == 0 || relative.rfind("blob:", 0) == 0 ||
      relative.rfind("about:", 0) == 0 ||
      relative.rfind("javascript:", 0) == 0) {
    return relative;
  }
  const UrlParts base_parts = ParseUrl(base);
  if (relative[0] == '/') {
    return base_parts.protocol + "//" + base_parts.host + relative;
  }
  std::string dir = base_parts.pathname;
  const size_t slash = dir.find_last_of('/');
  dir = slash == std::string::npos ? "/" : dir.substr(0, slash + 1);
  return base_parts.protocol + "//" + base_parts.host + dir + relative;
}

v8::Local<v8::Array> GetList(v8::Local<v8::Context> ctx,
                             v8::Local<v8::Object> self) {
  v8::Local<v8::Value> value;
  if (self->Get(ctx, S(v8::Isolate::GetCurrent(), "__lengjing_engineList"))
          .ToLocal(&value) &&
      value->IsArray()) {
    return value.As<v8::Array>();
  }
  return v8::Array::New(v8::Isolate::GetCurrent(), 0);
}

void AppendPair(v8::Local<v8::Context> ctx, v8::Local<v8::Array> list,
                const std::string& key, const std::string& value) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Array> pair = v8::Array::New(iso, 2);
  pair->Set(ctx, 0, V8Str(iso, key)).Check();
  pair->Set(ctx, 1, V8Str(iso, value)).Check();
  list->Set(ctx, list->Length(), pair).Check();
}

v8::Local<v8::Object> MakeURLSearchParams(v8::Local<v8::Context> ctx,
                                          v8::Local<v8::Value> init);

void ParamsAppend(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 2) return;
  AppendPair(ctx, GetList(ctx, info.This()), Utf8(iso, info[0]),
             Utf8(iso, info[1]));
}

void ParamsDelete(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 1) return;
  const std::string key = Utf8(iso, info[0]);
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  v8::Local<v8::Array> out = v8::Array::New(iso, 0);
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
    v8::Local<v8::Array> p = pair.As<v8::Array>();
    v8::Local<v8::Value> k;
    if (!p->Get(ctx, 0).ToLocal(&k)) continue;
    if (Utf8(iso, k) != key) out->Set(ctx, out->Length(), pair).Check();
  }
  Set(ctx, info.This(), "__lengjing_engineList", out);
}

void ParamsGet(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 1) {
    info.GetReturnValue().Set(v8::Null(iso));
    return;
  }
  const std::string key = Utf8(iso, info[0]);
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
    v8::Local<v8::Array> p = pair.As<v8::Array>();
    v8::Local<v8::Value> k;
    v8::Local<v8::Value> v;
    if (p->Get(ctx, 0).ToLocal(&k) && p->Get(ctx, 1).ToLocal(&v) &&
        Utf8(iso, k) == key) {
      info.GetReturnValue().Set(v);
      return;
    }
  }
  info.GetReturnValue().Set(v8::Null(iso));
}

void ParamsGetAll(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Array> out = v8::Array::New(iso, 0);
  if (info.Length() < 1) {
    info.GetReturnValue().Set(out);
    return;
  }
  const std::string key = Utf8(iso, info[0]);
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
    v8::Local<v8::Array> p = pair.As<v8::Array>();
    v8::Local<v8::Value> k;
    v8::Local<v8::Value> v;
    if (p->Get(ctx, 0).ToLocal(&k) && p->Get(ctx, 1).ToLocal(&v) &&
        Utf8(iso, k) == key) {
      out->Set(ctx, out->Length(), v).Check();
    }
  }
  info.GetReturnValue().Set(out);
}

void ParamsHas(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  bool has = false;
  if (info.Length() >= 1) {
    const std::string key = Utf8(iso, info[0]);
    v8::Local<v8::Array> list = GetList(ctx, info.This());
    for (uint32_t i = 0; i < list->Length(); ++i) {
      v8::Local<v8::Value> pair;
      if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
      v8::Local<v8::Value> k;
      if (pair.As<v8::Array>()->Get(ctx, 0).ToLocal(&k) &&
          Utf8(iso, k) == key) {
        has = true;
        break;
      }
    }
  }
  info.GetReturnValue().Set(v8::Boolean::New(iso, has));
}

void ParamsSet(const v8::FunctionCallbackInfo<v8::Value>& info) {
  if (info.Length() < 2) return;
  ParamsDelete(info);
  ParamsAppend(info);
}

void ParamsToString(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  std::string out;
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
    v8::Local<v8::Array> p = pair.As<v8::Array>();
    v8::Local<v8::Value> k;
    v8::Local<v8::Value> v;
    if (!p->Get(ctx, 0).ToLocal(&k) || !p->Get(ctx, 1).ToLocal(&v)) continue;
    if (!out.empty()) out.push_back('&');
    out += EncodeComponent(Utf8(iso, k));
    out.push_back('=');
    out += EncodeComponent(Utf8(iso, v));
  }
  info.GetReturnValue().Set(V8Str(iso, out));
}

void ParamsForEach(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 1 || !info[0]->IsFunction()) return;
  v8::Local<v8::Function> callback = info[0].As<v8::Function>();
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
    v8::Local<v8::Array> p = pair.As<v8::Array>();
    v8::Local<v8::Value> k;
    v8::Local<v8::Value> v;
    if (!p->Get(ctx, 0).ToLocal(&k) || !p->Get(ctx, 1).ToLocal(&v)) continue;
    v8::Local<v8::Value> argv[] = {v, k, info.This()};
    (void)callback->Call(ctx, info.This(), 3, argv);
  }
}

void ParamsKeys(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  v8::Local<v8::Array> out = v8::Array::New(iso, 0);
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
    v8::Local<v8::Value> k;
    if (pair.As<v8::Array>()->Get(ctx, 0).ToLocal(&k)) {
      out->Set(ctx, out->Length(), k).Check();
    }
  }
  info.GetReturnValue().Set(out);
}

void ParamsValues(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  v8::Local<v8::Array> out = v8::Array::New(iso, 0);
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
    v8::Local<v8::Value> v;
    if (pair.As<v8::Array>()->Get(ctx, 1).ToLocal(&v)) {
      out->Set(ctx, out->Length(), v).Check();
    }
  }
  info.GetReturnValue().Set(out);
}

void ParamsEntries(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  v8::Local<v8::Array> out = v8::Array::New(iso, 0);
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (list->Get(ctx, i).ToLocal(&pair)) {
      out->Set(ctx, out->Length(), pair).Check();
    }
  }
  info.GetReturnValue().Set(out);
}

void ParamsSort(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Array> list = GetList(ctx, info.This());
  std::vector<std::pair<std::string, std::string>> values;
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> pair;
    if (!list->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
    v8::Local<v8::Value> k;
    v8::Local<v8::Value> v;
    if (!pair.As<v8::Array>()->Get(ctx, 0).ToLocal(&k) ||
        !pair.As<v8::Array>()->Get(ctx, 1).ToLocal(&v)) {
      continue;
    }
    values.emplace_back(Utf8(iso, k), Utf8(iso, v));
  }
  std::sort(values.begin(), values.end());
  v8::Local<v8::Array> sorted = v8::Array::New(iso, 0);
  for (const auto& kv : values) AppendPair(ctx, sorted, kv.first, kv.second);
  Set(ctx, info.This(), "__lengjing_engineList", sorted);
}

void ParamsSizeGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Local<v8::Context> ctx = info.GetIsolate()->GetCurrentContext();
  info.GetReturnValue().Set(v8::Integer::New(
      info.GetIsolate(), static_cast<int>(GetList(ctx, info.This())->Length())));
}

v8::Local<v8::Object> MakeURLSearchParams(v8::Local<v8::Context> ctx,
                                          v8::Local<v8::Value> init) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  v8::Local<v8::Array> list = v8::Array::New(iso, 0);
  Set(ctx, obj, "__lengjing_engineList", list);
  if (!init.IsEmpty() && init->IsString()) {
    const std::string query = Utf8(iso, init);
    size_t start = 0;
    while (start <= query.size()) {
      size_t amp = query.find('&', start);
      if (amp == std::string::npos) amp = query.size();
      const std::string part = query.substr(start, amp - start);
      if (!part.empty()) {
        const size_t eq = part.find('=');
        AppendPair(ctx, list,
                   DecodeComponent(eq == std::string::npos
                                       ? part
                                       : part.substr(0, eq)),
                   DecodeComponent(eq == std::string::npos
                                       ? ""
                                       : part.substr(eq + 1)));
      }
      if (amp == query.size()) break;
      start = amp + 1;
    }
  } else if (!init.IsEmpty() && init->IsObject()) {
    if (init->IsArray()) {
      v8::Local<v8::Array> pairs = init.As<v8::Array>();
      for (uint32_t i = 0; i < pairs->Length(); ++i) {
        v8::Local<v8::Value> pair;
        if (!pairs->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
        v8::Local<v8::Array> p = pair.As<v8::Array>();
        v8::Local<v8::Value> k;
        v8::Local<v8::Value> v;
        if (p->Get(ctx, 0).ToLocal(&k) && p->Get(ctx, 1).ToLocal(&v)) {
          AppendPair(ctx, list, Utf8(iso, k), Utf8(iso, v));
        }
      }
    } else {
      v8::Local<v8::Object> source = init.As<v8::Object>();
      v8::Local<v8::Array> names =
          source->GetOwnPropertyNames(ctx).ToLocalChecked();
      for (uint32_t i = 0; i < names->Length(); ++i) {
        v8::Local<v8::Value> key;
        v8::Local<v8::Value> value;
        if (names->Get(ctx, i).ToLocal(&key) &&
            source->Get(ctx, key).ToLocal(&value)) {
          AppendPair(ctx, list, Utf8(iso, key), Utf8(iso, value));
        }
      }
    }
  }
  AttachMethod(ctx, obj, "append", ParamsAppend, 2);
  AttachMethod(ctx, obj, "delete", ParamsDelete, 1);
  AttachMethod(ctx, obj, "get", ParamsGet, 1);
  AttachMethod(ctx, obj, "getAll", ParamsGetAll, 1);
  AttachMethod(ctx, obj, "has", ParamsHas, 1);
  AttachMethod(ctx, obj, "set", ParamsSet, 2);
  AttachMethod(ctx, obj, "sort", ParamsSort, 0);
  AttachMethod(ctx, obj, "toString", ParamsToString, 0);
  AttachMethod(ctx, obj, "forEach", ParamsForEach, 1);
  AttachMethod(ctx, obj, "keys", ParamsKeys, 0);
  AttachMethod(ctx, obj, "values", ParamsValues, 0);
  AttachMethod(ctx, obj, "entries", ParamsEntries, 0);
  obj->SetAccessorProperty(
      S(iso, "size"),
      Native(ctx, "get size", ParamsSizeGetter));
  obj->Set(ctx, v8::Symbol::GetToStringTag(iso),
           V8Str(iso, "URLSearchParams"))
      .Check();
  return obj;
}

void URLSearchParamsCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Local<v8::Context> ctx = info.GetIsolate()->GetCurrentContext();
  info.GetReturnValue().Set(
      MakeURLSearchParams(ctx, info.Length() >= 1 ? info[0]
                                                  : v8::Local<v8::Value>()));
}

void URLToString(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Value> href = Get(iso->GetCurrentContext(), info.This(), "href");
  info.GetReturnValue().Set(href);
}

void URLToJSON(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Value> href = Get(iso->GetCurrentContext(), info.This(), "href");
  info.GetReturnValue().Set(href);
}

v8::Local<v8::Object> MakeURL(v8::Local<v8::Context> ctx,
                              const std::string& href,
                              const std::string& base) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  const std::string resolved = base.empty() ? href : ResolveUrl(base, href);
  const UrlParts parts = ParseUrl(resolved);
  v8::Local<v8::Object> url = v8::Object::New(iso);
  Set(ctx, url, "href", V8Str(iso, parts.href));
  Set(ctx, url, "origin", V8Str(iso, parts.origin));
  Set(ctx, url, "protocol", V8Str(iso, parts.protocol));
  Set(ctx, url, "host", V8Str(iso, parts.host));
  Set(ctx, url, "hostname", V8Str(iso, parts.hostname));
  Set(ctx, url, "port", V8Str(iso, parts.port));
  Set(ctx, url, "pathname", V8Str(iso, parts.pathname));
  Set(ctx, url, "search", V8Str(iso, parts.search));
  Set(ctx, url, "hash", V8Str(iso, parts.hash));
  Set(ctx, url, "username", V8Str(iso, ""));
  Set(ctx, url, "password", V8Str(iso, ""));
  v8::Local<v8::Value> query = V8Str(
      iso, parts.search.empty() ? "" : parts.search.substr(1));
  Set(ctx, url, "searchParams", MakeURLSearchParams(ctx, query));
  AttachMethod(ctx, url, "toString", URLToString, 0);
  AttachMethod(ctx, url, "toJSON", URLToJSON, 0);
  url->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "URL")).Check();
  return url;
}

void URLCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 1) return;
  const std::string href = Utf8(iso, info[0]);
  const std::string base =
      info.Length() >= 2 ? Utf8(iso, info[1]) : std::string();
  info.GetReturnValue().Set(MakeURL(ctx, href, base));
}

void URLCreateObjectURL(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  info.GetReturnValue().Set(
      V8Str(iso, "blob:https://lengjing_engine.local/00000000-0000-4000-8000-000000000000"));
}

void URLRevokeObjectURL(const v8::FunctionCallbackInfo<v8::Value>& info) {}
void URLCanParse(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), true));
}

v8::Local<v8::Object> MakeHeaders(v8::Local<v8::Context> ctx,
                                  v8::Local<v8::Value> init) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> headers = v8::Object::New(iso);
  v8::Local<v8::Object> map = v8::Object::New(iso);
  Set(ctx, headers, "__lengjing_engineMap", map);
  if (!init.IsEmpty() && init->IsObject()) {
    if (init->IsArray()) {
      v8::Local<v8::Array> pairs = init.As<v8::Array>();
      for (uint32_t i = 0; i < pairs->Length(); ++i) {
        v8::Local<v8::Value> pair;
        if (!pairs->Get(ctx, i).ToLocal(&pair) || !pair->IsArray()) continue;
        v8::Local<v8::Array> p = pair.As<v8::Array>();
        v8::Local<v8::Value> k;
        v8::Local<v8::Value> v;
        if (p->Get(ctx, 0).ToLocal(&k) && p->Get(ctx, 1).ToLocal(&v)) {
          Set(ctx, map, Lower(Utf8(iso, k)).c_str(), V8Str(iso, Utf8(iso, v)));
        }
      }
    } else {
      v8::Local<v8::Array> names = init.As<v8::Object>()
                                       ->GetOwnPropertyNames(ctx)
                                       .ToLocalChecked();
      for (uint32_t i = 0; i < names->Length(); ++i) {
        v8::Local<v8::Value> key;
        v8::Local<v8::Value> value;
        if (names->Get(ctx, i).ToLocal(&key) &&
            init.As<v8::Object>()->Get(ctx, key).ToLocal(&value)) {
          Set(ctx, map, Lower(Utf8(iso, key)).c_str(), V8Str(iso, Utf8(iso, value)));
        }
      }
    }
  }
  AttachMethod(ctx, headers, "append",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 if (info.Length() < 2) return;
                 v8::Local<v8::Value> map_value =
                     Get(ctx, info.This(), "__lengjing_engineMap");
                 if (!map_value->IsObject()) return;
                 Set(ctx, map_value.As<v8::Object>(),
                     Lower(Utf8(iso, info[0])).c_str(), V8Str(iso, Utf8(iso, info[1])));
               },
               2);
  AttachMethod(ctx, headers, "set",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 if (info.Length() < 2) return;
                 v8::Local<v8::Value> map_value =
                     Get(ctx, info.This(), "__lengjing_engineMap");
                 if (!map_value->IsObject()) return;
                 Set(ctx, map_value.As<v8::Object>(),
                     Lower(Utf8(iso, info[0])).c_str(), V8Str(iso, Utf8(iso, info[1])));
               },
               2);
  AttachMethod(ctx, headers, "get",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 if (info.Length() < 1) {
                   info.GetReturnValue().Set(v8::Null(iso));
                   return;
                 }
                 v8::Local<v8::Value> map_value =
                     Get(ctx, info.This(), "__lengjing_engineMap");
                 if (!map_value->IsObject()) {
                   info.GetReturnValue().Set(v8::Null(iso));
                   return;
                 }
                 v8::Local<v8::Value> value;
                 if (map_value.As<v8::Object>()
                         ->Get(ctx, V8Str(iso, Lower(Utf8(iso, info[0]))))
                         .ToLocal(&value) &&
                     !value->IsUndefined()) {
                   info.GetReturnValue().Set(value);
                 } else {
                   info.GetReturnValue().Set(v8::Null(iso));
                 }
               },
               1);
  AttachMethod(ctx, headers, "has",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 bool has = false;
                 if (info.Length() >= 1) {
                   v8::Local<v8::Value> map_value =
                       Get(ctx, info.This(), "__lengjing_engineMap");
                   if (map_value->IsObject()) {
                     v8::Local<v8::Value> value;
                     has = map_value.As<v8::Object>()
                               ->Get(ctx, V8Str(iso, Lower(Utf8(iso, info[0]))))
                               .ToLocal(&value) &&
                           !value->IsUndefined();
                   }
                 }
                 info.GetReturnValue().Set(v8::Boolean::New(iso, has));
               },
               1);
  AttachMethod(ctx, headers, "delete",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 if (info.Length() < 1) return;
                 v8::Local<v8::Value> map_value =
                     Get(ctx, info.This(), "__lengjing_engineMap");
                 if (map_value->IsObject()) {
                   (void)map_value.As<v8::Object>()
                       ->Delete(ctx, V8Str(iso, Lower(Utf8(iso, info[0]))));
                 }
               },
               1);
  headers->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "Headers"))
      .Check();
  return headers;
}

void HeadersCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Local<v8::Context> ctx = info.GetIsolate()->GetCurrentContext();
  info.GetReturnValue().Set(MakeHeaders(
      ctx, info.Length() >= 1 ? info[0] : v8::Local<v8::Value>()));
}

v8::Local<v8::Object> MakeHeadersFromMap(
    v8::Local<v8::Context> ctx,
    const std::map<std::string, std::string>* values) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> headers = MakeHeaders(ctx, v8::Local<v8::Value>());
  v8::Local<v8::Value> map_value = Get(ctx, headers, "__lengjing_engineMap");
  if (values && map_value->IsObject()) {
    for (const auto& kv : *values) {
      Set(ctx, map_value.As<v8::Object>(), Lower(kv.first).c_str(),
          V8Str(iso, kv.second));
    }
  }
  return headers;
}

v8::Local<v8::Object> MakeResponse(
    v8::Local<v8::Context> ctx, const std::string& body, int status,
    const std::map<std::string, std::string>* headers = nullptr,
    const std::string& url = std::string(),
    const std::string& status_text = std::string()) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> response = v8::Object::New(iso);
  Set(ctx, response, "__lengjing_engineBody", V8Str(iso, body));
  Set(ctx, response, "status", v8::Integer::New(iso, status));
  Set(ctx, response, "statusText",
      V8Str(iso, status_text.empty()
                     ? (status == 200 ? std::string("OK") : std::string())
                     : status_text));
  Set(ctx, response, "ok", v8::Boolean::New(iso, status >= 200 && status < 300));
  Set(ctx, response, "url", V8Str(iso, url));
  Set(ctx, response, "redirected", v8::Boolean::New(iso, false));
  Set(ctx, response, "type", V8Str(iso, "default"));
  Set(ctx, response, "headers", MakeHeadersFromMap(ctx, headers));
  AttachMethod(ctx, response, "text",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Local<v8::Context> ctx =
                     info.GetIsolate()->GetCurrentContext();
                 info.GetReturnValue().Set(
                     Resolved(ctx, Get(ctx, info.This(), "__lengjing_engineBody")));
               },
               0);
  AttachMethod(ctx, response, "arrayBuffer",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 info.GetReturnValue().Set(Resolved(
                     ctx, v8::ArrayBuffer::New(iso, 0)));
               },
               0);
  AttachMethod(ctx, response, "json",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 const std::string body =
                     Utf8(iso, Get(ctx, info.This(), "__lengjing_engineBody"));
                 if (body.empty()) {
                   info.GetReturnValue().Set(Resolved(ctx, v8::Null(iso)));
                   return;
                 }
                 v8::Local<v8::Value> parsed;
                 if (v8::JSON::Parse(ctx, V8Str(iso, body)).ToLocal(&parsed)) {
                   info.GetReturnValue().Set(Resolved(ctx, parsed));
                 } else {
                   info.GetReturnValue().Set(Resolved(ctx, v8::Null(iso)));
                 }
               },
               0);
  AttachMethod(ctx, response, "clone",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 const std::string body =
                     Utf8(iso, Get(ctx, info.This(), "__lengjing_engineBody"));
                 info.GetReturnValue().Set(MakeResponse(ctx, body, 200));
               },
               0);
  response->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "Response"))
      .Check();
  return response;
}

void ResponseCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  std::string body;
  int status = 200;
  if (info.Length() >= 1 && info[0]->IsString()) body = Utf8(iso, info[0]);
  if (info.Length() >= 2 && info[1]->IsObject()) {
    v8::Local<v8::Value> value = Get(ctx, info[1].As<v8::Object>(), "status");
    if (value->IsNumber()) status = static_cast<int>(value.As<v8::Number>()->Value());
  }
  info.GetReturnValue().Set(MakeResponse(ctx, body, status));
}

void RequestCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> request = v8::Object::New(iso);
  Set(ctx, request, "url", info.Length() >= 1 ? info[0]
                                              : v8::String::NewFromUtf8Literal(iso, ""));
  Set(ctx, request, "method", V8Str(iso, "GET"));
  Set(ctx, request, "headers", MakeHeaders(ctx, v8::Local<v8::Value>()));
  request->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "Request"))
      .Check();
  info.GetReturnValue().Set(request);
}

void Fetch(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->real_network || !env->net) {
    info.GetReturnValue().Set(Resolved(ctx, MakeResponse(ctx, "", 200)));
    return;
  }
  if (info.Length() < 1) {
    info.GetReturnValue().Set(Rejected(ctx, "TypeError: fetch needs a URL"));
    return;
  }

  NetRequest request;
  std::string input_url;
  if (info[0]->IsString()) {
    input_url = Utf8(iso, info[0]);
  } else if (info[0]->IsObject()) {
    input_url = Utf8(iso, Get(ctx, info[0].As<v8::Object>(), "url"));
    const std::string method =
        Utf8(iso, Get(ctx, info[0].As<v8::Object>(), "method"));
    if (!method.empty()) request.method = method;
  }
  if (input_url.empty()) {
    info.GetReturnValue().Set(Rejected(ctx, "TypeError: invalid URL"));
    return;
  }
  const std::string resolved =
      env->dom ? env->dom->ResolveUrl(env->url, input_url) : input_url;
  request.url = resolved;

  v8::Local<v8::Object> signal;
  if (info.Length() >= 2 && info[1]->IsObject()) {
    v8::Local<v8::Object> options = info[1].As<v8::Object>();
    v8::Local<v8::Value> signal_value = Get(ctx, options, "signal");
    if (signal_value->IsObject()) signal = signal_value.As<v8::Object>();
    v8::Local<v8::Value> method = Get(ctx, options, "method");
    if (method->IsString()) request.method = Utf8(iso, method);
    v8::Local<v8::Value> body = Get(ctx, options, "body");
    if (body->IsString()) request.body = Utf8(iso, body);
    v8::Local<v8::Value> headers_value = Get(ctx, options, "headers");
    if (headers_value->IsObject()) {
      v8::Local<v8::Object> headers = headers_value.As<v8::Object>();
      v8::Local<v8::Array> names =
          headers->GetOwnPropertyNames(ctx).ToLocalChecked();
      for (uint32_t i = 0; i < names->Length(); ++i) {
        v8::Local<v8::Value> key;
        v8::Local<v8::Value> value;
        if (names->Get(ctx, i).ToLocal(&key) &&
            headers->Get(ctx, key).ToLocal(&value)) {
          request.headers[Utf8(iso, key)] = Utf8(iso, value);
        }
      }
    }
  }
  if (!signal.IsEmpty() &&
      Get(ctx, signal, "aborted")->BooleanValue(iso)) {
    info.GetReturnValue().Set(Rejected(ctx, "AbortError: signal is aborted"));
    return;
  }
  const std::string cookie = env->CookieHeader(resolved);
  if (!cookie.empty()) request.headers["Cookie"] = cookie;
  if (env->dom) {
    v8::Local<v8::Object> entry = v8::Object::New(iso);
    Set(ctx, entry, "method", V8Str(iso, request.method));
    Set(ctx, entry, "url", V8Str(iso, request.url));
    v8::Local<v8::Object> header_obj = v8::Object::New(iso);
    for (const auto& kv : request.headers) {
      Set(ctx, header_obj, kv.first.c_str(), V8Str(iso, kv.second));
    }
    Set(ctx, entry, "headers", header_obj);
    Set(ctx, entry, "cookieHeader", V8Str(iso, cookie));
    Set(ctx, entry, "body", V8Str(iso, request.body));
    Set(ctx, entry, "async", v8::Boolean::New(iso, true));
    Set(ctx, entry, "time",
        v8::Number::New(iso, env->loop ? env->loop->Now() : 0.0));
    env->dom->RecordNetRequest(ctx, entry);
  }

  const std::string user_agent =
      env->profile.String("navigator.userAgent");
  const std::string language =
      env->profile.String("navigator.language");
  if (env->loop_ref) {
    v8::Local<v8::Promise::Resolver> resolver =
        v8::Promise::Resolver::New(ctx).ToLocalChecked();
    auto resolver_global =
        std::make_shared<v8::Global<v8::Promise::Resolver>>(iso, resolver);
    info.GetReturnValue().Set(resolver->GetPromise());
    auto pending_id = std::make_shared<uint64_t>(0);
    *pending_id = env->loop->RegisterNetPending(
        [resolver_global, env, resolved](const NetResponse& response) {
          v8::Isolate* loop_iso = v8::Isolate::GetCurrent();
          v8::HandleScope handle_scope(loop_iso);
          v8::Local<v8::Context> ctx = loop_iso->GetCurrentContext();
          if (resolver_global->IsEmpty()) return;
          v8::Local<v8::Promise::Resolver> resolver =
              resolver_global->Get(loop_iso);
          if (!response.error.empty()) {
            resolver
                ->Reject(ctx, v8::Exception::Error(
                                  V8Str(loop_iso, response.error)))
                .Check();
            resolver_global->Reset();
            return;
          }
          for (const auto& header : response.header_lines) {
            if (Lower(header.first) == "set-cookie") {
              env->SetCookie(
                  header.second,
                  response.url.empty() ? resolved : response.url);
            }
          }
          resolver
              ->Resolve(
                  ctx, MakeResponse(ctx, response.body, response.status,
                                    &response.headers, response.url,
                                    response.status_text))
              .Check();
          resolver_global->Reset();
        });
    std::weak_ptr<EventLoop> weak_loop = env->loop_ref;
    const uint64_t request_id = env->net->FetchAsync(
        request, user_agent, language,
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
    if (!signal.IsEmpty() && request_id != 0) {
      Set(ctx, signal, "__lengjing_engineNetId",
          v8::Number::New(iso, static_cast<double>(request_id)));
    }
    return;
  }

  NetResponse response =
      env->net->Fetch(request, user_agent, language);
  if (!response.error.empty()) {
    info.GetReturnValue().Set(Rejected(ctx, response.error));
    return;
  }
  for (const auto& header : response.header_lines) {
    if (Lower(header.first) == "set-cookie") {
      env->SetCookie(header.second,
                     response.url.empty() ? resolved : response.url);
    }
  }
  info.GetReturnValue().Set(Resolved(
      ctx, MakeResponse(ctx, response.body, response.status, &response.headers,
                        response.url, response.status_text)));
}

void Abort(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Value> signal_value = Get(ctx, info.This(), "signal");
  if (!signal_value->IsObject()) return;
  v8::Local<v8::Object> signal = signal_value.As<v8::Object>();
  Set(ctx, signal, "aborted", v8::Boolean::New(iso, true));
  Set(ctx, signal, "reason",
      info.Length() >= 1 ? info[0] : v8::Exception::Error(
                                           v8::String::NewFromUtf8Literal(iso, "AbortError")));
  ContextEnv* env = GetEnv(iso);
  v8::Local<v8::Value> net_id = Get(ctx, signal, "__lengjing_engineNetId");
  if (env && env->net && net_id->IsNumber()) {
    env->net->Cancel(static_cast<uint64_t>(net_id->IntegerValue(ctx).FromMaybe(0)));
  }
  Set(ctx, signal, "__lengjing_engineNetId", v8::Number::New(iso, 0));
  v8::Local<v8::Value> handler = Get(ctx, signal, "onabort");
  if (handler->IsFunction()) {
    v8::Local<v8::Object> event = v8::Object::New(iso);
    Set(ctx, event, "type", V8Str(iso, "abort"));
    v8::Local<v8::Value> argv[] = {event};
    (void)handler.As<v8::Function>()->Call(ctx, signal, 1, argv);
  }
}

void AbortControllerCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> controller = v8::Object::New(iso);
  v8::Local<v8::Object> signal = v8::Object::New(iso);
  Set(ctx, signal, "aborted", v8::Boolean::New(iso, false));
  Set(ctx, signal, "reason", v8::Undefined(iso));
  Set(ctx, signal, "__lengjing_engineNetId", v8::Number::New(iso, 0));
  Set(ctx, signal, "onabort", v8::Null(iso));
  AttachMethod(ctx, signal, "addEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, signal, "removeEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, signal, "throwIfAborted",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  signal->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "AbortSignal"))
      .Check();
  Set(ctx, controller, "signal", signal);
  AttachMethod(ctx, controller, "abort", Abort, 1);
  controller->Set(ctx, v8::Symbol::GetToStringTag(iso),
                  V8Str(iso, "AbortController"))
      .Check();
  info.GetReturnValue().Set(controller);
}

void WebSocketCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() >= 1 && info[0]->IsString()) {
    std::string url = Utf8(iso, info[0]);
    size_t colon = url.find(':');
    std::string scheme =
        colon == std::string::npos ? url : url.substr(0, colon);
    std::string lower = scheme;
    for (char& ch : lower) ch = static_cast<char>(std::tolower(ch));
    if (lower != "ws" && lower != "wss" && lower != "http" &&
        lower != "https") {
      std::string msg =
          "Failed to construct 'WebSocket': Failed to construct 'WebSocket': "
          "The URL's scheme must be either 'http', 'https', 'ws', or 'wss'. '" +
          scheme + "' is not allowed.";
      iso->ThrowException(v8::Exception::SyntaxError(V8Str(iso, msg)));
      return;
    }
  }
  v8::Local<v8::Object> ws = v8::Object::New(iso);
  Set(ctx, ws, "url", info.Length() >= 1 ? info[0]
                                         : v8::String::NewFromUtf8Literal(iso, ""));
  Set(ctx, ws, "readyState", v8::Integer::New(iso, 0));
  Set(ctx, ws, "bufferedAmount", v8::Number::New(iso, 0.0));
  Set(ctx, ws, "binaryType", V8Str(iso, "blob"));
  Set(ctx, ws, "protocol", V8Str(iso, ""));
  Set(ctx, ws, "extensions", V8Str(iso, ""));
  Set(ctx, ws, "onopen", v8::Null(iso));
  Set(ctx, ws, "onmessage", v8::Null(iso));
  Set(ctx, ws, "onerror", v8::Null(iso));
  Set(ctx, ws, "onclose", v8::Null(iso));
  AttachMethod(ctx, ws, "send",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 1);
  AttachMethod(ctx, ws, "close",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 Set(ctx, info.This(), "readyState", v8::Integer::New(iso, 3));
                 v8::Local<v8::Value> handler = Get(ctx, info.This(), "onclose");
                 if (handler->IsFunction()) {
                   v8::Local<v8::Object> event = v8::Object::New(iso);
                   Set(ctx, event, "type", V8Str(iso, "close"));
                   v8::Local<v8::Value> argv[] = {event};
                   (void)handler.As<v8::Function>()->Call(ctx, info.This(), 1, argv);
                 }
               },
               0);
  AttachMethod(ctx, ws, "addEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, ws, "removeEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  ws->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "WebSocket"))
      .Check();
  info.GetReturnValue().Set(ws);
}

void WorkerCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> worker = v8::Object::New(iso);
  Set(ctx, worker, "onmessage", v8::Null(iso));
  Set(ctx, worker, "onerror", v8::Null(iso));
  AttachMethod(ctx, worker, "postMessage",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 1);
  AttachMethod(ctx, worker, "terminate",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  AttachMethod(ctx, worker, "addEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, worker, "removeEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  worker->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "Worker"))
      .Check();
  info.GetReturnValue().Set(worker);
}

}  // namespace

#include "src/env/extra_apis.inc"

void InstallExtraDocumentApis(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                              v8::Local<v8::Object> global, ContextEnv* env) {
  InstallExtraDocument(iso, ctx, global, env);
}

void InstallExtraApis(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                      v8::Local<v8::Object> global, ContextEnv* env) {
  auto install_ctor = [&](const char* name, v8::FunctionCallback callback) {
    v8::Local<v8::FunctionTemplate> tpl =
        v8::FunctionTemplate::New(iso, callback);
    tpl->SetClassName(S(iso, name));
    v8::Local<v8::Function> fn = tpl->GetFunction(ctx).ToLocalChecked();
    Set(ctx, global, name, fn);
    return fn;
  };
  install_ctor("URLSearchParams", URLSearchParamsCtor);
  v8::Local<v8::Function> url_ctor = install_ctor("URL", URLCtor);
  Set(ctx, url_ctor, "createObjectURL",
      Native(ctx, "createObjectURL", URLCreateObjectURL, 1));
  Set(ctx, url_ctor, "revokeObjectURL",
      Native(ctx, "revokeObjectURL", URLRevokeObjectURL, 1));
  Set(ctx, url_ctor, "canParse", Native(ctx, "canParse", URLCanParse, 1));
  install_ctor("Headers", HeadersCtor);
  install_ctor("Request", RequestCtor);
  install_ctor("Response", ResponseCtor);
  install_ctor("AbortController", AbortControllerCtor);
  install_ctor("WebSocket", WebSocketCtor);
  install_ctor("Worker", WorkerCtor);
  install_ctor("SharedWorker", WorkerCtor);
  Set(ctx, global, "fetch", Native(ctx, "fetch", Fetch, 1));

  InstallExtraNavigator(iso, ctx, global, env);
  InstallExtraDocument(iso, ctx, global, env);
  InstallExtraMisc(iso, ctx, global, env);
}
