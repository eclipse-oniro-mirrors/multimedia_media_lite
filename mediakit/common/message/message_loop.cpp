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

#include "message_loop.h"

#include "media_log.h"

namespace OHOS {

namespace Media {

MessageLoop::~MessageLoop()
{
    Stop();
}

void MessageLoop::SetHandler(Handler h)
{
    std::lock_guard<std::mutex> lk(mtx_);
    handler_ = std::move(h);
}

void MessageLoop::Post(MessageParcel msg)
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (stopped_) {
        return;
    }
    queue_.push_back(std::move(msg));
    cv_.notify_all();
}

void MessageLoop::Run()
{
    MEDIA_LOGI("[MDK-0240] message loop enter");
    {
        std::lock_guard<std::mutex> lk(mtx_);
        running_ = true;
    }
    while (true) {
        MessageParcel msg;
        Handler h;
        {
            std::unique_lock<std::mutex> lk(mtx_);
            cv_.wait(lk, [this] {return stopped_ || !queue_.empty(); });
            if (stopped_ && queue_.empty()) {
                running_ = false;
                MEDIA_LOGI("[MDK-0241] message loop exit");
                return;
            }
            msg = std::move(queue_.front());
            queue_.pop_front();
            h = handler_;
        }
        if (h) {
            h(msg);
        }
    }
}

void MessageLoop::Stop()
{
    MEDIA_LOGI("[MDK-0242] message loop stop");
    std::lock_guard<std::mutex> lk(mtx_);
    stopped_ = true;
    cv_.notify_all();
}
}
}