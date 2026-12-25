// Included by graphics.cc: deterministic Web Audio subset.

namespace {

v8::Local<v8::Object> MakeAudioParam(v8::Local<v8::Context> ctx,
                                     double value) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> param = v8::Object::New(iso);
  Set(ctx, param, "value", v8::Number::New(iso, value));
  Set(ctx, param, "defaultValue", v8::Number::New(iso, value));
  Set(ctx, param, "minValue", v8::Number::New(iso, -3.4028235e38));
  Set(ctx, param, "maxValue", v8::Number::New(iso, 3.4028235e38));
  for (const char* name :
       {"setValueAtTime", "linearRampToValueAtTime",
        "exponentialRampToValueAtTime", "setTargetAtTime",
        "setValueCurveAtTime", "cancelScheduledValues",
        "cancelAndHoldAtTime"}) {
    AttachMethod(ctx, param, name,
                 [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                   if (info.Length() >= 1 && info[0]->IsNumber()) {
                     Set(info.GetIsolate()->GetCurrentContext(), info.This(),
                         "value", info[0]);
                   }
                   info.GetReturnValue().Set(info.This());
                 },
                 1);
  }
  param->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "AudioParam"))
      .Check();
  return param;
}

v8::Local<v8::Object> MakeAudioNode(v8::Local<v8::Context> ctx,
                                    v8::Local<v8::Object> context,
                                    const char* type) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> node = v8::Object::New(iso);
  Set(ctx, node, "context", context);
  Set(ctx, node, "numberOfInputs", v8::Integer::New(iso, 1));
  Set(ctx, node, "numberOfOutputs", v8::Integer::New(iso, 1));
  Set(ctx, node, "channelCount", v8::Integer::New(iso, 2));
  Set(ctx, node, "channelCountMode", V8Str(iso, "max"));
  Set(ctx, node, "channelInterpretation", V8Str(iso, "speakers"));
  AttachMethod(ctx, node, "connect",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 if (info.Length() >= 1) {
                   info.GetReturnValue().Set(info[0]);
                 }
               },
               1);
  AttachMethod(ctx, node, "disconnect",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  node->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, type)).Check();
  return node;
}

v8::Local<v8::Object> MakeAudioBuffer(v8::Local<v8::Context> ctx,
                                      int channels, int length,
                                      double sample_rate) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> buffer = v8::Object::New(iso);
  Set(ctx, buffer, "numberOfChannels", v8::Integer::New(iso, channels));
  Set(ctx, buffer, "length", v8::Integer::New(iso, length));
  Set(ctx, buffer, "sampleRate", v8::Number::New(iso, sample_rate));
  Set(ctx, buffer, "duration",
      v8::Number::New(iso, sample_rate > 0 ? length / sample_rate : 0.0));
  v8::Local<v8::Array> channel_array = v8::Array::New(iso, channels);
  for (int i = 0; i < channels; ++i) {
    v8::Local<v8::ArrayBuffer> data =
        v8::ArrayBuffer::New(iso, sizeof(float) * static_cast<size_t>(length));
    channel_array
        ->Set(ctx, static_cast<uint32_t>(i),
              v8::Float32Array::New(data, 0, static_cast<size_t>(length)))
        .Check();
  }
  Set(ctx, buffer, "__lengjing_engineChannels", channel_array);
  Set(ctx, buffer, "getChannelData",
      Native(ctx, "getChannelData",
             [](const v8::FunctionCallbackInfo<v8::Value>& info) {
               v8::Isolate* iso = info.GetIsolate();
               v8::Local<v8::Context> ctx = iso->GetCurrentContext();
               if (info.Length() < 1) return;
               const int index =
                   static_cast<int>(info[0]->Int32Value(ctx).FromMaybe(0));
               v8::Local<v8::Value> channels;
               if (info.This()
                       ->Get(ctx, S(iso, "__lengjing_engineChannels"))
                       .ToLocal(&channels) &&
                   channels->IsArray()) {
                 v8::Local<v8::Value> channel;
                 if (channels.As<v8::Array>()->Get(ctx, index).ToLocal(&channel)) {
                   info.GetReturnValue().Set(channel);
                 }
               }
             },
             1));
  for (const char* name : {"copyFromChannel", "copyToChannel"}) {
    AttachMethod(ctx, buffer, name,
                 [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 2);
  }
  buffer->Set(ctx, v8::Symbol::GetToStringTag(iso), V8Str(iso, "AudioBuffer"))
      .Check();
  return buffer;
}

