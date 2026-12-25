#include "src/dom/dom.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <v8.h>

#include "src/core/convert.h"
#include "src/env/environment.h"
#include "src/env/extra_apis.h"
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

std::string DecodeEntities(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '&') {
      out.push_back(text[i]);
      continue;
    }
    const size_t semi = text.find(';', i + 1);
    if (semi == std::string::npos || semi - i > 10) {
      out.push_back(text[i]);
      continue;
    }
    const std::string entity = text.substr(i + 1, semi - i - 1);
    if (entity == "amp") out += '&';
    else if (entity == "lt") out += '<';
    else if (entity == "gt") out += '>';
    else if (entity == "quot") out += '"';
    else if (entity == "apos") out += '\'';
    else if (entity == "nbsp") out += ' ';
    else if (!entity.empty() && entity[0] == '#') {
      int code = 0;
      for (size_t k = 1; k < entity.size(); ++k) {
        if (entity[k] < '0' || entity[k] > '9') break;
        code = code * 10 + (entity[k] - '0');
      }
      if (code > 0 && code < 128) out.push_back(static_cast<char>(code));
    } else {
      out += "&" + entity + ";";
    }
    i = semi;
  }
  return out;
}

std::string EscapeHtml(const std::string& text, bool attribute) {
  std::string out;
  out.reserve(text.size() + 16);
  for (char c : text) {
    switch (c) {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += attribute ? "&quot;" : "\"";
        break;
      default:
        out.push_back(c);
    }
  }
  return out;
}

bool IsVoidTag(const std::string& tag) {
  static const char* kVoid[] = {"area", "base", "br", "col", "embed", "hr",
                                "img", "input", "link", "meta", "param",
                                "source", "track", "wbr"};
  for (const char* v : kVoid) {
    if (tag == v) return true;
  }
  return false;
}

bool IsHeadTag(const std::string& tag) {
  return tag == "title" || tag == "meta" || tag == "link" ||
         tag == "style" || tag == "base";
}

v8::Local<v8::Private> NodeKey(v8::Isolate* iso) {
  return v8::Private::ForApi(iso, S(iso, "lengjing_engine.node"));
}

v8::Local<v8::Private> EventKey(v8::Isolate* iso) {
  return v8::Private::ForApi(iso, S(iso, "lengjing_engine.event"));
}

v8::Local<v8::Private> EventsKey(v8::Isolate* iso) {
  return v8::Private::ForApi(iso, S(iso, "lengjing_engine.events"));
}

DomNode* ThisNode(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return nullptr;
  return env->dom->Unwrap(info.This());
}

DomNode* UnwrapNode(v8::Local<v8::Value> value) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  ContextEnv* env = GetEnv(iso);
  return env && env->dom ? env->dom->Unwrap(value) : nullptr;
}

bool TraceDomEnabled() {
  static const bool enabled = []() {
    const char* value = std::getenv("LENGJING_ENGINE_TRACE_DOM");
    return value && value[0] != '\0' && value[0] != '0';
  }();
  return enabled;
}

// Diagnostic wrapper used by LENGJING_ENGINE_TRACE_DOM.  It logs the DOM method/getter
// name and a short argument preview to stderr before forwarding to the real
// callback.  A native crash in a binding therefore shows the last call made
// by the page script, which is otherwise hard to locate in obfuscated code.
void TracedDomCallback(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Array> data = info.Data().As<v8::Array>();
  v8::Local<v8::Value> name_value;
  v8::Local<v8::Value> fn_value;
  if (data.IsEmpty() ||
      !data->Get(ctx, 0).ToLocal(&name_value) ||
      !data->Get(ctx, 1).ToLocal(&fn_value) ||
      !fn_value->IsExternal()) {
    return;
  }
  v8::String::Utf8Value name(iso, name_value);
  std::string line = "[dom] ";
  line += *name ? *name : "?";
  line += "(";
  for (int i = 0; i < info.Length(); ++i) {
    if (i) line += ", ";
    v8::Local<v8::Value> arg = info[i];
    if (arg->IsString()) {
      std::string text = Utf8(iso, arg);
      if (text.size() > 60) text = text.substr(0, 60) + "...";
      line += "\"" + text + "\"";
    } else if (arg->IsNumber()) {
      line += Utf8(iso, arg);
    } else if (arg->IsUndefined()) {
      line += "undefined";
    } else if (arg->IsNull()) {
      line += "null";
    } else if (arg->IsBoolean()) {
      line += arg->BooleanValue(iso) ? "true" : "false";
    } else if (arg->IsFunction()) {
      line += "<function>";
    } else if (arg->IsObject()) {
      line += "<object>";
    } else {
      line += "<other>";
    }
  }
  line += ")";
  ContextEnv* env = GetEnv(iso);
  if (env && env->dom && info.This()->IsObject()) {
    DomNode* node = env->dom->Unwrap(info.This());
    char detail[160];
    if (node) {
      std::snprintf(detail, sizeof(detail),
                    " [node=%p type=%d tag=%s parent=%p rt=%p]",
                    reinterpret_cast<void*>(node), static_cast<int>(node->type),
                    node->tag.c_str(), reinterpret_cast<void*>(node->parent),
                    reinterpret_cast<void*>(node->runtime));
    } else {
      std::snprintf(detail, sizeof(detail), " [node=?]");
    }
    line += detail;
  }
  line += "\n";
  std::fprintf(stderr, "%s", line.c_str());
  std::fflush(stderr);
  auto callback = reinterpret_cast<v8::FunctionCallback>(
      fn_value.As<v8::External>()->Value(v8::kExternalPointerTypeTagDefault));
  callback(info);
}

