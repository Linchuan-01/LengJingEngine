// Included by extra_apis.cc: navigator/document/window completeness layer.

namespace {

v8::Local<v8::Object> MakePlugin(v8::Local<v8::Context> ctx,
                                 const Json& item, bool mime) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  if (item.IsObject()) {
    std::array<const char*, 3> keys = mime
        ? std::array<const char*, 3>{"type", "suffixes", "description"}
        : std::array<const char*, 3>{"name", "filename", "description"};
    for (size_t k = 0; k < keys.size(); ++k) {
      auto it = item.obj.find(keys.at(k));
      if (it != item.obj.end()) {
        Set(ctx, obj, keys.at(k), JsonToV8(iso, ctx, it->second));
      }
    }
    if (!mime) {
      auto it = item.obj.find("length");
      if (it != item.obj.end()) {
        Set(ctx, obj, "length", JsonToV8(iso, ctx, it->second));
      }
    } else {
      auto it = item.obj.find("enabledPlugin");
      if (it != item.obj.end()) {
        Set(ctx, obj, "enabledPlugin", JsonToV8(iso, ctx, it->second));
      }
    }
  }
  AttachMethod(ctx, obj, "item",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(v8::Null(info.GetIsolate()));
               },
               1);
  AttachMethod(ctx, obj, "namedItem",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(v8::Null(info.GetIsolate()));
               },
               1);
  obj->Set(ctx, v8::Symbol::GetToStringTag(iso),
           V8Str(iso, mime ? "MimeType" : "Plugin"))
      .Check();
  return obj;
}

v8::Local<v8::Object> MakePluginArray(v8::Local<v8::Context> ctx,
                                      ContextEnv* env, bool mime) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  const Json* list =
      env->profile.Get(mime ? "navigator.mimeTypes" : "navigator.plugins");
  v8::Local<v8::Object> array = v8::Object::New(iso);
  int count = 0;
  if (list && list->IsArray()) {
    count = static_cast<int>(list->arr.size());
    for (int i = 0; i < count; ++i) {
      array->Set(ctx, static_cast<uint32_t>(i),
                 MakePlugin(ctx, list->arr[static_cast<size_t>(i)], mime))
          .Check();
    }
  }
  Set(ctx, array, "length", v8::Integer::New(iso, count));
  AttachMethod(ctx, array, "item",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 if (info.Length() < 1) return;
                 const int index =
                     static_cast<int>(info[0]->Int32Value(ctx).FromMaybe(0));
                 v8::Local<v8::Value> value;
                 if (info.This()
                         ->Get(ctx, static_cast<uint32_t>(index))
                         .ToLocal(&value)) {
                   info.GetReturnValue().Set(value);
                 } else {
                   info.GetReturnValue().Set(v8::Null(iso));
                 }
               },
               1);
  AttachMethod(ctx, array, "namedItem",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 if (info.Length() < 1) return;
                 const std::string name = Utf8(iso, info[0]);
                 for (uint32_t i = 0;; ++i) {
                   v8::Local<v8::Value> item;
                   if (!info.This()->Get(ctx, i).ToLocal(&item)) break;
                   if (item->IsUndefined()) break;
                   if (item->IsObject()) {
                     v8::Local<v8::Value> value = Get(
                         ctx, item.As<v8::Object>(),
                         item.As<v8::Object>()->Has(
                                 ctx, S(iso, "name"))
                             .FromMaybe(false)
                             ? "name"
                             : "type");
                     if (Utf8(iso, value) == name) {
                       info.GetReturnValue().Set(item);
                       return;
                     }
                   }
                 }
                 info.GetReturnValue().Set(v8::Null(iso));
               },
               1);
  AttachMethod(ctx, array, "refresh",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  array->Set(ctx, v8::Symbol::GetToStringTag(iso),
             V8Str(iso, mime ? "MimeTypeArray" : "PluginArray"))
      .Check();
  return array;
}