void FillTypedArray(v8::Local<v8::Context> ctx, v8::Local<v8::Value> value,
                    float number, uint8_t byte) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  if (value->IsFloat32Array()) {
    v8::Local<v8::Float32Array> array = value.As<v8::Float32Array>();
    for (uint32_t i = 0; i < array->Length(); ++i) {
      array->Set(ctx, i, v8::Number::New(iso, number)).Check();
    }
    return;
  }
  if (value->IsUint8Array()) {
    v8::Local<v8::Uint8Array> array = value.As<v8::Uint8Array>();
    for (uint32_t i = 0; i < array->Length(); ++i) {
      array->Set(ctx, i, v8::Integer::New(iso, byte)).Check();
    }
    return;
  }
  if (value->IsUint8ClampedArray()) {
    v8::Local<v8::Uint8ClampedArray> array =
        value.As<v8::Uint8ClampedArray>();
    for (uint32_t i = 0; i < array->Length(); ++i) {
      array->Set(ctx, i, v8::Integer::New(iso, byte)).Check();
    }
  }
}

v8::Local<v8::Object> MakeAnalyser(v8::Local<v8::Context> ctx,
                                   v8::Local<v8::Object> context) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> node = MakeAudioNode(ctx, context, "AnalyserNode");
  Set(ctx, node, "fftSize", v8::Integer::New(iso, 2048));
  Set(ctx, node, "frequencyBinCount", v8::Integer::New(iso, 1024));
  Set(ctx, node, "minDecibels", v8::Number::New(iso, -100.0));
  Set(ctx, node, "maxDecibels", v8::Number::New(iso, -30.0));
  Set(ctx, node, "smoothingTimeConstant", v8::Number::New(iso, 0.8));
  AttachMethod(ctx, node, "getFloatFrequencyData",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 if (info.Length() >= 1) {
                   FillTypedArray(info.GetIsolate()->GetCurrentContext(),
                                  info[0], -100.0f, 0);
                 }
               },
               1);
  AttachMethod(ctx, node, "getByteFrequencyData",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 if (info.Length() >= 1) {
                   FillTypedArray(info.GetIsolate()->GetCurrentContext(),
                                  info[0], 0.0f, 0);
                 }
               },
               1);
  AttachMethod(ctx, node, "getFloatTimeDomainData",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 if (info.Length() >= 1) {
                   FillTypedArray(info.GetIsolate()->GetCurrentContext(),
                                  info[0], 0.0f, 0);
                 }
               },
               1);
  AttachMethod(ctx, node, "getByteTimeDomainData",
               [](const v8::FunctionCallbackInfo<v8::Value>& info) {
                 if (info.Length() >= 1) {
                   FillTypedArray(info.GetIsolate()->GetCurrentContext(),
                                  info[0], 0.0f, 128);
                 }
               },
               1);
  return node;
}

v8::Local<v8::Object> MakeOscillator(v8::Local<v8::Context> ctx,
                                     v8::Local<v8::Object> context) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> node = MakeAudioNode(ctx, context, "OscillatorNode");
  Set(ctx, node, "type", V8Str(iso, "sine"));
  Set(ctx, node, "frequency", MakeAudioParam(ctx, 440.0));
  Set(ctx, node, "detune", MakeAudioParam(ctx, 0.0));
  Set(ctx, node, "onended", v8::Null(iso));
  AttachMethod(ctx, node, "start",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  AttachMethod(ctx, node, "stop",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  return node;
}

v8::Local<v8::Object> MakeGain(v8::Local<v8::Context> ctx,
                               v8::Local<v8::Object> context) {
  v8::Local<v8::Object> node = MakeAudioNode(ctx, context, "GainNode");
  Set(ctx, node, "gain", MakeAudioParam(ctx, 1.0));
  return node;
}

v8::Local<v8::Object> MakeCompressor(v8::Local<v8::Context> ctx,
                                     v8::Local<v8::Object> context) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> node =
      MakeAudioNode(ctx, context, "DynamicsCompressorNode");
  Set(ctx, node, "threshold", MakeAudioParam(ctx, -24.0));
  Set(ctx, node, "knee", MakeAudioParam(ctx, 30.0));
  Set(ctx, node, "ratio", MakeAudioParam(ctx, 12.0));
  Set(ctx, node, "attack", MakeAudioParam(ctx, 0.003));
  Set(ctx, node, "release", MakeAudioParam(ctx, 0.25));
  Set(ctx, node, "reduction", v8::Number::New(iso, 0.0));
  return node;
}

