#pragma once

#include <v8.h>

struct ContextEnv;
struct DomNode;

void InstallGraphicsGlobals(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                            v8::Local<v8::Object> global, ContextEnv* env);
void AttachCanvas(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                  v8::Local<v8::Object> element, DomNode* node,
                  ContextEnv* env);
void AttachCanvasPrototype(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                           v8::Local<v8::Object> proto);
