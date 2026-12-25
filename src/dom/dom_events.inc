// Included by dom.cc: event objects, dispatch, DomRuntime Install/Load.

#include "src/core/event_loop.h"
#include "src/crypto/crypto.h"
#include "src/env/extra_apis.h"
#include "src/net/xhr.h"

DomRuntime::DomRuntime(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                       ContextEnv* env)
    : iso_(iso), ctx_(iso, ctx), env_(env) {}

DomRuntime::~DomRuntime() {
  event_states_.clear();
  trash_.clear();
  orphans_.clear();
  retired_.clear();
  doc_.reset();
  document_.Reset();
  window_.Reset();
  event_ctor_.Reset();
  mouse_event_ctor_.Reset();
  pointer_event_ctor_.Reset();
  message_event_ctor_.Reset();
  node_proto_.Reset();
  element_proto_.Reset();
  html_element_proto_.Reset();
  canvas_proto_.Reset();
  document_proto_.Reset();
  text_proto_.Reset();
  comment_proto_.Reset();
  fragment_proto_.Reset();
}

namespace {

EventState* GetEventState(v8::Local<v8::Context> ctx,
                          v8::Local<v8::Object> event) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Value> value;
  if (event->GetPrivate(ctx, EventKey(iso)).ToLocal(&value) &&
      value->IsExternal()) {
    return static_cast<EventState*>(
        value.As<v8::External>()->Value(
            v8::kExternalPointerTypeTagDefault));
  }
  return nullptr;
}

EventTargetState* TargetState(v8::Local<v8::Value> value) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (!value->IsObject()) return nullptr;
  v8::Local<v8::Object> obj = value.As<v8::Object>();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return nullptr;
  if (obj == env->dom->window_object()) return env->dom->window_events();
  v8::Local<v8::Value> events;
  if (obj->GetPrivate(ctx, EventsKey(iso)).ToLocal(&events) &&
      events->IsExternal()) {
    return static_cast<EventTargetState*>(
        events.As<v8::External>()->Value(
            v8::kExternalPointerTypeTagDefault));
  }
  DomNode* node = env->dom->Unwrap(obj);
  return node ? &node->events : nullptr;
}

void PreventDefault(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  EventState* state = GetEventState(ctx, info.This());
  if (!state) return;
  v8::Local<v8::Value> cancelable;
  if (info.This()->Get(ctx, S(iso, "cancelable")).ToLocal(&cancelable) &&
      cancelable->BooleanValue(iso)) {
    state->default_prevented = true;
    Set(ctx, info.This(), "defaultPrevented", v8::Boolean::New(iso, true));
  }
}

void StopPropagation(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  EventState* state = GetEventState(iso->GetCurrentContext(), info.This());
  if (state) state->propagation_stopped = true;
}

void StopImmediatePropagation(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  EventState* state = GetEventState(iso->GetCurrentContext(), info.This());
  if (state) {
    state->propagation_stopped = true;
    state->immediate_stopped = true;
  }
}

void ComposedPath(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Array::New(info.GetIsolate(), 0));
}

void ApplyListenerList(v8::Local<v8::Context> ctx, EventTargetState* state,
                       const std::string& type, bool capture,
                       v8::Local<v8::Object> self,
                       v8::Local<v8::Object> event, EventState* event_state) {
  if (!state) return;
  auto it = state->listeners.find(type);
  if (it == state->listeners.end()) return;
  for (auto& listener : it->second) {
    if (listener.removed || listener.capture != capture) continue;
    v8::Local<v8::Value> argv[] = {event};
    v8::TryCatch try_catch(v8::Isolate::GetCurrent());
    (void)listener.callback.Get(v8::Isolate::GetCurrent())
        ->Call(ctx, self, 1, argv);
    if (listener.once) listener.removed = true;
    if (event_state && event_state->immediate_stopped) break;
  }
}

void AddEventListener(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 2 || !info[0]->IsString() || !info[1]->IsFunction()) {
    return;
  }
  EventTargetState* state = TargetState(info.This());
  if (!state) return;
  EventListener listener;
  listener.callback.Reset(iso, info[1].As<v8::Function>());
  if (info.Length() >= 3) {
    if (info[2]->IsBoolean()) {
      listener.capture = info[2]->BooleanValue(iso);
    } else if (info[2]->IsObject()) {
      v8::Local<v8::Value> value;
      if (info[2].As<v8::Object>()->Get(ctx, S(iso, "capture")).ToLocal(&value)) {
        listener.capture = value->BooleanValue(iso);
      }
      if (info[2].As<v8::Object>()->Get(ctx, S(iso, "once")).ToLocal(&value)) {
        listener.once = value->BooleanValue(iso);
      }
      if (info[2].As<v8::Object>()->Get(ctx, S(iso, "passive")).ToLocal(&value)) {
        listener.passive = value->BooleanValue(iso);
      }
    }
  }
  state->listeners[Utf8(iso, info[0])].push_back(std::move(listener));
}

void RemoveEventListener(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (info.Length() < 2 || !info[0]->IsString() || !info[1]->IsFunction()) {
    return;
  }
  EventTargetState* state = TargetState(info.This());
  if (!state) return;
  const std::string type = Utf8(iso, info[0]);
  bool capture = false;
  if (info.Length() >= 3 && info[2]->IsBoolean()) {
    capture = info[2]->BooleanValue(iso);
  }
  auto it = state->listeners.find(type);
  if (it == state->listeners.end()) return;
  v8::Local<v8::Function> fn = info[1].As<v8::Function>();
  for (auto& listener : it->second) {
    if (!listener.callback.IsEmpty() &&
        listener.callback.Get(iso)->StrictEquals(fn) &&
        listener.capture == capture) {
      listener.removed = true;
      break;
    }
  }
}

}  // namespace

v8::Local<v8::Object> DomRuntime::MakeEvent(v8::Local<v8::Context> ctx,
                                            const char* type, bool bubbles,
                                            bool cancelable, bool trusted) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> event = v8::Object::New(iso);
  auto state = std::make_unique<EventState>();
  state->trusted = trusted;
  EventState* raw = state.get();
  event_states_.push_back(std::move(state));
  event->SetPrivate(ctx, EventKey(iso),
                    v8::External::New(iso, raw,
                                      v8::kExternalPointerTypeTagDefault))
      .Check();
  Set(ctx, event, "type", V8Str(iso, type));
  Set(ctx, event, "bubbles", v8::Boolean::New(iso, bubbles));
  Set(ctx, event, "cancelable", v8::Boolean::New(iso, cancelable));
  Set(ctx, event, "composed", v8::Boolean::New(iso, false));
  Set(ctx, event, "defaultPrevented", v8::Boolean::New(iso, false));
  Set(ctx, event, "isTrusted", v8::Boolean::New(iso, trusted));
  Set(ctx, event, "target", v8::Null(iso));
  Set(ctx, event, "currentTarget", v8::Null(iso));
  Set(ctx, event, "eventPhase", v8::Integer::New(iso, 0));
  Set(ctx, event, "timeStamp",
      v8::Number::New(iso, env_ && env_->loop ? env_->loop->Now() : 0.0));
  AttachMethod(ctx, event, "preventDefault", PreventDefault);
  AttachMethod(ctx, event, "stopPropagation", StopPropagation);
  AttachMethod(ctx, event, "stopImmediatePropagation",
               StopImmediatePropagation);
  AttachMethod(ctx, event, "composedPath", ComposedPath);
  if (!event_ctor_.IsEmpty()) Set(ctx, event, "constructor", event_ctor());
  event->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "Event")).Check();
  return event;
}

v8::Local<v8::Object> DomRuntime::MakeMouseEvent(
    v8::Local<v8::Context> ctx, const char* type, bool bubbles,
    bool cancelable, bool trusted) {
  v8::Local<v8::Object> event =
      MakeEvent(ctx, type, bubbles, cancelable, trusted);
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  for (const char* key : {"clientX", "clientY", "pageX", "pageY", "screenX",
                          "screenY", "offsetX", "offsetY", "movementX",
                          "movementY"}) {
    Set(ctx, event, key, v8::Number::New(iso, 0.0));
  }
  Set(ctx, event, "button", v8::Integer::New(iso, 0));
  Set(ctx, event, "buttons", v8::Integer::New(iso, 0));
  Set(ctx, event, "ctrlKey", v8::Boolean::New(iso, false));
  Set(ctx, event, "shiftKey", v8::Boolean::New(iso, false));
  Set(ctx, event, "altKey", v8::Boolean::New(iso, false));
  Set(ctx, event, "metaKey", v8::Boolean::New(iso, false));
  Set(ctx, event, "relatedTarget", v8::Null(iso));
  event->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "MouseEvent"))
      .Check();
  return event;
}

