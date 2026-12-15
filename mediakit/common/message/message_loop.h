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
 
#ifndef OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_IMESSAGE_LOOP_H
#define OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_IMESSAGE_LOOP_H

#include "message_parcel.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>

namespace OHOS {
namespace Media {

class MessageLoop {
public:
    using Handler = std::function<void(const MessageParcel&)>;

    MessageLoop() = default;
    ~MessageLoop();

    void SetHandler(Handler h);
    void Post(MessageParcel msg);
    void Run();
    void Stop();

private:
    std::mutex mtx_;
    std::condition_variable cv_;
    std::deque<MessageParcel> queue_;
    Handler handler;
    bool stopped_ = false;
    bool running_ = false;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_IMESSAGE_LOOP_H