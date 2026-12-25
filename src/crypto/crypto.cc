#include "src/crypto/crypto.h"

#include <openssl/evp.h>
#include <openssl/hkdf.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <v8.h>

#include "src/dom/dom.h"
#include "src/env/environment.h"

namespace {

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

std::string Upper(std::string value) {
  for (char& c : value) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return value;
}

std::string AlgorithmName(v8::Local<v8::Context> ctx,
                          v8::Local<v8::Value> alg) {
  if (alg.IsEmpty()) return "";
  if (alg->IsString()) return Utf8(v8::Isolate::GetCurrent(), alg);
  if (alg->IsObject()) {
    return Utf8(v8::Isolate::GetCurrent(),
                Get(ctx, alg.As<v8::Object>(), "name"));
  }
  return "";
}

std::string HashName(v8::Local<v8::Context> ctx, v8::Local<v8::Value> alg) {
  if (alg->IsObject()) {
    v8::Local<v8::Value> hash;
    if (alg.As<v8::Object>()->Get(ctx, S(v8::Isolate::GetCurrent(), "hash"))
            .ToLocal(&hash)) {
      if (hash->IsString()) return Upper(Utf8(v8::Isolate::GetCurrent(), hash));
      if (hash->IsObject()) {
        return Upper(
            Utf8(v8::Isolate::GetCurrent(),
                 Get(ctx, hash.As<v8::Object>(), "name")));
      }
    }
  }
  return "SHA-256";
}

const EVP_MD* DigestFor(const std::string& name) {
  const std::string n = Upper(name);
  if (n == "SHA-1" || n == "SHA1") return EVP_sha1();
  if (n == "SHA-384" || n == "SHA384") return EVP_sha384();
  if (n == "SHA-512" || n == "SHA512") return EVP_sha512();
  return EVP_sha256();
}

bool ToBytes(v8::Local<v8::Context> ctx, v8::Local<v8::Value> value,
             std::vector<uint8_t>* out) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  if (value->IsArrayBuffer()) {
    v8::Local<v8::ArrayBuffer> buffer = value.As<v8::ArrayBuffer>();
    std::shared_ptr<v8::BackingStore> store = buffer->GetBackingStore();
    std::span<const uint8_t> bytes(
        static_cast<const uint8_t*>(store->Data()), store->ByteLength());
    out->assign(bytes.begin(), bytes.end());
    return true;
  }
  if (value->IsArrayBufferView()) {
    v8::Local<v8::ArrayBufferView> view = value.As<v8::ArrayBufferView>();
    std::shared_ptr<v8::BackingStore> store =
        view->Buffer()->GetBackingStore();
    std::span<const uint8_t> bytes(
        static_cast<const uint8_t*>(store->Data()), store->ByteLength());
    const size_t offset = view->ByteOffset();
    const size_t length = view->ByteLength();
    if (offset + length > bytes.size()) return false;
    std::span<const uint8_t> sub = bytes.subspan(offset, length);
    out->assign(sub.begin(), sub.end());
    return true;
  }
  if (value->IsString()) {
    const std::string text = Utf8(iso, value);
    out->assign(text.begin(), text.end());
    return true;
  }
  if (value->IsObject()) {
    v8::Local<v8::Value> key;
    if (value.As<v8::Object>()
            ->Get(ctx, S(iso, "__lengjing_engineKey"))
            .ToLocal(&key)) {
      return ToBytes(ctx, key, out);
    }
  }
  return false;
}

v8::Local<v8::ArrayBuffer> ToArrayBuffer(v8::Isolate* iso,
                                         const std::vector<uint8_t>& data) {
  v8::Local<v8::ArrayBuffer> buffer =
      v8::ArrayBuffer::New(iso, data.size());
  std::shared_ptr<v8::BackingStore> store = buffer->GetBackingStore();
  std::span<uint8_t> bytes(static_cast<uint8_t*>(store->Data()),
                           store->ByteLength());
  std::copy(data.begin(), data.end(), bytes.begin());
  return buffer;
}

