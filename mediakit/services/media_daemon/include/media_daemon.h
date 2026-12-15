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

#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_INCLUDE_MEDIA_DAEMON_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_INCLUDE_MEDIA_DAEMON_H

#include "imessage_transceiver.h"
#include "media_service_manager.h"
#include "media_thread.h"
#include "message_loop.h"

#include <atomic>
#include <memory>

namespace OHOS {
namespace Media {


class MediaDaemon : public MediaThread, public IMessageReceiver {
public:
    static MediaDaemon& GetInstance();

    MediaDaemon(const MediaDaemon&) = delete;

    int32_t Start();    // 注册 IPC 服务并启动命令分发
    int32_t Stop();    // 注册 IPC 服务并启动命令分发
    void OnReceive(const MessageParce& msg) override;   // 停止服务并销毁全部实例
    void SetMessenger(std::shared_ptr<IMessageTransceiver> messenger);   // 停止服务并销毁全部实例

    std::shared_ptr<IMessageTransceiver> GetMessenger() const; // 查询服务运行状态

private:
    MediaDaemon();
    ~MediaDaemon() override;
    MediaDaemon(const MediaDaemon&) = delete;
    MediaDaemon& operator=(const MediaDaemon&) = delete;

    void Run() override;
    void HandleMessage(const MessageParcel& msg);
    void HandleCreateInstance(const MessageParcel& msg, MessageParcel& resp);
    void HandleReleaseInstanc(const MessageParcel& msg, MessageParcel& resp);
    void HandleQueryInstance(const MessageParcel& msg, MessageParcel& resp);
    void HandleQueryAll(const MessageParcel& msg, MessageParcel& resp);
    void HandleExtractorInit(const MessageParcel& msg, MessageParcel& resp);
    void HandleExtractorThumbnail(const MessageParcel& msg, MessageParcel& resp);
    void HandleGetMeidaInfo(const MessageParcel& msg, MessageParcel& resp);
    void SendResponse(MessageParcel& resp);

    std::shared_ptr<IMessageTransceiver> messenger_;                  // SERVER 角色通道
    MessageLoop loop_; // sessionId -> 媒体实例
    std::atomic<bool> started_{false};
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_INCLUDE_MEDIA_DAEMON_H
