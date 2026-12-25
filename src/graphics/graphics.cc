#include "src/graphics/graphics.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <v8.h>

#include "src/core/convert.h"
#include "src/dom/dom.h"
#include "src/env/environment.h"

namespace {

const char* kPngDataUrl =
    "data:image/png;base64,"
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGA"
    "WjR9awAAAABJRU5ErkJggg==";

v8::Local<v8::String> S(v8::Isolate* iso, const char* s) {
  return v8::String::NewFromUtf8(iso, s, v8::NewStringType::kInternalized)
      .ToLocalChecked();
}

v8::Local<v8::String> V8Str(v8::Isolate* iso, const std::string& s) {
  return v8::String::NewFromUtf8(iso, s.data(), v8::NewStringType::kNormal,
                                 static_cast<int>(s.size()))
      .ToLocalChecked();
}

void Set(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
         const char* name, v8::Local<v8::Value> value) {
  obj->Set(ctx, S(v8::Isolate::GetCurrent(), name), value).Check();
}

v8::Local<v8::Value> Get(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                         const char* name) {
  v8::Local<v8::Value> value;
  if (!obj->Get(ctx, S(v8::Isolate::GetCurrent(), name)).ToLocal(&value)) {
    return v8::Undefined(v8::Isolate::GetCurrent());
  }
  return value;
}

std::string Utf8(v8::Isolate* iso, v8::Local<v8::Value> value) {
  v8::String::Utf8Value text(iso, value);
  return *text ? *text : std::string();
}

std::string Lower(std::string value) {
  for (char& c : value) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return value;
}

int ParseInt(const std::string& value, int fallback) {
  int out = 0;
  bool any = false;
  for (char c : value) {
    if (c < '0' || c > '9') break;
    out = out * 10 + (c - '0');
    any = true;
  }
  return any ? out : fallback;
}

bool TraceGfxEnabled() {
  static const bool enabled = []() {
    const char* value = std::getenv("LENGJING_ENGINE_TRACE_GFX");
    return value && value[0] != '\0' && value[0] != '0';
  }();
  return enabled;
}

void TracedGfxCallback(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Array> data = info.Data().As<v8::Array>();
  v8::Local<v8::Value> name_value;
  v8::Local<v8::Value> fn_value;
  if (data.IsEmpty() || !data->Get(ctx, 0).ToLocal(&name_value) ||
      !data->Get(ctx, 1).ToLocal(&fn_value) || !fn_value->IsExternal()) {
    return;
  }
  v8::String::Utf8Value name(iso, name_value);
  std::string line = "[gfx] ";
  line += *name ? *name : "?";
  line += "(";
  for (int i = 0; i < info.Length(); ++i) {
    if (i) line += ", ";
    v8::Local<v8::Value> arg = info[i];
    if (arg->IsString()) {
      std::string text = Utf8(iso, arg);
      if (text.size() > 1200) text = text.substr(0, 1200) + "...";
      line += "\"" + text + "\"";
    } else if (arg->IsNumber()) {
      line += Utf8(iso, arg);
    } else if (arg->IsUndefined()) {
      line += "undefined";
    } else if (arg->IsNull()) {
      line += "null";
    } else if (arg->IsBoolean()) {
      line += arg->BooleanValue(iso) ? "true" : "false";
    } else if (arg->IsFunction()) {
      line += "<function>";
    } else if (arg->IsObject()) {
      line += "<object>";
    } else {
      line += "<other>";
    }
  }
  line += ")";
  if (info.This()->IsObject()) {
    v8::Local<v8::Object> self = info.This().As<v8::Object>();
    for (const char* prop : {"fillStyle", "strokeStyle", "font",
                             "textBaseline", "textAlign", "globalAlpha"}) {
      v8::Local<v8::Value> value = Get(ctx, self, prop);
      if (value->IsString() || value->IsNumber()) {
        line += " ";
        line += prop;
        line += "=";
        line += Utf8(iso, value);
      }
    }
  }
  line += "\n";
  std::fprintf(stderr, "%s", line.c_str());
  std::fflush(stderr);
  auto callback = reinterpret_cast<v8::FunctionCallback>(
      fn_value.As<v8::External>()->Value(v8::kExternalPointerTypeTagDefault));
  callback(info);
}

v8::Local<v8::Function> Native(v8::Local<v8::Context> ctx,
                               const std::string& name,
                               v8::FunctionCallback callback, int length = 0) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  if (TraceGfxEnabled()) {
    v8::Local<v8::Array> data = v8::Array::New(iso, 2);
    data->Set(ctx, 0, V8Str(iso, name)).Check();
    data->Set(ctx, 1,
              v8::External::New(iso, reinterpret_cast<void*>(callback),
                                v8::kExternalPointerTypeTagDefault))
        .Check();
    v8::Local<v8::Function> traced =
        v8::Function::New(ctx, TracedGfxCallback, data, length)
            .ToLocalChecked();
    traced->SetName(V8Str(iso, name));
    return traced;
  }
  v8::Local<v8::Function> fn =
      v8::Function::New(ctx, callback, v8::Local<v8::Value>(), length)
          .ToLocalChecked();
  fn->SetName(V8Str(iso, name));
  return fn;
}