v8::Local<v8::Promise> Resolved(v8::Local<v8::Context> ctx,
                                v8::Local<v8::Value> value) {
  v8::Local<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(ctx).ToLocalChecked();
  resolver->Resolve(ctx, value).Check();
  return resolver->GetPromise();
}

v8::Local<v8::Promise> Rejected(v8::Local<v8::Context> ctx,
                                const std::string& message) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(ctx).ToLocalChecked();
  resolver->Reject(ctx, v8::Exception::TypeError(V8Str(iso, message))).Check();
  return resolver->GetPromise();
}

v8::Local<v8::Object> MakeKey(v8::Local<v8::Context> ctx,
                              const std::vector<uint8_t>& bytes,
                              const std::string& type,
                              const std::string& algorithm,
                              const std::string& hash, bool extractable,
                              v8::Local<v8::Value> usages) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Object> key = v8::Object::New(iso);
  Set(ctx, key, "type", V8Str(iso, type));
  Set(ctx, key, "extractable", v8::Boolean::New(iso, extractable));
  v8::Local<v8::Object> alg = v8::Object::New(iso);
  Set(ctx, alg, "name", V8Str(iso, algorithm));
  if (!hash.empty()) {
    v8::Local<v8::Object> hash_obj = v8::Object::New(iso);
    Set(ctx, hash_obj, "name", V8Str(iso, hash));
    Set(ctx, alg, "hash", hash_obj);
  }
  Set(ctx, key, "algorithm", alg);
  Set(ctx, key, "usages", usages->IsArray() ? usages
                                            : v8::Array::New(iso, 0));
  v8::Local<v8::ArrayBuffer> buffer = ToArrayBuffer(iso, bytes);
  Set(ctx, key, "__lengjing_engineKey",
      v8::Uint8Array::New(buffer, 0, bytes.size()));
  return key;
}

bool AesGcmEncrypt(const std::vector<uint8_t>& key,
                   const std::vector<uint8_t>& iv,
                   const std::vector<uint8_t>& aad, int tag_len,
                   const std::vector<uint8_t>& plain,
                   std::vector<uint8_t>* out) {
  const EVP_CIPHER* cipher =
      key.size() == 16 ? EVP_aes_128_gcm() : EVP_aes_256_gcm();
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  if (!c) return false;
  int len = 0;
  bool ok = EVP_EncryptInit_ex(c, cipher, nullptr, nullptr, nullptr) == 1;
  ok = ok && EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_IVLEN,
                                 static_cast<int>(iv.size()), nullptr) == 1;
  ok = ok && EVP_EncryptInit_ex(c, nullptr, nullptr, key.data(), iv.data()) == 1;
  if (ok && !aad.empty()) {
    ok = EVP_EncryptUpdate(c, nullptr, &len, aad.data(),
                           static_cast<int>(aad.size())) == 1;
  }
  out->resize(plain.size() + static_cast<size_t>(tag_len));
  int out_len = 0;
  if (ok) {
    ok = EVP_EncryptUpdate(c, out->data(), &out_len, plain.data(),
                           static_cast<int>(plain.size())) == 1;
  }
  std::span<uint8_t> span(*out);
  int final_len = 0;
  if (ok) {
    ok = EVP_EncryptFinal_ex(c, span.subspan(static_cast<size_t>(out_len)).data(),
                             &final_len) == 1;
  }
  out_len += final_len;
  if (ok) {
    ok = EVP_CIPHER_CTX_ctrl(
             c, EVP_CTRL_GCM_GET_TAG, tag_len,
             span.subspan(static_cast<size_t>(out_len)).data()) == 1;
  }
  out->resize(static_cast<size_t>(out_len) + static_cast<size_t>(tag_len));
  EVP_CIPHER_CTX_free(c);
  return ok;
}

