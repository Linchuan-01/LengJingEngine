// Included by extra_apis.inc: functional in-memory IndexedDB subset.
//
// The tax/Ruishu 202 VM opens a version-1 database, creates an object store in
// `upgradeneeded`, writes $_YWTU/$_YVTX and reads them back. Requests must
// complete asynchronously (macrotasks) so handlers attached right after the
// call are observed, exactly like a real browser.

namespace {

v8::Local<v8::Private> IdbKey(v8::Isolate* iso, const char* name) {
  return v8::Private::ForApi(iso, S(iso, name));
}

void IdbSetPriv(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                const char* name, v8::Local<v8::Value> value) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  obj->SetPrivate(ctx, IdbKey(iso, name), value).Check();
}

bool IdbGetPriv(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                const char* name, v8::Local<v8::Value>* out) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  return obj->GetPrivate(ctx, IdbKey(iso, name)).ToLocal(out) &&
         !(*out)->IsUndefined();
}

v8::Local<v8::Object> IdbNewProto(v8::Local<v8::Context> ctx,
                                  const char* name,
                                  v8::Local<v8::Object>* ctor_out) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::FunctionTemplate> tpl = v8::FunctionTemplate::New(iso);
  tpl->SetClassName(V8Str(iso, name));
  v8::Local<v8::Function> ctor = tpl->GetFunction(ctx).ToLocalChecked();
  v8::Local<v8::Value> proto_value;
  v8::Local<v8::Object> proto = v8::Object::New(iso);
  if (ctor->Get(ctx, S(iso, "prototype")).ToLocal(&proto_value) &&
      proto_value->IsObject()) {
    proto = proto_value.As<v8::Object>();
  }
  proto->DefineOwnProperty(ctx, v8::Symbol::GetToStringTag(iso),
                           V8Str(iso, name),
                           v8::PropertyAttribute::DontEnum)
      .Check();
  (void)proto->DefineOwnProperty(ctx, S(iso, "constructor"), ctor,
                                 static_cast<v8::PropertyAttribute>(
                                     v8::DontEnum));
  if (ctor_out) *ctor_out = proto;
  return proto;
}

v8::Local<v8::Object> IdbNewInstance(v8::Local<v8::Context> ctx,
                                     v8::Local<v8::Object> proto) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  obj->SetPrototype(ctx, proto).Check();
  return obj;
}

v8::Local<v8::Object> IdbEventObj(v8::Local<v8::Context> ctx,
                                  const std::string& type,
                                  v8::Local<v8::Object> target) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> event = v8::Object::New(iso);
  Set(ctx, event, "type", V8Str(iso, type));
  Set(ctx, event, "target", target);
  Set(ctx, event, "currentTarget", target);
  Set(ctx, event, "srcElement", target);
  Set(ctx, event, "isTrusted", v8::Boolean::New(iso, true));
  Set(ctx, event, "bubbles", v8::Boolean::New(iso, false));
  Set(ctx, event, "cancelable", v8::Boolean::New(iso, false));
  Set(ctx, event, "eventPhase", v8::Integer::New(iso, 2));
  Set(ctx, event, "defaultPrevented", v8::Boolean::New(iso, false));
  Set(ctx, event, "timeStamp", v8::Number::New(iso, 0.0));
  const char* extra[] = {"oldVersion", "newVersion"};
  for (const char* field : extra) {
    v8::Local<v8::Value> value;
    if (IdbGetPriv(ctx, target, field, &value)) {
      Set(ctx, event, field, value);
    } else if (target->Get(ctx, S(iso, field)).ToLocal(&value) &&
               !value->IsUndefined()) {
      Set(ctx, event, field, value);
    }
  }
  return event;
}

void IdbDispatch(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                 v8::Local<v8::Object> target, const std::string& type) {
  v8::Local<v8::Object> event = IdbEventObj(ctx, type, target);
  v8::TryCatch try_catch(iso);
  v8::Local<v8::Value> handler;
  const std::string handler_name = "on" + type;
  if (target->Get(ctx, V8Str(iso, handler_name)).ToLocal(&handler) &&
      handler->IsFunction()) {
    v8::Local<v8::Value> argv[] = {event};
    (void)handler.As<v8::Function>()->Call(ctx, target, 1, argv);
  }
  if (try_catch.HasCaught()) {
    try_catch.Reset();
    return;
  }
  v8::Local<v8::Value> listeners_value;
  if (IdbGetPriv(ctx, target, "lengjing_engine.idb.listeners", &listeners_value) &&
      listeners_value->IsObject()) {
    v8::Local<v8::Value> list_value;
    if (listeners_value.As<v8::Object>()
            ->Get(ctx, V8Str(iso, type))
            .ToLocal(&list_value) &&
        list_value->IsArray()) {
      v8::Local<v8::Array> list = list_value.As<v8::Array>();
      for (uint32_t i = 0; i < list->Length(); ++i) {
        v8::Local<v8::Value> fn;
        if (!list->Get(ctx, i).ToLocal(&fn) || !fn->IsFunction()) continue;
        v8::Local<v8::Value> argv[] = {event};
        (void)fn.As<v8::Function>()->Call(ctx, target, 1, argv);
        if (try_catch.HasCaught()) {
          try_catch.Reset();
          break;
        }
      }
    }
  }
}

void IdbListen(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 2 || !info[0]->IsString() || !info[1]->IsFunction()) {
    return;
  }
  v8::Local<v8::Value> listeners_value;
  v8::Local<v8::Object> listeners;
  if (IdbGetPriv(ctx, info.This(), "lengjing_engine.idb.listeners", &listeners_value) &&
      listeners_value->IsObject()) {
    listeners = listeners_value.As<v8::Object>();
  } else {
    listeners = v8::Object::New(iso);
    IdbSetPriv(ctx, info.This(), "lengjing_engine.idb.listeners", listeners);
  }
  const std::string type = Utf8(iso, info[0]);
  v8::Local<v8::Value> list_value;
  v8::Local<v8::Array> list;
  if (listeners->Get(ctx, V8Str(iso, type)).ToLocal(&list_value) &&
      list_value->IsArray()) {
    list = list_value.As<v8::Array>();
  } else {
    list = v8::Array::New(iso, 0);
    Set(ctx, listeners, type.c_str(), list);
  }
  (void)list->Set(ctx, list->Length(), info[1]);
}

