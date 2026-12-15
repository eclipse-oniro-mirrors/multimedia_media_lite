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

#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_PLAYER_AV_PLAYER_INSTANCE_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_PLAYER_AV_PLAYER_INSTANCE_H

#include "i_instance.h"

namespace OHOS {
namespace Media {

// Basic-framework stub for the AVPlayer instance (design 3.3 / 3.6).
// The business thread, decoder pipeline and So loading are deferred to the
// follow-up play feature; here we only carry the instance metadata and a
// task queue stub so that instance management can be validated end-to-end.
class AVPlayerInstance : public IInstance {
public:
    AVPlayerInstance(int32_t id, const std::string& ownerUid, bool isBackground);
    ~AVPlayerInstance() override;

    int32_t Start() override;
    int32_t Stop() override;
    InstanceInfo GetInfo() const override;
    bool IsBackground() const override;

private:
    int32_t id_;
    std::string ownerUid_;
    bool isBackground_;
    InstanceState state_;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_PLAYER_AV_PLAYER_INSTANCE_H