bool AesGcmDecrypt(const std::vector<uint8_t>& key,
                   const std::vector<uint8_t>& iv,
                   const std::vector<uint8_t>& aad, int tag_len,
                   const std::vector<uint8_t>& cipher_text,
                   std::vector<uint8_t>* out) {
  if (cipher_text.size() < static_cast<size_t>(tag_len)) return false;
  const size_t body_len = cipher_text.size() - static_cast<size_t>(tag_len);
  std::span<const uint8_t> span(cipher_text);
  std::span<const uint8_t> body = span.subspan(0, body_len);
  std::span<const uint8_t> tag = span.subspan(body_len);

  const EVP_CIPHER* cipher =
      key.size() == 16 ? EVP_aes_128_gcm() : EVP_aes_256_gcm();
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  if (!c) return false;
  int len = 0;
  bool ok = EVP_DecryptInit_ex(c, cipher, nullptr, nullptr, nullptr) == 1;
  ok = ok && EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_IVLEN,
                                 static_cast<int>(iv.size()), nullptr) == 1;
  ok = ok && EVP_DecryptInit_ex(c, nullptr, nullptr, key.data(), iv.data()) == 1;
  if (ok && !aad.empty()) {
    ok = EVP_DecryptUpdate(c, nullptr, &len, aad.data(),
                           static_cast<int>(aad.size())) == 1;
  }
  out->resize(body_len);
  int out_len = 0;
  if (ok) {
    ok = EVP_DecryptUpdate(c, out->data(), &out_len, body.data(),
                           static_cast<int>(body.size())) == 1;
  }
  if (ok) {
    ok = EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, tag_len,
                             const_cast<uint8_t*>(tag.data())) == 1;
  }
  std::span<uint8_t> output(*out);
  int final_len = 0;
  if (ok) {
    ok = EVP_DecryptFinal_ex(
             c, output.subspan(static_cast<size_t>(out_len)).data(),
             &final_len) == 1;
  }
  out->resize(static_cast<size_t>(out_len) + static_cast<size_t>(final_len));
  EVP_CIPHER_CTX_free(c);
  return ok;
}

bool AesCipher(bool encrypt, const std::vector<uint8_t>& key,
               const std::vector<uint8_t>& iv, bool ctr,
               const std::vector<uint8_t>& input, std::vector<uint8_t>* out) {
  const EVP_CIPHER* cipher = nullptr;
  if (ctr) {
    cipher = key.size() == 16 ? EVP_aes_128_ctr() : EVP_aes_256_ctr();
  } else {
    cipher = key.size() == 16 ? EVP_aes_128_cbc() : EVP_aes_256_cbc();
  }
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  if (!c) return false;
  bool ok;
  if (encrypt) {
    ok = EVP_EncryptInit_ex(c, cipher, nullptr, key.data(), iv.data()) == 1;
  } else {
    ok = EVP_DecryptInit_ex(c, cipher, nullptr, key.data(), iv.data()) == 1;
  }
  out->resize(input.size() + 32);
  int out_len = 0;
  if (ok) {
    if (encrypt) {
      ok = EVP_EncryptUpdate(c, out->data(), &out_len, input.data(),
                             static_cast<int>(input.size())) == 1;
    } else {
      ok = EVP_DecryptUpdate(c, out->data(), &out_len, input.data(),
                             static_cast<int>(input.size())) == 1;
    }
  }
  std::span<uint8_t> span(*out);
  int final_len = 0;
  if (ok) {
    if (encrypt) {
      ok = EVP_EncryptFinal_ex(
               c, span.subspan(static_cast<size_t>(out_len)).data(),
               &final_len) == 1;
    } else {
      ok = EVP_DecryptFinal_ex(
               c, span.subspan(static_cast<size_t>(out_len)).data(),
               &final_len) == 1;
    }
  }
  out->resize(static_cast<size_t>(out_len) + static_cast<size_t>(final_len));
  EVP_CIPHER_CTX_free(c);
  return ok;
}

