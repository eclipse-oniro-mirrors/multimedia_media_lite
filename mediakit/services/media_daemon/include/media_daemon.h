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

#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_MEDIA_DAEMON_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_MEDIA_DAEMON_H

#include "imessage_transceiver.h"
#include "media_service_manager.h"
#include "media_thread.h"
#include "message_loop.h"

#include <atomic>
#include <memory>

namespace OHOS {
namespace Media {

// Media_Daemon single instance.
//
// Responsibilities:
//   - registered with samgr_lite via SYSEX_SERVICE_INIT (see media_daemon_reg.cpp)
//   - owns the MessageLoop and MediaService
//   - hosts the service-side messenger (IntraProcMessenger / IpcMessenger
//     selected at compile time)
//   - dispatches inbound messages to MediaService and posts responses
class MediaDaemon : public MediaThread, public IMessageReceiver {
public:
    static MediaDaemon& GetInstance();

    // Called by the registration macro on system boot.
    int32_t Start();

    // Graceful shutdown; used by tests and system teardown.
    int32_t Stop();

    // IMessageReceiver: invoked when a message arrives from a client.
    void OnReceive(const MessageParcel& msg) override;

    // Test seam: inject a custom messenger (e.g. in-process IntraProcMessenger
    // shared with the client). When nullptr, the daemon constructs its own
    // default messenger. Must be called before Start().
    void SetMessenger(std::shared_ptr<IMessageTransceiver> messenger);

    // Test seam: obtain the daemon's messenger so the client side can connect
    // to it. In multi-process builds the connection is established via fd.
    std::shared_ptr<IMessageTransceiver> GetMessenger() const;

private:
    MediaDaemon();
    ~MediaDaemon() override;
    MediaDaemon(const MediaDaemon&) = delete;
    MediaDaemon& operator=(const MediaDaemon&) = delete;

    void Run() override;
    void HandleMessage(const MessageParcel& msg);
    void HandleCreateInstance(const MessageParcel& msg, MessageParcel& resp);
    void HandleReleaseInstance(const MessageParcel& msg, MessageParcel& resp);
    void HandleQueryInstance(const MessageParcel& msg, MessageParcel& resp);
    void HandleQueryAll(const MessageParcel& msg, MessageParcel& resp);
    void HandleHeartbeat(const MessageParcel& msg, MessageParcel& resp);
    void HandleExtractorInit(const MessageParcel& msg, MessageParcel& resp);
    void HandleExtractThumbnail(const MessageParcel& msg, MessageParcel& resp);
    void HandleGetMediaInfo(const MessageParcel& msg, MessageParcel& resp);
    void SendResponse(MessageParcel& resp);

    std::shared_ptr<IMessageTransceiver> messenger_;
    MessageLoop loop_;
    std::atomic<bool> started_{false};
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_MEDIA_DAEMON_H
