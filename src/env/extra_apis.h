#pragma once

#include <v8.h>

struct ContextEnv;

void InstallExtraApis(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                      v8::Local<v8::Object> global, ContextEnv* env);

// Re-applies document-level own properties after ResetDocument() creates a new
// document object (navigation / page.load).
void InstallExtraDocumentApis(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                              v8::Local<v8::Object> global, ContextEnv* env);
