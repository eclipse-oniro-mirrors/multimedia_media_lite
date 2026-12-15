/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "so_loader.h"

#include <dlfcn.h>

#include "media_errors.h"
#include "media_log.h"

// liteos_m (single-process mini system) does not ship the NuttX dlfcn
// implementation in its libc build, so dlopen/dlclose/dlerror are absent
// at link time. SoLoader is only reached in multi-process / dynamic-load
// scenarios (design 2.2.3 / 3.6); on liteos_m every scenario is statically
// linked and Load("") short-circuits to the sentinel before any dl* call.
// Provide weak stubs so the link succeeds; if ever called at runtime they
// return failure and SoLoader surfaces MSERR_SO_LOAD_FAIL.
extern "C" {
__attribute__((weak)) void* dlopen(const char* /*file*/, int /*mode*/)
{
    return nullptr;
}
__attribute__((weak)) int dlclose(void* /*handle*/)
{
    return -1;
}
__attribute__((weak)) char* dlerror(void)
{
    static char err[] = "dlfcn not supported on this platform";
    return err;
}
__attribute__((weak)) void* dlsym(void* /*handle*/, const char* /*name*/)
{
    return nullptr;
}
} // extern "C"

namespace OHOS {
namespace Media {

namespace {
// Sentinel handle returned when the requested scenario is statically linked
// (design 2.2.3). Non-null so callers can proceed without dlopen.
constexpr uintptr_t STATIC_LINK_SENTINEL = 0x1;
} // namespace

SoLoader& SoLoader::GetInstance()
{
    static SoLoader inst;
    return inst;
}

SoLoader::~SoLoader()
{
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto& kv : entries_) {
        if (kv.second.handle != nullptr &&
            reinterpret_cast<uintptr_t>(kv.second.handle) != STATIC_LINK_SENTINEL) {
            dlclose(kv.second.handle);
        }
    }
}

void* SoLoader::Load(const std::string& path)
{
    if (path.empty()) {
        // Empty path => statically linked scenario; return the sentinel.
        return reinterpret_cast<void*>(STATIC_LINK_SENTINEL);
    }
    std::lock_guard<std::mutex> lk(mtx_);
    auto it = entries_.find(path);
    if (it != entries_.end()) {
        it->second.refcount++;
        MEDIA_LOGI("[MDK-0401] so reload ref=%d", it->second.refcount);
        return it->second.handle;
    }
    void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (h == nullptr) {
        MEDIA_LOGE("[MDK-0402] dlopen fail, hasErr=%d", (dlerror() != nullptr) ? 1 : 0);
        return nullptr;
    }
    Entry e;
    e.handle = h;
    e.refcount = 1;
    entries_[path] = e;
    MEDIA_LOGI("[MDK-0403] so loaded");
    return h;
}

int32_t SoLoader::Unload(const std::string& path)
{
    if (path.empty()) {
        return MSERR_OK; // statically linked: nothing to unload
    }
    std::lock_guard<std::mutex> lk(mtx_);
    auto it = entries_.find(path);
    if (it == entries_.end()) {
        return MSERR_INVALID_VAL;
    }
    it->second.refcount--;
    if (it->second.refcount <= 0) {
        if (reinterpret_cast<uintptr_t>(it->second.handle) != STATIC_LINK_SENTINEL) {
            dlclose(it->second.handle);
        }
        entries_.erase(it);
        MEDIA_LOGI("[MDK-0404] so unloaded");
    }
    return MSERR_OK;
}

} // namespace Media
} // namespace OHOS