void GetHighEntropyValues(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  if (!env) return;
  v8::Local<v8::Object> result = v8::Object::New(iso);
  const char* keys[] = {"brands", "fullVersionList", "platform",
                        "platformVersion", "architecture", "bitness", "model",
                        "mobile", "wow64"};
  for (const char* key : keys) {
    const Json* value = env->profile.Get(std::string("navigator.userAgentData.") + key);
    if (value) Set(ctx, result, key, JsonToV8(iso, ctx, *value));
  }
  const Json* full = env->profile.Get("navigator.userAgentData.fullVersionList");
  const Json* chosen = nullptr;
  if (full && full->IsArray()) {
    for (const Json& item : full->arr) {
      if (!item.IsObject()) continue;
      auto bit = item.obj.find("brand");
      if (bit == item.obj.end()) continue;
      const std::string& brand = bit->second.s;
      if (brand.find("Google Chrome") != std::string::npos) {
        chosen = &item;
        break;
      }
      if (!chosen && brand.find("Chromium") != std::string::npos) chosen = &item;
    }
    if (!chosen && !full->arr.empty() && full->arr.front().IsObject())
      chosen = &full->arr.front();
  } else {
    const Json* direct = env->profile.Get("navigator.userAgentData.uaFullVersion");
    if (direct) Set(ctx, result, "uaFullVersion", JsonToV8(iso, ctx, *direct));
  }
  if (chosen) {
    auto it = chosen->obj.find("version");
    if (it != chosen->obj.end())
      Set(ctx, result, "uaFullVersion", JsonToV8(iso, ctx, it->second));
  }
  info.GetReturnValue().Set(Resolved(ctx, result));
}

void PermissionsQuery(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  std::string state = "prompt";
  if (env && info.Length() >= 1 && info[0]->IsObject()) {
    v8::Local<v8::Value> name = Get(ctx, info[0].As<v8::Object>(), "name");
    const std::string permission = Utf8(iso, name);
    const std::string configured =
        env->profile.String("permissions." + permission);
    if (!configured.empty()) state = configured;
  }
  v8::Local<v8::Object> status = v8::Object::New(iso);
  Set(ctx, status, "state", V8Str(iso, state));
  Set(ctx, status, "onchange", v8::Null(iso));
  AttachMethod(ctx, status, "addEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, status, "removeEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  info.GetReturnValue().Set(Resolved(ctx, status));
}

void StorageEstimate(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  ContextEnv* env = GetEnv(iso);
  v8::Local<v8::Object> estimate = v8::Object::New(iso);
  const Json* usage = env ? env->profile.Get("storage.usage") : nullptr;
  const Json* quota = env ? env->profile.Get("storage.quota") : nullptr;
  Set(ctx, estimate, "usage",
      usage ? JsonToV8(iso, ctx, *usage) : v8::Number::New(iso, 0.0));
  Set(ctx, estimate, "quota",
      quota ? JsonToV8(iso, ctx, *quota)
            : v8::Number::New(iso, 10.0 * 1024 * 1024 * 1024));
  Set(ctx, estimate, "usageDetails", v8::Object::New(iso));
  info.GetReturnValue().Set(Resolved(ctx, estimate));
}

void StoragePersisted(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      Resolved(info.GetIsolate()->GetCurrentContext(),
               v8::Boolean::New(info.GetIsolate(), false)));
}

void StoragePersist(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      Resolved(info.GetIsolate()->GetCurrentContext(),
               v8::Boolean::New(info.GetIsolate(), true)));
}

void EnumerateDevices(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  const std::array<const char*, 3> kinds = {
      "audioinput", "audiooutput", "videoinput"};
  v8::Local<v8::Array> devices =
      v8::Array::New(iso, static_cast<int>(kinds.size()));
  for (uint32_t i = 0; i < devices->Length(); ++i) {
    v8::Local<v8::Object> device = v8::Object::New(iso);
    Set(ctx, device, "deviceId", V8Str(iso, "default"));
    Set(ctx, device, "kind", V8Str(iso, kinds.at(i)));
    Set(ctx, device, "label", V8Str(iso, ""));
    Set(ctx, device, "groupId", V8Str(iso, "default"));
    devices->Set(ctx, i, device).Check();
  }
  info.GetReturnValue().Set(Resolved(ctx, devices));
}

void GetUserMedia(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      Rejected(info.GetIsolate()->GetCurrentContext(),
               "NotAllowedError: Permission denied"));
}

void MakeEventListenerStub(v8::Local<v8::Context> ctx,
                           v8::Local<v8::Object> obj);

v8::Local<v8::Object> MakeBattery(v8::Local<v8::Context> ctx) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> battery = v8::Object::New(iso);
  battery
      ->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "BatteryManager"))
      .Check();
  Set(ctx, battery, "charging", v8::Boolean::New(iso, true));
  Set(ctx, battery, "chargingTime", v8::Number::New(iso, 0.0));
  Set(ctx, battery, "dischargingTime", v8::Number::New(iso, 1e9));
  Set(ctx, battery, "level", v8::Number::New(iso, 1.0));
  Set(ctx, battery, "onchargingchange", v8::Null(iso));
  Set(ctx, battery, "onchargingtimechange", v8::Null(iso));
  Set(ctx, battery, "ondischargingtimechange", v8::Null(iso));
  Set(ctx, battery, "onlevelchange", v8::Null(iso));
  MakeEventListenerStub(ctx, battery);
  return battery;
}