void IdbUnlisten(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 2 || !info[0]->IsString() || !info[1]->IsFunction()) {
    return;
  }
  v8::Local<v8::Value> listeners_value;
  if (!IdbGetPriv(ctx, info.This(), "lengjing_engine.idb.listeners", &listeners_value) ||
      !listeners_value->IsObject()) {
    return;
  }
  const std::string type = Utf8(iso, info[0]);
  v8::Local<v8::Value> list_value;
  if (!listeners_value.As<v8::Object>()
           ->Get(ctx, V8Str(iso, type))
           .ToLocal(&list_value) ||
      !list_value->IsArray()) {
    return;
  }
  v8::Local<v8::Array> list = list_value.As<v8::Array>();
  v8::Local<v8::Array> kept = v8::Array::New(iso, 0);
  for (uint32_t i = 0; i < list->Length(); ++i) {
    v8::Local<v8::Value> fn;
    if (!list->Get(ctx, i).ToLocal(&fn)) continue;
    if (fn->StrictEquals(info[1])) continue;
    (void)kept->Set(ctx, kept->Length(), fn);
  }
  Set(ctx, listeners_value.As<v8::Object>(), type.c_str(), kept);
}

void IdbReqDispatch(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  std::string type = "success";
  if (info.Length() >= 1) {
    if (info[0]->IsString()) {
      type = Utf8(iso, info[0]);
    } else if (info[0]->IsObject()) {
      v8::Local<v8::Value> t = Get(ctx, info[0].As<v8::Object>(), "type");
      if (t->IsString()) type = Utf8(iso, t);
    }
  }
  IdbDispatch(iso, ctx, info.This(), type);
  info.GetReturnValue().Set(v8::Boolean::New(iso, true));
}

v8::Local<v8::Object> IdbNewRequest(v8::Local<v8::Context> ctx,
                                    v8::Local<v8::Object> proto,
                                    v8::Local<v8::Value> source) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> req = IdbNewInstance(ctx, proto);
  Set(ctx, req, "onsuccess", v8::Null(iso));
  Set(ctx, req, "onerror", v8::Null(iso));
  Set(ctx, req, "result", v8::Undefined(iso));
  Set(ctx, req, "error", v8::Null(iso));
  Set(ctx, req, "readyState", V8Str(iso, "pending"));
  Set(ctx, req, "source", source);
  Set(ctx, req, "transaction", v8::Null(iso));
  return req;
}

v8::Local<v8::Value> IdbClone(v8::Local<v8::Context> ctx,
                              v8::Local<v8::Value> value) {
  if (!value->IsObject() && !value->IsFunction()) return value;
  v8::TryCatch try_catch(v8::Isolate::GetCurrent());
  v8::Local<v8::String> text;
  if (v8::JSON::Stringify(ctx, value).ToLocal(&text)) {
    v8::Local<v8::Value> parsed;
    if (v8::JSON::Parse(ctx, text).ToLocal(&parsed)) return parsed;
  }
  try_catch.Reset();
  return value;
}

std::string IdbToString(v8::Local<v8::Context> ctx,
                        v8::Local<v8::Value> value) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  if (value->IsString()) return Utf8(iso, value);
  v8::Local<v8::String> text;
  if (value->ToString(ctx).ToLocal(&text)) return Utf8(iso, text);
  return std::string();
}

void IdbFinish(v8::Local<v8::Context> ctx, v8::Local<v8::Object> req,
               v8::Local<v8::Value> result) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  Set(ctx, req, "result", result);
  Set(ctx, req, "readyState", V8Str(iso, "done"));
  Set(ctx, req, "error", v8::Null(iso));
}

using IdbPrepare = std::function<v8::Local<v8::Value>(
    v8::Local<v8::Context>, v8::Local<v8::Object>)>;

void IdbSchedule(v8::Local<v8::Context> ctx, v8::Local<v8::Object> req,
                 const std::string& type, IdbPrepare prepare) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  ContextEnv* env = GetEnv(iso);
  auto req_global = std::make_shared<v8::Global<v8::Object>>(iso, req);
  auto prepare_ptr = std::make_shared<IdbPrepare>(std::move(prepare));
  auto run = [req_global, prepare_ptr, type]() {
    v8::Isolate* iso = v8::Isolate::GetCurrent();
    v8::HandleScope handle_scope(iso);
    v8::Local<v8::Context> ctx = iso->GetCurrentContext();
    if (req_global->IsEmpty()) return;
    v8::Local<v8::Object> req = req_global->Get(iso);
    if (*prepare_ptr) {
      v8::Local<v8::Value> result = (*prepare_ptr)(ctx, req);
      IdbFinish(ctx, req, result);
    }
    IdbDispatch(iso, ctx, req, type);
    req_global->Reset();
  };
  if (env && env->loop) {
    env->loop->PostTask(run);
  } else {
    run();
  }
}

