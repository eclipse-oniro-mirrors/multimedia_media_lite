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

#ifndef OHOS_MEDIA_MEDIAKIT_COMMON_THREAD_MEDIA_THREAD_H
#define OHOS_MEDIA_MEDIAKIT_COMMON_THREAD_MEDIA_THREAD_H

#include <atomic>
#include <functional>
#include <pthread.h>
#include <string>

namespace OHOS {
namespace Media {

class MediaThread {
public:
    using ThreadFunc = std::function<void()>;

    MediaThread() = default;
    virtual ~MediaThread();

    void SetName(const std::string& name);
    void SetStackSize(size_t bytes);
    void SetPriority(int32_t prio);

    int32_t Start(ThreadFunc func = nullptr);
    int32_t Join();

    bool IsRunning() const { return running_; }

protected:
    virtual void Run();

private:
    static void* Trampoline(void* arg);

    std::string name_ = "MediaThread";
    size_t stackSize_ = 32 * 1024;
    int32_t priority_ = 0;
    pthread_t tid_ = 0;
    std::atomic<bool> running_{false};
    bool joined_ = true;
    ThreadFunc func_;
    char* stackBuf_ = nullptr;
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIA_MEDIAKIT_COMMON_THREAD_MEDIA_THREAD_H