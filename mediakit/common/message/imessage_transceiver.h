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
 
#ifndef OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_IMESSAGE_TRANSCEIVER_H
#define OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_IMESSAGE_TRANSCEIVER_H

#include "message_parcel.h"

namespace OHOS {
namespace Media {

// Unified communication interface (design 2.5)
// Upper-layer Client/Service code only depends on these two interface
// Concrete implementation is selected at complie time via media_lite_signle_process.

class IMessageSender {
public:
    virtual ~IMessageSender() = default;
    // Returns MSERR_* code; 0 means queued/sent successfully
    virtual int32_t Send(const MessageParcel& msg) = 0;
};

class IMessageReceiver {
public:
    virtual ~IMessageReceiver() = default;
    // Called by the messenger when a message arrivers on this side.
    virtual void OnReceive(const MessageParcel& msg) = 0;
};

// Convenience: a transceiver is both a sender (outbound) and a receiver (inbound).
class IMessageTransceiver : public IMessageSender, public IMessageReceiver {
public:
    ~IMessageTransceiver() override = default;
    virtual void SetReceiver(IMessageReceiver* /*receiver*/) {}
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_IMESSAGE_TRANSCEIVER_H