void RTCOffer(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> desc = v8::Object::New(iso);
  Set(ctx, desc, "type", V8Str(iso, "offer"));
  Set(ctx, desc, "sdp", V8Str(iso, "v=0\r\no=- 0 0 IN IP4 127.0.0.1\r\n"));
  info.GetReturnValue().Set(Resolved(ctx, desc));
}

void RTCSetDescription(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      Resolved(info.GetIsolate()->GetCurrentContext(),
               v8::Undefined(info.GetIsolate())));
}

void RTCStats(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(Resolved(info.GetIsolate()->GetCurrentContext(),
                                     v8::Array::New(info.GetIsolate(), 0)));
}

void RTCPeerConnectionCtor(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> pc = v8::Object::New(iso);
  Set(ctx, pc, "connectionState", V8Str(iso, "new"));
  Set(ctx, pc, "iceConnectionState", V8Str(iso, "new"));
  Set(ctx, pc, "iceGatheringState", V8Str(iso, "complete"));
  Set(ctx, pc, "signalingState", V8Str(iso, "stable"));
  Set(ctx, pc, "localDescription", v8::Null(iso));
  Set(ctx, pc, "remoteDescription", v8::Null(iso));
  Set(ctx, pc, "onicecandidate", v8::Null(iso));
  Set(ctx, pc, "ondatachannel", v8::Null(iso));
  Set(ctx, pc, "ontrack", v8::Null(iso));
  AttachMethod(ctx, pc, "createOffer", RTCOffer, 0);
  AttachMethod(ctx, pc, "createAnswer", RTCOffer, 0);
  AttachMethod(ctx, pc, "setLocalDescription", RTCSetDescription, 1);
  AttachMethod(ctx, pc, "setRemoteDescription", RTCSetDescription, 1);
  AttachMethod(ctx, pc, "addIceCandidate", RTCSetDescription, 1);
  AttachMethod(ctx, pc, "getStats", RTCStats, 0);
  AttachMethod(ctx, pc, "close",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  AttachMethod(ctx, pc, "addEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, pc, "removeEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  pc->Set(ctx, v8::Symbol::GetToStringTag(iso),
          V8Str(iso, "RTCPeerConnection"))
      .Check();
  info.GetReturnValue().Set(pc);
}

void MakeEventListenerStub(v8::Local<v8::Context> ctx,
                           v8::Local<v8::Object> obj) {
  AttachMethod(ctx, obj, "addEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, obj, "removeEventListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, obj, "dispatchEvent",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Boolean::New(info.GetIsolate(), true));
               },
               1);
}

void MoveOwnToPrototype(v8::Local<v8::Context> ctx,
                        v8::Local<v8::Object> obj, const char* name) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::String> key = S(iso, name);
  v8::Local<v8::Value> value;
  if (!obj->Get(ctx, key).ToLocal(&value)) return;
  v8::Local<v8::Value> proto_value = obj->GetPrototype();
  if (!proto_value->IsObject()) return;
  v8::Local<v8::Object> proto = proto_value.As<v8::Object>();
  v8::Local<v8::Private> hidden = v8::Private::ForApi(iso, key);
  obj->SetPrivate(ctx, hidden, value).Check();
  obj->Delete(ctx, key).Check();
  v8::Local<v8::Function> getter =
      v8::Function::New(
          ctx,
          [](const v8::FunctionCallbackInfo<v8::Value>& info) {
            v8::Isolate* iso = info.GetIsolate();
            v8::Local<v8::Context> ctx = iso->GetCurrentContext();
            if (!info.Data()->IsString()) return;
            const std::string name = Utf8(iso, info.Data());
            v8::Local<v8::Value> stored;
            if (info.This()
                    ->GetPrivate(
                        ctx, v8::Private::ForApi(iso, S(iso, name.c_str())))
                    .ToLocal(&stored)) {
              info.GetReturnValue().Set(stored);
            }
          },
          key)
          .ToLocalChecked();
  getter->SetName(V8Str(iso, std::string("get ") + name));
  proto->SetAccessorProperty(key, getter);
}

[[maybe_unused]] void PromoteObjectProperties(v8::Local<v8::Context> ctx,
                             v8::Local<v8::Object> obj,
                             const char* keep) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Array> names = obj->GetOwnPropertyNames(ctx).ToLocalChecked();
  for (uint32_t i = 0; i < names->Length(); ++i) {
    v8::Local<v8::Value> value;
    if (!names->Get(ctx, i).ToLocal(&value)) continue;
    const std::string name = Utf8(iso, value);
    if (keep && name == keep) continue;
    if (name == "constructor") continue;
    MoveOwnToPrototype(ctx, obj, name.c_str());
  }
}