v8::Local<v8::Object> MakeBiquad(v8::Local<v8::Context> ctx,
                                 v8::Local<v8::Object> context) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> node = MakeAudioNode(ctx, context, "BiquadFilterNode");
  Set(ctx, node, "type", V8Str(iso, "lowpass"));
  Set(ctx, node, "frequency", MakeAudioParam(ctx, 350.0));
  Set(ctx, node, "Q", MakeAudioParam(ctx, 1.0));
  Set(ctx, node, "gain", MakeAudioParam(ctx, 0.0));
  Set(ctx, node, "detune", MakeAudioParam(ctx, 0.0));
  return node;
}

v8::Local<v8::Object> MakeBufferSource(v8::Local<v8::Context> ctx,
                                       v8::Local<v8::Object> context) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> node =
      MakeAudioNode(ctx, context, "AudioBufferSourceNode");
  Set(ctx, node, "buffer", v8::Null(iso));
  Set(ctx, node, "playbackRate", MakeAudioParam(ctx, 1.0));
  Set(ctx, node, "detune", MakeAudioParam(ctx, 0.0));
  Set(ctx, node, "loop", v8::Boolean::New(iso, false));
  Set(ctx, node, "onended", v8::Null(iso));
  AttachMethod(ctx, node, "start",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  AttachMethod(ctx, node, "stop",
               [](const v8::FunctionCallbackInfo<v8::Value>&) {}, 0);
  return node;
}

void AudioCreateOscillator(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  info.GetReturnValue().Set(
      MakeOscillator(iso->GetCurrentContext(), info.This()));
}
void AudioCreateGain(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  info.GetReturnValue().Set(MakeGain(iso->GetCurrentContext(), info.This()));
}
void AudioCreateCompressor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  info.GetReturnValue().Set(
      MakeCompressor(iso->GetCurrentContext(), info.This()));
}
void AudioCreateAnalyser(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  info.GetReturnValue().Set(
      MakeAnalyser(iso->GetCurrentContext(), info.This()));
}
void AudioCreateBiquad(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  info.GetReturnValue().Set(MakeBiquad(iso->GetCurrentContext(), info.This()));
}
void AudioCreateBufferSource(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  info.GetReturnValue().Set(
      MakeBufferSource(iso->GetCurrentContext(), info.This()));
}

void AudioCreateBuffer(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  int channels = 1;
  int length = 0;
  double sample_rate = 44100;
  if (info.Length() >= 3) {
    channels = static_cast<int>(info[0]->Int32Value(ctx).FromMaybe(1));
    length = static_cast<int>(info[1]->Int32Value(ctx).FromMaybe(0));
    sample_rate = info[2]->NumberValue(ctx).FromMaybe(44100);
  }
  info.GetReturnValue().Set(MakeAudioBuffer(ctx, channels, length, sample_rate));
}

void AudioDecode(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> buffer = MakeAudioBuffer(ctx, 1, 44100, 44100);
  info.GetReturnValue().Set(Resolved(ctx, buffer));
}

void AudioResume(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  info.GetReturnValue().Set(
      Resolved(ctx, v8::Undefined(iso)));
}

void OfflineStartRendering(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  int length = static_cast<int>(
      Get(ctx, info.This(), "length")->Int32Value(ctx).FromMaybe(44100));
  double sample_rate =
      Get(ctx, info.This(), "sampleRate")->NumberValue(ctx).FromMaybe(44100);
  v8::Local<v8::Object> buffer =
      MakeAudioBuffer(ctx, 1, length, sample_rate);
  info.GetReturnValue().Set(Resolved(ctx, buffer));
}

