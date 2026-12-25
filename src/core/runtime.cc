#include "src/core/runtime.h"

#include <libplatform/libplatform.h>
#include <unicode/locid.h>
#include <unicode/timezone.h>
#include <unicode/unistr.h>

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "base/at_exit.h"
#include "base/command_line.h"
#include "base/feature_list.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "src/core/context.h"
#include "src/net/net_service.h"

namespace {

std::once_flag g_init_once;
v8::Platform* g_platform = nullptr;
base::AtExitManager* g_at_exit = nullptr;
const char* g_argv[] = {"lengjing_engine", nullptr};

std::mutex g_intl_mutex;
std::string* g_timezone = nullptr;
std::string* g_locale = nullptr;

void ApplyIntlDefaults(const std::string& timezone, const std::string& locale) {
  std::lock_guard<std::mutex> lock(g_intl_mutex);
  if (!g_timezone && !timezone.empty()) g_timezone = new std::string(timezone);
  if (!g_locale && !locale.empty()) g_locale = new std::string(locale);
  if (!timezone.empty() && g_timezone && timezone != *g_timezone) {
    std::fprintf(stderr,
                 "lengjing_engine: timezone '%s' ignored; process already uses '%s'\n",
                 timezone.c_str(), g_timezone->c_str());
  }
  if (g_timezone) {
    icu::TimeZone* zone = icu::TimeZone::createTimeZone(
        icu::UnicodeString::fromUTF8(*g_timezone));
    if (zone) {
      icu::TimeZone::setDefault(*zone);
      delete zone;
    }
  }
  if (g_locale) {
    UErrorCode status = U_ZERO_ERROR;
    icu::Locale::setDefault(icu::Locale::createFromName(g_locale->c_str()),
                            status);
  }
}

}  // namespace

void Runtime::GlobalInit(const std::string& data_dir) {
  std::call_once(g_init_once, [&]() {
    g_at_exit = new base::AtExitManager();
    base::CommandLine::Init(1, g_argv);
    base::FeatureList::SetInstance(std::make_unique<base::FeatureList>());
    base::ThreadPoolInstance::CreateAndStartWithDefaultParams("lengjing_engine");

    const std::string icu = data_dir + "/icudtl.dat";
    const std::string snapshot = data_dir + "/snapshot_blob.bin";
    v8::V8::InitializeICUDefaultLocation(data_dir.c_str(), icu.c_str());
    v8::V8::InitializeExternalStartupDataFromFile(snapshot.c_str());
    g_platform = v8::platform::NewDefaultPlatform(
                     0, v8::platform::IdleTaskSupport::kEnabled,
                     v8::platform::InProcessStackDumping::kDisabled, nullptr)
                     .release();
    v8::V8::InitializePlatform(g_platform);
    // Needed once to materialize an HTMLDDA object for document.all
    // (%GetUndetectable); normal page code is unaffected.
    v8::V8::SetFlagsFromString("--allow-natives-syntax");
    v8::V8::Initialize();
  });
}

Runtime::Runtime(std::shared_ptr<Profile> profile, std::string tool_namespace,
                 bool logical_time, bool real_network, std::string proxy)
    : profile_(std::move(profile)),
      tool_namespace_(std::move(tool_namespace)),
      logical_time_(logical_time),
      real_network_(real_network),
      proxy_(std::move(proxy)) {
  ApplyIntlDefaults(profile_->String("timezone"),
                    profile_->String("locale"));
  allocator_.reset(v8::ArrayBuffer::Allocator::NewDefaultAllocator());
  v8::Isolate::CreateParams params;
  params.array_buffer_allocator = allocator_.get();
  isolate_ = v8::Isolate::New(params);
  isolate_->SetData(0, profile_.get());
  isolate_->SetMicrotasksPolicy(v8::MicrotasksPolicy::kExplicit);
  isolate_->DateTimeConfigurationChangeNotification();
  if (real_network_) net_ = std::make_unique<NetService>(proxy_);
}

Runtime::~Runtime() {
  net_.reset();
  if (isolate_) {
    isolate_->Dispose();
    isolate_ = nullptr;
  }
  allocator_.reset();
}

Context* Runtime::NewContext(const std::string& url) {
  return new Context(this, url);
}