void InstallExtraNavigator(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                           v8::Local<v8::Object> global, ContextEnv* env) {
  v8::Local<v8::Value> navigator_value;
  if (!global->Get(ctx, S(iso, "navigator")).ToLocal(&navigator_value) ||
      !navigator_value->IsObject()) {
    return;
  }
  v8::Local<v8::Object> navigator = navigator_value.As<v8::Object>();
  v8::Local<v8::Object> nav_target = navigator;
  {
    v8::Local<v8::Value> proto_value = navigator->GetPrototype();
    if (proto_value->IsObject()) {
      nav_target = proto_value.As<v8::Object>();
    }
  }
  SetOwn(ctx, nav_target, "plugins", MakePluginArray(ctx, env, false));
  SetOwn(ctx, nav_target, "mimeTypes", MakePluginArray(ctx, env, true));

  v8::Local<v8::Value> ua_data_value;
  if (navigator->Get(ctx, S(iso, "userAgentData")).ToLocal(&ua_data_value) &&
      ua_data_value->IsObject()) {
    v8::Local<v8::Object> ua_data = ua_data_value.As<v8::Object>();
    AttachMethod(ctx, ua_data, "getHighEntropyValues",
                 GetHighEntropyValues, 1);
    SetOwn(ctx, nav_target, "userAgentData", ua_data);
  }

  v8::Local<v8::Object> permissions = v8::Object::New(iso);
  AttachMethod(ctx, permissions, "query", PermissionsQuery, 1);
  SetOwn(ctx, nav_target, "permissions", permissions);

  v8::Local<v8::Object> storage = v8::Object::New(iso);
  AttachMethod(ctx, storage, "estimate", StorageEstimate, 0);
  AttachMethod(ctx, storage, "persisted", StoragePersisted, 0);
  AttachMethod(ctx, storage, "persist", StoragePersist, 0);
  SetOwn(ctx, nav_target, "storage", storage);

  v8::Local<v8::Object> media_devices = v8::Object::New(iso);
  AttachMethod(ctx, media_devices, "enumerateDevices", EnumerateDevices, 0);
  AttachMethod(ctx, media_devices, "getUserMedia", GetUserMedia, 1);
  MakeEventListenerStub(ctx, media_devices);
  SetOwn(ctx, nav_target, "mediaDevices", media_devices);
  AttachMethod(ctx, nav_target, "getGamepads",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Array::New(info.GetIsolate(), 0));
               },
               0);
  AttachMethod(ctx, nav_target, "vibrate",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Boolean::New(info.GetIsolate(), true));
               },
               1);

  v8::Local<v8::Value> connection_value;
  if (navigator->Get(ctx, S(iso, "connection")).ToLocal(&connection_value) &&
      connection_value->IsObject()) {
    v8::Local<v8::Object> connection = connection_value.As<v8::Object>();
    connection
        ->Set(ctx, v8::Symbol::GetToStringTag(iso),
              V8Str(iso, "NetworkInformation"))
        .Check();
    MakeEventListenerStub(ctx, connection);
    Set(ctx, connection, "onchange", v8::Null(iso));
    SetOwn(ctx, nav_target, "connection", connection);
    // Chrome aliases navigator.clientInformation to the Navigator itself.
    SetOwn(ctx, nav_target, "clientInformation", navigator);
  }

  AttachMethod(
      ctx, nav_target, "getBattery",
      [](const v8::FunctionCallbackInfo<v8::Value>& info) {
        info.GetReturnValue().Set(
            Resolved(info.GetIsolate()->GetCurrentContext(),
                     MakeBattery(info.GetIsolate()->GetCurrentContext())));
      },
      0);
  AttachMethod(
      ctx, nav_target, "sendBeacon",
      [](const v8::FunctionCallbackInfo<v8::Value>& info) {
        info.GetReturnValue().Set(
            v8::Boolean::New(info.GetIsolate(), true));
      },
      2);

  auto make_quota_storage = [&]() {
    v8::Local<v8::Object> store = v8::Object::New(iso);
    Set(ctx, store, "TEMPORARY", v8::Integer::New(iso, 0));
    Set(ctx, store, "PERSISTENT", v8::Integer::New(iso, 1));
    AttachMethod(
        ctx, store, "queryUsageAndQuota",
        [](const v8::FunctionCallbackInfo<v8::Value>& info) {
          v8::Isolate* iso = info.GetIsolate();
          v8::Local<v8::Context> ctx = iso->GetCurrentContext();
          if (info.Length() >= 1 && info[0]->IsFunction()) {
            v8::Local<v8::Value> argv[] = {v8::Integer::New(iso, 0),
                                           v8::Number::New(iso, 1e9)};
            (void)info[0].As<v8::Function>()->Call(ctx, info.This(), 2, argv);
          }
        },
        1);
    AttachMethod(
        ctx, store, "requestQuota",
        [](const v8::FunctionCallbackInfo<v8::Value>& info) {
          v8::Isolate* iso = info.GetIsolate();
          v8::Local<v8::Context> ctx = iso->GetCurrentContext();
          if (info.Length() >= 2 && info[1]->IsFunction()) {
            v8::Local<v8::Value> argv[] = {v8::Number::New(iso, 1e9)};
            (void)info[1].As<v8::Function>()->Call(ctx, info.This(), 1, argv);
          }
        },
        2);
    AttachMethod(
        ctx, store, "persist",
        [](const v8::FunctionCallbackInfo<v8::Value>& info) {
          v8::Isolate* iso = info.GetIsolate();
          v8::Local<v8::Context> ctx = iso->GetCurrentContext();
          if (info.Length() >= 1 && info[0]->IsFunction()) {
            v8::Local<v8::Value> argv[] = {
                v8::Boolean::New(iso, true)};
            (void)info[0].As<v8::Function>()->Call(ctx, info.This(), 1, argv);
          }
        },
        1);
    AttachMethod(
        ctx, store, "persisted",
        [](const v8::FunctionCallbackInfo<v8::Value>& info) {
          v8::Isolate* iso = info.GetIsolate();
          v8::Local<v8::Context> ctx = iso->GetCurrentContext();
          if (info.Length() >= 1 && info[0]->IsFunction()) {
            v8::Local<v8::Value> argv[] = {
                v8::Boolean::New(iso, false)};
            (void)info[0].As<v8::Function>()->Call(ctx, info.This(), 1, argv);
          }
        },
        1);
    return store;
  };
  SetOwn(ctx, nav_target, "webkitPersistentStorage", make_quota_storage());
  SetOwn(ctx, nav_target, "webkitTemporaryStorage", make_quota_storage());

  Set(ctx, global, "RTCPeerConnection",
      Native(ctx, "RTCPeerConnection", RTCPeerConnectionCtor, 1));
  Set(ctx, global, "webkitRTCPeerConnection",
      Native(ctx, "webkitRTCPeerConnection", RTCPeerConnectionCtor, 1));
  // Navigator stays as accessor-backed instance for now.
}