v8::Local<v8::Array> IdbNameList(v8::Local<v8::Context> ctx) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Array> list = v8::Array::New(iso, 0);
  AttachMethod(ctx, list, "item",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 if (info.Length() < 1) return;
                 const int index = static_cast<int>(
                     info[0]->Int32Value(ctx).FromMaybe(0));
                 v8::Local<v8::Value> value;
                 if (info.This()->Get(ctx, static_cast<uint32_t>(index))
                         .ToLocal(&value)) {
                   info.GetReturnValue().Set(value);
                 }
               },
               1);
  AttachMethod(ctx, list, "contains",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 if (info.Length() < 1) {
                   info.GetReturnValue().Set(v8::Boolean::New(iso, false));
                   return;
                 }
                 const std::string needle = Utf8(iso, info[0]);
                 v8::Local<v8::Array> arr = info.This().As<v8::Array>();
                 bool found = false;
                 for (uint32_t i = 0; i < arr->Length(); ++i) {
                   v8::Local<v8::Value> item;
                   if (!arr->Get(ctx, i).ToLocal(&item)) continue;
                   if (Utf8(iso, item) == needle) {
                     found = true;
                     break;
                   }
                 }
                 info.GetReturnValue().Set(v8::Boolean::New(iso, found));
               },
               1);
  return list;
}

// ---- factory ---------------------------------------------------------------

v8::Local<v8::Object> factory_proto_of(v8::Local<v8::Object> factory,
                                       v8::Local<v8::Context> ctx) {
  v8::Local<v8::Value> proto_value = factory->GetPrototype();
  return proto_value->IsObject() ? proto_value.As<v8::Object>()
                                 : v8::Object::New(v8::Isolate::GetCurrent());
}

void IdbOpen(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> factory = info.This();
  const std::string name =
      IdbToString(ctx, info.Length() >= 1 ? info[0] : v8::Undefined(iso));
  int version = 1;
  if (info.Length() >= 2 && info[1]->IsNumber()) {
    version = static_cast<int>(info[1]->NumberValue(ctx).FromMaybe(1.0));
    if (version < 1) {
      iso->ThrowException(v8::Exception::TypeError(
          V8Str(iso, "The version provided must be > 0")));
      return;
    }
  }
  v8::Local<v8::Value> dbs_value;
  v8::Local<v8::Object> dbs;
  if (IdbGetPriv(ctx, factory, "lengjing_engine.idb.dbs", &dbs_value) &&
      dbs_value->IsObject()) {
    dbs = dbs_value.As<v8::Object>();
  } else {
    dbs = v8::Object::New(iso);
    IdbSetPriv(ctx, factory, "lengjing_engine.idb.dbs", dbs);
  }
  v8::Local<v8::Value> proto_value;
  IdbGetPriv(ctx, factory, "lengjing_engine.idb.open_proto", &proto_value);
  v8::Local<v8::Object> open_proto = proto_value->IsObject()
                                        ? proto_value.As<v8::Object>()
                                        : v8::Object::New(iso);
  v8::Local<v8::Object> req = IdbNewRequest(ctx, open_proto, factory);
  Set(ctx, req, "onupgradeneeded", v8::Null(iso));
  Set(ctx, req, "onblocked", v8::Null(iso));

  v8::Local<v8::Value> db_value;
  bool fresh = false;
  v8::Local<v8::Object> db;
  if (dbs->Get(ctx, V8Str(iso, name)).ToLocal(&db_value) &&
      db_value->IsObject()) {
    db = db_value.As<v8::Object>();
  } else {
    v8::Local<v8::Value> db_proto_value;
    IdbGetPriv(ctx, factory, "lengjing_engine.idb.db_proto", &db_proto_value);
    v8::Local<v8::Object> db_proto = db_proto_value->IsObject()
                                        ? db_proto_value.As<v8::Object>()
                                        : v8::Object::New(iso);
    db = IdbNewInstance(ctx, db_proto);
    Set(ctx, db, "name", V8Str(iso, name));
    Set(ctx, db, "version", v8::Integer::New(iso, version));
    Set(ctx, db, "onabort", v8::Null(iso));
    Set(ctx, db, "onclose", v8::Null(iso));
    Set(ctx, db, "onerror", v8::Null(iso));
    Set(ctx, db, "onversionchange", v8::Null(iso));
    v8::Local<v8::Object> stores = v8::Object::New(iso);
    IdbSetPriv(ctx, db, "lengjing_engine.idb.stores", stores);
    v8::Local<v8::Array> order = v8::Array::New(iso, 0);
    IdbSetPriv(ctx, db, "lengjing_engine.idb.store_order", order);
    const char* proto_keys[] = {"lengjing_engine.idb.store_proto", "lengjing_engine.idb.tx_proto",
                                "lengjing_engine.idb.req_proto"};
    for (const char* proto_key : proto_keys) {
      v8::Local<v8::Value> inherited;
      if (IdbGetPriv(ctx, factory, proto_key, &inherited)) {
        IdbSetPriv(ctx, db, proto_key, inherited);
      } else {
        v8::Local<v8::Value> from_proto;
        if (IdbGetPriv(ctx, factory_proto_of(factory, ctx), proto_key,
                       &from_proto)) {
          IdbSetPriv(ctx, db, proto_key, from_proto);
        }
      }
    }
    Set(ctx, db, "objectStoreNames", IdbNameList(ctx));
    Set(ctx, dbs, name.c_str(), db);
    fresh = true;
  }
  Set(ctx, req, "result", db);
  IdbSetPriv(ctx, req, "lengjing_engine.idb.db", db);
  if (fresh) {
    Set(ctx, req, "oldVersion", v8::Integer::New(iso, 0));
    Set(ctx, req, "newVersion", v8::Integer::New(iso, version));
    IdbSchedule(ctx, req, "upgradeneeded",
                [](v8::Local<v8::Context> c,
                   v8::Local<v8::Object> request) -> v8::Local<v8::Value> {
                  IdbSchedule(c, request, "success",
                              [](v8::Local<v8::Context> c2,
                                 v8::Local<v8::Object> request2)
                                  -> v8::Local<v8::Value> {
                                return Get(c2, request2, "result");
                              });
                  return Get(c, request, "result");
                });
  } else {
    IdbSchedule(ctx, req, "success",
                [](v8::Local<v8::Context> c,
                   v8::Local<v8::Object> request) -> v8::Local<v8::Value> {
                  return Get(c, request, "result");
                });
  }
  info.GetReturnValue().Set(req);
}

