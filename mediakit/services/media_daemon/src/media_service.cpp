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
 
#include "media_service_manager.h"

#include "av_extractor_instance.h"
#include "instance_factory.h"
#include "media_errors.h"
#include "media_log.h"

// Compile-time single-instance switch.
#if defined(MEDIA_LITE_SINGLE_INSTANCE) && (MEDIA_LITE_SINGLE_INSTANCE == 1)
#define MEDIAKIT_SINGLE_INSTANCE_ENABLED 1
#else
#define MEDIAKIT_SINGLE_INSTANCE_ENABLED 0
#endif

namespace OHOS{
namespace Media{

namespace {


} // namespace

MediaService::MediaService()
    : factory_(CreateDefaultInstanceFactory())
{
    MEDIA_LOGI("[MDK-0100] MediaService ctor, singleInstance=%d",
               MEDIAKIT_SINGLE_INSTANCE_ENABLED);
}

MediaService& MediaService::GetInstance()
{
    static MediaService inst;
    return inst;
}

bool MediaService::IsSingleInstanceMode() const
{
    return MEDIAKIT_SINGLE_INSTANCE_ENABLED != 0;
}

int32_t MediaService::CheckSingleInstanceConstraint(InstanceType type, bool isBackground) const
{
    (void)isBackground;
    switch (type) {
            case InstanceType::AV_PLAYER:
            case InstanceType::AV_RECORDER:
            case InstanceType::AV_EXTRACTOR:
                break;
            default:
              MEDIA_LOGE("[MDK-0101a] invalid instance type=%d", static_cast<int32_t>(type));
              return MSERR_INVALID_VAL;  
    }
    return MSERR_OK;
}

int32_t MediaService::AllocInstanceId()
{
    while (true) {
        int32_t id = nextInstanceId_++;
        if (id <= 0) {
            nextInstanceId_ = 1;
            continue;
        }
        if (instances_.find(id) == instances_.end()) {
            return id;
        }
    }
}


int32_t MediaService::CreateInstance(InstanceType type, const std::string& ownerUid,
                                    bool isBackground, int32_t& outInstanceId)
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    int32_t check = CheckSingleInstanceConstraint(type, isBackground);
    if (check != MSERR_OK) {
        MEDIA_LOGW("[MDK-0101] create rejected, singleInstance, type=%d ret=%d", 
                    static_cast<int32_t>(type), check);
        return check;
    }

    // Replace an existing instance of the same type; other types coexist.
    if (IsSingleInstanceMode()) {
        for (auto it = instances_.begin(); it != instances_.end(); ++it) {
            if (it->second == nullptr || it->second->GetInfo().type != type) {
                continue;
            }
            MEDIA_LOGI("[MDEIA-0102] replace existing inst=%d type=%d", 
                    it->first, static_cast<int32_t>(type));
            it->second->Stop();
            instances_.erase(it);
            break;
        }
    }

    if (factory_ == nullptr) {
        MEDIA_LOGE("[MDK-0103] no factory");
        return MSERR_SERVICE_UNAVAILABLE;
    }

    int32_t id = AllocInstanceId();
    auto inst = factory_->Create(type, id, ownerUid);
    if (inst == nullptr) {
        MEDIA_LOGE("[MDK-0104] factory create fail type=%d", static_cast<int32_t>(type));
        return MSERR_NO_MEMORY;
    }
    int32_t ret = inst->Start();
    if (ret != MSERR_OK) {
        MEDIA_LOGE("[MDK-0105] inst start fail ret=%d", ret);
        return ret;
    }
    instances_[id] = inst;
    outInstanceId = id;
    MEDIA_LOGI("[MDK-0106] instance created id=%d type=%d ownerLen=%d bg=%d",
                id, static_cast<int32_t>(type), static_cast<int32_t>(ownerUid.size()), isBackground ? 1 : 0);
    return MSERR_OK;
}

std::shared_ptr<IInstance> MediaService::GetInstanceById(int32_t instanceId)
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    auto it = instances_.find(instanceId);
    if (it == instances_.end()) {
        return nullptr;
    }
    return it->second;
}

int32_t MediaService::ReleaseInstance(int32_t instanceId)
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    auto it = instances_.find(instanceId);
    if (it == instances_.end()) {
        MEDIA_LOGW("[MDK-0107] release not found id=%d", instanceId);
        return MSERR_INSTANCE_NOT_FOUND;
    }
    if (it->second != nullptr) {
        it->second->Stop();
    }
    instances_.erase(it);
    MEDIA_LOGI("[MDK-0108] instance released id=%d", instanceId);
    return MSERR_OK;
}

int32_t MediaService::QueryInstance(int32_t instanceId, InstanceInfo& outInfo) const
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    auto it = instances_.find(instanceId);
    if (it == instances_.end() || it->second == nullptr) {
        MEDIA_LOGW("[MDK-0109] query not found id=%d", instanceId);
        return MSERR_INSTANCE_NOT_FOUND;
    }
    outInfo = it->second->GetInfo();
    MEDIA_LOGI("[MDK-010a] query id=%d type=%d state=%d", 
                instanceId, static_cast<int32_t>(outInfo.type), outInfo.state);
    return MSERR_OK;
}

int32_t MediaService::QueryAllInstances(std::vector<InstanceInfo>& outInfos) const
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    outInfos.clear();
    outInfos.reserve(instances_.size());
    for (const auto& kv : instances_) {
        if (kv.second != nullptr) {
            outInfos.push_back(kv.second->GetInfo());
        }
    }
    MEDIA_LOGI("[MDK-010b] queryAll count=%d", static_cast<int32_t>(outInfos.size()));
    return MSERR_OK;
}

int32_t MediaService::GetMediaInfo(int32_t instanceId, const std::string& filePath, MediaInfo& outInfo)
{
    MEDIA_LOGI("[MDK-0112] daemon getmediainfo enter id=%d path=%s", instanceId, filePath.c_str());
    std::shared_ptr<AVExtractorInstance> extractor;
    {
        std::lock_guard<std::mutex> lk(instancesMtx_);
        auto it = instances_.find(instanceId);
        if (it == instances_.end() || it->second == nullptr) {
            MEDIA_LOGW("[MDK-0109] getmediainfo instance not found id=%d", instanceId);
            return MSERR_INSTANCE_NOT_FOUND;
        }
        if (it->second->GetInfo().type != InstanceType::AV_EXTRACTOR) {
            MEDIA_LOGW("[MDK-0110] getmediainfo on non-extractor instance id=%d", instanceId);
            return ERR_FORMAT_NOT_SUPPORTED;
        }
        extractor = std::static_pointer_cast<AVExtractorInstance>(it->second);
    }
    int32_t ret = extractor->GetMediaInfo(filePath, outInfo);
    MEDIA_LOGI("[MDK-0113] daemon getmediainfo response id=%d ret=%d", instanceId, ret);
    return ret;
}

} // namespace Media
} // namespace OHOS