void FontCheck(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Boolean::New(info.GetIsolate(), true));
}

void FontLoad(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      Resolved(info.GetIsolate()->GetCurrentContext(),
               v8::Array::New(info.GetIsolate(), 0)));
}

void InstallExtraDocument(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                          v8::Local<v8::Object> global, ContextEnv* env) {
  (void)env;
  v8::Local<v8::Value> document_value;
  if (!global->Get(ctx, S(iso, "document")).ToLocal(&document_value) ||
      !document_value->IsObject()) {
    return;
  }
  v8::Local<v8::Object> document = document_value.As<v8::Object>();
  v8::Local<v8::Object> doc_target = document;
  {
    v8::Local<v8::Value> proto_value = document->GetPrototype();
    if (proto_value->IsObject()) {
      doc_target = proto_value.As<v8::Object>();
    }
  }
  SetOwn(ctx, doc_target, "defaultView", global);
  v8::Local<v8::Value> location;
  if (global->Get(ctx, S(iso, "location")).ToLocal(&location)) {
    SetOwn(ctx, doc_target, "location", location);
  }
  SetOwn(ctx, doc_target, "hidden", v8::Boolean::New(iso, false));
  SetOwn(ctx, doc_target, "visibilityState", V8Str(iso, "visible"));
  SetOwn(ctx, doc_target, "webkitVisibilityState", V8Str(iso, "visible"));
  SetOwn(ctx, doc_target, "wasDiscarded", v8::Boolean::New(iso, false));
  SetOwn(ctx, doc_target, "characterSet", V8Str(iso, "UTF-8"));
  SetOwn(ctx, doc_target, "charset", V8Str(iso, "UTF-8"));
  SetOwn(ctx, doc_target, "contentType", V8Str(iso, "text/html"));
  AttachMethod(ctx, doc_target, "hasFocus",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Boolean::New(info.GetIsolate(), true));
               },
               0);
  v8::Local<v8::Object> fonts = v8::Object::New(iso);
  AttachMethod(ctx, fonts, "check", FontCheck, 1);
  AttachMethod(ctx, fonts, "load", FontLoad, 1);
  Set(ctx, fonts, "ready",
      Resolved(ctx, v8::Undefined(iso)));
  AttachMethod(ctx, fonts, "add",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 1);
  AttachMethod(ctx, fonts, "delete",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 1);
  SetOwn(ctx, doc_target, "fonts", fonts);

  v8::Local<v8::Object> font_face = v8::Object::New(iso);
  Set(ctx, font_face, "family", V8Str(iso, "Arial"));
  Set(ctx, font_face, "style", V8Str(iso, "normal"));
  Set(ctx, font_face, "weight", V8Str(iso, "400"));
  Set(ctx, font_face, "status", V8Str(iso, "loaded"));
  AttachMethod(ctx, font_face, "load",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(Resolved(
                     info.GetIsolate()->GetCurrentContext(),
                     v8::Undefined(info.GetIsolate())));
               },
               0);
  Set(ctx, global, "FontFace",
      Native(ctx, "FontFace", [](const v8::FunctionCallbackInfo<
                                 v8::Value>& info) {
        v8::Isolate* iso = info.GetIsolate();
        v8::Local<v8::Context> ctx = iso->GetCurrentContext();
        v8::Local<v8::Object> face = v8::Object::New(iso);
        Set(ctx, face, "family", V8Str(iso, "Arial"));
        Set(ctx, face, "style", V8Str(iso, "normal"));
        Set(ctx, face, "weight", V8Str(iso, "400"));
        Set(ctx, face, "status", V8Str(iso, "loaded"));
        AttachMethod(ctx, face, "load",
                     [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                       info.GetReturnValue().Set(Resolved(
                           info.GetIsolate()->GetCurrentContext(),
                           v8::Undefined(info.GetIsolate())));
                     },
                     0);
        info.GetReturnValue().Set(face);
      }, 1));
  // Document-level own properties stay for now; navigator shape is the
  // primary Ruishu branch signal.
}

