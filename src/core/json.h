#pragma once

#include "src/python/py_compat.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Minimal recursive JSON value used for fingerprint/config profiles.
struct Json {
  enum class Type { kNull, kBool, kInt, kDouble, kString, kArray, kObject };

  Type type = Type::kNull;
  bool b = false;
  int64_t i = 0;
  double d = 0.0;
  std::string s;
  std::vector<Json> arr;
  std::map<std::string, Json> obj;

  Json();
  Json(const Json&);
  Json(Json&&) noexcept;
  Json& operator=(const Json&);
  Json& operator=(Json&&) noexcept;
  ~Json();

  static Json Null();
  static Json Bool(bool v);
  static Json Int(int64_t v);
  static Json Double(double v);
  static Json Str(std::string v);
  static Json Array();
  static Json Object();

  bool IsNull() const { return type == Type::kNull; }
  bool IsBool() const { return type == Type::kBool; }
  bool IsNumber() const { return type == Type::kInt || type == Type::kDouble; }
  bool IsString() const { return type == Type::kString; }
  bool IsArray() const { return type == Type::kArray; }
  bool IsObject() const { return type == Type::kObject; }

  std::string AsString(const std::string& def = "") const;
  double AsDouble(double def = 0.0) const;
  int64_t AsInt(int64_t def = 0) const;
  bool AsBool(bool def = false) const;

  Json* Find(const std::string& dotted);
  const Json* Find(const std::string& dotted) const;
  Json& Set(const std::string& dotted, Json value);

  void Merge(const Json& other);
  Json Clone() const { return *this; }

  PyObject* ToPy() const;
  static bool FromPy(PyObject* obj, Json* out, std::string* err);
};
