#pragma once

#include <v8.h>

struct ContextEnv;

void InstallCrypto(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                   v8::Local<v8::Object> global, ContextEnv* env);