v8::Local<v8::Object> DomRuntime::MakeMessageEvent(
    v8::Local<v8::Context> ctx, const char* type, v8::Local<v8::Value> data) {
  v8::Local<v8::Object> event = MakeEvent(ctx, type, false, false, false);
  Set(ctx, event, "data", data);
  event->Set(ctx, v8::Symbol::GetToStringTag(v8::Isolate::GetCurrent()),
             V8Str(v8::Isolate::GetCurrent(), "MessageEvent"))
      .Check();
  return event;
}

namespace {

void EventCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return;
  std::string type;
  bool bubbles = false;
  bool cancelable = false;
  if (info.Length() >= 1 && info[0]->IsString()) type = Utf8(iso, info[0]);
  if (info.Length() >= 2 && info[1]->IsObject()) {
    v8::Local<v8::Object> init = info[1].As<v8::Object>();
    v8::Local<v8::Value> value;
    if (init->Get(ctx, S(iso, "bubbles")).ToLocal(&value)) {
      bubbles = value->BooleanValue(iso);
    }
    if (init->Get(ctx, S(iso, "cancelable")).ToLocal(&value)) {
      cancelable = value->BooleanValue(iso);
    }
  }
  info.GetReturnValue().Set(
      env->dom->MakeEvent(ctx, type.c_str(), bubbles, cancelable, false));
}

void MouseEventCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return;
  std::string type;
  bool bubbles = false;
  bool cancelable = false;
  v8::Local<v8::Object> init;
  if (info.Length() >= 1 && info[0]->IsString()) type = Utf8(iso, info[0]);
  if (info.Length() >= 2 && info[1]->IsObject()) {
    init = info[1].As<v8::Object>();
    v8::Local<v8::Value> value;
    if (init->Get(ctx, S(iso, "bubbles")).ToLocal(&value)) {
      bubbles = value->BooleanValue(iso);
    }
    if (init->Get(ctx, S(iso, "cancelable")).ToLocal(&value)) {
      cancelable = value->BooleanValue(iso);
    }
  }
  v8::Local<v8::Object> event =
      env->dom->MakeMouseEvent(ctx, type.c_str(), bubbles, cancelable, false);
  if (!init.IsEmpty()) {
    for (const char* key : {"clientX", "clientY", "pageX", "pageY", "screenX",
                            "screenY", "offsetX", "offsetY", "movementX",
                            "movementY", "button", "buttons"}) {
      v8::Local<v8::Value> value;
      if (init->Get(ctx, S(iso, key)).ToLocal(&value) && !value->IsUndefined()) {
        Set(ctx, event, key, value);
      }
    }
  }
  info.GetReturnValue().Set(event);
}

void PointerEventCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return;
  std::string type;
  bool bubbles = false;
  bool cancelable = false;
  if (info.Length() >= 1 && info[0]->IsString()) type = Utf8(iso, info[0]);
  if (info.Length() >= 2 && info[1]->IsObject()) {
    v8::Local<v8::Object> init = info[1].As<v8::Object>();
    v8::Local<v8::Value> value;
    if (init->Get(ctx, S(iso, "bubbles")).ToLocal(&value)) {
      bubbles = value->BooleanValue(iso);
    }
    if (init->Get(ctx, S(iso, "cancelable")).ToLocal(&value)) {
      cancelable = value->BooleanValue(iso);
    }
  }
  v8::Local<v8::Object> event =
      env->dom->MakeMouseEvent(ctx, type.c_str(), bubbles, cancelable, false);
  Set(ctx, event, "pointerId", v8::Integer::New(iso, 1));
  Set(ctx, event, "pointerType", V8Str(iso, "mouse"));
  Set(ctx, event, "isPrimary", v8::Boolean::New(iso, true));
  Set(ctx, event, "width", v8::Number::New(iso, 1.0));
  Set(ctx, event, "height", v8::Number::New(iso, 1.0));
  Set(ctx, event, "pressure", v8::Number::New(iso, 0.5));
  Set(ctx, event, "tiltX", v8::Integer::New(iso, 0));
  Set(ctx, event, "tiltY", v8::Integer::New(iso, 0));
  Set(ctx, event, "twist", v8::Integer::New(iso, 0));
  event->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "PointerEvent"))
      .Check();
  info.GetReturnValue().Set(event);
}

void MessageEventCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return;
  std::string type;
  if (info.Length() >= 1 && info[0]->IsString()) type = Utf8(iso, info[0]);
  v8::Local<v8::Value> data = v8::Null(iso);
  if (info.Length() >= 2 && info[1]->IsObject()) {
    v8::Local<v8::Value> value;
    if (info[1].As<v8::Object>()->Get(ctx, S(iso, "data")).ToLocal(&value)) {
      data = value;
    }
  }
  info.GetReturnValue().Set(
      env->dom->MakeMessageEvent(ctx, type.c_str(), data));
}

void DispatchEvent(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom || info.Length() < 1 || !info[0]->IsObject()) return;
  v8::Local<v8::Object> event = info[0].As<v8::Object>();
  if (!GetEventState(ctx, event)) {
    auto state = std::make_unique<EventState>();
    EventState* raw = state.get();
    env->dom->event_states_.push_back(std::move(state));
    event->SetPrivate(ctx, EventKey(iso),
                      v8::External::New(iso, raw,
                                        v8::kExternalPointerTypeTagDefault))
        .Check();
    Set(ctx, event, "type", V8Str(iso, ""));
    Set(ctx, event, "bubbles", v8::Boolean::New(iso, false));
    Set(ctx, event, "cancelable", v8::Boolean::New(iso, false));
    Set(ctx, event, "defaultPrevented", v8::Boolean::New(iso, false));
    Set(ctx, event, "isTrusted", v8::Boolean::New(iso, false));
    AttachMethod(ctx, event, "preventDefault", PreventDefault);
    AttachMethod(ctx, event, "stopPropagation", StopPropagation);
    AttachMethod(ctx, event, "stopImmediatePropagation",
                 StopImmediatePropagation);
  }
  DomNode* node = ThisNode(info);
  if (node) {
    env->dom->InvokeEvent(node, event, false);
  } else {
    env->dom->InvokeEvent(nullptr, event, false);
  }
  v8::Local<v8::Value> prevented;
  bool default_prevented = false;
  if (event->Get(ctx, S(iso, "defaultPrevented")).ToLocal(&prevented)) {
    default_prevented = prevented->BooleanValue(iso);
  }
  info.GetReturnValue().Set(v8::Boolean::New(iso, !default_prevented));
}

}  // namespace

void DomRuntime::ApplyListeners(DomNode* node, v8::Local<v8::Object> event,
                                int phase) {
  v8::Local<v8::Context> ctx = context();
  EventState* state = GetEventState(ctx, event);
  if (!state) return;
  EventTargetState* target_state = node ? &node->events : &window_events_;
  const std::string type = Utf8(iso_, Get(ctx, event, "type"));
  v8::Local<v8::Object> self =
      node ? node->runtime->Wrap(node) : window_object();
  if (phase == 1) {
    ApplyListenerList(ctx, target_state, type, true, self, event, state);
  } else if (phase == 3) {
    ApplyListenerList(ctx, target_state, type, false, self, event, state);
  } else {
    ApplyListenerList(ctx, target_state, type, true, self, event, state);
    if (!state->immediate_stopped) {
      ApplyListenerList(ctx, target_state, type, false, self, event, state);
    }
  }
  if (!state->immediate_stopped) {
    v8::Local<v8::Value> handler;
    if (self->Get(ctx, V8Str(iso_, "on" + type)).ToLocal(&handler) &&
        handler->IsFunction()) {
      v8::Local<v8::Value> argv[] = {event};
      v8::TryCatch try_catch(iso_);
      (void)handler.As<v8::Function>()->Call(ctx, self, 1, argv);
    }
  }
}