void AttachMethod(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                  const char* name, v8::FunctionCallback callback,
                  int length = 0) {
  Set(ctx, obj, name, Native(ctx, name, callback, length));
}

void AttachProp(v8::Local<v8::Context> ctx, v8::Local<v8::Object> obj,
                const char* name, v8::FunctionCallback getter,
                v8::FunctionCallback setter = nullptr) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Function> get =
      Native(ctx, std::string("get ") + name, getter, 0);
  v8::Local<v8::Function> put;
  if (setter) put = Native(ctx, std::string("set ") + name, setter, 1);
  obj->SetAccessorProperty(S(iso, name), get, put);
}

DomNode* ThisNode(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  return env && env->dom ? env->dom->Unwrap(info.This()) : nullptr;
}

v8::Local<v8::Object> MakeWebGL(v8::Local<v8::Context> ctx,
                                v8::Local<v8::Object> canvas, bool webgl2);
void InstallWebGLGlobals(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                         v8::Local<v8::Object> global);
void InstallAudioGlobals(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                         v8::Local<v8::Object> global);

v8::Local<v8::Promise> Resolved(v8::Local<v8::Context> ctx,
                                v8::Local<v8::Value> value) {
  v8::Local<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(ctx).ToLocalChecked();
  resolver->Resolve(ctx, value).Check();
  return resolver->GetPromise();
}

v8::Local<v8::Object> MakeImageData(v8::Local<v8::Context> ctx, int width,
                                    int height) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> obj = v8::Object::New(iso);
  // Chrome reports ImageData instances as [object ImageData] and keeps
  // width/height/data on the interface prototype; expose the tag at least.
  obj->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "ImageData"))
      .Check();
  v8::Local<v8::Value> ctor;
  if (ctx->Global()->Get(ctx, S(iso, "ImageData")).ToLocal(&ctor) &&
      ctor->IsFunction()) {
    v8::Local<v8::Value> proto;
    if (ctor.As<v8::Function>()->Get(ctx, S(iso, "prototype")).ToLocal(&proto) &&
        proto->IsObject()) {
      obj->SetPrototype(ctx, proto).Check();
    }
  }
  Set(ctx, obj, "width", v8::Integer::New(iso, width));
  Set(ctx, obj, "height", v8::Integer::New(iso, height));
  const size_t length = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
  v8::Local<v8::ArrayBuffer> buffer =
      v8::ArrayBuffer::New(iso, length);
  Set(ctx, obj, "data", v8::Uint8ClampedArray::New(buffer, 0, length));
  return obj;
}

v8::Local<v8::Object> MakeBlob(v8::Local<v8::Context> ctx, size_t size,
                               const std::string& type) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> blob = v8::Object::New(iso);
  Set(ctx, blob, "size", v8::Number::New(iso, static_cast<double>(size)));
  Set(ctx, blob, "type", V8Str(iso, type));
  AttachMethod(ctx, blob, "text",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 info.GetReturnValue().Set(
                     Resolved(ctx, v8::String::NewFromUtf8Literal(iso, "")));
               },
               0);
  AttachMethod(ctx, blob, "arrayBuffer",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 v8::Local<v8::Context> ctx = iso->GetCurrentContext();
                 info.GetReturnValue().Set(Resolved(
                     ctx, v8::ArrayBuffer::New(iso, 0)));
               },
               0);
  return blob;
}

void CanvasWidthGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  int width = 300;
  if (node) {
    auto it = node->attrs.find("width");
    if (it != node->attrs.end()) width = ParseInt(it->second, 300);
  }
  info.GetReturnValue().Set(v8::Integer::New(info.GetIsolate(), width));
}

void CanvasWidthSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->attrs["width"] = std::to_string(
        static_cast<int>(info[0]->Int32Value(info.GetIsolate()->GetCurrentContext())
                             .FromMaybe(0)));
  }
}

void CanvasHeightGetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  int height = 150;
  if (node) {
    auto it = node->attrs.find("height");
    if (it != node->attrs.end()) height = ParseInt(it->second, 150);
  }
  info.GetReturnValue().Set(v8::Integer::New(info.GetIsolate(), height));
}

void CanvasHeightSetter(const v8::FunctionCallbackInfo<v8::Value>& info) {
  DomNode* node = ThisNode(info);
  if (node && info.Length() >= 1) {
    node->attrs["height"] = std::to_string(
        static_cast<int>(info[0]->Int32Value(info.GetIsolate()->GetCurrentContext())
                             .FromMaybe(0)));
  }
}

void ToDataUrl(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  std::string data = env ? env->profile.String("canvas.toDataURL.png") : "";
  if (data.empty()) data = kPngDataUrl;
  info.GetReturnValue().Set(V8Str(iso, data));
}

void ToBlob(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  int callback_index = -1;
  for (int i = 0; i < info.Length(); ++i) {
    if (info[i]->IsFunction()) {
      callback_index = i;
      break;
    }
  }
  if (callback_index < 0) return;
  v8::Local<v8::Object> blob = MakeBlob(ctx, 0, "image/png");
  v8::Local<v8::Value> argv[] = {blob};
  (void)info[callback_index].As<v8::Function>()->Call(ctx, info.This(), 1, argv);
}

void MeasureText(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  const std::string text =
      info.Length() >= 1 ? Utf8(iso, info[0]) : std::string();
  v8::Local<v8::Object> metrics = v8::Object::New(iso);
  Set(ctx, metrics, "width", v8::Number::New(iso, text.size() * 7.0));
  Set(ctx, metrics, "actualBoundingBoxLeft", v8::Number::New(iso, 0.0));
  Set(ctx, metrics, "actualBoundingBoxRight",
      v8::Number::New(iso, text.size() * 7.0));
  Set(ctx, metrics, "actualBoundingBoxAscent", v8::Number::New(iso, 10.0));
  Set(ctx, metrics, "actualBoundingBoxDescent", v8::Number::New(iso, 2.0));
  Set(ctx, metrics, "fontBoundingBoxAscent", v8::Number::New(iso, 12.0));
  Set(ctx, metrics, "fontBoundingBoxDescent", v8::Number::New(iso, 3.0));
  info.GetReturnValue().Set(metrics);
}

void GetImageData(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  int width = 0;
  int height = 0;
  if (info.Length() >= 4) {
    width = static_cast<int>(
        info[2]->Int32Value(ctx).FromMaybe(0));
    height = static_cast<int>(
        info[3]->Int32Value(ctx).FromMaybe(0));
  }
  if (width < 0) width = 0;
  if (height < 0) height = 0;
  info.GetReturnValue().Set(MakeImageData(ctx, width, height));
}

void CreateImageData(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  int width = 0;
  int height = 0;
  if (info.Length() >= 1 && info[0]->IsObject()) {
    v8::Local<v8::Object> source = info[0].As<v8::Object>();
    width = static_cast<int>(
        Get(ctx, source, "width")->Int32Value(ctx).FromMaybe(0));
    height = static_cast<int>(
        Get(ctx, source, "height")->Int32Value(ctx).FromMaybe(0));
  } else if (info.Length() >= 2) {
    width = static_cast<int>(info[0]->Int32Value(ctx).FromMaybe(0));
    height = static_cast<int>(info[1]->Int32Value(ctx).FromMaybe(0));
  }
  info.GetReturnValue().Set(MakeImageData(ctx, width, height));
}

