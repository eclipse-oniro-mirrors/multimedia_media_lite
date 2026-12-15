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

#ifndef OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_INTRA_PROC_MESSENGER_H
#define OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_INTRA_PROC_MESSENGER_H

#include "imessage_transceiver.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>

namespace OHOS {
namespace Media {

// liteOS single-process implementation (design 2.5 / 4.2.2).
//
// Both the client side and the service side live in the same process. A single
// IntraProcMessengerPair owns two queues; CreateClientEnd() and
// CreateServiceEnd() hand out independent IMessageTransceiver views that share
// those queues. A message sent from the client end lands on the service
// queue and is read by the service end's WaitAndPop, and vice versa.
class IntraProcMessengerPair;

class IntraProcMessenger : public IMessageTransceiver {
public:
    // The endpoint this view represents.
    enum class Endpoint : int32_t { CLIENT = 0, SERVICE = 1 };

    IntraProcMessenger(std::shared_ptr<IntraProcMessengerPair> pair, Endpoint side);
    ~IntraProcMessenger() override;

    // IMessageSender: enqueue on the peer's queue.
    int32_t Send(const MessageParcel& msg) override;

    // IMessageReceiver: default no-op; install the real handler via
    // SetReceiver.
    void OnReceive(const MessageParcel& msg) override;

    void SetReceiver(IMessageReceiver* receiver) override;

    // Blocking pop for this endpoint's queue. Returns false on Shutdown.
    // timeoutMs < 0 means wait forever; 0 means non-blocking; > 0 waits up
    // to that many milliseconds.
    bool WaitAndPop(MessageParcel& out, int32_t timeoutMs = -1);

    // Shuts down the underlying pair; wakes any WaitAndPop on both ends.
    void Shutdown();

    Endpoint GetEndpoint() const { return side_; }

private:
    std::shared_ptr<IntraProcMessengerPair> pair_;
    Endpoint side_;
    IMessageReceiver* receiver_ = nullptr;
};

// Owns the two shared queues. Lives as long as either end references it.
class IntraProcMessengerPair : public std::enable_shared_from_this<IntraProcMessengerPair> {
public:
    std::shared_ptr<IntraProcMessenger> CreateClientEnd()
    {
        return std::make_shared<IntraProcMessenger>(shared_from_this(),
                                                    IntraProcMessenger::Endpoint::CLIENT);
    }
    std::shared_ptr<IntraProcMessenger> CreateServiceEnd()
    {
        return std::make_shared<IntraProcMessenger>(shared_from_this(),
                                                    IntraProcMessenger::Endpoint::SERVICE);
    }

    void Post(IntraProcMessenger::Endpoint target, MessageParcel msg)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (shutdown_) {
            return;
        }
        Queue(target).push_back(std::move(msg));
        cv_.notify_all();
    }

    bool WaitAndPop(IntraProcMessenger::Endpoint who, MessageParcel& out,
                    int32_t timeoutMs = -1)
    {
        std::unique_lock<std::mutex> lk(mtx_);
        auto pred = [this, who] {
            if (shutdown_) {
                return true;
            }
            return !Queue(who).empty();
        };
        if (timeoutMs < 0) {
            cv_.wait(lk, pred);
        } else {
            if (!cv_.wait_for(lk, std::chrono::milliseconds(timeoutMs), pred)) {
                return false; // timed out
            }
        }
        if (shutdown_) {
            return false;
        }
        out = std::move(Queue(who).front());
        Queue(who).pop_front();
        return true;
    }

    void Shutdown()
    {
        std::lock_guard<std::mutex> lk(mtx_);
        shutdown_ = true;
        cv_.notify_all();
    }

    void SetReceiver(IntraProcMessenger::Endpoint who, IMessageReceiver* r)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        receivers_[static_cast<int32_t>(who)] = r;
    }

    IMessageReceiver* GetReceiver(IntraProcMessenger::Endpoint who)
    {
        std::lock_guard<std::mutex> lk(mtx_);
        return receivers_[static_cast<int32_t>(who)];
    }

private:
    std::deque<MessageParcel>& Queue(IntraProcMessenger::Endpoint who)
    {
        return who == IntraProcMessenger::Endpoint::CLIENT ? clientQueue_ : serviceQueue_;
    }

    std::mutex mtx_;
    std::condition_variable cv_;
    std::deque<MessageParcel> clientQueue_;
    std::deque<MessageParcel> serviceQueue_;
    IMessageReceiver* receivers_[2] = {nullptr, nullptr};
    bool shutdown_ = false;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_INTRA_PROC_MESSENGER_H