void DomRuntime::InvokeEvent(DomNode* target, v8::Local<v8::Object> event,
                             bool trusted) {
  v8::Local<v8::Context> ctx = context();
  EventState* state = GetEventState(ctx, event);
  if (!state) return;
  state->trusted = trusted;
  v8::Local<v8::Object> target_obj =
      target ? target->runtime->Wrap(target) : window_object();
  Set(ctx, event, "target", target_obj);
  Set(ctx, event, "isTrusted", v8::Boolean::New(iso_, trusted));
  Set(ctx, event, "defaultPrevented", v8::Boolean::New(iso_, false));

  std::vector<DomNode*> path;
  if (target) {
    for (DomNode* n = target; n; n = n->parent) path.push_back(n);
  }

  Set(ctx, event, "currentTarget", window_object());
  Set(ctx, event, "eventPhase", v8::Integer::New(iso_, 1));
  ApplyListeners(nullptr, event, 1);
  if (state->propagation_stopped) {
    Set(ctx, event, "currentTarget", v8::Null(iso_));
    return;
  }
  for (int i = static_cast<int>(path.size()) - 1; i >= 1; --i) {
    DomNode* node = path[static_cast<size_t>(i)];
    Set(ctx, event, "currentTarget", node->runtime->Wrap(node));
    Set(ctx, event, "eventPhase", v8::Integer::New(iso_, 1));
    ApplyListeners(node, event, 1);
    if (state->propagation_stopped) {
      Set(ctx, event, "currentTarget", v8::Null(iso_));
      return;
    }
  }
  if (!path.empty()) {
    Set(ctx, event, "currentTarget", path[0]->runtime->Wrap(path[0]));
    Set(ctx, event, "eventPhase", v8::Integer::New(iso_, 2));
    ApplyListeners(path[0], event, 2);
    if (state->propagation_stopped) {
      Set(ctx, event, "currentTarget", v8::Null(iso_));
      return;
    }
  } else {
    Set(ctx, event, "currentTarget", window_object());
    Set(ctx, event, "eventPhase", v8::Integer::New(iso_, 2));
    ApplyListeners(nullptr, event, 2);
  }

  v8::Local<v8::Value> bubbles;
  bool does_bubble = false;
  if (event->Get(ctx, S(iso_, "bubbles")).ToLocal(&bubbles)) {
    does_bubble = bubbles->BooleanValue(iso_);
  }
  if (does_bubble) {
    for (size_t i = 1; i < path.size(); ++i) {
      Set(ctx, event, "currentTarget", path[i]->runtime->Wrap(path[i]));
      Set(ctx, event, "eventPhase", v8::Integer::New(iso_, 3));
      ApplyListeners(path[i], event, 3);
      if (state->propagation_stopped) break;
    }
    if (!state->propagation_stopped) {
      Set(ctx, event, "currentTarget", window_object());
      Set(ctx, event, "eventPhase", v8::Integer::New(iso_, 3));
      ApplyListeners(nullptr, event, 3);
    }
  }
  Set(ctx, event, "currentTarget", v8::Null(iso_));
  Set(ctx, event, "eventPhase", v8::Integer::New(iso_, 0));
}

void DomRuntime::Dispatch(DomNode* target, v8::Local<v8::Object> event,
                          bool trusted) {
  InvokeEvent(target, event, trusted);
}

void DomRuntime::DispatchWindow(const char* type, bool bubbles,
                                bool cancelable) {
  v8::Local<v8::Object> event =
      MakeEvent(context(), type, bubbles, cancelable, true);
  InvokeEvent(nullptr, event, true);
}

void DomRuntime::DispatchDocument(const char* type, bool bubbles,
                                  bool cancelable) {
  v8::Local<v8::Object> event =
      MakeEvent(context(), type, bubbles, cancelable, true);
  InvokeEvent(&doc_->root, event, true);
}

void DomRuntime::DispatchClick(DomNode* node) {
  if (!node) return;
  v8::Local<v8::Object> event =
      MakeMouseEvent(context(), "click", true, true, false);
  InvokeEvent(node, event, false);
}

void DomRuntime::DispatchInput(v8::Local<v8::Object> init, bool pointer) {
  v8::Local<v8::Context> ctx = context();
  v8::Isolate* iso = iso_;
  std::string type;
  v8::Local<v8::Value> value;
  if (init->Get(ctx, S(iso, "type")).ToLocal(&value)) type = Utf8(iso, value);
  DomNode* target = nullptr;
  if (init->Get(ctx, S(iso, "target")).ToLocal(&value)) {
    target = Unwrap(value);
  }
  if (!target) target = doc_->body ? doc_->body : doc_->html;
  v8::Local<v8::Object> event =
      MakeMouseEvent(ctx, type.c_str(), true, true, true);
  for (const char* key : {"clientX", "clientY", "pageX", "pageY", "screenX",
                          "screenY", "offsetX", "offsetY", "movementX",
                          "movementY", "button", "buttons"}) {
    if (init->Get(ctx, S(iso, key)).ToLocal(&value) && !value->IsUndefined()) {
      Set(ctx, event, key, value);
    }
  }
  if (pointer) {
    for (const char* key : {"pointerId", "pointerType", "isPrimary", "width",
                            "height", "pressure", "tiltX", "tiltY", "twist"}) {
      if (init->Get(ctx, S(iso, key)).ToLocal(&value) &&
          !value->IsUndefined()) {
        Set(ctx, event, key, value);
      }
    }
    event->Set(ctx, v8::Symbol::GetToStringTag(iso),
               V8Str(iso, "PointerEvent"))
        .Check();
  }
  Set(ctx, event, "isTrusted", v8::Boolean::New(iso, true));
  InvokeEvent(target, event, true);
}

void DomRuntime::RecordNetRequest(v8::Local<v8::Context> ctx,
                                  v8::Local<v8::Object> entry) {
  v8::Local<v8::Object> window = window_object();
  if (window.IsEmpty()) return;
  v8::Local<v8::Value> tool;
  if (!window->Get(ctx, V8Str(iso_, env_->tool_namespace)).ToLocal(&tool) ||
      !tool->IsObject()) {
    return;
  }
  v8::Local<v8::Value> netlog;
  if (!tool.As<v8::Object>()->Get(ctx, S(iso_, "netLog")).ToLocal(&netlog) ||
      !netlog->IsObject()) {
    return;
  }
  v8::Local<v8::Value> entries;
  if (!netlog.As<v8::Object>()->Get(ctx, S(iso_, "entries")).ToLocal(&entries) ||
      !entries->IsArray()) {
    return;
  }
  v8::Local<v8::Array> array = entries.As<v8::Array>();
  array->Set(ctx, array->Length(), entry).Check();
}

bool IsAllReceiver(const v8::FunctionCallbackInfo<v8::Value>& info);

void AllItem(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (!IsAllReceiver(info)) {
    iso->ThrowException(v8::Exception::TypeError(V8Str(iso, "Illegal invocation")));
    return;
  }
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return;
  env->dom->SyncAllCollection(false);
  int index = info.Length() > 0 ? info[0]->Int32Value(ctx).FromMaybe(-1) : -1;
  if (index >= 0 && index < static_cast<int>(env->dom->all_nodes_.size())) {
    info.GetReturnValue().Set(env->dom->Wrap(env->dom->all_nodes_[index]));
  }
}

void AllNamedItem(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (!IsAllReceiver(info)) {
    iso->ThrowException(v8::Exception::TypeError(V8Str(iso, "Illegal invocation")));
    return;
  }
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom || info.Length() < 1) return;
  env->dom->SyncAllCollection(false);
  const std::string name = Utf8(iso, info[0]);
  if (name.empty()) return;
  for (DomNode* node : env->dom->all_nodes_) {
    if (!node) continue;
    auto id = node->attrs.find("id");
    if (id != node->attrs.end() && id->second == name) {
      info.GetReturnValue().Set(env->dom->Wrap(node));
      return;
    }
    auto named = node->attrs.find("name");
    if (named != node->attrs.end() && named->second == name) {
      info.GetReturnValue().Set(env->dom->Wrap(node));
      return;
    }
  }
  info.GetReturnValue().SetNull();
}

void MediaCanPlayType(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  std::string mime;
  if (info.Length() >= 1) mime = Utf8(iso, info[0]);
  for (char& ch : mime) ch = static_cast<char>(std::tolower(ch));
  const bool has_codecs = mime.find("codecs=") != std::string::npos;
  auto starts = [&mime](const char* p) { return mime.rfind(p, 0) == 0; };
  auto has = [&mime](const char* p) { return mime.find(p) != std::string::npos; };
  std::string result;
  if (starts("video/mp4") || starts("audio/mp4") || starts("video/x-m4v") ||
      starts("video/quicktime")) {
    if (!has_codecs) {
      result = "maybe";
    } else if (has("avc1") || has("avc3") || has("mp4a") || has("hvc1") ||
               has("hev1")) {
      result = "probably";
    } else {
      result = "maybe";
    }
  } else if (starts("video/webm") || starts("audio/webm")) {
    if (!has_codecs || has("vp8") || has("vp9") || has("vp09") || has("av01") ||
        has("opus") || has("vorbis")) {
      result = "probably";
    } else {
      result = "maybe";
    }
  } else if (starts("audio/mpeg") || starts("audio/mp3")) {
    result = "probably";
  } else if (starts("audio/ogg") || starts("video/ogg") ||
             starts("application/ogg")) {
    result = "probably";
  } else if (starts("audio/flac") || starts("audio/x-flac")) {
    result = "probably";
  } else if (starts("audio/wav") || starts("audio/x-wav") ||
             starts("audio/wave")) {
    result = "maybe";
  } else if (starts("video/3gpp") || starts("audio/3gpp")) {
    result = "maybe";
  } else if (starts("application/vnd.apple.mpegurl") ||
             starts("application/x-mpegurl")) {
    result = "maybe";
  }
  info.GetReturnValue().Set(V8Str(iso, result));
}