void IdbDeleteDatabase(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> factory = info.This();
  const std::string name =
      IdbToString(ctx, info.Length() >= 1 ? info[0] : v8::Undefined(iso));
  v8::Local<v8::Value> dbs_value;
  if (IdbGetPriv(ctx, factory, "lengjing_engine.idb.dbs", &dbs_value) &&
      dbs_value->IsObject()) {
    (void)dbs_value.As<v8::Object>()->Delete(ctx, V8Str(iso, name));
  }
  v8::Local<v8::Value> proto_value;
  IdbGetPriv(ctx, factory, "lengjing_engine.idb.open_proto", &proto_value);
  v8::Local<v8::Object> open_proto = proto_value->IsObject()
                                        ? proto_value.As<v8::Object>()
                                        : v8::Object::New(iso);
  v8::Local<v8::Object> req = IdbNewRequest(ctx, open_proto, factory);
  IdbSchedule(ctx, req, "success", nullptr);
  info.GetReturnValue().Set(req);
}

void IdbCmp(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 2) {
    info.GetReturnValue().Set(v8::Integer::New(iso, 0));
    return;
  }
  const std::string a = IdbToString(ctx, info[0]);
  const std::string b = IdbToString(ctx, info[1]);
  info.GetReturnValue().Set(
      v8::Integer::New(iso, a < b ? -1 : (a > b ? 1 : 0)));
}

// ---- database --------------------------------------------------------------

v8::Local<v8::Object> IdbStoresOf(v8::Local<v8::Context> ctx,
                                  v8::Local<v8::Object> db) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Value> stores_value;
  if (IdbGetPriv(ctx, db, "lengjing_engine.idb.stores", &stores_value) &&
      stores_value->IsObject()) {
    return stores_value.As<v8::Object>();
  }
  v8::Local<v8::Object> stores = v8::Object::New(iso);
  IdbSetPriv(ctx, db, "lengjing_engine.idb.stores", stores);
  return stores;
}

void IdbCreateObjectStore(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> db = info.This();
  if (info.Length() < 1) return;
  const std::string name = IdbToString(ctx, info[0]);
  std::string key_path;
  bool auto_increment = false;
  if (info.Length() >= 2 && info[1]->IsObject()) {
    v8::Local<v8::Object> options = info[1].As<v8::Object>();
    v8::Local<v8::Value> kp = Get(ctx, options, "keyPath");
    if (kp->IsString()) key_path = Utf8(iso, kp);
    v8::Local<v8::Value> ai = Get(ctx, options, "autoIncrement");
    auto_increment = ai->BooleanValue(iso);
  }
  v8::Local<v8::Value> store_proto_value;
  IdbGetPriv(ctx, db, "lengjing_engine.idb.store_proto", &store_proto_value);
  v8::Local<v8::Object> store_proto = store_proto_value->IsObject()
                                          ? store_proto_value.As<v8::Object>()
                                          : v8::Object::New(iso);
  v8::Local<v8::Object> store = IdbNewInstance(ctx, store_proto);
  Set(ctx, store, "name", V8Str(iso, name));
  Set(ctx, store, "keyPath",
      key_path.empty() ? v8::Null(iso) : V8Str(iso, key_path));
  Set(ctx, store, "indexNames", IdbNameList(ctx));
  Set(ctx, store, "autoIncrement", v8::Boolean::New(iso, auto_increment));
  Set(ctx, store, "transaction", v8::Null(iso));
  v8::Local<v8::Object> records = v8::Object::New(iso);
  IdbSetPriv(ctx, store, "lengjing_engine.idb.records", records);
  v8::Local<v8::Array> order = v8::Array::New(iso, 0);
  IdbSetPriv(ctx, store, "lengjing_engine.idb.record_order", order);
  IdbSetPriv(ctx, store, "lengjing_engine.idb.db", db);
  v8::Local<v8::Object> stores = IdbStoresOf(ctx, db);
  Set(ctx, stores, name.c_str(), store);
  v8::Local<v8::Value> store_order_value;
  if (IdbGetPriv(ctx, db, "lengjing_engine.idb.store_order", &store_order_value) &&
      store_order_value->IsArray()) {
    v8::Local<v8::Array> store_order = store_order_value.As<v8::Array>();
    (void)store_order->Set(ctx, store_order->Length(), V8Str(iso, name));
    v8::Local<v8::Value> names_value = Get(ctx, db, "objectStoreNames");
    if (names_value->IsArray()) {
      v8::Local<v8::Array> names = names_value.As<v8::Array>();
      (void)names->Set(ctx, names->Length(), V8Str(iso, name));
    }
  }
  info.GetReturnValue().Set(store);
}

void IdbDeleteObjectStore(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> db = info.This();
  const std::string name =
      IdbToString(ctx, info.Length() >= 1 ? info[0] : v8::Undefined(iso));
  v8::Local<v8::Object> stores = IdbStoresOf(ctx, db);
  (void)stores->Delete(ctx, V8Str(iso, name));
  v8::Local<v8::Value> store_order_value;
  if (IdbGetPriv(ctx, db, "lengjing_engine.idb.store_order", &store_order_value) &&
      store_order_value->IsArray()) {
    v8::Local<v8::Array> order = store_order_value.As<v8::Array>();
    v8::Local<v8::Array> kept = v8::Array::New(iso, 0);
    for (uint32_t i = 0; i < order->Length(); ++i) {
      v8::Local<v8::Value> item;
      if (!order->Get(ctx, i).ToLocal(&item)) continue;
      if (Utf8(iso, item) == name) continue;
      (void)kept->Set(ctx, kept->Length(), item);
    }
    IdbSetPriv(ctx, db, "lengjing_engine.idb.store_order", kept);
  }
}

void IdbCloseDatabase(const v8::FunctionCallbackInfo<v8::Value>&) {}