void GradientAddColorStop(const v8::FunctionCallbackInfo<v8::Value>& info) {}

void CreateGradient(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> gradient = v8::Object::New(iso);
  AttachMethod(ctx, gradient, "addColorStop", GradientAddColorStop, 2);
  info.GetReturnValue().Set(gradient);
}

v8::Local<v8::Object> Make2D(v8::Local<v8::Context> ctx,
                             v8::Local<v8::Object> canvas) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> context = v8::Object::New(iso);
  Set(ctx, context, "canvas", canvas);
  Set(ctx, context, "fillStyle", V8Str(iso, "#000000"));
  Set(ctx, context, "strokeStyle", V8Str(iso, "#000000"));
  Set(ctx, context, "globalAlpha", v8::Number::New(iso, 1.0));
  Set(ctx, context, "globalCompositeOperation", V8Str(iso, "source-over"));
  Set(ctx, context, "font", V8Str(iso, "10px sans-serif"));
  Set(ctx, context, "textAlign", V8Str(iso, "start"));
  Set(ctx, context, "textBaseline", V8Str(iso, "alphabetic"));
  Set(ctx, context, "lineWidth", v8::Number::New(iso, 1.0));
  Set(ctx, context, "lineCap", V8Str(iso, "butt"));
  Set(ctx, context, "lineJoin", V8Str(iso, "miter"));
  Set(ctx, context, "shadowBlur", v8::Number::New(iso, 0.0));
  Set(ctx, context, "shadowColor", V8Str(iso, "rgba(0, 0, 0, 0)"));
  for (const char* name :
       {"save", "restore", "beginPath", "closePath", "fill", "stroke", "clip",
        "moveTo", "lineTo", "arc", "arcTo", "rect", "quadraticCurveTo",
        "bezierCurveTo", "fillRect", "strokeRect", "clearRect", "fillText",
        "strokeText", "drawImage", "translate", "rotate", "scale",
        "transform", "setTransform", "resetTransform", "putImageData",
        "setLineDash"}) {
    AttachMethod(ctx, context, name,
                 [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  }
  AttachMethod(ctx, context, "measureText", MeasureText, 1);
  AttachMethod(ctx, context, "getImageData", GetImageData, 4);
  AttachMethod(ctx, context, "createImageData", CreateImageData, 2);
  AttachMethod(ctx, context, "createLinearGradient", CreateGradient, 4);
  AttachMethod(ctx, context, "createRadialGradient", CreateGradient, 6);
  AttachMethod(ctx, context, "createPattern", CreateGradient, 2);
  AttachMethod(ctx, context, "getLineDash",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(
                     v8::Array::New(info.GetIsolate(), 0));
               },
               0);
  AttachMethod(ctx, context, "isPointInPath",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(v8::Boolean::New(
                     info.GetIsolate(), false));
               },
               2);
  {
    v8::Local<v8::Value> ctor;
    if (ctx->Global()
            ->Get(ctx, S(iso, "CanvasRenderingContext2D"))
            .ToLocal(&ctor) &&
        ctor->IsFunction()) {
      v8::Local<v8::Value> proto;
      if (ctor.As<v8::Function>()
              ->Get(ctx, S(iso, "prototype"))
              .ToLocal(&proto) &&
          proto->IsObject()) {
        context->SetPrototype(ctx, proto.As<v8::Object>()).FromMaybe(false);
      }
    }
  }
  return context;
}