void AllIteratorNext(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> self = info.This();
  v8::Local<v8::Value> items_value;
  if (!self->Get(ctx, S(iso, "items")).ToLocal(&items_value) ||
      !items_value->IsArray()) {
    return;
  }
  v8::Local<v8::Array> items = items_value.As<v8::Array>();
  int index = 0;
  v8::Local<v8::Value> index_value;
  if (self->Get(ctx, S(iso, "i")).ToLocal(&index_value)) {
    index = index_value->Int32Value(ctx).FromMaybe(0);
  }
  v8::Local<v8::Object> out = v8::Object::New(iso);
  if (index >= 0 && index < static_cast<int>(items->Length())) {
    v8::Local<v8::Value> value;
    if (!items->Get(ctx, static_cast<uint32_t>(index)).ToLocal(&value)) {
      value = v8::Undefined(iso);
    }
    Set(ctx, self, "i", v8::Integer::New(iso, index + 1));
    Set(ctx, out, "value", value);
    Set(ctx, out, "done", v8::Boolean::New(iso, false));
  } else {
    Set(ctx, out, "value", v8::Undefined(iso));
    Set(ctx, out, "done", v8::Boolean::New(iso, true));
  }
  info.GetReturnValue().Set(out);
}

void AllIterator(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (env && env->dom) env->dom->SyncAllCollection(false);
  const int count =
      env && env->dom ? static_cast<int>(env->dom->all_nodes_.size()) : 0;
  v8::Local<v8::Array> items = v8::Array::New(iso, count);
  if (env && env->dom) {
    for (int i = 0; i < count; ++i) {
      items->Set(ctx, static_cast<uint32_t>(i),
                 env->dom->Wrap(env->dom->all_nodes_[i]))
          .Check();
    }
  }
  v8::Local<v8::Object> out = v8::Object::New(iso);
  Set(ctx, out, "items", items);
  Set(ctx, out, "i", v8::Integer::New(iso, 0));
  Set(ctx, out, "next",
      v8::Function::New(ctx, AllIteratorNext).ToLocalChecked());
  info.GetReturnValue().Set(out);
}

// HTMLAllCollection members are platform accessors in Chrome: calling them
// with a foreign receiver throws "Illegal invocation".
bool IsAllReceiver(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom || env->dom->html_dda_.IsEmpty()) return false;
  v8::Local<v8::Value> dda = env->dom->html_dda_.Get(iso);
  return dda->StrictEquals(info.This());
}

void AllLengthGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (!IsAllReceiver(info)) {
    iso->ThrowException(v8::Exception::TypeError(V8Str(iso, "Illegal invocation")));
    return;
  }
  ContextEnv* env = GetEnv(iso);
  int n = 0;
  if (env && env->dom) {
    env->dom->SyncAllCollection(false);
    n = static_cast<int>(env->dom->all_nodes_.size());
  }
  info.GetReturnValue().Set(n);
}

void DomRuntime::SyncAllCollection(bool bind) {
  (void)bind;
  all_nodes_.clear();
  if (!doc_) {
    all_count_ = 0;
    all_synced_ = true;
    return;
  }
  std::function<void(DomNode*)> walk = [&](DomNode* node) {
    if (!node) return;
    if (node != &doc_->root && node->type == DomNodeType::kElement)
      all_nodes_.push_back(node);
    for (const auto& child : node->children) walk(child.get());
  };
  walk(&doc_->root);
  all_count_ = static_cast<int>(all_nodes_.size());
  all_synced_ = true;
}

namespace {

DomNode* ResolveAllKey(DomRuntime* dom, const std::string& key) {
  if (!dom || key.empty()) return nullptr;
  dom->SyncAllCollection(false);
  bool numeric = true;
  for (char ch : key) {
    if (ch < '0' || ch > '9') {
      numeric = false;
      break;
    }
  }
  if (numeric) {
    if (key.size() > 9) return nullptr;
    size_t index = 0;
    for (char ch : key) index = index * 10 + static_cast<size_t>(ch - '0');
    if (index < dom->all_nodes_.size()) return dom->all_nodes_[index];
    return nullptr;
  }
  static const char* kReserved[] = {
      "length", "item", "namedItem", "forEach", "entries", "keys", "values",
      "constructor", "__proto__"};
  for (const char* reserved : kReserved) {
    if (key == reserved) return nullptr;
  }
  for (DomNode* node : dom->all_nodes_) {
    if (!node) continue;
    auto id = node->attrs.find("id");
    if (id != node->attrs.end() && id->second == key) return node;
    auto name = node->attrs.find("name");
    if (name != node->attrs.end() && name->second == key) return node;
  }
  return nullptr;
}

void AllCallAsFunction(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().SetNull();
}

v8::Intercepted AllIndexedGetter(
    uint32_t index, const v8::PropertyCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return v8::Intercepted::kNo;
  env->dom->SyncAllCollection(false);
  if (index >= env->dom->all_nodes_.size()) return v8::Intercepted::kNo;
  info.GetReturnValue().Set(env->dom->Wrap(env->dom->all_nodes_[index]));
  return v8::Intercepted::kYes;
}

v8::Intercepted AllIndexedQuery(
    uint32_t index, const v8::PropertyCallbackInfo<v8::Integer>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return v8::Intercepted::kNo;
  env->dom->SyncAllCollection(false);
  if (index >= env->dom->all_nodes_.size()) return v8::Intercepted::kNo;
  info.GetReturnValue().Set(
      v8::Integer::New(iso, static_cast<int>(v8::PropertyAttribute::None)));
  return v8::Intercepted::kYes;
}

v8::Intercepted AllIndexedSetter(
    uint32_t index, v8::Local<v8::Value> value,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  return v8::Intercepted::kNo;
}

v8::Intercepted AllIndexedDeleter(
    uint32_t index,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  return v8::Intercepted::kNo;
}

void AllIndexedEnumerator(const v8::PropertyCallbackInfo<v8::Array>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  uint32_t count = 0;
  if (env && env->dom) {
    env->dom->SyncAllCollection(false);
    count = static_cast<uint32_t>(env->dom->all_nodes_.size());
  }
  v8::Local<v8::Array> out = v8::Array::New(iso, count);
  for (uint32_t i = 0; i < count; ++i) {
    out->Set(ctx, i, v8::Integer::NewFromUnsigned(iso, i)).Check();
  }
  info.GetReturnValue().Set(out);
}

v8::Intercepted AllNamedGetter(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (!property->IsString()) return v8::Intercepted::kNo;
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  if (!*key) return v8::Intercepted::kNo;
  DomNode* node = ResolveAllKey(env->dom, *key);
  if (!node) return v8::Intercepted::kNo;
  info.GetReturnValue().Set(env->dom->Wrap(node));
  return v8::Intercepted::kYes;
}

v8::Intercepted AllNamedQuery(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Integer>& info) {
  v8::Isolate* iso = info.GetIsolate();
  if (!property->IsString()) return v8::Intercepted::kNo;
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return v8::Intercepted::kNo;
  v8::String::Utf8Value key(iso, property);
  if (!*key) return v8::Intercepted::kNo;
  DomNode* node = ResolveAllKey(env->dom, *key);
  if (!node) return v8::Intercepted::kNo;
  info.GetReturnValue().Set(
      v8::Integer::New(iso, static_cast<int>(v8::PropertyAttribute::None)));
  return v8::Intercepted::kYes;
}

v8::Intercepted AllNamedSetter(
    v8::Local<v8::Name> property, v8::Local<v8::Value> value,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  return v8::Intercepted::kNo;
}

v8::Intercepted AllNamedDeleter(
    v8::Local<v8::Name> property,
    const v8::PropertyCallbackInfo<v8::Boolean>& info) {
  return v8::Intercepted::kNo;
}

void AllNamedEnumerator(const v8::PropertyCallbackInfo<v8::Array>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  int count = 0;
  if (env && env->dom) {
    env->dom->SyncAllCollection(false);
    count = static_cast<int>(env->dom->all_nodes_.size());
  }
  v8::Local<v8::Array> out = v8::Array::New(iso, count);
  for (int i = 0; i < count; ++i) {
    v8::Local<v8::String> key =
        v8::Integer::New(iso, i)->ToString(ctx).ToLocalChecked();
    out->Set(ctx, static_cast<uint32_t>(i), key).Check();
  }
  info.GetReturnValue().Set(out);
}

}  // namespace

