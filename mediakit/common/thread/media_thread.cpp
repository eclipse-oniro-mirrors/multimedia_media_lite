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

#include "media_thread.h"

#include <cstdint>
#include <algorithm>
#include <new>
#include <pthread.h>
#include <sched.h>

#include "media_errors.h"
#include "media_log.h"
namespace OHOS {
namespace Media {

namespace {
constexpr size_t MAX_THREAD_NAME = 16;
}

MediaThread::~MediaThread()
{
    if (running_ && !joined_) {
        // Detach rather than leak; production code should always Join().
        pthread_detach(tid_);
    }
    if (stackBuf_ != nullptr) {
        MEDIA_LOGE("[MDK-0506] MediaThread free stackBuf size~%d\r\n",
                            static_cast<int>(stackSize_));
    }
    delete[] stackBuf_;
}

void MediaThread::SetName(const std::string& name)
{
    name_ = name;
}

void MediaThread::SetStackSize(size_t bytes)
{
    stackSize_ = bytes;
}

void MediaThread::SetPriority(int32_t prio)
{
    priority_ = prio;
}

void MediaThread::Run()
{
    if (func_) {
        func_();
    }
}

void* MediaThread::Trampoline(void* arg)
{
    auto* self = static_cast<MediaThread*>(arg);
    if (self == nullptr) {
        return nullptr;
    }
    // Apply thread name (truncated to 15 chars + NUL).
    char buf[MAX_THREAD_NAME] = {0};
    size_t n = self->name_.size() < (MAX_THREAD_NAME - 1) ? self->name_.size()
                                                          : (MAX_THREAD_NAME - 1);
    std::copy_n(self->name_.begin(), n, buf);
    pthread_setname_np(pthread_self(), buf);

    self->Run();
    self->running_ = false;
    return nullptr;
}

int32_t MediaThread::Start(ThreadFunc func)
{
    if (running_) {
        return MSERR_ALREADY_EXISTS;
    }
    if (func) {
        func_ = std::move(func);
    }

    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) {
        MEDIA_LOGE("[MDK-0501] pthread_attr_init fail");
        return MSERR_INTERNAL;
    }

    // lite environments sometimes cannot use the default stack; allocate our
    // own to guarantee the declared size. On host glibc the
    // custom stack is left disabled so std::thread internals have enough
    // headroom; production lite builds enable it via -DMEDIA_LITE_CUSTOM_STACK=1.
#if defined(MEDIA_LITE_CUSTOM_STACK) && (MEDIA_LITE_CUSTOM_STACK == 1)
    constexpr size_t stackAlign = 16;
    const size_t alignedSize = stackSize_ & ~(stackAlign - 1);
    stackBuf_ = new (std::nothrow) char[alignedSize + stackAlign];
    char* stackBase = nullptr;
    if (stackBuf_ != nullptr) {
        std::uintptr_t raw = reinterpret_cast<std::uintptr_t>(stackBuf_);
        stackBase = reinterpret_cast<char*>((raw + stackAlign - 1) & ~(stackAlign - 1));
    }
    if ((stackBase == nullptr) ||
        (pthread_attr_setstack(&attr, stackBase, alignedSize) != 0)) {
        delete[] stackBuf_;
        stackBuf_ = nullptr;
        pthread_attr_setstacksize(&attr, alignedSize);
    } else {
    }
#else
    pthread_attr_setstacksize(&attr, stackSize_ > 1024 * 1024 ? stackSize_ : 1024 * 1024);
#endif

    struct sched_param sp;
    sp.sched_priority = priority_;
    pthread_attr_setschedparam(&attr, &sp);

    int ret = pthread_create(&tid_, &attr, Trampoline, this);
    pthread_attr_destroy(&attr);
    if (ret != 0) {
        MEDIA_LOGE("[MDK-0502] pthread_create fail ret=%d", ret);
        delete[] stackBuf_;
        stackBuf_ = nullptr;
        return MSERR_INTERNAL;
    }
    running_ = true;
    joined_ = false;
    MEDIA_LOGI("[MDK-0503] thread started stack=%d", static_cast<int32_t>(stackSize_));
    return MSERR_OK;
}

int32_t MediaThread::Join()
{
    if (!running_ && joined_) {
        return MSERR_OK;
    }
    int ret = pthread_join(tid_, nullptr);
    if (ret != 0) {
        MEDIA_LOGE("[MDK-0504] pthread_join fail ret=%d", ret);
        return MSERR_INTERNAL;
    }
    joined_ = true;
    running_ = false;
    return MSERR_OK;
}

} // namespace Media
} // namespace OHOS
