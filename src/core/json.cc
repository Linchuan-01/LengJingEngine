#include "src/core/json.h"

#include <utility>

Json::Json() = default;
Json::Json(const Json&) = default;
Json::Json(Json&&) noexcept = default;
Json& Json::operator=(const Json&) = default;
Json& Json::operator=(Json&&) noexcept = default;
Json::~Json() = default;

Json Json::Null() {
  Json j;
  j.type = Type::kNull;
  return j;
}

Json Json::Bool(bool v) {
  Json j;
  j.type = Type::kBool;
  j.b = v;
  return j;
}

Json Json::Int(int64_t v) {
  Json j;
  j.type = Type::kInt;
  j.i = v;
  return j;
}

Json Json::Double(double v) {
  Json j;
  j.type = Type::kDouble;
  j.d = v;
  return j;
}

Json Json::Str(std::string v) {
  Json j;
  j.type = Type::kString;
  j.s = std::move(v);
  return j;
}

Json Json::Array() {
  Json j;
  j.type = Type::kArray;
  return j;
}

Json Json::Object() {
  Json j;
  j.type = Type::kObject;
  return j;
}

std::string Json::AsString(const std::string& def) const {
  if (type == Type::kString) return s;
  return def;
}

double Json::AsDouble(double def) const {
  if (type == Type::kDouble) return d;
  if (type == Type::kInt) return static_cast<double>(i);
  return def;
}

int64_t Json::AsInt(int64_t def) const {
  if (type == Type::kInt) return i;
  if (type == Type::kDouble) return static_cast<int64_t>(d);
  return def;
}

bool Json::AsBool(bool def) const {
  if (type == Type::kBool) return b;
  return def;
}

Json* Json::Find(const std::string& dotted) {
  Json* cur = this;
  size_t start = 0;
  while (cur) {
    size_t pos = dotted.find('.', start);
    std::string key =
        dotted.substr(start, pos == std::string::npos ? std::string::npos
                                                      : pos - start);
    if (!cur->IsObject()) return nullptr;
    auto it = cur->obj.find(key);
    if (it == cur->obj.end()) return nullptr;
    cur = &it->second;
    if (pos == std::string::npos) return cur;
    start = pos + 1;
  }
  return nullptr;
}

const Json* Json::Find(const std::string& dotted) const {
  return const_cast<Json*>(this)->Find(dotted);
}

Json& Json::Set(const std::string& dotted, Json value) {
  if (!IsObject()) {
    type = Type::kObject;
    obj.clear();
    arr.clear();
    s.clear();
  }
  Json* cur = this;
  size_t start = 0;
  while (true) {
    size_t pos = dotted.find('.', start);
    std::string key =
        dotted.substr(start, pos == std::string::npos ? std::string::npos
                                                      : pos - start);
    if (pos == std::string::npos) {
      cur->obj[key] = std::move(value);
      return cur->obj[key];
    }
    Json& next = cur->obj[key];
    if (!next.IsObject()) next = Json::Object();
    cur = &next;
    start = pos + 1;
  }
}

void Json::Merge(const Json& other) {
  if (!IsObject() || !other.IsObject()) {
    *this = other;
    return;
  }
  for (const auto& kv : other.obj) {
    auto it = obj.find(kv.first);
    if (it != obj.end() && it->second.IsObject() && kv.second.IsObject()) {
      it->second.Merge(kv.second);
    } else {
      obj[kv.first] = kv.second;
    }
  }
}

