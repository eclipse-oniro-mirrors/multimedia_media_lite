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

#include "intra_proc_messenger.h"

#include "media_errors.h"
#include "media_log.h"

namespace OHOS {
namespace Media {

IntraProcMessenger::IntraProcMessenger(std::shared_ptr<IntraProcMessengerPair> pair, Endpoint side)
    : pair_(std::move(pair)), side_(side)
{
}

IntraProcMessenger::~IntraProcMessenger()
{
    if (pair_ != nullptr) {
        pair_->SetReceiver(side_, nullptr);
    }
}

void IntraProcMessenger::SetReceiver(IMessageReceiver* receiver)
{
    if (pair_ != nullptr) {
        pair_->SetReceiver(side_, receiver);
    }
}

int32_t IntraProcMessenger::Send(const MessageParcel& msg)
{
    if (pair_ == nullptr) {
        MEDIA_LOGE("[MDK-0210] intra send rejected, no pair");
        return MSERR_SERVICE_UNAVAILABLE;
    }
    Endpoint peer = (side_ == Endpoint::CLIENT) ? Endpoint::SERVICE : Endpoint::CLIENT;
    pair_->Post(peer, msg);
    return MSERR_OK;
}

void IntraProcMessenger::OnReceive(const MessageParcel& msg)
{
    (void)msg;
}

int32_t IntraProcMessenger::PostToSelf(const MessageParcel& msg)
{
    if (pair_ == nullptr) {
        MEDIA_LOGE("[MDK-0211] intra post-to-self rejected, no pair");
        return MSERR_SERVICE_UNAVAILABLE;
    }
    pair_->Post(side_, msg);
    return MSERR_OK;
}

bool IntraProcMessenger::WaitAndPop(MessageParcel& out, int32_t timeoutMs)
{
    if (pair_ == nullptr) {
        return false;
    }
    return pair_->WaitAndPop(side_, out, timeoutMs);
}

void IntraProcMessenger::Shutdown()
{
    if (pair_ != nullptr) {
        pair_->Shutdown();
    }
}
} // namespace Media
} // namespace OHOS