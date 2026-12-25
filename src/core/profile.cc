#include "src/core/profile.h"

#include <initializer_list>
#include <utility>

Profile::Profile() = default;
Profile::Profile(const Profile&) = default;
Profile::Profile(Profile&&) noexcept = default;
Profile& Profile::operator=(const Profile&) = default;
Profile& Profile::operator=(Profile&&) noexcept = default;
Profile::~Profile() = default;

namespace {

Json Obj(std::initializer_list<std::pair<const char*, Json>> items) {
  Json o = Json::Object();
  for (const auto& kv : items) o.obj[kv.first] = kv.second;
  return o;
}

Json Arr(std::initializer_list<Json> items) {
  Json a = Json::Array();
  for (const auto& item : items) a.arr.push_back(item);
  return a;
}

}  // namespace

Profile Profile::Defaults() {
  Profile p;
  Json& r = p.root;
  r = Json::Object();

  const char* kUa =
      "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
      "(KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36";
  const char* kAppVersion =
      "5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
      "(KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36";

  r.Set("navigator.userAgent", Json::Str(kUa));
  r.Set("navigator.appVersion", Json::Str(kAppVersion));
  r.Set("navigator.platform", Json::Str("Win32"));
  r.Set("navigator.vendor", Json::Str("Google Inc."));
  r.Set("navigator.vendorSub", Json::Str(""));
  r.Set("navigator.product", Json::Str("Gecko"));
  r.Set("navigator.productSub", Json::Str("20030107"));
  r.Set("navigator.appName", Json::Str("Netscape"));
  r.Set("navigator.appCodeName", Json::Str("Mozilla"));
  r.Set("navigator.language", Json::Str("zh-CN"));
  r.Set("navigator.languages", Arr({Json::Str("zh-CN"), Json::Str("en")}));
  r.Set("navigator.hardwareConcurrency", Json::Int(8));
  r.Set("navigator.deviceMemory", Json::Double(8.0));
  r.Set("navigator.maxTouchPoints", Json::Int(0));
  r.Set("navigator.webdriver", Json::Bool(false));
  r.Set("navigator.onLine", Json::Bool(true));
  r.Set("navigator.cookieEnabled", Json::Bool(true));
  r.Set("navigator.pdfViewerEnabled", Json::Bool(true));
  r.Set("navigator.doNotTrack", Json::Null());
  Json plugins = Arr({});
  for (const char* name :
       {"PDF Viewer", "Chrome PDF Viewer", "Chromium PDF Viewer",
        "Microsoft Edge PDF Viewer", "WebKit built-in PDF"}) {
    plugins.arr.push_back(Obj({{"name", Json::Str(name)},
                               {"filename", Json::Str("internal-pdf-viewer")},
                               {"description",
                                Json::Str("Portable Document Format")},
                               {"length", Json::Int(2)}}));
  }
  r.Set("navigator.plugins", plugins);
  Json mime_types = Arr({});
  for (const char* type : {"application/pdf", "text/pdf"}) {
    mime_types.arr.push_back(
        Obj({{"type", Json::Str(type)},
             {"suffixes", Json::Str("pdf")},
             {"description", Json::Str("Portable Document Format")},
             {"enabledPlugin", Obj({{"name", Json::Str("PDF Viewer")}})}}));
  }
  r.Set("navigator.mimeTypes", mime_types);

  r.Set("navigator.userAgentData.platform", Json::Str("Windows"));
  r.Set("navigator.userAgentData.platformVersion", Json::Str("10.0.0"));
  r.Set("navigator.userAgentData.architecture", Json::Str("x86"));
  r.Set("navigator.userAgentData.bitness", Json::Str("64"));
  r.Set("navigator.userAgentData.model", Json::Str(""));
  r.Set("navigator.userAgentData.mobile", Json::Bool(false));
  r.Set("navigator.userAgentData.wow64", Json::Bool(false));
  r.Set("navigator.userAgentData.brands",
        Arr({Obj({{"brand", Json::Str("Chromium")},
                  {"version", Json::Str("156")}}),
             Obj({{"brand", Json::Str("Google Chrome")},
                  {"version", Json::Str("156")}}),
             Obj({{"brand", Json::Str("Not?A_Brand")},
                  {"version", Json::Str("24")}})}));
  r.Set("navigator.userAgentData.fullVersionList",
        Arr({Obj({{"brand", Json::Str("Chromium")},
                  {"version", Json::Str("156.0.8078.47")}}),
             Obj({{"brand", Json::Str("Google Chrome")},
                  {"version", Json::Str("156.0.8078.47")}}),
             Obj({{"brand", Json::Str("Not?A_Brand")},
                  {"version", Json::Str("24.0.0.0")}})}));

  r.Set("navigator.connection.type", Json::Str("wifi"));
  r.Set("navigator.connection.effectiveType", Json::Str("4g"));
  r.Set("navigator.connection.downlinkMax", Json::Double(10.0));
  r.Set("navigator.connection.rtt", Json::Double(50.0));
  r.Set("navigator.connection.downlink", Json::Double(10.0));
  r.Set("navigator.connection.saveData", Json::Bool(false));

  r.Set("screen.width", Json::Int(1920));
  r.Set("screen.height", Json::Int(1080));
  r.Set("screen.availWidth", Json::Int(1920));
  r.Set("screen.availHeight", Json::Int(1040));
  r.Set("screen.availLeft", Json::Int(0));
  r.Set("screen.availTop", Json::Int(0));
  r.Set("screen.colorDepth", Json::Int(24));
  r.Set("screen.pixelDepth", Json::Int(24));
  r.Set("screen.isExtended", Json::Bool(false));
  r.Set("screen.orientation.type", Json::Str("landscape-primary"));
  r.Set("screen.orientation.angle", Json::Int(0));

  r.Set("window.innerWidth", Json::Int(1920));
  r.Set("window.innerHeight", Json::Int(969));
  r.Set("window.outerWidth", Json::Int(1920));
  r.Set("window.outerHeight", Json::Int(1040));
  r.Set("window.screenX", Json::Int(0));
  r.Set("window.screenY", Json::Int(0));
  r.Set("window.screenLeft", Json::Int(0));
  r.Set("window.screenTop", Json::Int(0));
  r.Set("window.scrollX", Json::Double(0.0));
  r.Set("window.scrollY", Json::Double(0.0));
  r.Set("window.devicePixelRatio", Json::Double(1.0));
  r.Set("window.name", Json::Str(""));
  r.Set("window.status", Json::Str(""));
  r.Set("window.closed", Json::Bool(false));
  r.Set("window.crossOriginIsolated", Json::Bool(false));
  r.Set("window.originAgentCluster", Json::Bool(false));

  r.Set("location.href", Json::Str("about:blank"));
  r.Set("location.origin", Json::Str("null"));
  r.Set("location.protocol", Json::Str("about:"));
  r.Set("location.host", Json::Str(""));
  r.Set("location.hostname", Json::Str(""));
  r.Set("location.port", Json::Str(""));
  r.Set("location.pathname", Json::Str("blank"));
  r.Set("location.search", Json::Str(""));
  r.Set("location.hash", Json::Str(""));

  r.Set("document.domain", Json::Str(""));
  r.Set("document.referrer", Json::Str(""));
  r.Set("document.readyState", Json::Str("complete"));
  r.Set("document.visibilityState", Json::Str("visible"));
  r.Set("document.lastModified", Json::Str("01/01/1970 00:00:00"));
  r.Set("document.dir", Json::Str(""));
  r.Set("document.designMode", Json::Str("off"));
  r.Set("document.wasDiscarded", Json::Bool(false));
  r.Set("document.prerendering", Json::Bool(false));

  r.Set("timezone", Json::Str("Asia/Shanghai"));
  r.Set("locale", Json::Str("zh-CN"));

  r.Set("chrome.loadTimes.navigationType", Json::Str("Other"));
  r.Set("chrome.loadTimes.npnNegotiatedProtocol", Json::Str("h2"));
  r.Set("chrome.loadTimes.connectionInfo", Json::Str("h2"));
  r.Set("chrome.loadTimes.wasFetchedViaSpdy", Json::Bool(true));
  r.Set("chrome.loadTimes.wasNpnNegotiated", Json::Bool(true));
  r.Set("chrome.loadTimes.wasAlternateProtocolAvailable", Json::Bool(false));
  r.Set("chrome.csi.startE", Json::Double(0.0));
  r.Set("chrome.csi.onloadT", Json::Double(0.0));
  r.Set("chrome.csi.pageT", Json::Double(0.0));

  r.Set("webgl.VENDOR", Json::Str("WebKit"));
  r.Set("webgl.RENDERER", Json::Str("WebKit WebGL"));
  r.Set("webgl.VERSION", Json::Str("WebGL 1.0 (OpenGL ES 2.0 Chromium)"));
  r.Set("webgl.SHADING_LANGUAGE_VERSION",
        Json::Str("WebGL GLSL ES 1.0 (OpenGL ES GLSL ES 1.0 Chromium)"));
  r.Set("webgl.UNMASKED_VENDOR_WEBGL", Json::Str("Google Inc. (NVIDIA)"));
  r.Set("webgl.UNMASKED_RENDERER_WEBGL",
        Json::Str("ANGLE (NVIDIA, NVIDIA GeForce GTX 1650 Direct3D11 vs_5_0 "
                  "ps_5_0, D3D11)"));
  r.Set("webgl.MAX_TEXTURE_SIZE", Json::Int(16384));
  r.Set("webgl.MAX_CUBE_MAP_TEXTURE_SIZE", Json::Int(16384));
  r.Set("webgl.MAX_TEXTURE_IMAGE_UNITS", Json::Int(16));
  r.Set("webgl.MAX_COMBINED_TEXTURE_IMAGE_UNITS", Json::Int(32));
  r.Set("webgl.MAX_VERTEX_TEXTURE_IMAGE_UNITS", Json::Int(16));
  r.Set("webgl.MAX_VERTEX_ATTRIBS", Json::Int(16));
  r.Set("webgl.MAX_VERTEX_UNIFORM_VECTORS", Json::Int(4095));
  r.Set("webgl.MAX_VARYING_VECTORS", Json::Int(30));
  r.Set("webgl.MAX_FRAGMENT_UNIFORM_VECTORS", Json::Int(1024));
  r.Set("webgl.MAX_RENDERBUFFER_SIZE", Json::Int(16384));
  r.Set("webgl.RED_BITS", Json::Int(8));
  r.Set("webgl.GREEN_BITS", Json::Int(8));
  r.Set("webgl.BLUE_BITS", Json::Int(8));
  r.Set("webgl.ALPHA_BITS", Json::Int(8));
  r.Set("webgl.DEPTH_BITS", Json::Int(24));
  r.Set("webgl.STENCIL_BITS", Json::Int(0));
  r.Set("webgl.SUBPIXEL_BITS", Json::Int(4));

  r.Set("webgl2.MAX_COMBINED_UNIFORM_BLOCKS", Json::Int(24));
  r.Set("webgl2.MAX_UNIFORM_BUFFER_BINDINGS", Json::Int(24));
  r.Set("webgl2.MAX_UNIFORM_BLOCK_SIZE", Json::Int(65536));
  r.Set("webgl2.MAX_VERTEX_UNIFORM_COMPONENTS", Json::Int(16380));
  r.Set("webgl2.MAX_FRAGMENT_UNIFORM_COMPONENTS", Json::Int(4096));
  r.Set("webgl2.MAX_DRAW_BUFFERS", Json::Int(8));
  r.Set("webgl2.MAX_COLOR_ATTACHMENTS", Json::Int(8));
  r.Set("webgl2.MAX_SAMPLES", Json::Int(8));
  r.Set("webgl2.MAX_3D_TEXTURE_SIZE", Json::Int(2048));
  r.Set("webgl2.MAX_ARRAY_TEXTURE_LAYERS", Json::Int(2048));

  r.Set("canvas.toDataURL.png", Json::Str(""));
  r.Set("canvas.toDataURL.jpeg", Json::Str(""));
  r.Set("canvas.toDataURL.webp", Json::Str(""));

  r.Set("storage.usage", Json::Double(0.0));
  r.Set("storage.quota", Json::Double(2400014910258.0));
  r.Set("storage.persisted", Json::Bool(false));

  r.Set("permissions.geolocation", Json::Str("prompt"));
  r.Set("permissions.notifications", Json::Str("prompt"));
  r.Set("permissions.camera", Json::Str("prompt"));
  r.Set("permissions.microphone", Json::Str("prompt"));
  r.Set("permissions.clipboard-read", Json::Str("prompt"));
  r.Set("permissions.clipboard-write", Json::Str("granted"));

  return p;
}

