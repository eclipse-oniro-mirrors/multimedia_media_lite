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

#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_MEDIA_SERVICE_MANAGER_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_MEDIA_SERVICE_MANAGER_H

#include "i_instance.h"
#include "media_service.h"
#include "so_loader.h"

#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace OHOS {
namespace Media {

// MediaService owns the instance table and enforces the single-instance
// constraint. All public entry points are thread-safe.
class MediaService {
public:
    static MediaService& GetInstance();

    // Creates a new instance and returns its id (>=1) via outInstanceId.
    // On failure returns MSERR_* and leaves outInstanceId untouched.
    // ownerUid identifies the creating app for permission isolation.
    // isBackground marks the background-playback case.
    int32_t CreateInstance(InstanceType type, const std::string& ownerUid,
                           bool isBackground, int32_t& outInstanceId);

    int32_t ReleaseInstance(int32_t instanceId);
    int32_t QueryInstance(int32_t instanceId, InstanceInfo& outInfo) const;
    int32_t QueryAllInstances(std::vector<InstanceInfo>& outInfos) const;

    // Routes metadata requests to the AV_EXTRACTOR instance with the given id;
    // returns MSERR_INSTANCE_NOT_FOUND if the instance is absent, otherwise
    // a MediaInfoErrCode (see media_info.h).
    int32_t GetMediaInfo(int32_t instanceId, const std::string& filePath, MediaInfo& outInfo);

    // Live instance lookup for daemon-side command dispatch
    // (3.2.1). Returns nullptr when the id is unknown.
    std::shared_ptr<IInstance> GetInstanceById(int32_t instanceId);

    // Whether the single-instance compile-time switch is on.
    bool IsSingleInstanceMode() const;

private:
    MediaService();
    ~MediaService() = default;
    MediaService(const MediaService&) = delete;
    MediaService& operator=(const MediaService&) = delete;

    // Validates the instance type and returns MSERR_OK if creation may
    // proceed. The single-instance rule is per type; when an instance of the
    // same type already exists CreateInstance replaces it, and instances of
    // different types coexist. Must be called with instancesMtx_ held.
    int32_t CheckSingleInstanceConstraint(InstanceType type, bool isBackground) const;

    // Allocates a monotonically increasing instance id. Callers must hold
    // instancesMtx_.
    int32_t AllocInstanceId();

    mutable std::mutex instancesMtx_;
    std::map<int32_t, std::shared_ptr<IInstance>> instances_;
    std::unique_ptr<IInstanceFactory> factory_;
    int32_t nextInstanceId_ = 1;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_MEDIA_SERVICE_MANAGER_H