std::string MediaValue(const std::string& query, const char* name) {
  const std::string needle = name;
  const size_t pos = query.find(needle);
  if (pos == std::string::npos) return "";
  size_t start = pos + needle.size();
  while (start < query.size() &&
         (query[start] == ':' || query[start] == ' ')) {
    ++start;
  }
  size_t end = start;
  while (end < query.size() && query[end] != ')' && query[end] != ' ') ++end;
  return query.substr(start, end - start);
}

void MatchMediaImpl(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  const std::string query =
      info.Length() >= 1 && info[0]->IsString() ? Utf8(iso, info[0]) : "";
  bool matches = false;
  const std::string lower = Lower(query);
  if (lower.find("prefers-color-scheme: dark") != std::string::npos) {
    matches = false;
  } else if (lower.find("prefers-color-scheme: light") != std::string::npos) {
    matches = true;
  } else if (lower.find("prefers-reduced-motion: reduce") !=
             std::string::npos) {
    matches = false;
  } else if (lower.find("prefers-reduced-motion: no-preference") !=
             std::string::npos) {
    matches = true;
  } else if (lower.find("pointer: coarse") != std::string::npos) {
    matches = false;
  } else if (lower.find("pointer: fine") != std::string::npos) {
    matches = true;
  } else if (lower.find("hover: none") != std::string::npos) {
    matches = false;
  } else if (lower.find("hover: hover") != std::string::npos) {
    matches = true;
  } else if (lower.find("orientation: portrait") != std::string::npos) {
    matches = false;
  } else if (lower.find("orientation: landscape") != std::string::npos) {
    matches = true;
  } else if (lower.find("min-width:") != std::string::npos) {
    const std::string value = MediaValue(lower, "min-width:");
    const int width = std::atoi(value.c_str());
    v8::Local<v8::Value> inner = Get(ctx, info.GetIsolate()->GetCurrentContext()
                                           ->Global(), "innerWidth");
    matches = inner->Int32Value(ctx).FromMaybe(0) >= width;
  } else if (lower.find("max-width:") != std::string::npos) {
    const std::string value = MediaValue(lower, "max-width:");
    const int width = std::atoi(value.c_str());
    v8::Local<v8::Value> inner = Get(ctx, iso->GetCurrentContext()->Global(),
                                     "innerWidth");
    matches = inner->Int32Value(ctx).FromMaybe(0) <= width;
  } else if (lower.find("min-resolution:") != std::string::npos) {
    const std::string value = MediaValue(lower, "min-resolution:");
    const double ratio = std::atof(value.c_str());
    v8::Local<v8::Value> dpr = Get(ctx, iso->GetCurrentContext()->Global(),
                                   "devicePixelRatio");
    matches = dpr->NumberValue(ctx).FromMaybe(1.0) >= ratio;
  }
  v8::Local<v8::Object> list = v8::Object::New(iso);
  Set(ctx, list, "matches", v8::Boolean::New(iso, matches));
  Set(ctx, list, "media", V8Str(iso, query));
  Set(ctx, list, "onchange", v8::Null(iso));
  AttachMethod(ctx, list, "addListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 1);
  AttachMethod(ctx, list, "removeListener",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 1);
  MakeEventListenerStub(ctx, list);
  info.GetReturnValue().Set(list);
}

void StructuredClone(const v8::FunctionCallbackInfo<v8::Value>& info) {
  if (info.Length() >= 1) {
    info.GetReturnValue().Set(info[0]);
  }
}

void PerformanceEntries(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(v8::Array::New(info.GetIsolate(), 0));
}

void PerformanceObserverCtor(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> observer = v8::Object::New(iso);
  AttachMethod(ctx, observer, "observe",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 1);
  AttachMethod(ctx, observer, "disconnect",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  AttachMethod(ctx, observer, "takeRecords",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Array::New(info.GetIsolate(), 0));
               },
               0);
  observer->Set(ctx, v8::Symbol::GetToStringTag(iso),
                V8Str(iso, "PerformanceObserver"))
      .Check();
  info.GetReturnValue().Set(observer);
}