void GetContext(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 1) return;
  const std::string type = Lower(Utf8(iso, info[0]));
  v8::Local<v8::Object> element = info.This();
  if (type == "2d") {
    v8::Local<v8::Value> cached;
    if (element->Get(ctx, S(iso, "__lengjing_engine_ctx2d")).ToLocal(&cached) &&
        cached->IsObject()) {
      info.GetReturnValue().Set(cached);
      return;
    }
    v8::Local<v8::Object> context = Make2D(ctx, element);
    Set(ctx, element, "__lengjing_engine_ctx2d", context);
    info.GetReturnValue().Set(context);
    return;
  }
  if (type == "webgl" || type == "experimental-webgl" || type == "webgl2") {
    v8::Local<v8::Value> cached;
    if (element->Get(ctx, S(iso, "__lengjing_engine_ctxgl")).ToLocal(&cached) &&
        cached->IsObject()) {
      info.GetReturnValue().Set(cached);
      return;
    }
    v8::Local<v8::Object> context =
        MakeWebGL(ctx, element, type == "webgl2");
    Set(ctx, element, "__lengjing_engine_ctxgl", context);
    info.GetReturnValue().Set(context);
    return;
  }
  info.GetReturnValue().Set(v8::Null(iso));
}

void ImageDataCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  int width = 0;
  int height = 0;
  if (info.Length() == 2) {
    width = static_cast<int>(info[0]->Int32Value(ctx).FromMaybe(0));
    height = static_cast<int>(info[1]->Int32Value(ctx).FromMaybe(0));
  } else if (info.Length() >= 3) {
    width = static_cast<int>(info[1]->Int32Value(ctx).FromMaybe(0));
    height = static_cast<int>(info[2]->Int32Value(ctx).FromMaybe(0));
  }
  info.GetReturnValue().Set(MakeImageData(ctx, width, height));
}

void BlobCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  size_t size = 0;
  std::string type;
  if (info.Length() >= 1 && info[0]->IsArray()) {
    v8::Local<v8::Array> parts = info[0].As<v8::Array>();
    for (uint32_t i = 0; i < parts->Length(); ++i) {
      v8::Local<v8::Value> part;
      if (parts->Get(ctx, i).ToLocal(&part) && part->IsString()) {
        size += Utf8(iso, part).size();
      }
    }
  }
  if (info.Length() >= 2 && info[1]->IsObject()) {
    v8::Local<v8::Value> value = Get(ctx, info[1].As<v8::Object>(), "type");
    if (value->IsString()) type = Utf8(iso, value);
  }
  info.GetReturnValue().Set(MakeBlob(ctx, size, type));
}

void TextEncoderCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> encoder = v8::Object::New(iso);
  Set(ctx, encoder, "encoding", V8Str(iso, "utf-8"));
  AttachMethod(ctx, encoder, "encode",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 const std::string text =
                     info.Length() >= 1 ? Utf8(iso, info[0]) : std::string();
                 v8::Local<v8::ArrayBuffer> buffer =
                     v8::ArrayBuffer::New(iso, text.size());
                 std::shared_ptr<v8::BackingStore> store =
                     buffer->GetBackingStore();
                 std::span<uint8_t> bytes(
                     static_cast<uint8_t*>(store->Data()),
                     store->ByteLength());
                 std::copy(text.begin(), text.end(), bytes.begin());
                 info.GetReturnValue().Set(
                     v8::Uint8Array::New(buffer, 0, text.size()));
               },
               1);
  info.GetReturnValue().Set(encoder);
}

void TextDecoderCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> decoder = v8::Object::New(iso);
  Set(ctx, decoder, "encoding", V8Str(iso, "utf-8"));
  AttachMethod(ctx, decoder, "decode",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 v8::Isolate* iso = info.GetIsolate();
                 std::string text;
                 if (info.Length() >= 1 && info[0]->IsArrayBufferView()) {
                   v8::Local<v8::ArrayBufferView> view =
                       info[0].As<v8::ArrayBufferView>();
                   std::shared_ptr<v8::BackingStore> store =
                       view->Buffer()->GetBackingStore();
                   std::span<const uint8_t> bytes(
                       static_cast<const uint8_t*>(store->Data()),
                       store->ByteLength());
                   std::span<const uint8_t> sub =
                       bytes.subspan(view->ByteOffset(), view->ByteLength());
                   text.assign(reinterpret_cast<const char*>(sub.data()),
                               sub.size());
                 } else if (info.Length() >= 1 && info[0]->IsArrayBuffer()) {
                   v8::Local<v8::ArrayBuffer> buffer =
                       info[0].As<v8::ArrayBuffer>();
                   std::shared_ptr<v8::BackingStore> store =
                       buffer->GetBackingStore();
                   std::span<const uint8_t> bytes(
                       static_cast<const uint8_t*>(store->Data()),
                       store->ByteLength());
                   text.assign(reinterpret_cast<const char*>(bytes.data()),
                               bytes.size());
                 }
                 info.GetReturnValue().Set(V8Str(iso, text));
               },
               1);
  info.GetReturnValue().Set(decoder);
}

void ImageCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  ContextEnv* env = GetEnv(iso);
  if (!env || !env->dom) return;
  auto node = std::make_unique<DomNode>();
  node->type = DomNodeType::kElement;
  node->runtime = env->dom;
  node->tag = "img";
  DomNode* raw = env->dom->AdoptNode(std::move(node));
  info.GetReturnValue().Set(raw->runtime->Wrap(raw));
}

}  // namespace

#include "src/graphics/graphics_webgl.inc"
#include "src/graphics/graphics_audio.inc"

void AttachCanvas(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                  v8::Local<v8::Object> element, DomNode* node,
                  ContextEnv* /*env*/) {
  AttachProp(ctx, element, "width", CanvasWidthGetter, CanvasWidthSetter);
  AttachProp(ctx, element, "height", CanvasHeightGetter, CanvasHeightSetter);
  AttachMethod(ctx, element, "getContext", GetContext, 1);
  AttachMethod(ctx, element, "toDataURL", ToDataUrl, 0);
  AttachMethod(ctx, element, "toBlob", ToBlob, 1);
  AttachMethod(ctx, element, "captureStream",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(v8::Object::New(info.GetIsolate()));
               },
               0);
  element->Set(ctx, v8::Symbol::GetToStringTag(iso),
               V8Str(iso, "HTMLCanvasElement"))
      .Check();
}

void AttachCanvasPrototype(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                           v8::Local<v8::Object> proto) {
  AttachProp(ctx, proto, "width", CanvasWidthGetter, CanvasWidthSetter);
  AttachProp(ctx, proto, "height", CanvasHeightGetter, CanvasHeightSetter);
  AttachMethod(ctx, proto, "getContext", GetContext, 1);
  AttachMethod(ctx, proto, "toDataURL", ToDataUrl, 0);
  AttachMethod(ctx, proto, "toBlob", ToBlob, 1);
  AttachMethod(ctx, proto, "captureStream",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 info.GetReturnValue().Set(v8::Object::New(info.GetIsolate()));
               },
               0);
}

void InstallGraphicsGlobals(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                            v8::Local<v8::Object> global, ContextEnv* env) {
  auto install_ctor = [&](const char* name, v8::FunctionCallback callback) {
    v8::Local<v8::FunctionTemplate> tpl =
        v8::FunctionTemplate::New(iso, callback);
    tpl->SetClassName(S(iso, name));
    Set(ctx, global, name, tpl->GetFunction(ctx).ToLocalChecked());
  };
  install_ctor("ImageData", ImageDataCtor);
  install_ctor("Blob", BlobCtor);
  install_ctor("TextEncoder", TextEncoderCtor);
  install_ctor("TextDecoder", TextDecoderCtor);
  install_ctor("Image", ImageCtor);
  {
    v8::Local<v8::Value> ctor;
    if (ctx->Global()
            ->Get(ctx, S(iso, "CanvasRenderingContext2D"))
            .ToLocal(&ctor) &&
        ctor->IsFunction()) {
      v8::Local<v8::Value> proto;
      if (ctor.As<v8::Function>()
              ->Get(ctx, S(iso, "prototype"))
              .ToLocal(&proto) &&
          proto->IsObject()) {
        v8::Local<v8::Object> proto_obj = proto.As<v8::Object>();
        AttachMethod(ctx, proto_obj, "getImageData", GetImageData, 4);
        AttachMethod(ctx, proto_obj, "measureText", MeasureText, 1);
      }
    }
  }
  InstallWebGLGlobals(iso, ctx, global);
  InstallAudioGlobals(iso, ctx, global);
}

