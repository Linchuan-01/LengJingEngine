#include "src/core/convert.h"

#include <string>
#include <unordered_set>

namespace {

v8::Local<v8::String> V8Str(v8::Isolate* iso, const std::string& s) {
  return v8::String::NewFromUtf8(iso, s.data(), v8::NewStringType::kNormal,
                                 static_cast<int>(s.size()))
      .ToLocalChecked();
}

v8::Local<v8::String> S(v8::Isolate* iso, const char* s) {
  return v8::String::NewFromUtf8(iso, s, v8::NewStringType::kInternalized)
      .ToLocalChecked();
}

bool IsDomNode(v8::Isolate* iso, v8::Local<v8::Context> ctx,
               v8::Local<v8::Object> obj) {
  v8::Local<v8::Private> key =
      v8::Private::ForApi(iso, v8::String::NewFromUtf8Literal(iso, "lengjing_engine.node"));
  v8::Local<v8::Value> value;
  return obj->GetPrivate(ctx, key).ToLocal(&value) && value->IsExternal();
}

PyObject* V8ToPyImpl(v8::Isolate* iso, v8::Local<v8::Value> value, int depth,
                     std::unordered_set<int>* visited) {
  if (value.IsEmpty() || depth > 24 || visited->size() > 5000) {
    Py_RETURN_NONE;
  }
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (value->IsUndefined() || value->IsNull()) Py_RETURN_NONE;
  if (value->IsBoolean()) {
    return PyBool_FromLong(value->BooleanValue(iso) ? 1 : 0);
  }
  if (value->IsInt32()) {
    return PyLong_FromLong(value->Int32Value(ctx).FromMaybe(0));
  }
  if (value->IsUint32()) {
    return PyLong_FromUnsignedLong(value->Uint32Value(ctx).FromMaybe(0));
  }
  if (value->IsNumber()) {
    return PyFloat_FromDouble(value->NumberValue(ctx).FromMaybe(0.0));
  }
  if (value->IsString()) {
    v8::String::Utf8Value text(iso, value);
    if (!*text) Py_RETURN_NONE;
    return PyUnicode_DecodeUTF8(*text, static_cast<Py_ssize_t>(text.length()),
                                "replace");
  }
  if (value->IsArray()) {
    v8::Local<v8::Array> arr = value.As<v8::Array>();
    const int id = arr->GetIdentityHash();
    if (id != 0) {
      if (visited->count(id)) Py_RETURN_NONE;
      visited->insert(id);
    }
    const uint32_t n = arr->Length();
    PyObject* list = PyList_New(static_cast<Py_ssize_t>(n));
    if (!list) return nullptr;
    for (uint32_t k = 0; k < n; ++k) {
      v8::Local<v8::Value> item;
      if (!arr->Get(ctx, k).ToLocal(&item)) {
        Py_DECREF(list);
        Py_RETURN_NONE;
      }
      PyObject* py_item = V8ToPyImpl(iso, item, depth + 1, visited);
      if (!py_item) {
        Py_DECREF(list);
        return nullptr;
      }
      if (PyList_SetItem(list, static_cast<Py_ssize_t>(k), py_item) != 0) {
        Py_DECREF(list);
        return nullptr;
      }
    }
    return list;
  }
  if (value->IsFunction()) Py_RETURN_NONE;
  if (value->IsObject()) {
    v8::Local<v8::Object> obj;
    if (!value->ToObject(ctx).ToLocal(&obj)) Py_RETURN_NONE;
    if (IsDomNode(iso, ctx, obj)) {
      // DOM wrappers are live objects with cyclic parent/child links; return a
      // shallow snapshot instead of recursively walking the whole tree.
      PyObject* dict = PyDict_New();
      if (!dict) return nullptr;
      for (const char* key : {"nodeType", "nodeName", "tagName", "id",
                              "className"}) {
        v8::Local<v8::Value> item;
        if (!obj->Get(ctx, S(iso, key)).ToLocal(&item)) continue;
        PyObject* py_item = V8ToPyImpl(iso, item, depth + 1, visited);
        if (!py_item) {
          Py_DECREF(dict);
          return nullptr;
        }
        PyDict_SetItemString(dict, key, py_item);
        Py_DECREF(py_item);
      }
      return dict;
    }
    const int id = obj->GetIdentityHash();
    if (id != 0) {
      if (visited->count(id)) Py_RETURN_NONE;
      visited->insert(id);
    }
    v8::Local<v8::Array> names;
    if (!obj->GetOwnPropertyNames(ctx).ToLocal(&names)) Py_RETURN_NONE;
    PyObject* dict = PyDict_New();
    if (!dict) return nullptr;
    for (uint32_t k = 0; k < names->Length(); ++k) {
      v8::Local<v8::Value> key;
      if (!names->Get(ctx, k).ToLocal(&key)) continue;
      v8::Local<v8::Value> item;
      if (!obj->Get(ctx, key).ToLocal(&item)) continue;
      v8::String::Utf8Value key_text(iso, key);
      if (!*key_text) continue;
      PyObject* py_key = PyUnicode_DecodeUTF8(
          *key_text, static_cast<Py_ssize_t>(key_text.length()), "replace");
      if (!py_key) {
        Py_DECREF(dict);
        return nullptr;
      }
      PyObject* py_item = V8ToPyImpl(iso, item, depth + 1, visited);
      if (!py_item) {
        Py_DECREF(py_key);
        Py_DECREF(dict);
        return nullptr;
      }
      int rc = PyDict_SetItem(dict, py_key, py_item);
      Py_DECREF(py_key);
      Py_DECREF(py_item);
      if (rc != 0) {
        Py_DECREF(dict);
        return nullptr;
      }
    }
    return dict;
  }
  Py_RETURN_NONE;
}

}  // namespace

v8::Local<v8::Value> JsonToV8(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                              const Json& j) {
  switch (j.type) {
    case Json::Type::kNull:
      return v8::Null(iso);
    case Json::Type::kBool:
      return v8::Boolean::New(iso, j.b);
    case Json::Type::kInt:
      return v8::Number::New(iso, static_cast<double>(j.i));
    case Json::Type::kDouble:
      return v8::Number::New(iso, j.d);
    case Json::Type::kString:
      return V8Str(iso, j.s);
    case Json::Type::kArray: {
      v8::Local<v8::Array> arr =
          v8::Array::New(iso, static_cast<int>(j.arr.size()));
      for (size_t k = 0; k < j.arr.size(); ++k) {
        arr->Set(ctx, static_cast<uint32_t>(k), JsonToV8(iso, ctx, j.arr[k]))
            .Check();
      }
      return arr;
    }
    case Json::Type::kObject: {
      v8::Local<v8::Object> obj = v8::Object::New(iso);
      for (const auto& kv : j.obj) {
        obj->Set(ctx, V8Str(iso, kv.first), JsonToV8(iso, ctx, kv.second))
            .Check();
      }
      return obj;
    }
  }
  return v8::Null(iso);
}

PyObject* V8ToPy(v8::Isolate* iso, v8::Local<v8::Value> value) {
  std::unordered_set<int> visited;
  return V8ToPyImpl(iso, value, 0, &visited);
}

bool PyToV8(v8::Isolate* iso, v8::Local<v8::Context> ctx, PyObject* obj,
            v8::Local<v8::Value>* out, std::string* err) {
  Json j;
  if (!Json::FromPy(obj, &j, err)) return false;
  *out = JsonToV8(iso, ctx, j);
  return true;
}