void Digest(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 2) {
    info.GetReturnValue().Set(Rejected(ctx, "digest requires algorithm and data"));
    return;
  }
  std::vector<uint8_t> data;
  if (!ToBytes(ctx, info[1], &data)) {
    info.GetReturnValue().Set(Rejected(ctx, "digest data must be BufferSource"));
    return;
  }
  const EVP_MD* md = DigestFor(AlgorithmName(ctx, info[0]));
  std::vector<uint8_t> digest(EVP_MAX_MD_SIZE);
  unsigned int length = 0;
  if (EVP_Digest(data.data(), data.size(), digest.data(), &length, md,
                 nullptr) != 1) {
    info.GetReturnValue().Set(Rejected(ctx, "digest failed"));
    return;
  }
  digest.resize(length);
  info.GetReturnValue().Set(Resolved(ctx, ToArrayBuffer(iso, digest)));
}

void ImportKey(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 3) {
    info.GetReturnValue().Set(Rejected(ctx, "importKey arguments"));
    return;
  }
  std::vector<uint8_t> bytes;
  if (!ToBytes(ctx, info[1], &bytes)) {
    info.GetReturnValue().Set(Rejected(ctx, "unsupported key data"));
    return;
  }
  const std::string name = AlgorithmName(ctx, info[2]);
  const std::string hash = HashName(ctx, info[2]);
  const bool extractable =
      info.Length() >= 4 && info[3]->BooleanValue(iso);
  v8::Local<v8::Value> usages =
      info.Length() >= 5 ? info[4] : v8::Array::New(iso, 0);
  info.GetReturnValue().Set(
      Resolved(ctx, MakeKey(ctx, bytes, "secret", name, hash, extractable,
                            usages)));
}

void ExportKey(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 2 || !info[1]->IsObject()) {
    info.GetReturnValue().Set(Rejected(ctx, "exportKey requires a CryptoKey"));
    return;
  }
  std::vector<uint8_t> bytes;
  if (!ToBytes(ctx, info[1], &bytes)) {
    info.GetReturnValue().Set(Rejected(ctx, "key is not extractable"));
    return;
  }
  info.GetReturnValue().Set(Resolved(ctx, ToArrayBuffer(iso, bytes)));
}

void GenerateKey(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 1) {
    info.GetReturnValue().Set(Rejected(ctx, "generateKey arguments"));
    return;
  }
  const std::string name = AlgorithmName(ctx, info[0]);
  int length = 256;
  if (info[0]->IsObject()) {
    v8::Local<v8::Value> value =
        Get(ctx, info[0].As<v8::Object>(), "length");
    if (value->IsNumber()) {
      length = static_cast<int>(value.As<v8::Number>()->Value());
    }
  }
  if (length < 8) length = 256;
  std::vector<uint8_t> bytes(static_cast<size_t>(length / 8));
  if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
    info.GetReturnValue().Set(Rejected(ctx, "random generation failed"));
    return;
  }
  const bool extractable =
      info.Length() >= 2 && info[1]->BooleanValue(iso);
  v8::Local<v8::Value> usages =
      info.Length() >= 3 ? info[2] : v8::Array::New(iso, 0);
  info.GetReturnValue().Set(
      Resolved(ctx, MakeKey(ctx, bytes, "secret", name, HashName(ctx, info[0]),
                            extractable, usages)));
}

void Sign(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 3) {
    info.GetReturnValue().Set(Rejected(ctx, "sign arguments"));
    return;
  }
  const std::string name = AlgorithmName(ctx, info[0]);
  if (Upper(name) != "HMAC") {
    info.GetReturnValue().Set(Rejected(ctx, "only HMAC sign is implemented"));
    return;
  }
  std::vector<uint8_t> key;
  std::vector<uint8_t> data;
  if (!ToBytes(ctx, info[1], &key) || !ToBytes(ctx, info[2], &data)) {
    info.GetReturnValue().Set(Rejected(ctx, "invalid key/data"));
    return;
  }
  const EVP_MD* md = DigestFor(HashName(ctx, info[0]));
  std::vector<uint8_t> out(EVP_MAX_MD_SIZE);
  unsigned int out_len = 0;
  if (!HMAC(md, key.data(), static_cast<int>(key.size()), data.data(),
            data.size(), out.data(), &out_len)) {
    info.GetReturnValue().Set(Rejected(ctx, "HMAC failed"));
    return;
  }
  out.resize(out_len);
  info.GetReturnValue().Set(Resolved(ctx, ToArrayBuffer(iso, out)));
}