void AudioContextCtor(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Object> context = v8::Object::New(iso);
  Set(ctx, context, "sampleRate", v8::Number::New(iso, 44100.0));
  Set(ctx, context, "currentTime", v8::Number::New(iso, 0.0));
  Set(ctx, context, "state", V8Str(iso, "running"));
  Set(ctx, context, "baseLatency", v8::Number::New(iso, 0.01));
  Set(ctx, context, "outputLatency", v8::Number::New(iso, 0.02));
  Set(ctx, context, "onstatechange", v8::Null(iso));
  Set(ctx, context, "destination",
      MakeAudioNode(ctx, context, "AudioDestinationNode"));
  AttachMethod(ctx, context, "createOscillator", AudioCreateOscillator, 0);
  AttachMethod(ctx, context, "createGain", AudioCreateGain, 0);
  AttachMethod(ctx, context, "createDynamicsCompressor", AudioCreateCompressor,
               0);
  AttachMethod(ctx, context, "createAnalyser", AudioCreateAnalyser, 0);
  AttachMethod(ctx, context, "createBiquadFilter", AudioCreateBiquad, 0);
  AttachMethod(ctx, context, "createBufferSource", AudioCreateBufferSource, 0);
  AttachMethod(ctx, context, "createBuffer", AudioCreateBuffer, 3);
  AttachMethod(ctx, context, "decodeAudioData", AudioDecode, 1);
  AttachMethod(ctx, context, "resume", AudioResume, 0);
  AttachMethod(ctx, context, "suspend", AudioResume, 0);
  AttachMethod(ctx, context, "close", AudioResume, 0);
  context->Set(ctx, v8::Symbol::GetToStringTag(iso),
               V8Str(iso, "AudioContext"))
      .Check();
  info.GetReturnValue().Set(context);
}

void OfflineAudioContextCtor(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  int channels = 1;
  int length = 44100;
  double sample_rate = 44100;
  if (info.Length() >= 3 && info[0]->IsNumber()) {
    channels = static_cast<int>(info[0]->Int32Value(ctx).FromMaybe(1));
    length = static_cast<int>(info[1]->Int32Value(ctx).FromMaybe(44100));
    sample_rate = info[2]->NumberValue(ctx).FromMaybe(44100);
  } else if (info.Length() >= 1 && info[0]->IsObject()) {
    v8::Local<v8::Object> init = info[0].As<v8::Object>();
    channels = static_cast<int>(
        Get(ctx, init, "numberOfChannels")->Int32Value(ctx).FromMaybe(1));
    length = static_cast<int>(
        Get(ctx, init, "length")->Int32Value(ctx).FromMaybe(44100));
    sample_rate =
        Get(ctx, init, "sampleRate")->NumberValue(ctx).FromMaybe(44100);
  }
  v8::Local<v8::Object> context = v8::Object::New(iso);
  Set(ctx, context, "sampleRate", v8::Number::New(iso, sample_rate));
  Set(ctx, context, "currentTime", v8::Number::New(iso, 0.0));
  Set(ctx, context, "state", V8Str(iso, "suspended"));
  Set(ctx, context, "numberOfChannels", v8::Integer::New(iso, channels));
  Set(ctx, context, "length", v8::Integer::New(iso, length));
  Set(ctx, context, "oncomplete", v8::Null(iso));
  Set(ctx, context, "destination",
      MakeAudioNode(ctx, context, "AudioDestinationNode"));
  AttachMethod(ctx, context, "createOscillator", AudioCreateOscillator, 0);
  AttachMethod(ctx, context, "createGain", AudioCreateGain, 0);
  AttachMethod(ctx, context, "createDynamicsCompressor", AudioCreateCompressor,
               0);
  AttachMethod(ctx, context, "createAnalyser", AudioCreateAnalyser, 0);
  AttachMethod(ctx, context, "createBiquadFilter", AudioCreateBiquad, 0);
  AttachMethod(ctx, context, "createBufferSource", AudioCreateBufferSource, 0);
  AttachMethod(ctx, context, "createBuffer", AudioCreateBuffer, 3);
  AttachMethod(ctx, context, "startRendering", OfflineStartRendering, 0);
  AttachMethod(ctx, context, "resume", AudioResume, 0);
  AttachMethod(ctx, context, "suspend", AudioResume, 0);
  AttachMethod(ctx, context, "close", AudioResume, 0);
  context->Set(ctx, v8::Symbol::GetToStringTag(iso),
               V8Str(iso, "OfflineAudioContext"))
      .Check();
  info.GetReturnValue().Set(context);
}

void InstallAudioGlobals(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                         v8::Local<v8::Object> global) {
  auto install = [&](const char* name, v8::FunctionCallback callback) {
    v8::Local<v8::FunctionTemplate> tpl =
        v8::FunctionTemplate::New(iso, callback);
    tpl->SetClassName(S(iso, name));
    Set(ctx, global, name, tpl->GetFunction(ctx).ToLocalChecked());
  };
  install("AudioContext", AudioContextCtor);
  install("webkitAudioContext", AudioContextCtor);
  install("OfflineAudioContext", OfflineAudioContextCtor);
  install("webkitOfflineAudioContext", OfflineAudioContextCtor);
}

}  // namespace
