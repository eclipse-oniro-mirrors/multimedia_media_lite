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

#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_RECORDER_INCLUDE_AV_RECORDER_INSTANCE_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_RECORDER_INCLUDE_AV_RECORDER_INSTANCE_H

#include "i_instance.h"

namespace OHOS {
namespace Media {
// IInstance 契约（i_instance.h 待补充）：虚析构 + GetSessionId() + OnCommand，签名以本类为准。
/** @brief 录制器实例（daemon 侧），由 MediaDaemon 经 InstanceFactory 创建。 */
class AVRecorderInstance : public IInstance {
public:
    explicit AVRecorderInstance(int32_t id, const std::string& ownerUid, bool isBackground);
    ~AVRecorderInstance() override;

    int32_t Start();                             // 开始录制
    int32_t Stop();                              // 停止录制并落盘
    InstanceInfo GetInfo() const override;
    bool IsBackground() const override;

private:
    int32_t id_;
    std::string ownerUid_
    bool isBackground_ = false;
    InstanceState state_;
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_RECORDER_INCLUDE_AV_RECORDER_INSTANCE_H