void IdbTransaction(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> db = info.This();
  v8::Local<v8::Value> proto_value;
  IdbGetPriv(ctx, db, "lengjing_engine.idb.tx_proto", &proto_value);
  v8::Local<v8::Object> proto = proto_value->IsObject()
                                    ? proto_value.As<v8::Object>()
                                    : v8::Object::New(iso);
  v8::Local<v8::Object> tx = IdbNewInstance(ctx, proto);
  std::string mode = "readonly";
  if (info.Length() >= 2 && info[1]->IsString()) mode = Utf8(iso, info[1]);
  v8::Local<v8::Array> names = IdbNameList(ctx);
  if (info.Length() >= 1) {
    if (info[0]->IsArray()) {
      v8::Local<v8::Array> src = info[0].As<v8::Array>();
      for (uint32_t i = 0; i < src->Length(); ++i) {
        v8::Local<v8::Value> item;
        if (src->Get(ctx, i).ToLocal(&item)) {
          (void)names->Set(ctx, names->Length(), item);
        }
      }
    } else if (info[0]->IsString()) {
      (void)names->Set(ctx, 0, info[0]);
    }
  }
  Set(ctx, tx, "mode", V8Str(iso, mode));
  Set(ctx, tx, "durability", V8Str(iso, "default"));
  Set(ctx, tx, "db", db);
  Set(ctx, tx, "error", v8::Null(iso));
  Set(ctx, tx, "objectStoreNames", names);
  Set(ctx, tx, "onabort", v8::Null(iso));
  Set(ctx, tx, "oncomplete", v8::Null(iso));
  Set(ctx, tx, "onerror", v8::Null(iso));
  IdbSetPriv(ctx, tx, "lengjing_engine.idb.db", db);
  info.GetReturnValue().Set(tx);
}

void IdbTxObjectStore(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Value> db_value;
  if (!IdbGetPriv(ctx, info.This(), "lengjing_engine.idb.db", &db_value) ||
      !db_value->IsObject() || info.Length() < 1) {
    return;
  }
  v8::Local<v8::Object> db = db_value.As<v8::Object>();
  const std::string name = IdbToString(ctx, info[0]);
  v8::Local<v8::Object> stores = IdbStoresOf(ctx, db);
  v8::Local<v8::Value> store;
  if (stores->Get(ctx, V8Str(iso, name)).ToLocal(&store) &&
      store->IsObject()) {
    info.GetReturnValue().Set(store);
  }
}

void IdbTxAbort(const v8::FunctionCallbackInfo<v8::Value>&) {}
void IdbTxCommit(const v8::FunctionCallbackInfo<v8::Value>&) {}

// ---- object store ----------------------------------------------------------

v8::Local<v8::Object> IdbReqProtoOf(v8::Local<v8::Context> ctx,
                                    v8::Local<v8::Object> store) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Value> db_value;
  if (IdbGetPriv(ctx, store, "lengjing_engine.idb.db", &db_value) && db_value->IsObject()) {
    v8::Local<v8::Value> proto_value;
    if (IdbGetPriv(ctx, db_value.As<v8::Object>(), "lengjing_engine.idb.req_proto",
                   &proto_value) &&
        proto_value->IsObject()) {
      return proto_value.As<v8::Object>();
    }
  }
  return v8::Object::New(iso);
}

v8::Local<v8::Value> IdbKeyOf(v8::Local<v8::Context> ctx,
                              v8::Local<v8::Object> store,
                              v8::Local<v8::Value> value, bool has_key,
                              v8::Local<v8::Value> explicit_key) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  if (has_key) return explicit_key;
  v8::Local<v8::Value> key_path_value = Get(ctx, store, "keyPath");
  if (!key_path_value->IsString() || !value->IsObject()) {
    return v8::Undefined(iso);
  }
  const std::string key_path = Utf8(iso, key_path_value);
  return Get(ctx, value.As<v8::Object>(), key_path.c_str());
}

void IdbStorePut(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> store = info.This();
  if (info.Length() < 1) {
    iso->ThrowException(v8::Exception::TypeError(V8Str(
        iso, "Failed to execute 'put' on 'IDBObjectStore': 1 argument required")));
    return;
  }
  v8::Local<v8::Object> req =
      IdbNewRequest(ctx, IdbReqProtoOf(ctx, store), store);
  v8::Local<v8::Value> key =
      IdbKeyOf(ctx, store, info[0], info.Length() >= 2,
               info.Length() >= 2 ? info[1] : v8::Undefined(iso));
  v8::Local<v8::Value> stored = IdbClone(ctx, info[0]);
  auto key_global =
      std::make_shared<v8::Global<v8::Value>>(iso, key);
  auto value_global =
      std::make_shared<v8::Global<v8::Value>>(iso, stored);
  auto store_global =
      std::make_shared<v8::Global<v8::Object>>(iso, store);
  IdbSchedule(
      ctx, req, "success",
      [store_global, key_global, value_global](v8::Local<v8::Context> c, v8::Local<v8::Object> req)
          -> v8::Local<v8::Value> {
        v8::Isolate* iso = v8::Isolate::GetCurrent();
        v8::Local<v8::Object> store = store_global->Get(iso);
        v8::Local<v8::Value> key = key_global->Get(iso);
        if (key->IsUndefined()) return v8::Undefined(iso);
        v8::Local<v8::Value> records_value;
        if (!IdbGetPriv(c, store, "lengjing_engine.idb.records", &records_value) ||
            !records_value->IsObject()) {
          return key;
        }
        v8::Local<v8::Object> records = records_value.As<v8::Object>();
        const std::string key_text = IdbToString(c, key);
        (void)records->Set(c, V8Str(iso, key_text), value_global->Get(iso));
        v8::Local<v8::Value> order_value;
        v8::Local<v8::Array> order;
        if (IdbGetPriv(c, store, "lengjing_engine.idb.record_order", &order_value) &&
            order_value->IsArray()) {
          order = order_value.As<v8::Array>();
        } else {
          order = v8::Array::New(iso, 0);
          IdbSetPriv(c, store, "lengjing_engine.idb.record_order", order);
        }
        bool found = false;
        for (uint32_t i = 0; i < order->Length(); ++i) {
          v8::Local<v8::Value> item;
          if (order->Get(c, i).ToLocal(&item) &&
              Utf8(iso, item) == key_text) {
            found = true;
            break;
          }
        }
        if (!found) {
          (void)order->Set(c, order->Length(), V8Str(iso, key_text));
        }
        return key;
      });
  info.GetReturnValue().Set(req);
}