void Verify(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 4) {
    info.GetReturnValue().Set(Rejected(ctx, "verify arguments"));
    return;
  }
  const std::string name = AlgorithmName(ctx, info[0]);
  if (Upper(name) != "HMAC") {
    info.GetReturnValue().Set(Rejected(ctx, "only HMAC verify is implemented"));
    return;
  }
  std::vector<uint8_t> key;
  std::vector<uint8_t> data;
  std::vector<uint8_t> signature;
  if (!ToBytes(ctx, info[1], &key) || !ToBytes(ctx, info[2], &data) ||
      !ToBytes(ctx, info[3], &signature)) {
    info.GetReturnValue().Set(Rejected(ctx, "invalid verify input"));
    return;
  }
  const EVP_MD* md = DigestFor(HashName(ctx, info[0]));
  std::vector<uint8_t> out(EVP_MAX_MD_SIZE);
  unsigned int out_len = 0;
  HMAC(md, key.data(), static_cast<int>(key.size()), data.data(), data.size(),
       out.data(), &out_len);
  out.resize(out_len);
  info.GetReturnValue().Set(
      Resolved(ctx, v8::Boolean::New(iso, out == signature)));
}

void Encrypt(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 3 || !info[0]->IsObject()) {
    info.GetReturnValue().Set(Rejected(ctx, "encrypt arguments"));
    return;
  }
  v8::Local<v8::Object> alg = info[0].As<v8::Object>();
  const std::string name = Upper(AlgorithmName(ctx, alg));
  std::vector<uint8_t> key;
  std::vector<uint8_t> data;
  std::vector<uint8_t> iv;
  std::vector<uint8_t> aad;
  if (!ToBytes(ctx, info[1], &key) || !ToBytes(ctx, info[2], &data)) {
    info.GetReturnValue().Set(Rejected(ctx, "invalid key/data"));
    return;
  }
  ToBytes(ctx, Get(ctx, alg, "iv"), &iv);
  ToBytes(ctx, Get(ctx, alg, "additionalData"), &aad);
  int tag_len = 16;
  v8::Local<v8::Value> tag = Get(ctx, alg, "tagLength");
  if (tag->IsNumber()) {
    tag_len = static_cast<int>(tag.As<v8::Number>()->Value()) / 8;
  }
  std::vector<uint8_t> out;
  bool ok = false;
  if (name == "AES-GCM") {
    ok = AesGcmEncrypt(key, iv, aad, tag_len, data, &out);
  } else if (name == "AES-CBC") {
    ok = AesCipher(true, key, iv, false, data, &out);
  } else if (name == "AES-CTR") {
    ok = AesCipher(true, key, iv, true, data, &out);
  }
  if (!ok) {
    info.GetReturnValue().Set(Rejected(ctx, "encrypt failed"));
    return;
  }
  info.GetReturnValue().Set(Resolved(ctx, ToArrayBuffer(iso, out)));
}

void Decrypt(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 3 || !info[0]->IsObject()) {
    info.GetReturnValue().Set(Rejected(ctx, "decrypt arguments"));
    return;
  }
  v8::Local<v8::Object> alg = info[0].As<v8::Object>();
  const std::string name = Upper(AlgorithmName(ctx, alg));
  std::vector<uint8_t> key;
  std::vector<uint8_t> data;
  std::vector<uint8_t> iv;
  std::vector<uint8_t> aad;
  if (!ToBytes(ctx, info[1], &key) || !ToBytes(ctx, info[2], &data)) {
    info.GetReturnValue().Set(Rejected(ctx, "invalid key/data"));
    return;
  }
  ToBytes(ctx, Get(ctx, alg, "iv"), &iv);
  ToBytes(ctx, Get(ctx, alg, "additionalData"), &aad);
  int tag_len = 16;
  v8::Local<v8::Value> tag = Get(ctx, alg, "tagLength");
  if (tag->IsNumber()) {
    tag_len = static_cast<int>(tag.As<v8::Number>()->Value()) / 8;
  }
  std::vector<uint8_t> out;
  bool ok = false;
  if (name == "AES-GCM") {
    ok = AesGcmDecrypt(key, iv, aad, tag_len, data, &out);
  } else if (name == "AES-CBC") {
    ok = AesCipher(false, key, iv, false, data, &out);
  } else if (name == "AES-CTR") {
    ok = AesCipher(false, key, iv, true, data, &out);
  }
  if (!ok) {
    info.GetReturnValue().Set(Rejected(ctx, "decrypt failed"));
    return;
  }
  info.GetReturnValue().Set(Resolved(ctx, ToArrayBuffer(iso, out)));
}

