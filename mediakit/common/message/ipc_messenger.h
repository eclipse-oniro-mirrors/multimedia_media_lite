/*
 * Copyright (c) 2024-2025 Huawei Device Co., Ltd.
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

#ifndef OHOS_MEDIA_MEDIAKIT_COMMON_MESSAGE_IPC_MESSENGER_H
#define OHOS_MEDIA_MEDIAKIT_COMMON_MESSAGE_IPC_MESSENGER_H

#include "imessage_transceiver.h"

#include <atomic>
#include <mutex>
#include <thread>

namespace OHOS {
namespace Media {

class IpcMessenger : public IMessageTransceiver {
public:
    IpcMessenger() = default;
    ~IpcMessenger() override;

    int32_t Init(int32_t fd);

    int32_t Send(const MessageParcel& msg) override;

    void OnReceive(const MessageParcel& msg) override;

    void SetReceiver(IMessageReceiver* receiver) override;
    void Shutdown();

    
private:
    void ReaderLoop();

    int32_t socketFd_ = -1;
    IMessageReceiver* receiver_ = nullptr;
    std::mutex sendMtx_;
    std::atomic<bool> running_{false};      // 生命周期标志
    std::thread reader_;                  // 端点名
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIA_MEDIAKIT_COMMON_MESSAGE_IPC_MESSENGER_H