void IdbStoreGet(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> store = info.This();
  v8::Local<v8::Object> req =
      IdbNewRequest(ctx, IdbReqProtoOf(ctx, store), store);
  const std::string key =
      IdbToString(ctx, info.Length() >= 1 ? info[0] : v8::Undefined(iso));
  auto store_global =
      std::make_shared<v8::Global<v8::Object>>(iso, store);
  IdbSchedule(ctx, req, "success", [store_global, key](v8::Local<v8::Context> c, v8::Local<v8::Object> req)
                  -> v8::Local<v8::Value> {
    v8::Isolate* iso = v8::Isolate::GetCurrent();
    v8::Local<v8::Object> store = store_global->Get(iso);
    v8::Local<v8::Value> records_value;
    if (!IdbGetPriv(c, store, "lengjing_engine.idb.records", &records_value) ||
        !records_value->IsObject()) {
      return v8::Undefined(iso);
    }
    v8::Local<v8::Value> value;
    if (records_value.As<v8::Object>()
            ->Get(c, V8Str(iso, key))
            .ToLocal(&value) &&
        !value->IsUndefined()) {
      return IdbClone(c, value);
    }
    return v8::Undefined(iso);
  });
  info.GetReturnValue().Set(req);
}

void IdbStoreDelete(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> store = info.This();
  v8::Local<v8::Object> req =
      IdbNewRequest(ctx, IdbReqProtoOf(ctx, store), store);
  const std::string key =
      IdbToString(ctx, info.Length() >= 1 ? info[0] : v8::Undefined(iso));
  auto store_global =
      std::make_shared<v8::Global<v8::Object>>(iso, store);
  IdbSchedule(ctx, req, "success", [store_global, key](v8::Local<v8::Context> c, v8::Local<v8::Object> req)
                  -> v8::Local<v8::Value> {
    v8::Isolate* iso = v8::Isolate::GetCurrent();
    v8::Local<v8::Object> store = store_global->Get(iso);
    v8::Local<v8::Value> records_value;
    if (IdbGetPriv(c, store, "lengjing_engine.idb.records", &records_value) &&
        records_value->IsObject()) {
      (void)records_value.As<v8::Object>()->Delete(c, V8Str(iso, key));
    }
    return v8::Undefined(iso);
  });
  info.GetReturnValue().Set(req);
}

void IdbStoreClear(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> store = info.This();
  v8::Local<v8::Object> req =
      IdbNewRequest(ctx, IdbReqProtoOf(ctx, store), store);
  auto store_global =
      std::make_shared<v8::Global<v8::Object>>(iso, store);
  IdbSchedule(ctx, req, "success", [store_global](v8::Local<v8::Context> c, v8::Local<v8::Object> req)
                  -> v8::Local<v8::Value> {
    v8::Isolate* iso = v8::Isolate::GetCurrent();
    v8::Local<v8::Object> store = store_global->Get(iso);
    IdbSetPriv(c, store, "lengjing_engine.idb.records", v8::Object::New(iso));
    IdbSetPriv(c, store, "lengjing_engine.idb.record_order", v8::Array::New(iso, 0));
    return v8::Undefined(iso);
  });
  info.GetReturnValue().Set(req);
}

void IdbStoreCount(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> store = info.This();
  v8::Local<v8::Object> req =
      IdbNewRequest(ctx, IdbReqProtoOf(ctx, store), store);
  auto store_global =
      std::make_shared<v8::Global<v8::Object>>(iso, store);
  IdbSchedule(ctx, req, "success", [store_global](v8::Local<v8::Context> c, v8::Local<v8::Object> req)
                  -> v8::Local<v8::Value> {
    v8::Isolate* iso = v8::Isolate::GetCurrent();
    v8::Local<v8::Object> store = store_global->Get(iso);
    v8::Local<v8::Value> order_value;
    int count = 0;
    if (IdbGetPriv(c, store, "lengjing_engine.idb.record_order", &order_value) &&
        order_value->IsArray()) {
      count = static_cast<int>(order_value.As<v8::Array>()->Length());
    }
    return v8::Number::New(iso, count);
  });
  info.GetReturnValue().Set(req);
}

void IdbStoreGetAll(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> store = info.This();
  v8::Local<v8::Object> req =
      IdbNewRequest(ctx, IdbReqProtoOf(ctx, store), store);
  auto store_global =
      std::make_shared<v8::Global<v8::Object>>(iso, store);
  IdbSchedule(ctx, req, "success", [store_global](v8::Local<v8::Context> c, v8::Local<v8::Object> req)
                  -> v8::Local<v8::Value> {
    v8::Isolate* iso = v8::Isolate::GetCurrent();
    v8::Local<v8::Object> store = store_global->Get(iso);
    v8::Local<v8::Array> out = v8::Array::New(iso, 0);
    v8::Local<v8::Value> order_value;
    v8::Local<v8::Value> records_value;
    if (IdbGetPriv(c, store, "lengjing_engine.idb.record_order", &order_value) &&
        order_value->IsArray() &&
        IdbGetPriv(c, store, "lengjing_engine.idb.records", &records_value) &&
        records_value->IsObject()) {
      v8::Local<v8::Array> order = order_value.As<v8::Array>();
      v8::Local<v8::Object> records = records_value.As<v8::Object>();
      for (uint32_t i = 0; i < order->Length(); ++i) {
        v8::Local<v8::Value> key;
        v8::Local<v8::Value> value;
        if (!order->Get(c, i).ToLocal(&key)) continue;
        if (records->Get(c, key).ToLocal(&value) && !value->IsUndefined()) {
          (void)out->Set(c, out->Length(), IdbClone(c, value));
        }
      }
    }
    return out;
  });
  info.GetReturnValue().Set(req);
}