v8::Local<v8::Function> MakeFn(v8::Local<v8::Context> ctx,
                               const std::string& name,
                               v8::FunctionCallback callback, int length = 0) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  if (TraceDomEnabled()) {
    v8::Local<v8::Array> data = v8::Array::New(iso, 2);
    data->Set(ctx, 0, V8Str(iso, name)).Check();
    data->Set(ctx, 1,
              v8::External::New(iso, reinterpret_cast<void*>(callback),
                                v8::kExternalPointerTypeTagDefault))
        .Check();
    v8::Local<v8::Function> traced =
        v8::Function::New(ctx, TracedDomCallback, data, length)
            .ToLocalChecked();
    traced->SetName(V8Str(iso, name));
    return traced;
  }
  v8::Local<v8::Function> fn =
      v8::Function::New(ctx, callback, v8::Local<v8::Value>(), length)
          .ToLocalChecked();
  fn->SetName(V8Str(iso, name));
  return fn;
}

void AttachMethod(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                  const char* name, v8::FunctionCallback callback,
                  int length = 0) {
  Set(ctx, obj, name, MakeFn(ctx, name, callback, length));
}

void AttachProp(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                const char* name, v8::FunctionCallback getter,
                v8::FunctionCallback setter = nullptr) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Function> get =
      MakeFn(ctx, std::string("get ") + name, getter, 0);
  v8::Local<v8::Function> put;
  if (setter) put = MakeFn(ctx, std::string("set ") + name, setter, 1);
  obj->SetAccessorProperty(S(iso, name), get, put);
}

void AddEventListener(const v8::FunctionCallbackInfo<v8::Value>& info);
void RemoveEventListener(const v8::FunctionCallbackInfo<v8::Value>& info);
void DispatchEvent(const v8::FunctionCallbackInfo<v8::Value>& info);

}  // namespace

DomNode* DomNode::Append(std::unique_ptr<DomNode> child) {
  child->parent = this;
  children.push_back(std::move(child));
  return children.back().get();
}

void DomNode::Remove(DomNode* child) {
  for (auto it = children.begin(); it != children.end(); ++it) {
    if (it->get() == child) {
      (*it)->parent = nullptr;
      auto holder = std::move(*it);
      children.erase(it);
      if (runtime && holder->SubtreeHasWrapper()) {
        runtime->retired_.push_back(std::move(holder));
      }
      return;
    }
  }
}

std::string DomNode::TextContent() const {
  if (type == DomNodeType::kText || type == DomNodeType::kComment) return data;
  std::string out;
  for (const auto& child : children) out += child->TextContent();
  return out;
}

void DomNode::SetTextContent(const std::string& text) {
  if (runtime) {
    runtime->RetireChildren(&children);
  } else {
    children.clear();
  }
  auto child = std::make_unique<DomNode>();
  child->type = DomNodeType::kText;
  child->runtime = runtime;
  child->data = text;
  Append(std::move(child));
}

bool DomNode::SubtreeHasWrapper() const {
  if (!wrapper.IsEmpty() || !class_list.IsEmpty() || !style_obj.IsEmpty() ||
      !dataset_obj.IsEmpty() || !attributes_obj.IsEmpty()) {
    return true;
  }
  for (const auto& child : children) {
    if (child->SubtreeHasWrapper()) return true;
  }
  return false;
}

std::string DomNode::InnerHtml() const {
  std::string out;
  if (runtime) {
    for (const auto& child : children) runtime->Serialize(child.get(), &out);
  }
  return out;
}

void DomNode::SetInnerHtml(const std::string& html) {
  if (runtime) {
    runtime->RetireChildren(&children);
    runtime->ParseInto(this, html, true);
  } else {
    children.clear();
  }
}

std::string DomNode::OuterHtml() const {
  std::string out;
  if (runtime) runtime->Serialize(const_cast<DomNode*>(this), &out);
  return out;
}

#include "src/dom/dom_parser.inc"
#include "src/dom/dom_bindings.inc"
#include "src/dom/dom_events.inc"