void DeriveBits(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 3 || !info[0]->IsObject()) {
    info.GetReturnValue().Set(Rejected(ctx, "deriveBits arguments"));
    return;
  }
  v8::Local<v8::Object> alg = info[0].As<v8::Object>();
  const std::string name = Upper(AlgorithmName(ctx, alg));
  std::vector<uint8_t> key;
  std::vector<uint8_t> salt;
  std::vector<uint8_t> info_bytes;
  if (!ToBytes(ctx, info[1], &key)) {
    info.GetReturnValue().Set(Rejected(ctx, "invalid base key"));
    return;
  }
  if (info.Length() >= 3 && info[2]->IsNumber()) {
    const int bits = static_cast<int>(info[2].As<v8::Number>()->Value());
    if (bits <= 0 || bits % 8 != 0) {
      info.GetReturnValue().Set(Rejected(ctx, "invalid bit length"));
      return;
    }
    std::vector<uint8_t> out(static_cast<size_t>(bits / 8));
    bool ok = false;
    if (name == "PBKDF2") {
      ToBytes(ctx, Get(ctx, alg, "salt"), &salt);
      int iterations = 100000;
      v8::Local<v8::Value> it = Get(ctx, alg, "iterations");
      if (it->IsNumber()) iterations = static_cast<int>(it.As<v8::Number>()->Value());
      ok = PKCS5_PBKDF2_HMAC(
               reinterpret_cast<const char*>(key.data()),
               static_cast<int>(key.size()), salt.data(),
               static_cast<int>(salt.size()), iterations,
               DigestFor(HashName(ctx, alg)), static_cast<int>(out.size()),
               out.data()) == 1;
    } else if (name == "HKDF") {
      ToBytes(ctx, Get(ctx, alg, "salt"), &salt);
      ToBytes(ctx, Get(ctx, alg, "info"), &info_bytes);
      const EVP_MD* md = DigestFor(HashName(ctx, alg));
      unsigned char prk[EVP_MAX_MD_SIZE];
      size_t prk_len = 0;
      if (HKDF_extract(prk, &prk_len, md, key.data(), key.size(), salt.data(),
                       salt.size()) == 1) {
        ok = HKDF_expand(out.data(), out.size(), md, prk, prk_len,
                         info_bytes.data(), info_bytes.size()) == 1;
      }
    }
    if (!ok) {
      info.GetReturnValue().Set(Rejected(ctx, "deriveBits failed"));
      return;
    }
    info.GetReturnValue().Set(Resolved(ctx, ToArrayBuffer(iso, out)));
    return;
  }
  info.GetReturnValue().Set(Rejected(ctx, "invalid length"));
}