PyObject* Json::ToPy() const {
  switch (type) {
    case Type::kNull:
      Py_RETURN_NONE;
    case Type::kBool:
      return PyBool_FromLong(b ? 1 : 0);
    case Type::kInt:
      return PyLong_FromLongLong(static_cast<long long>(i));
    case Type::kDouble:
      return PyFloat_FromDouble(d);
    case Type::kString:
      return PyUnicode_DecodeUTF8(s.data(), static_cast<Py_ssize_t>(s.size()),
                                  "replace");
    case Type::kArray: {
      PyObject* list = PyList_New(static_cast<Py_ssize_t>(arr.size()));
      if (!list) return nullptr;
      for (size_t k = 0; k < arr.size(); ++k) {
        PyObject* item = arr[k].ToPy();
        if (!item) {
          Py_DECREF(list);
          return nullptr;
        }
        if (PyList_SetItem(list, static_cast<Py_ssize_t>(k), item) != 0) {
          Py_DECREF(list);
          return nullptr;
        }
      }
      return list;
    }
    case Type::kObject: {
      PyObject* dict = PyDict_New();
      if (!dict) return nullptr;
      for (const auto& kv : obj) {
        PyObject* key = PyUnicode_DecodeUTF8(
            kv.first.data(), static_cast<Py_ssize_t>(kv.first.size()),
            "replace");
        if (!key) {
          Py_DECREF(dict);
          return nullptr;
        }
        PyObject* val = kv.second.ToPy();
        if (!val) {
          Py_DECREF(key);
          Py_DECREF(dict);
          return nullptr;
        }
        int rc = PyDict_SetItem(dict, key, val);
        Py_DECREF(key);
        Py_DECREF(val);
        if (rc != 0) {
          Py_DECREF(dict);
          return nullptr;
        }
      }
      return dict;
    }
  }
  Py_RETURN_NONE;
}

bool Json::FromPy(PyObject* obj, Json* out, std::string* err) {
  if (!obj || obj == Py_None) {
    *out = Null();
    return true;
  }
  if (PyBool_Check(obj)) {
    *out = Bool(obj == Py_True);
    return true;
  }
  if (PyLong_Check(obj)) {
    int overflow = 0;
    long long v = PyLong_AsLongLongAndOverflow(obj, &overflow);
    if (overflow != 0) {
      double dv = PyLong_AsDouble(obj);
      if (dv == -1.0 && PyErr_Occurred()) {
        if (err) *err = "integer out of range";
        return false;
      }
      *out = Double(dv);
      return true;
    }
    if (v == -1 && PyErr_Occurred()) {
      PyErr_Clear();
      double dv = PyLong_AsDouble(obj);
      *out = Double(dv);
      return true;
    }
    *out = Int(static_cast<int64_t>(v));
    return true;
  }
  if (PyFloat_Check(obj)) {
    *out = Double(PyFloat_AsDouble(obj));
    return true;
  }
  if (PyUnicode_Check(obj)) {
    Py_ssize_t len = 0;
    const char* s = PyUnicode_AsUTF8AndSize(obj, &len);
    if (!s) {
      if (err) *err = "invalid utf-8 string";
      return false;
    }
    *out = Str(std::string(s, static_cast<size_t>(len)));
    return true;
  }
  if (PyBytes_Check(obj)) {
    char* s = nullptr;
    Py_ssize_t len = 0;
    if (PyBytes_AsStringAndSize(obj, &s, &len) != 0) {
      if (err) *err = "invalid bytes object";
      return false;
    }
    *out = Str(std::string(s, static_cast<size_t>(len)));
    return true;
  }
  if (PyList_Check(obj) || PyTuple_Check(obj)) {
    Py_ssize_t n = PySequence_Size(obj);
    if (n < 0) {
      if (err) *err = "invalid sequence";
      return false;
    }
    *out = Json::Array();
    out->arr.reserve(static_cast<size_t>(n));
    for (Py_ssize_t k = 0; k < n; ++k) {
      PyObject* item = PySequence_GetItem(obj, k);
      if (!item) {
        if (err) *err = "failed to read sequence item";
        return false;
      }
      Json j;
      bool ok = FromPy(item, &j, err);
      Py_DECREF(item);
      if (!ok) return false;
      out->arr.push_back(std::move(j));
    }
    return true;
  }
  if (PyDict_Check(obj)) {
    *out = Json::Object();
    PyObject* key = nullptr;
    PyObject* value = nullptr;
    Py_ssize_t pos = 0;
    while (PyDict_Next(obj, &pos, &key, &value)) {
      Py_ssize_t klen = 0;
      const char* ks = PyUnicode_AsUTF8AndSize(key, &klen);
      if (!ks) {
        PyErr_Clear();
        if (err) *err = "dict keys must be str";
        return false;
      }
      Json j;
      if (!FromPy(value, &j, err)) return false;
      out->obj[std::string(ks, static_cast<size_t>(klen))] = std::move(j);
    }
    return true;
  }
  if (err) {
    *err =
        "unsupported python type (expected dict/list/str/bytes/int/float/"
        "bool/None)";
  }
  return false;
}