void DomRuntime::InstallPrototypes(v8::Local<v8::Context> ctx) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::FunctionTemplate> event_tpl =
      v8::FunctionTemplate::New(iso, EventCtor);
  event_tpl->SetClassName(S(iso, "Event"));
  event_ctor_.Reset(iso, event_tpl->GetFunction(ctx).ToLocalChecked());
  Set(ctx, ctx->Global(), "Event", event_ctor());

  v8::Local<v8::FunctionTemplate> mouse_tpl =
      v8::FunctionTemplate::New(iso, MouseEventCtor);
  mouse_tpl->SetClassName(S(iso, "MouseEvent"));
  mouse_event_ctor_.Reset(iso, mouse_tpl->GetFunction(ctx).ToLocalChecked());
  Set(ctx, ctx->Global(), "MouseEvent", mouse_event_ctor());

  v8::Local<v8::FunctionTemplate> pointer_tpl =
      v8::FunctionTemplate::New(iso, PointerEventCtor);
  pointer_tpl->SetClassName(S(iso, "PointerEvent"));
  pointer_event_ctor_.Reset(iso, pointer_tpl->GetFunction(ctx).ToLocalChecked());
  Set(ctx, ctx->Global(), "PointerEvent", pointer_event_ctor());

  v8::Local<v8::FunctionTemplate> message_tpl =
      v8::FunctionTemplate::New(iso, MessageEventCtor);
  message_tpl->SetClassName(S(iso, "MessageEvent"));
  message_event_ctor_.Reset(iso, message_tpl->GetFunction(ctx).ToLocalChecked());
  Set(ctx, ctx->Global(), "MessageEvent", message_event_ctor());

  auto set_ctor_len = [&](v8::Local<v8::Function> fn, int len) {
    fn->DefineOwnProperty(ctx, S(iso, "length"), v8::Integer::New(iso, len),
                          v8::PropertyAttribute::DontEnum)
        .Check();
  };
  set_ctor_len(event_ctor(), 1);
  set_ctor_len(mouse_event_ctor(), 1);
  set_ctor_len(pointer_event_ctor(), 1);
  set_ctor_len(message_event_ctor(), 1);

  auto make_interface = [&](const char* name) {
    v8::Local<v8::FunctionTemplate> tpl = v8::FunctionTemplate::New(iso);
    tpl->SetClassName(S(iso, name));
    v8::Local<v8::Function> fn = tpl->GetFunction(ctx).ToLocalChecked();
    fn->DefineOwnProperty(ctx, S(iso, "arguments"), v8::Null(iso),
                          v8::PropertyAttribute::DontEnum)
        .Check();
    fn->DefineOwnProperty(ctx, S(iso, "caller"), v8::Null(iso),
                          v8::PropertyAttribute::DontEnum)
        .Check();
    ctx->Global()
        ->DefineOwnProperty(ctx, S(iso, name), fn,
                            v8::PropertyAttribute::DontEnum)
        .Check();
    v8::Local<v8::Value> proto;
    if (fn->Get(ctx, S(iso, "prototype")).ToLocal(&proto) &&
        proto->IsObject()) {
      v8::Local<v8::Object> proto_obj = proto.As<v8::Object>();
      proto_obj
          ->DefineOwnProperty(ctx, S(iso, "constructor"), fn,
                              v8::PropertyAttribute::DontEnum)
          .Check();
      proto_obj
          ->DefineOwnProperty(ctx, v8::Symbol::GetToStringTag(iso),
                              V8Str(iso, name),
                              v8::PropertyAttribute::DontEnum)
          .Check();
      return proto_obj;
    }
    return v8::Object::New(iso);
  };
  v8::Local<v8::Object> event_target_proto = make_interface("EventTarget");
  AttachMethod(ctx, event_target_proto, "addEventListener", AddEventListener, 2);
  AttachMethod(ctx, event_target_proto, "removeEventListener",
               RemoveEventListener, 2);
  AttachMethod(ctx, event_target_proto, "dispatchEvent", DispatchEvent, 1);
  // iv8/Blink order: operations first, constructor last on EventTarget.prototype.
  {
    v8::Local<v8::Value> ctor_value;
    if (event_target_proto->Get(ctx, S(iso, "constructor")).ToLocal(&ctor_value)) {
      (void)event_target_proto->Delete(ctx, S(iso, "constructor"));
      (void)event_target_proto->DefineOwnProperty(ctx, S(iso, "constructor"),
                                                  ctor_value, v8::DontEnum);
    }
  }
  // Chrome: Screen and Performance inherit from EventTarget.
  for (const char* iface : {"Screen", "Performance", "NetworkInformation", "BatteryManager"}) {
    v8::Local<v8::Value> ctor_value;
    if (!ctx->Global()->Get(ctx, S(iso, iface)).ToLocal(&ctor_value) ||
        !ctor_value->IsFunction()) {
      continue;
    }
    v8::Local<v8::Value> proto_value;
    if (ctor_value.As<v8::Function>()
            ->Get(ctx, S(iso, "prototype"))
            .ToLocal(&proto_value) &&
        proto_value->IsObject()) {
      proto_value.As<v8::Object>()
          ->SetPrototype(ctx, event_target_proto)
          .Check();
    }
  }
  v8::Local<v8::Object> node_proto = make_interface("Node");
  node_proto->SetPrototype(ctx, event_target_proto).Check();
  AttachNodePrototypeApis(ctx, node_proto);
  v8::Local<v8::Object> element_proto = make_interface("Element");
  AttachElementPrototypeApis(ctx, element_proto);
  v8::Local<v8::Object> html_proto = make_interface("HTMLElement");
  v8::Local<v8::Object> canvas_proto = make_interface("HTMLCanvasElement");
  AttachCanvasPrototype(iso, ctx, canvas_proto);
  v8::Local<v8::Object> document_proto = make_interface("Document");
  v8::Local<v8::Object> text_proto = make_interface("Text");
  AttachCharacterDataApis(ctx, text_proto);
  v8::Local<v8::Object> comment_proto = make_interface("Comment");
  AttachCharacterDataApis(ctx, comment_proto);
  v8::Local<v8::Object> fragment_proto = make_interface("DocumentFragment");
  element_proto->SetPrototype(ctx, node_proto).Check();
  html_proto->SetPrototype(ctx, element_proto).Check();
  canvas_proto->SetPrototype(ctx, html_proto).Check();
  document_proto->SetPrototype(ctx, node_proto).Check();
  AttachDocumentPrototypeApis(ctx, document_proto);
  text_proto->SetPrototype(ctx, node_proto).Check();
  comment_proto->SetPrototype(ctx, node_proto).Check();
  fragment_proto->SetPrototype(ctx, node_proto).Check();
  node_proto_.Reset(iso, node_proto);
  element_proto_.Reset(iso, element_proto);
  html_element_proto_.Reset(iso, html_proto);
  canvas_proto_.Reset(iso, canvas_proto);
  document_proto_.Reset(iso, document_proto);
  event_target_proto_.Reset(iso, event_target_proto);
  text_proto_.Reset(iso, text_proto);
  comment_proto_.Reset(iso, comment_proto);
  fragment_proto_.Reset(iso, fragment_proto);

  v8::Local<v8::Object> window_proto = make_interface("Window");
  // Blink/iv8 insert WindowProperties between Window.prototype and
  // EventTarget.prototype; window-prototype walks observe the extra level.
  v8::Local<v8::Object> window_properties = v8::Object::New(iso);
  (void)window_properties->DefineOwnProperty(
      ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "WindowProperties"),
      v8::DontEnum);
  window_properties->SetPrototype(ctx, event_target_proto).Check();
  window_proto->SetPrototype(ctx, window_properties).Check();
  // Blink/iv8 Window.prototype order: PERSISTENT, TEMPORARY, constructor;
  // `origin` lives on the global object, not on the prototype.
  {
    v8::Local<v8::Value> ctor_value;
    if (window_proto->Get(ctx, S(iso, "constructor")).ToLocal(&ctor_value)) {
      (void)window_proto->Delete(ctx, S(iso, "constructor"));
      (void)window_proto->Delete(ctx, S(iso, "origin"));
      (void)window_proto->DefineOwnProperty(
          ctx, S(iso, "PERSISTENT"), v8::Integer::New(iso, 1),
          static_cast<v8::PropertyAttribute>(v8::None));
      (void)window_proto->DefineOwnProperty(
          ctx, S(iso, "TEMPORARY"), v8::Integer::New(iso, 0),
          static_cast<v8::PropertyAttribute>(v8::None));
      (void)window_proto->DefineOwnProperty(ctx, S(iso, "constructor"),
                                            ctor_value, v8::DontEnum);
    }
  }
  window_proto_.Reset(iso, window_proto);
  // Keep the default global prototype for page-script compatibility.
  v8::Local<v8::Object> html_document = make_interface("HTMLDocument");
  html_document->SetPrototype(ctx, document_proto).Check();
  html_document_proto_.Reset(iso, html_document);
  make_interface("CanvasRenderingContext2D");
  for (const char* name :
       {"HTMLDivElement", "HTMLSpanElement", "HTMLScriptElement",
        "HTMLStyleElement", "HTMLInputElement", "HTMLButtonElement",
        "HTMLAnchorElement", "HTMLImageElement", "HTMLBodyElement",
        "HTMLHtmlElement", "HTMLHeadElement", "HTMLLinkElement",
         "HTMLFormElement", "HTMLIFrameElement", "HTMLVideoElement",
         "HTMLAudioElement", "HTMLTableElement", "HTMLUListElement",
         "HTMLLIElement", "HTMLParagraphElement", "HTMLTemplateElement",
         "HTMLMetaElement", "HTMLBaseElement",
         "CharacterData", "DocumentType"}) {
    v8::Local<v8::Object> specific = make_interface(name);
    specific->SetPrototype(ctx, html_proto).Check();
    html_protos_[name].Reset(iso, specific);
  }
  make_interface("SVGElement")->SetPrototype(ctx, element_proto).Check();

  for (const char* media : {"HTMLVideoElement", "HTMLAudioElement"}) {
    auto it = html_protos_.find(media);
    if (it == html_protos_.end() || it->second.IsEmpty()) continue;
    v8::Local<v8::Function> fn =
        v8::Function::New(ctx, MediaCanPlayType).ToLocalChecked();
    fn->SetName(S(iso, "canPlayType"));
    fn->DefineOwnProperty(ctx, S(iso, "length"), v8::Integer::New(iso, 1),
                          v8::PropertyAttribute::DontEnum)
        .Check();
    it->second.Get(iso)
        ->DefineOwnProperty(ctx, S(iso, "canPlayType"), fn,
                            v8::PropertyAttribute::None)
        .Check();
  }

  // HTMLCollection / NodeList / NamedNodeMap: real array-like collection
  // interfaces (Chrome fingerprints these; plain Arrays are observable).
  for (const char* name : {"HTMLCollection", "NodeList", "NamedNodeMap"}) {
    v8::Local<v8::Object> proto = make_interface(name);
    html_protos_[name].Reset(iso, proto);
  }
  auto array_proto_member = [&](const char* member) -> v8::Local<v8::Value> {
    v8::Local<v8::Value> arr;
    if (!ctx->Global()->Get(ctx, S(iso, "Array")).ToLocal(&arr) ||
        !arr->IsObject()) {
      return v8::Undefined(iso);
    }
    v8::Local<v8::Value> proto_value;
    if (!arr.As<v8::Object>()
             ->Get(ctx, S(iso, "prototype"))
             .ToLocal(&proto_value) ||
        !proto_value->IsObject()) {
      return v8::Undefined(iso);
    }
    v8::Local<v8::Value> value;
    if (proto_value.As<v8::Object>()->Get(ctx, S(iso, member)).ToLocal(&value)) {
      return value;
    }
    return v8::Undefined(iso);
  };
  auto array_proto_iterator = [&]() -> v8::Local<v8::Value> {
    v8::Local<v8::Value> arr;
    if (!ctx->Global()->Get(ctx, S(iso, "Array")).ToLocal(&arr) ||
        !arr->IsObject()) {
      return v8::Undefined(iso);
    }
    v8::Local<v8::Value> proto_value;
    if (!arr.As<v8::Object>()
             ->Get(ctx, S(iso, "prototype"))
             .ToLocal(&proto_value) ||
        !proto_value->IsObject()) {
      return v8::Undefined(iso);
    }
    v8::Local<v8::Value> value;
    if (proto_value.As<v8::Object>()
            ->Get(ctx, v8::Symbol::GetIterator(iso))
            .ToLocal(&value)) {
      return value;
    }
    return v8::Undefined(iso);
  };
  auto collection_proto = [&](const char* name) -> v8::Local<v8::Object> {
    auto it = html_protos_.find(name);
    if (it == html_protos_.end() || it->second.IsEmpty()) {
      return v8::Object::New(iso);
    }
    return it->second.Get(iso);
  };
  {
    v8::Local<v8::Object> proto = collection_proto("HTMLCollection");
    AttachMethod(ctx, proto, "item", CollectionItem, 1);
    AttachMethod(ctx, proto, "namedItem", CollectionNamedItem, 1);
    v8::Local<v8::Value> iterator = array_proto_iterator();
    if (iterator->IsFunction()) {
      (void)proto->DefineOwnProperty(ctx, v8::Symbol::GetIterator(iso),
                                     iterator, v8::DontEnum);
    }
  }
  {
    v8::Local<v8::Object> proto = collection_proto("NodeList");
    AttachMethod(ctx, proto, "item", CollectionItem, 1);
    v8::Local<v8::Value> for_each = array_proto_member("forEach");
    if (for_each->IsFunction()) {
      (void)proto->DefineOwnProperty(ctx, S(iso, "forEach"), for_each,
                                     v8::DontEnum);
    }
    v8::Local<v8::Value> iterator = array_proto_iterator();
    if (iterator->IsFunction()) {
      (void)proto->DefineOwnProperty(ctx, v8::Symbol::GetIterator(iso),
                                     iterator, v8::DontEnum);
    }
  }
  {
    v8::Local<v8::Object> proto = collection_proto("NamedNodeMap");
    AttachMethod(ctx, proto, "item", CollectionItem, 1);
    AttachMethod(ctx, proto, "namedItem", CollectionNamedItem, 1);
    AttachMethod(ctx, proto, "getNamedItem", CollectionNamedItem, 1);
    v8::Local<v8::Value> iterator = array_proto_iterator();
    if (iterator->IsFunction()) {
      (void)proto->DefineOwnProperty(ctx, v8::Symbol::GetIterator(iso),
                                     iterator, v8::DontEnum);
    }
  }
  v8::Local<v8::Object> all_collection = make_interface("HTMLAllCollection");
  all_collection
      ->DefineOwnProperty(ctx, v8::Symbol::GetToStringTag(iso),
                          V8Str(iso, "HTMLAllCollection"),
                          v8::PropertyAttribute::DontEnum)
      .Check();
  auto add_all_method = [&](const char* name, v8::FunctionCallback cb) {
    v8::Local<v8::Function> fn =
        v8::Function::New(ctx, cb).ToLocalChecked();
    fn->SetName(S(iso, name));
    if (std::string(name) == "namedItem") {
      fn->DefineOwnProperty(ctx, S(iso, "length"), v8::Integer::New(iso, 1),
                            v8::PropertyAttribute::DontEnum)
          .Check();
    }
    all_collection
        ->DefineOwnProperty(ctx, S(iso, name), fn,
                            v8::PropertyAttribute::None)
        .Check();
  };
  v8::Local<v8::Function> length_getter =
      v8::Function::New(ctx, AllLengthGetter).ToLocalChecked();
  length_getter->SetName(V8Str(iso, "get length"));
  all_collection->SetAccessorProperty(S(iso, "length"), length_getter);
  v8::Local<v8::Function> all_iterator =
      v8::Function::New(ctx, AllIterator).ToLocalChecked();
  all_collection
      ->DefineOwnProperty(ctx, v8::Symbol::GetIterator(iso), all_iterator,
                          v8::PropertyAttribute::DontEnum)
      .Check();
  add_all_method("item", AllItem);
  add_all_method("namedItem", AllNamedItem);
  {
    v8::Local<v8::Value> ctor_value;
    if (all_collection->Get(ctx, S(iso, "constructor")).ToLocal(&ctor_value)) {
      all_collection->Delete(ctx, S(iso, "constructor")).FromMaybe(false);
      all_collection
          ->DefineOwnProperty(ctx, S(iso, "constructor"), ctor_value,
                              v8::PropertyAttribute::DontEnum)
          .Check();
    }
  }
  html_protos_["HTMLAllCollection"].Reset(iso, all_collection);
}