void DeriveKey(const v8::FunctionCallbackInfo<v8::Value>& info) {
  v8::Isolate* iso = info.GetIsolate();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  if (info.Length() < 4 || !info[0]->IsObject() || !info[3]->IsObject()) {
    info.GetReturnValue().Set(Rejected(ctx, "deriveKey arguments"));
    return;
  }
  std::vector<uint8_t> key;
  if (!ToBytes(ctx, info[1], &key)) {
    info.GetReturnValue().Set(Rejected(ctx, "invalid base key"));
    return;
  }
  v8::Local<v8::Object> alg = info[0].As<v8::Object>();
  const std::string name = Upper(AlgorithmName(ctx, alg));
  std::vector<uint8_t> salt;
  std::vector<uint8_t> info_bytes;
  std::vector<uint8_t> out(32);
  bool ok = false;
  if (name == "PBKDF2") {
    ToBytes(ctx, Get(ctx, alg, "salt"), &salt);
    int iterations = 100000;
    v8::Local<v8::Value> it = Get(ctx, alg, "iterations");
    if (it->IsNumber()) iterations = static_cast<int>(it.As<v8::Number>()->Value());
    ok = PKCS5_PBKDF2_HMAC(reinterpret_cast<const char*>(key.data()),
                           static_cast<int>(key.size()), salt.data(),
                           static_cast<int>(salt.size()), iterations,
                           DigestFor(HashName(ctx, alg)),
                           static_cast<int>(out.size()), out.data()) == 1;
  } else if (name == "HKDF") {
    ToBytes(ctx, Get(ctx, alg, "salt"), &salt);
    ToBytes(ctx, Get(ctx, alg, "info"), &info_bytes);
    const EVP_MD* md = DigestFor(HashName(ctx, alg));
    unsigned char prk[EVP_MAX_MD_SIZE];
    size_t prk_len = 0;
    if (HKDF_extract(prk, &prk_len, md, key.data(), key.size(), salt.data(),
                     salt.size()) == 1) {
      ok = HKDF_expand(out.data(), out.size(), md, prk, prk_len,
                       info_bytes.data(), info_bytes.size()) == 1;
    }
  }
  if (!ok) {
    info.GetReturnValue().Set(Rejected(ctx, "deriveKey failed"));
    return;
  }
  v8::Local<v8::Object> target = info[3].As<v8::Object>();
  const std::string target_name = AlgorithmName(ctx, target);
  info.GetReturnValue().Set(Resolved(
      ctx, MakeKey(ctx, out, "secret", target_name, HashName(ctx, target),
                   info[2]->BooleanValue(iso), v8::Array::New(iso, 0))));
}

void Method(v8::Local<v8::Object> target, const char* name,
            v8::FunctionCallback callback, int length = 0) {
  v8::Isolate* iso = v8::Isolate::GetCurrent();
  v8::Local<v8::Context> ctx = iso->GetCurrentContext();
  v8::Local<v8::Function> fn =
      v8::Function::New(ctx, callback, v8::Local<v8::Value>(), length)
          .ToLocalChecked();
  fn->SetName(V8Str(iso, name));
  target->Set(ctx, S(iso, name), fn).Check();
}

}  // namespace

void InstallCrypto(v8::Isolate* iso, v8::Local<v8::Context> ctx,
                   v8::Local<v8::Object> global, ContextEnv* env) {
  v8::Local<v8::Value> crypto_value;
  v8::Local<v8::Object> crypto;
  if (global->Get(ctx, S(iso, "crypto")).ToLocal(&crypto_value) &&
      crypto_value->IsObject()) {
    crypto = crypto_value.As<v8::Object>();
  } else {
    crypto = v8::Object::New(iso);
    Set(ctx, global, "crypto", crypto);
  }
  // WebCrypto SubtleCrypto is only exposed in secure contexts.
  if (env && !env->IsSecureContext()) return;
  v8::Local<v8::Object> subtle = v8::Object::New(iso);
  Method(subtle, "digest", Digest, 2);
  Method(subtle, "importKey", ImportKey, 5);
  Method(subtle, "exportKey", ExportKey, 2);
  Method(subtle, "generateKey", GenerateKey, 3);
  Method(subtle, "sign", Sign, 3);
  Method(subtle, "verify", Verify, 4);
  Method(subtle, "encrypt", Encrypt, 3);
  Method(subtle, "decrypt", Decrypt, 3);
  Method(subtle, "deriveBits", DeriveBits, 3);
  Method(subtle, "deriveKey", DeriveKey, 4);
  Set(ctx, crypto, "subtle", subtle);
}
