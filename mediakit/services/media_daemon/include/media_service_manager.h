/*
* Copyright (r) 2026 Huawei Device Co., Ltd.
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
*/

#ifndef OHOS_MEDIA_MEDIakit_SERVICES_MEDIA_DAEMON_MEDIA_SERVICE_MANAGER_H
#define OHOS_MEDIA_MEDIakit_SERVICES_MEDIA_DAEMON_MEDIA_SERVICE_MANAGER_H

#include "i_instance.h"
#include "media_service.h"
#include "so_loader.h"

#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace OHOS {
namespace Media {

class MediaService {
public:
    static MediaService& GetInstance();

    int32_t CreateInstance(InstanceType type, const std::string& ownerUid,
                           bool isBackground, int32_t& outInstanceId);
    
    int32_t ReleaseInstance(int32_t instanceId);
    int32_t QueryInstance(int32_t instanceId, InstanceInfo& outInfo) const;
    int32_t QueryAllInstances(std::vector<InstanceInfo>& outInfos) const;

    int32_t GetMediaInfo(int32_t instanceId, const std::string& filePath, MediaInfo& outInfo);
    std::shared_ptr<IInstance> GetInstanceById(int32_t instanceId);
    bool IsSingleInstanceMode() const;

private:
    MediaService();
    ~MediaService() = default;
    MediaService(const MediaService&) = delete;
    MediaService& operator=(const MediaService&) = delete;

    int32_t CheckSingleInstanceConstraint(InstanceType type, bool isBackground) const;

    int32_t AllocInstanceId();

    mutable std::mutex instancesMtx_;
    std::map<int32_t, std::shared_ptr<IInstance>> instances_;
    std::unique_ptr<IInstanceFactory> factory_;
    int32_t nextInstanceId_ = 1;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_SERVICES_MEDIA_DAEMON_MEDIA_SERVICE_MANAGER_H