static const char kElementShim[] = R"JS(
(function(){
  function attr(el,n){ try{var v=el.getAttribute(n); return v==null?'':String(v);}catch(e){return '';} }
  function setAttr(el,n,v){ try{el.setAttribute(n,String(v));}catch(e){} }
  function hasAttr(el,n){ try{return !!el.hasAttribute(n);}catch(e){return false;} }
  function abs(u){ if(!u) return ''; try{ return new URL(String(u), location.href).href; }catch(e){ return String(u); } }
  function def(proto,name,get,set){ if(!proto) return; try{ Object.defineProperty(proto,name,{configurable:true,enumerable:true,get:get,set:set}); }catch(e){} }
  function method(proto,name,fn){ if(!proto) return; try{ Object.defineProperty(proto,name,{configurable:true,enumerable:true,writable:true,value:fn}); }catch(e){} }
  function prop(proto,name,attrName,absolute){ def(proto,name,function(){var v=attr(this,attrName); return absolute?abs(v):v;},function(v){setAttr(this,attrName,v);}); }
  function boolProp(proto,name,attrName){ def(proto,name,function(){return hasAttr(this,attrName);},function(v){ if(v){setAttr(this,attrName,'');} else { try{this.removeAttribute(attrName);}catch(e){} } }); }

  try {
    var _ua = { isActive: false, hasBeenActive: false, addEventListener: function(){}, removeEventListener: function(){} };
    Object.defineProperty(Navigator.prototype, 'userActivation',
      { configurable: true, enumerable: true, get: function(){ return _ua; } });
  } catch(e) {}
  try {
    Object.defineProperty(Document.prototype, 'domain',
      { configurable: true, enumerable: true,
        get: function(){ return location.hostname; },
        set: function(v){} });
  } catch(e) {}
  try {
    Object.defineProperty(Document.prototype, 'referrer',
      { configurable: true, enumerable: true, get: function(){ return ''; } });
  } catch(e) {}
  try {
    Object.defineProperty(Document.prototype, 'baseURI',
      { configurable: true, enumerable: true, get: function(){ return String(location.href); } });
  } catch(e) {}
  try {
    Object.defineProperty(Document.prototype, 'dir',
      { configurable: true, enumerable: true, get: function(){ return ''; }, set: function(v){} });
  } catch(e) {}
  try {
    Object.defineProperty(Document.prototype, 'designMode',
      { configurable: true, enumerable: true, get: function(){ return 'off'; }, set: function(v){} });
  } catch(e) {}
  try {
    Object.defineProperty(Document.prototype, 'lastModified',
      { configurable: true, enumerable: true, get: function(){ return ''; } });
  } catch(e) {}
  ['alinkColor','bgColor','fgColor','linkColor','vlinkColor'].forEach(function(k){
    try {
      Object.defineProperty(Document.prototype, k,
        { configurable: true, enumerable: true, get: function(){ return ''; }, set: function(v){} });
    } catch(e) {}
  });
  try {
    Object.defineProperty(window, 'origin',
      { configurable: true, enumerable: true, get: function(){ return String(location.origin); } });
  } catch(e) {}

  var A = window.HTMLAnchorElement && HTMLAnchorElement.prototype;
  if (A) {
    prop(A,'href','href',true); prop(A,'target','target',false); prop(A,'rel','rel',false);
    prop(A,'download','download',false); prop(A,'hreflang','hreflang',false); prop(A,'type','type',false);
    prop(A,'name','name',false); prop(A,'rev','rev',false); prop(A,'shape','shape',false);
    prop(A,'coords','coords',false); prop(A,'charset','charset',false);
    def(A,'text',function(){return this.textContent;},function(v){this.textContent=v;});
    function urlOf(u){ try { return new URL(String(u == null ? '' : u), location.href); } catch(e) { return null; } }
    function urlPart(name){ return function(){ var x = urlOf(this.href); return x ? (x[name] || '') : ''; }; }
    ['protocol','host','hostname','port','pathname','search','hash','origin','username','password']
      .forEach(function(k){ def(A, k, urlPart(k)); });
    method(A,'toString',function(){ return this.href; });
  }

  var HT = window.HTMLElement && HTMLElement.prototype;
  if (HT) {
    prop(HT,'lang','lang',false); prop(HT,'dir','dir',false); prop(HT,'title','title',false);
    var _click = HT.click;
    method(HT,'click',function(){
      try{ if(this.tagName==='A' && this.href) location.assign(this.href); }catch(e){}
      if(typeof _click==='function') return _click.apply(this,arguments);
    });
  }

  var F = window.HTMLFormElement && HTMLFormElement.prototype;
  if (F) {
    def(F,'action',function(){return abs(attr(this,'action')||location.href);},function(v){setAttr(this,'action',v);});
    def(F,'method',function(){return (attr(this,'method')||'get').toLowerCase();},function(v){setAttr(this,'method',v);});
    def(F,'enctype',function(){return attr(this,'enctype')||'application/x-www-form-urlencoded';},function(v){setAttr(this,'enctype',v);});
    prop(F,'target','target',false);
    prop(F,'name','name',false); prop(F,'acceptCharset','accept-charset',false);
    def(F,'elements',function(){
      try{ var a=this.querySelectorAll('input,select,textarea,button'); var out=[]; for(var i=0;i<a.length;i++) out.push(a[i]); return out; }
      catch(e){ return []; }
    });
    def(F,'length',function(){ return this.elements.length; });
    method(F,'submit',function(){ try{ location.assign(this.action); }catch(e){} });
    method(F,'requestSubmit',function(){ try{ this.submit(); }catch(e){} });
    method(F,'reset',function(){});
  }

  var IF = window.HTMLIFrameElement && HTMLIFrameElement.prototype;
  if (IF) {
    prop(IF,'src','src',true); prop(IF,'srcdoc','srcdoc',false); prop(IF,'name','name',false);
    prop(IF,'width','width',false); prop(IF,'height','height',false);
    prop(IF,'sandbox','sandbox',false); prop(IF,'allow','allow',false); prop(IF,'loading','loading',false);
    var docs = new WeakMap(), wins = new WeakMap();
    function makeDoc(frame){
      var doc = {
        _html: '',
        get URL(){ return (frame && frame.src) || location.href; },
        get readyState(){ return 'complete'; },
        get cookie(){ return document.cookie; },
        set cookie(v){ document.cookie = v; },
        get location(){ return location; },
        write: function(s){ this._html += String(s); },
        writeln: function(s){ this._html += String(s) + '\n'; },
        open: function(){ this._html = ''; return this; },
        close: function(){
          var h = this._html; this._html = '';
          var re = /<script[^>]*>([\s\S]*?)<\/script>/gi, m;
          while ((m = re.exec(h))) { try { (0,eval)(m[1]); } catch(e) {} }
        },
        getElementById: function(id){ return document.getElementById(id); },
        querySelector: function(sel){ return document.querySelector(sel); },
        querySelectorAll: function(sel){ return document.querySelectorAll(sel); },
        createElement: function(t){ return document.createElement(t); },
        createTextNode: function(t){ return document.createTextNode(t); },
        createEvent: function(t){ try{ return document.createEvent(t); }catch(e){ return {}; } },
        getElementsByTagName: function(t){ try{ return document.getElementsByTagName(t); }catch(e){ return []; } }
      };
      try{ Object.defineProperty(doc,'body',{get:function(){return document.body;}}); }catch(e){}
      try{ Object.defineProperty(doc,'head',{get:function(){return document.head;}}); }catch(e){}
      try{ Object.defineProperty(doc,'documentElement',{get:function(){return document.documentElement;}}); }catch(e){}
      return doc;
    }
    function makeWin(frame, doc){
      var w = {
        document: doc, location: location, navigator: navigator, screen: screen,
        localStorage: localStorage, sessionStorage: sessionStorage,
        crypto: crypto, performance: performance,
        eval: function(s){ return (0,eval)(s); },
        setTimeout: function(f,d){ return setTimeout(f,d); },
        setInterval: function(f,d){ return setInterval(f,d); },
        clearTimeout: function(id){ return clearTimeout(id); },
        clearInterval: function(id){ return clearInterval(id); },
        postMessage: function(){}, addEventListener: function(){}, removeEventListener: function(){},
        dispatchEvent: function(){ return true; },
        getComputedStyle: function(el){ try{ return getComputedStyle(el); }catch(e){ return {}; } },
        focus: function(){}, blur: function(){}, close: function(){},
        name: '', length: 0, frameElement: frame, origin: location.origin
      };
      w.self = w; w.window = w; w.parent = window; w.top = window; w.frames = w;
      return w;
    }
    def(IF,'contentDocument',function(){ var d=docs.get(this); if(!d){ d=makeDoc(this); docs.set(this,d); } return d; });
    def(IF,'contentWindow',function(){ var w=wins.get(this); if(!w){ w=makeWin(this, this.contentDocument); wins.set(this,w); } return w; });
  }

  var I = window.HTMLImageElement && HTMLImageElement.prototype;
  if (I) {
    prop(I,'src','src',true); prop(I,'alt','alt',false); prop(I,'srcset','srcset',false);
    prop(I,'sizes','sizes',false); prop(I,'width','width',false); prop(I,'height','height',false);
    def(I,'complete',function(){return true;});
    def(I,'naturalWidth',function(){return Number(attr(this,'width'))||0;});
    def(I,'naturalHeight',function(){return Number(attr(this,'height'))||0;});
    def(I,'currentSrc',function(){return this.src;});
  }

  var S = window.HTMLScriptElement && HTMLScriptElement.prototype;
  if (S) {
    prop(S,'src','src',true); prop(S,'type','type',false); prop(S,'charset','charset',false);
    prop(S,'crossOrigin','crossorigin',false); boolProp(S,'async','async'); boolProp(S,'defer','defer');
    def(S,'text',function(){return this.textContent;},function(v){this.textContent=v;});
  }

  var L = window.HTMLLinkElement && HTMLLinkElement.prototype;
  if (L) {
    prop(L,'href','href',true); prop(L,'rel','rel',false); prop(L,'type','type',false);
    prop(L,'as','as',false); prop(L,'media','media',false); prop(L,'crossOrigin','crossorigin',false);
  }

  var ME = window.HTMLMetaElement && HTMLMetaElement.prototype;
  if (ME) {
    prop(ME,'content','content',false);
    prop(ME,'httpEquiv','http-equiv',false);
    prop(ME,'name','name',false);
    prop(ME,'scheme','scheme',false);
  }

  var BE = window.HTMLBaseElement && HTMLBaseElement.prototype;
  if (BE) {
    prop(BE,'href','href',true); prop(BE,'target','target',false);
  }

  var IN = window.HTMLInputElement && HTMLInputElement.prototype;
  if (IN) {
    def(IN,'value',function(){return attr(this,'value');},function(v){setAttr(this,'value',v);});
    prop(IN,'type','type',false); prop(IN,'name','name',false); prop(IN,'placeholder','placeholder',false);
    prop(IN,'accept','accept',false); prop(IN,'maxLength','maxlength',false);
    boolProp(IN,'checked','checked'); boolProp(IN,'disabled','disabled');
    boolProp(IN,'readOnly','readonly'); boolProp(IN,'required','required');
    def(IN,'defaultValue',function(){return attr(this,'value');},function(v){setAttr(this,'value',v);});
    def(IN,'defaultChecked',function(){return hasAttr(this,'checked');});
  }

  var V = window.HTMLVideoElement && HTMLVideoElement.prototype;
  if (V) {
    prop(V,'src','src',true);
    def(V,'currentTime',function(){return 0;},function(v){});
    def(V,'duration',function(){return NaN;});
    def(V,'paused',function(){return true;});
    def(V,'readyState',function(){return 0;});
    method(V,'play',function(){ return Promise.resolve(); });
    method(V,'pause',function(){});
    method(V,'load',function(){});
  }
})()
)JS";