void MutationObserverCtor(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> observer = v8::Object::New(iso);
  AttachMethod(ctx, observer, "observe",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  AttachMethod(ctx, observer, "disconnect",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  AttachMethod(ctx, observer, "takeRecords",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Array::New(info.GetIsolate(), 0));
               },
               0);
  observer->Set(ctx, v8::Symbol::GetToStringTag(iso),
                V8Str(iso, "MutationObserver"))
      .Check();
  info.GetReturnValue().Set(observer);
}

#include "src/env/indexed_db.inc"

void CacheMethodResolve(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(Resolved(info.GetIsolate()->GetCurrentContext(),
                                     v8::Undefined(info.GetIsolate())));
}

void CacheKeysResolve(const v8::FunctionCallbackInfo<v8::Value>& info) {
  info.GetReturnValue().Set(
      Resolved(info.GetIsolate()->GetCurrentContext(),
               v8::Array::New(info.GetIsolate(), 0)));
}

void NotificationCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> notification = v8::Object::New(iso);
  if (info.Length() >= 1) Set(ctx, notification, "title", info[0]);
  if (info.Length() >= 2 && info[1]->IsObject()) {
    Set(ctx, notification, "body", Get(ctx, info[1].As<v8::Object>(), "body"));
    Set(ctx, notification, "icon", Get(ctx, info[1].As<v8::Object>(), "icon"));
    Set(ctx, notification, "tag", Get(ctx, info[1].As<v8::Object>(), "tag"));
  }
  Set(ctx, notification, "onshow", v8::Null(iso));
  Set(ctx, notification, "onclick", v8::Null(iso));
  Set(ctx, notification, "onclose", v8::Null(iso));
  Set(ctx, notification, "onerror", v8::Null(iso));
  AttachMethod(ctx, notification, "close",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  MakeEventListenerStub(ctx, notification);
  notification->Set(ctx, v8::Symbol::GetToStringTag(iso),
                    V8Str(iso, "Notification"))
      .Check();
  info.GetReturnValue().Set(notification);
}