void IdbStoreGetAllKeys(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> store = info.This();
  v8::Local<v8::Object> req =
      IdbNewRequest(ctx, IdbReqProtoOf(ctx, store), store);
  auto store_global =
      std::make_shared<v8::Global<v8::Object>>(iso, store);
  IdbSchedule(ctx, req, "success", [store_global](v8::Local<v8::Context> c, v8::Local<v8::Object> req)
                  -> v8::Local<v8::Value> {
    v8::Isolate* iso = v8::Isolate::GetCurrent();
    v8::Local<v8::Object> store = store_global->Get(iso);
    v8::Local<v8::Array> out = v8::Array::New(iso, 0);
    v8::Local<v8::Value> order_value;
    if (IdbGetPriv(c, store, "lengjing_engine.idb.record_order", &order_value) &&
        order_value->IsArray()) {
      v8::Local<v8::Array> order = order_value.As<v8::Array>();
      for (uint32_t i = 0; i < order->Length(); ++i) {
        v8::Local<v8::Value> key;
        if (order->Get(c, i).ToLocal(&key)) {
          (void)out->Set(c, out->Length(), key);
        }
      }
    }
    return out;
  });
  info.GetReturnValue().Set(req);
}

void IdbStoreOpenCursor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> store = info.This();
  v8::Local<v8::Object> req =
      IdbNewRequest(ctx, IdbReqProtoOf(ctx, store), store);
  IdbSchedule(ctx, req, "success",
              [](v8::Local<v8::Context> c,
                 v8::Local<v8::Object> req) -> v8::Local<v8::Value> {
                return v8::Null(v8::Isolate::GetCurrent());
              });
  info.GetReturnValue().Set(req);
}

// ---- key range -------------------------------------------------------------

v8::Local<v8::Object> IdbMakeKeyRange(v8::Local<v8::Context> ctx,
                                      v8::Local<v8::Value> lower,
                                      v8::Local<v8::Value> upper,
                                      bool lower_open, bool upper_open) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> proto = v8::Object::New(iso);
  v8::Local<v8::Value> ctor_value = Get(ctx, ctx->Global(), "IDBKeyRange");
  if (ctor_value->IsFunction()) {
    v8::Local<v8::Value> p;
    if (ctor_value.As<v8::Function>()
            ->Get(ctx, S(iso, "prototype"))
            .ToLocal(&p) &&
        p->IsObject()) {
      proto = p.As<v8::Object>();
    }
  }
  v8::Local<v8::Object> range = IdbNewInstance(ctx, proto);
  Set(ctx, range, "lower", lower);
  Set(ctx, range, "upper", upper);
  Set(ctx, range, "lowerOpen", v8::Boolean::New(iso, lower_open));
  Set(ctx, range, "upperOpen", v8::Boolean::New(iso, upper_open));
  return range;
}

void IdbKeyRangeBound(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  info.GetReturnValue().Set(IdbMakeKeyRange(
      ctx, info.Length() >= 1 ? info[0] : v8::Undefined(iso),
      info.Length() >= 2 ? info[1] : v8::Undefined(iso),
      info.Length() >= 3 && info[2]->BooleanValue(iso),
      info.Length() >= 4 && info[3]->BooleanValue(iso)));
}

void IdbKeyRangeLower(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  info.GetReturnValue().Set(IdbMakeKeyRange(
      ctx, info.Length() >= 1 ? info[0] : v8::Undefined(iso),
      v8::Undefined(iso), info.Length() >= 2 && info[1]->BooleanValue(iso),
      true));
}

void IdbKeyRangeUpper(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  info.GetReturnValue().Set(IdbMakeKeyRange(
      ctx, v8::Undefined(iso),
      info.Length() >= 1 ? info[0] : v8::Undefined(iso), true,
      info.Length() >= 2 && info[1]->BooleanValue(iso)));
}

void IdbKeyRangeOnly(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Local<v8::Context> ctx = info.GetIsolate()->GetCurrentContext();
  v8::Local<v8::Value> value =
      info.Length() >= 1 ? info[0] : v8::Undefined(info.GetIsolate());
  info.GetReturnValue().Set(IdbMakeKeyRange(ctx, value, value, false, false));
}

// ---- installation ----------------------------------------------------------

