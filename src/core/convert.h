#pragma once

#include "src/python/py_compat.h"

#include <string>

#include <v8.h>

#include "src/core/json.h"

v8::Local<v8::Value> JsonToV8(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                              const Json& j);

PyObject* V8ToPy(v8::Isolate* iso, v8::Local<v8::Value> value);

bool PyToV8(v8::Isolate* iso, v8::Local<v8::Context> ctx, PyObject* obj,
            v8::Local<v8::Value>* out, std::string* err);