void Profile::Merge(const Json& overrides) { root.Merge(overrides); }

namespace {

// Extracts the Chrome major version from a UA string ("Chrome/114.0.0.0").
std::string ChromeVersionFromUa(const std::string& ua, std::string* full) {
  const size_t pos = ua.find("Chrome/");
  if (pos == std::string::npos) return "";
  const size_t start = pos + 7;
  size_t end = start;
  while (end < ua.size() &&
         (std::isdigit(static_cast<unsigned char>(ua[end])) || ua[end] == '.')) {
    ++end;
  }
  const std::string version = ua.substr(start, end - start);
  const size_t dot = version.find('.');
  if (full) *full = version;
  return dot == std::string::npos ? version : version.substr(0, dot);
}

}  // namespace

// Re-derive UA-dependent fields (appVersion, UA-CH versions) when the caller
// overrode navigator.userAgent but left the derived fields at their defaults.
// Chrome keeps appVersion == UA without the leading "Mozilla/", and the
// User-Agent Client Hints brands carry the same major version as the UA, so
// leaving the baseline values in place is an obvious automation tell.
void Profile::Derive() {
  const Profile defaults = Defaults();
  const std::string ua = String("navigator.userAgent");
  if (ua.empty()) return;
  const std::string default_ua = defaults.String("navigator.userAgent");
  if (ua == default_ua) return;

  if (String("navigator.appVersion") ==
      defaults.String("navigator.appVersion")) {
    std::string app = ua;
    const std::string prefix = "Mozilla/";
    if (app.rfind(prefix, 0) == 0) app = app.substr(prefix.size());
    root.Set("navigator.appVersion", Json::Str(app));
  }

  std::string full;
  const std::string major = ChromeVersionFromUa(ua, &full);
  if (major.empty() || major == "156") return;
  const Json* brands = root.Find("navigator.userAgentData.brands");
  if (!brands || brands->type != Json::Type::kArray) return;
  Json updated = *brands;
  for (Json& brand : updated.arr) {
    if (brand.type != Json::Type::kObject) continue;
    auto it = brand.obj.find("brand");
    if (it == brand.obj.end() || it->second.type != Json::Type::kString) {
      continue;
    }
    const std::string& name = it->second.s;
    if (name == "Chromium" || name == "Google Chrome" ||
        name == "Microsoft Edge") {
      brand.obj["version"] = Json::Str(major);
    }
  }
  root.Set("navigator.userAgentData.brands", updated);
  const Json* full_list =
      root.Find("navigator.userAgentData.fullVersionList");
  if (full_list && full_list->type == Json::Type::kArray) {
    Json updated_full = *full_list;
    for (Json& brand : updated_full.arr) {
      if (brand.type != Json::Type::kObject) continue;
      auto it = brand.obj.find("brand");
      if (it == brand.obj.end() || it->second.type != Json::Type::kString) {
        continue;
      }
      const std::string& name = it->second.s;
      if (name == "Chromium" || name == "Google Chrome" ||
          name == "Microsoft Edge") {
        brand.obj["version"] = Json::Str(full);
      }
    }
    root.Set("navigator.userAgentData.fullVersionList", updated_full);
  }
}

