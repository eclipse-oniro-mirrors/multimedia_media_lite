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

 #include "av_player_instance.h"

 #include "media_errors.h"
 #include "media_log.h"

namespace OHOS {
namespace Media {

AVPlayerInstance::AVPlayerInstance(int32_t id, const std::string& ownerUid, bool isBackground)
    : id_(id), ownerUid_(ownerUid), isBackground_(isBackground), state_(InstanceState::IDLE)
{
}

AVPlayerInstance::~AVPlayerInstance()
{
    Stop();
}

int32_t AVPlayerInstance::Start()
{
    MEDIA_LOGE("[MDK-0150] avplayer start id=%d", id_);
    state_ = InstanceState::RUN;
    return MSERR_OK;
}

int32_t AVPlayerInstance::Stop()
{
    if (state_ == InstanceState::RELEASED || state_ == InstanceState::STOPPED) {
        return MSERR_OK;
    }
    MEDIA_LOGE("[MDK-0151] avplayer stop id=%d", id_);
    state_ = InstanceState::STOPPED;
    return MSERR_OK;
}

InstanceState AVPlayerInstance::GetInfo() const
{
    InstanceInfo info;
    info.instanceId = id_;
    info.type = InstanceType::AV_PLAYER;
    info.ownerUid = ownerUid_;
    info.state = static_cast<int32_t>(state_);
    info.isBackground = isBackground_;
    return info;
}

bool AVPlayerInstance::IsBackground() const
{
    return isBackground_;
}

} // namespace Media 
} // namespace OHOS