void InstallExtraMisc(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                      v8::Local<v8::Object> global, ContextEnv* env) {
  (void)env;
  Set(ctx, global, "matchMedia", Native(ctx, "matchMedia", MatchMediaImpl, 1));
  Set(ctx, global, "structuredClone",
      Native(ctx, "structuredClone", StructuredClone, 1));
  Set(ctx, global, "webkitRequestAnimationFrame",
      Native(ctx, "webkitRequestAnimationFrame",
             [](const v8::FunctionCallbackInfo<v8::Value>& info) {
               info.GetReturnValue().Set(
                   v8::Integer::New(info.GetIsolate(), 1));
             },
             1));
  Set(ctx, global, "webkitCancelAnimationFrame",
      Native(ctx, "webkitCancelAnimationFrame",
             [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 1));

  v8::Local<v8::Object> visual_viewport = v8::Object::New(iso);
  Set(ctx, visual_viewport, "width", Get(ctx, global, "innerWidth"));
  Set(ctx, visual_viewport, "height", Get(ctx, global, "innerHeight"));
  Set(ctx, visual_viewport, "scale", v8::Number::New(iso, 1.0));
  Set(ctx, visual_viewport, "offsetLeft", v8::Number::New(iso, 0.0));
  Set(ctx, visual_viewport, "offsetTop", v8::Number::New(iso, 0.0));
  Set(ctx, visual_viewport, "pageLeft", v8::Number::New(iso, 0.0));
  Set(ctx, visual_viewport, "pageTop", v8::Number::New(iso, 0.0));
  Set(ctx, visual_viewport, "onresize", v8::Null(iso));
  Set(ctx, visual_viewport, "onscroll", v8::Null(iso));
  MakeEventListenerStub(ctx, visual_viewport);
  Set(ctx, global, "visualViewport", visual_viewport);

  Set(ctx, global, "clientInformation", Get(ctx, global, "navigator"));

  v8::Local<v8::Object> css = v8::Object::New(iso);
  AttachMethod(ctx, css, "supports",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Boolean::New(info.GetIsolate(), true));
               },
               2);
  AttachMethod(ctx, css, "escape",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 if (info.Length() >= 1) {
                   info.GetReturnValue().Set(info[0]);
                 }
               },
               1);
  Set(ctx, global, "CSS", css);

  v8::Local<v8::Value> perf_value;
  if (global->Get(ctx, S(iso, "performance")).ToLocal(&perf_value) &&
      perf_value->IsObject()) {
    v8::Local<v8::Object> performance = perf_value.As<v8::Object>();
    AttachMethod(ctx, performance, "getEntries", PerformanceEntries, 0);
    AttachMethod(ctx, performance, "getEntriesByType", PerformanceEntries, 1);
    AttachMethod(ctx, performance, "getEntriesByName", PerformanceEntries, 2);
    v8::Local<v8::Object> timing = v8::Object::New(iso);
    double base = 0.0;
    v8::Local<v8::Value> origin;
    if (performance->Get(ctx, S(iso, "timeOrigin")).ToLocal(&origin) &&
        origin->IsNumber()) {
      base = origin->NumberValue(ctx).FromMaybe(0.0);
    }
    struct TimingEntry {
      const char* key;
      double offset;
    };
    static const TimingEntry kTiming[] = {
        {"navigationStart", 0}, {"fetchStart", 0},
        {"domainLookupStart", 0}, {"domainLookupEnd", 0},
        {"connectStart", 0}, {"connectEnd", 0},
        {"requestStart", 0}, {"responseStart", 1},
        {"responseEnd", 2}, {"domLoading", 2},
        {"domInteractive", 3}, {"domContentLoadedEventStart", 3},
        {"domContentLoadedEventEnd", 3}, {"domComplete", 4},
        {"loadEventStart", 4}, {"loadEventEnd", 4}};
    for (const auto& entry : kTiming) {
      Set(ctx, timing, entry.key, v8::Number::New(iso, base + entry.offset));
    }
    Set(ctx, performance, "timing", timing);
    v8::Local<v8::Object> navigation = v8::Object::New(iso);
    Set(ctx, navigation, "type", v8::Integer::New(iso, 0));
    Set(ctx, navigation, "redirectCount", v8::Integer::New(iso, 0));
    Set(ctx, performance, "navigation", navigation);
  }
  v8::Local<v8::Function> notification =
      Native(ctx, "Notification", NotificationCtor, 2);
  Set(ctx, notification, "permission", V8Str(iso, "default"));
  Set(ctx, notification, "maxActions", v8::Integer::New(iso, 2));
  Set(ctx, notification, "requestPermission",
      Native(ctx, "requestPermission",
             [](const v8::FunctionCallbackInfo<v8::Value>& info) {
               info.GetReturnValue().Set(Resolved(
                   info.GetIsolate()->GetCurrentContext(),
                   V8Str(info.GetIsolate(), "default")));
             },
             0));
  Set(ctx, global, "Notification", notification);
  Set(ctx, global, "PerformanceObserver",
      Native(ctx, "PerformanceObserver", PerformanceObserverCtor, 1));
  Set(ctx, global, "MutationObserver",
      Native(ctx, "MutationObserver", MutationObserverCtor, 1));

  InstallIndexedDB(iso, ctx, global, env);

  v8::Local<v8::Object> caches = v8::Object::New(iso);
  AttachMethod(ctx, caches, "open", CacheMethodResolve, 1);
  AttachMethod(ctx, caches, "keys", CacheKeysResolve, 0);
  AttachMethod(ctx, caches, "delete", CacheMethodResolve, 1);
  AttachMethod(ctx, caches, "match", CacheMethodResolve, 1);
  AttachMethod(ctx, caches, "has", CacheMethodResolve, 1);
  Set(ctx, global, "caches", caches);
}

}  // namespace