void InstallIndexedDB(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                      v8::Local<v8::Object> global, ContextEnv* env) {
  (void)env;
  v8::Local<v8::Function> request_ctor;
  v8::Local<v8::Object> request_proto = IdbNewProto(ctx, "IDBRequest", nullptr);
  v8::Local<v8::Value> request_ctor_value;
  if (request_proto->Get(ctx, S(iso, "constructor")).ToLocal(&request_ctor_value) &&
      request_ctor_value->IsFunction()) {
    request_ctor = request_ctor_value.As<v8::Function>();
  }
  v8::Local<v8::Function> open_request_ctor;
  v8::Local<v8::Object> open_request_proto =
      IdbNewProto(ctx, "IDBOpenDBRequest", nullptr);
  v8::Local<v8::Value> open_ctor_value;
  if (open_request_proto->Get(ctx, S(iso, "constructor"))
          .ToLocal(&open_ctor_value) &&
      open_ctor_value->IsFunction()) {
    open_request_ctor = open_ctor_value.As<v8::Function>();
  }
  open_request_proto->SetPrototype(ctx, request_proto).Check();

  v8::Local<v8::Function> factory_ctor;
  v8::Local<v8::Object> factory_proto = IdbNewProto(ctx, "IDBFactory", nullptr);
  v8::Local<v8::Value> factory_ctor_value;
  if (factory_proto->Get(ctx, S(iso, "constructor"))
          .ToLocal(&factory_ctor_value) &&
      factory_ctor_value->IsFunction()) {
    factory_ctor = factory_ctor_value.As<v8::Function>();
  }
  v8::Local<v8::Object> db_proto = IdbNewProto(ctx, "IDBDatabase", nullptr);
  v8::Local<v8::Value> db_ctor_value = Get(ctx, db_proto, "constructor");
  v8::Local<v8::Object> store_proto = IdbNewProto(ctx, "IDBObjectStore", nullptr);
  v8::Local<v8::Value> store_ctor_value = Get(ctx, store_proto, "constructor");
  v8::Local<v8::Object> tx_proto = IdbNewProto(ctx, "IDBTransaction", nullptr);
  v8::Local<v8::Value> tx_ctor_value = Get(ctx, tx_proto, "constructor");
  v8::Local<v8::Object> key_range_proto = IdbNewProto(ctx, "IDBKeyRange", nullptr);
  v8::Local<v8::Value> key_range_ctor_value =
      Get(ctx, key_range_proto, "constructor");

  AttachMethod(ctx, factory_proto, "open", IdbOpen, 2);
  AttachMethod(ctx, factory_proto, "deleteDatabase", IdbDeleteDatabase, 1);
  AttachMethod(ctx, factory_proto, "cmp", IdbCmp, 2);
  AttachMethod(ctx, db_proto, "createObjectStore", IdbCreateObjectStore, 2);
  AttachMethod(ctx, db_proto, "deleteObjectStore", IdbDeleteObjectStore, 1);
  AttachMethod(ctx, db_proto, "transaction", IdbTransaction, 2);
  AttachMethod(ctx, db_proto, "close", IdbCloseDatabase, 0);
  AttachMethod(ctx, tx_proto, "objectStore", IdbTxObjectStore, 1);
  AttachMethod(ctx, tx_proto, "abort", IdbTxAbort, 0);
  AttachMethod(ctx, tx_proto, "commit", IdbTxCommit, 0);
  AttachMethod(ctx, store_proto, "put", IdbStorePut, 2);
  AttachMethod(ctx, store_proto, "add", IdbStorePut, 2);
  AttachMethod(ctx, store_proto, "get", IdbStoreGet, 1);
  AttachMethod(ctx, store_proto, "delete", IdbStoreDelete, 1);
  AttachMethod(ctx, store_proto, "clear", IdbStoreClear, 0);
  AttachMethod(ctx, store_proto, "count", IdbStoreCount, 1);
  AttachMethod(ctx, store_proto, "getAll", IdbStoreGetAll, 1);
  AttachMethod(ctx, store_proto, "getAllKeys", IdbStoreGetAllKeys, 1);
  AttachMethod(ctx, store_proto, "getKey", IdbStoreGet, 1);
  AttachMethod(ctx, store_proto, "openCursor", IdbStoreOpenCursor, 1);
  AttachMethod(ctx, request_proto, "addEventListener", IdbListen, 2);
  AttachMethod(ctx, request_proto, "removeEventListener", IdbUnlisten, 2);
  AttachMethod(ctx, request_proto, "dispatchEvent", IdbReqDispatch, 1);
  AttachMethod(ctx, key_range_proto, "includes",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Boolean::New(info.GetIsolate(), false));
               },
               1);
  Set(ctx, key_range_ctor_value.As<v8::Object>(), "bound",
      Native(ctx, "bound", IdbKeyRangeBound, 2));
  Set(ctx, key_range_ctor_value.As<v8::Object>(), "lowerBound",
      Native(ctx, "lowerBound", IdbKeyRangeLower, 2));
  Set(ctx, key_range_ctor_value.As<v8::Object>(), "upperBound",
      Native(ctx, "upperBound", IdbKeyRangeUpper, 2));
  Set(ctx, key_range_ctor_value.As<v8::Object>(), "only", Native(ctx, "only", IdbKeyRangeOnly, 1));

  IdbSetPriv(ctx, factory_proto, "lengjing_engine.idb.open_proto", open_request_proto);
  IdbSetPriv(ctx, factory_proto, "lengjing_engine.idb.db_proto", db_proto);
  IdbSetPriv(ctx, db_proto, "lengjing_engine.idb.store_proto", store_proto);
  IdbSetPriv(ctx, db_proto, "lengjing_engine.idb.tx_proto", tx_proto);
  IdbSetPriv(ctx, db_proto, "lengjing_engine.idb.req_proto", request_proto);

  Set(ctx, global, "IDBFactory", factory_ctor);
  Set(ctx, global, "IDBDatabase", db_ctor_value);
  Set(ctx, global, "IDBObjectStore", store_ctor_value);
  Set(ctx, global, "IDBTransaction", tx_ctor_value);
  Set(ctx, global, "IDBRequest", request_ctor);
  Set(ctx, global, "IDBOpenDBRequest", open_request_ctor);
  Set(ctx, global, "IDBKeyRange", key_range_ctor_value);

  v8::Local<v8::Object> factory = IdbNewInstance(ctx, factory_proto);
  IdbSetPriv(ctx, factory, "lengjing_engine.idb.dbs", v8::Object::New(iso));
  IdbSetPriv(ctx, factory, "lengjing_engine.idb.open_proto", open_request_proto);
  IdbSetPriv(ctx, factory, "lengjing_engine.idb.db_proto", db_proto);
  IdbSetPriv(ctx, factory, "lengjing_engine.idb.store_proto", store_proto);
  IdbSetPriv(ctx, factory, "lengjing_engine.idb.tx_proto", tx_proto);
  IdbSetPriv(ctx, factory, "lengjing_engine.idb.req_proto", request_proto);
  Set(ctx, global, "indexedDB", factory);
}

}  // namespace