std::string Profile::String(const std::string& dotted,
                            const std::string& def) const {
  const Json* v = root.Find(dotted);
  return v ? v->AsString(def) : def;
}

double Profile::Number(const std::string& dotted, double def) const {
  const Json* v = root.Find(dotted);
  return v ? v->AsDouble(def) : def;
}

int64_t Profile::Integer(const std::string& dotted, int64_t def) const {
  const Json* v = root.Find(dotted);
  return v ? v->AsInt(def) : def;
}

bool Profile::Boolean(const std::string& dotted, bool def) const {
  const Json* v = root.Find(dotted);
  return v ? v->AsBool(def) : def;
}

std::vector<std::string> Profile::Validate() const {
  std::vector<std::string> out;
  auto warn = [&](const std::string& msg) { out.push_back(msg); };

  const std::string ua = String("navigator.userAgent");
  if (ua.empty()) warn("navigator.userAgent is empty");
  if (!ua.empty() && ua.find("Mozilla/5.0") == std::string::npos) {
    warn("navigator.userAgent does not look like a browser UA");
  }
  if (String("navigator.platform").empty()) {
    warn("navigator.platform is empty");
  }
  const Json* langs = Get("navigator.languages");
  if (!langs || !langs->IsArray() || langs->arr.empty()) {
    warn("navigator.languages should be a non-empty array");
  }
  if (Integer("screen.width") <= 0 || Integer("screen.height") <= 0) {
    warn("screen.width/height must be positive");
  }
  if (Integer("window.innerWidth") <= 0 || Integer("window.innerHeight") <= 0) {
    warn("window.innerWidth/height must be positive");
  }
  if (Integer("window.innerWidth") > Integer("screen.width")) {
    warn("window.innerWidth exceeds screen.width");
  }
  if (Integer("window.innerHeight") > Integer("screen.height")) {
    warn("window.innerHeight exceeds screen.height");
  }
  if (Number("window.devicePixelRatio", 1.0) <= 0) {
    warn("window.devicePixelRatio must be positive");
  }
  const int64_t cores = Integer("navigator.hardwareConcurrency", 8);
  if (cores < 1 || cores > 128) {
    warn("navigator.hardwareConcurrency looks unusual");
  }
  const double mem = Number("navigator.deviceMemory", 8.0);
  if (mem < 0.25 || mem > 64.0) {
    warn("navigator.deviceMemory looks unusual");
  }
  if (String("timezone").empty()) warn("timezone is empty");
  if (String("locale").empty()) warn("locale is empty");
  return out;
}