DomRuntime* DomRuntime::Install(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                                ContextEnv* env) {
  DomRuntime* runtime = new DomRuntime(iso, ctx, env);
  env->dom = runtime;
  runtime->SetWindowObject(ctx->Global());
  runtime->InstallPrototypes(ctx);
  {
    v8::TryCatch try_catch(iso);
    v8::Local<v8::Script> shim;
    v8::Local<v8::String> src =
        v8::String::NewFromUtf8(iso, kElementShim).ToLocalChecked();
    if (v8::Script::Compile(ctx, src).ToLocal(&shim)) {
      v8::Local<v8::Value> ignored;
      if (!shim->Run(ctx).ToLocal(&ignored)) {
      }
    }
  }
  {
    v8::Local<v8::Object> win_proto = runtime->window_proto_.Get(iso);
    if (!win_proto.IsEmpty()) {
      ctx->Global()->SetPrototype(ctx, win_proto).Check();
    }
  }
  {
    v8::Local<v8::ObjectTemplate> all_tpl = v8::ObjectTemplate::New(iso);
    all_tpl->MarkAsUndetectable();
    all_tpl->SetCallAsFunctionHandler(AllCallAsFunction);
    all_tpl->SetHandler(v8::NamedPropertyHandlerConfiguration(
        AllNamedGetter, AllNamedSetter, AllNamedQuery, AllNamedDeleter,
        AllNamedEnumerator, v8::Local<v8::Value>(),
        v8::PropertyHandlerFlags::kOnlyInterceptStrings));
    all_tpl->SetHandler(v8::IndexedPropertyHandlerConfiguration(
        AllIndexedGetter, AllIndexedSetter, AllIndexedQuery, AllIndexedDeleter,
        AllIndexedEnumerator, v8::Local<v8::Value>(),
        v8::PropertyHandlerFlags::kNone));
    v8::Local<v8::Object> dda = all_tpl->NewInstance(ctx).ToLocalChecked();
    runtime->html_dda_.Reset(iso, dda);
    auto it = runtime->html_protos_.find("HTMLAllCollection");
    if (it != runtime->html_protos_.end() && !it->second.IsEmpty()) {
      dda->SetPrototype(ctx, it->second.Get(iso)).FromMaybe(false);
    }
  }
  runtime->ResetDocument(env->url.empty() ? "about:blank" : env->url);
  Set(ctx, ctx->Global(), "document", runtime->document_object());
  InstallXhr(iso, ctx, ctx->Global(), env, runtime);
  InstallCrypto(iso, ctx, ctx->Global(), env);
  InstallGraphicsGlobals(iso, ctx, ctx->Global(), env);
  InstallExtraApis(iso, ctx, ctx->Global(), env);
  return runtime;
}

