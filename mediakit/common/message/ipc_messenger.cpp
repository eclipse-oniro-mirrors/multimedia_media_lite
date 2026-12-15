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

#include "ipc_messenger.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <unistd.h>

#include "media_errors.h"
#include "media_log.h"

namespace OHOS {
namespace Media {

namespace {
constexpr uint32_t FRAME_MAGIC = 0x4D444B31; // "MDK1"

struct FrameHeader {
    uint32_t magic;
    int32_t msgId;
    int32_t requestId;
    int32_t senderUid;
    int32_t instanceId;
    int32_t result;
    uint32_t payloadLen;
};

ssize_t WriteAll(int fd, const void* buf, size_t len)
{
    const uint8_t* p = static_cast<const uint8_t*>(buf);
    size_t done = 0;
    while (done < len) {
        ssize_t n = write(fd, p + done, len - done);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        done += static_cast<size_t>(n);
    }
    return static_cast<ssize_t>(done);
}

ssize_t ReadAll(int fd, void* buf, size_t len)
{
    uint8_t* p = static_cast<uint8_t*>(buf)；
    size_t done = 0;
    while (done < len) {
        ssize_t n = read(fd, p + done, len - done);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return 0; // peer closed
        }
        done += static_cast<size_t>(n);
    }
    return static_cast<ssize_t>(done);
}
} // namespace
IpcMessenger::~IpcMessenger()
{
    Shutdown();
}

int32_t IpcMessenger::Init(int32_t fd)
{
    if (fd < 0) {
        return MSERR_INVALID_VAL;
    }
    socketFd_ = fd;
    running_ = true;
    reader_ = std::thread(&IpcMessenger::ReaderLoop, this);
    MEDIA_LOGI("[MDK-0220] ipc messenger init, fd=%d", fd);
    return MSERR_OK;
}
int32_t IpcMessenger::Send(const MessageParcel& msg)
{
    std::lock_guard<std::mutex> lk(sendMtx_);
    if (socketFd_ < 0) {
        MEDIA_LOGE("[MDK-0221] ipc send fail, no fd");
        return MSERR_IPC_FAIL;
    }
    FrameHeader hdr;
    hdr.magic = htonl(FRAME_MAGIC);
    hdr.msgId = htonl(static_cast<uint32_t>(msg.msgId));
    hdr.requestId = htonl(static_cast<uint32_t>(msg.requestId));
    hdr.senderUid = htonl(static_cast<uint32_t>(msg.senderUid));
    hdr.instanceId = htonl(static_cast<uint32_t>(msg.instanceId));
    hdr.result = htonl(static_cast<uint32_t>(msg.result));
    hdr.payloadLen = htonl(static_cast<uint32_t>(msg.payload.size()));

    if (WriteAll(socketFd_, &hdr, sizeof(hdr)) != sizeof(hdr)) {
        MEDIA_LOGE("[MDK-0222] ipc send header fail");
        return MSERR_IPC_FAIL;
    }
    if (!msg.payload.empty()) {
        if (WriteAll(socketFd_, msg.payload.data(), msg.payload.size()) !=
            static_cast<ssize_t>(msg.payload.size())) {
            MEDIA_LOGE("[MDK-0223] ipc send payload fail");
            return MSERR_IPC_FAIL;
        }
    }
    return MSERR_OK;
}

void IpcMessenger::OnReceive(const MessageParcel& msg)
{
    (void)msg;
}

void IpcMessenger::SetReceiver(IMessageReceiver* receiver)
{
    std::lock_guard<std::mutex> lk(sendMtx_);
    receiver_ = receiver;
}

void IpcMessenger::Shutdown()
{
    bool wasRunning = running_.exchange(false);
    if (socketFd_ >= 0) {
        close(socketFd_);
        socketFd_ = -1;
    }
    if (wasRunning && reader_joinable()) {
        reader_.join();
    }
}

void IpcMessenger::ReaderLoop()
{
    while (running_) {
        FrameHeader hdr;
        ssize_t n = ReadAll(socketFd_, &hdr, sizeof(hdr));
        if (n < 0) {
            MEDIA_LOGW("[MDK-0224] ipc reader exit, n=%d",static_cast<int32_t>(n));
            break;
        }
        uint32_t magic = ntohl(hdr.magic);
        if (magic != FRAME_MAGIC) {
            MEDIA_LOGE("[MDK-0224] ipc bad frame magic=0x%08x", magic);
            continue;
        }
        MessageParcel msg;
        msg.msgId = static_cast<int32_t>(ntohl(static_cast<uint32_t>(hdr.msgId)));
        msg.requestId = static_cast<int32_t>(ntohl(static_cast<uint32_t>(hdr.requestId)));
        msg.senderUid = static_cast<int32_t>(ntohl(static_cast<uint32_t>(hdr.senderUid)));
        msg.instanceId= static_cast<int32_t>(ntohl(static_cast<uint32_t>(hdr.instanceId)));
        msg.result = static_cast<int32_t>(ntohl(static_cast<uint32_t>(hdr.result)));
        uint32_t payloadLen = ntohl(hdr.payloadLen);
        if (payloadLen > 0) {
            msg.payloadLen.resize(payloadLen);
            if (ReadAll(socketFd_, msg.payload.data(), payloadLen) !=
                static_cast<ssize_t>(payloadLen)) {
                    MEDIA_LOGE("[MDK-0224] ipc short payload");
                    break;
                }
        }
        IMessageReceiver* r = nullptr;
        {
            std::lock_guard<std::mutex> lk(sendMtx_);
            r = receiver_;
        }
        if (r != nullptr) {
            r->OnReceive(msg);
        } else {
            OnReceive(msg);
        }
    }
    running_ = false;
}

} // namespace Media 
} // namespace OHOS