bool DomRuntime::Load(
    v8::Local<v8::Context> ctx, const std::string& base_url,
    const std::string& html,
    const std::map<std::string, std::string>& resources,
    const std::vector<std::pair<std::string, std::string>>& headers) {
  resources_ = resources;
  if (env_ && !base_url.empty()) env_->SetUrl(base_url);
  suppress_scripts_ = true;
  ResetDocument(base_url);
  ParseInto(&doc_->root, html, false);
  SyncAllCollection(false);
  const int document_element_count = all_count_;
  suppress_scripts_ = false;
  ResetDocument(base_url);
  all_document_count_ = document_element_count;
  doc_->ready_state = "loading";
  if (TraceDomEnabled()) {
    std::fprintf(stderr, "[dom] load: parse\n");
    std::fflush(stderr);
  }
  ParseInto(&doc_->root, html, false);
  if (TraceDomEnabled()) {
    std::fprintf(stderr, "[dom] load: parsed\n");
    std::fflush(stderr);
  }
  RefreshDocumentPointers();
  for (const auto& header : headers) {
    if (Lower(header.first) == "set-cookie") {
      env_->SetCookie(header.second, base_url);
    }
  }
  // Record the main document navigation in netLog so scripts can read the
  // cookie header / headers set by the page response.
  v8::Local<v8::Object> entry = v8::Object::New(iso_);
  Set(ctx, entry, "method", V8Str(iso_, "GET"));
  Set(ctx, entry, "url", V8Str(iso_, base_url));
  v8::Local<v8::Object> header_obj = v8::Object::New(iso_);
  for (const auto& header : headers) {
    Set(ctx, header_obj, Lower(header.first).c_str(),
        V8Str(iso_, header.second));
  }
  Set(ctx, entry, "headers", header_obj);
  Set(ctx, entry, "cookieHeader", V8Str(iso_, env_->CookieHeader(base_url)));
  Set(ctx, entry, "body", V8Str(iso_, ""));
  Set(ctx, entry, "async", v8::Boolean::New(iso_, false));
  Set(ctx, entry, "time",
      v8::Number::New(iso_, env_->loop ? env_->loop->Now() : 0.0));
  RecordNetRequest(ctx, entry);
  doc_->ready_state = "interactive";
  DispatchDocument("readystatechange", true, false);
  if (TraceDomEnabled()) {
    std::fprintf(stderr, "[dom] load: DOMContentLoaded\n");
    std::fflush(stderr);
  }
  DispatchDocument("DOMContentLoaded", true, false);
  doc_->ready_state = "complete";
  DispatchDocument("readystatechange", true, false);
  if (TraceDomEnabled()) {
    std::fprintf(stderr, "[dom] load: window.load\n");
    std::fflush(stderr);
  }
  DispatchWindow("load", false, false);
  if (TraceDomEnabled()) {
    std::fprintf(stderr, "[dom] load: done\n");
    std::fflush(stderr);
  }
  SyncAllCollection();
  return true;
}


