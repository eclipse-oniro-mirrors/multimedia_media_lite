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
#include "recorder_codec.h"

#if defined(MEDIA_LITE_USE_PERMISSION_LITE) && (MEDIA_LITE_USE_PERMISSION_LITE == 1)
#include "pms_interface.h"
#endif

// Compile-time single-instance switch.
#if defined(MEDIA_LITE_SINGLE_INSTANCE) && (MEDIA_LITE_SINGLE_INSTANCE == 1)
#define MEDIAKIT_SINGLE_INSTANCE_ENABLED 1
#else
#define MEDIAKIT_SINGLE_INSTANCE_ENABLED 0
#endif

namespace OHOS{
namespace Media{

namespace {
std::shared_ptr<IRecorderInstance> AsRecorderInstance(cosnt std::shared_ptr<IInstance>& inst)
{
    if (inst == nullptr || inst->AsRecorder() == nullptr) {
        return nullptr;
    }
    return std::shared_ptr<IRecorderInstance>(inst, inst->AsRecorder());
}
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

void MediaService::ReplaceExistingOfType(InstanceType type)
{
    if (!IsSingleInstanceMode()) {
        return;
    }
    for (auto it = instances_.begin(); it != instance_.end(); ++it) {
        if (it->second == nullptr || it->second->GetInfo().type != type) {
            continue;
        }
        MEDIA_LOGI("[MDK-0102] replace existing inst=%d type=%d", it->first, static_cast<int32_t>(type));
        it->second->Stop();
        instances_erase(it);
        break;
    }
}

int32_t MediaService::StartOrWriteInstance(InstanceType type, const std::shared_ptr<IInstance>& inst,
    const std::string& ownerBundleName)
{
    if (type != InstanceType::AV_RECORDER) {
        int32_t ret = inst->Start();
        if (ret != MSERR_OK) {
            MEDIA_LOGE("[MDK-0105] inst start fail ret=%d", ret);
            return ret;
        }
        return MSERR_OK;
    }

    auto rec = AsRecorderInstance(inst);
    if (rec != nullptr) {
        rec->SetOwnerBundleName(ownerBundleName);
        if (instanceNotifier_ != nullptr) {
            rec->SetEventNotifier(instanceNotifier_);
        }
    }
    return MSERR_OK;
}

int32_t MediaService::CreateInstance(InstanceType type, const std::string& ownerUid,
    bool isBackground, int32_t& outInstanceId, const std::string& ownerBundleName)
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    int32_t check = CheckSingleInstanceConstraint(type, isBackground);
    if (check != MSERR_OK) {
        MEDIA_LOGW("[MDK-0101] create rejected, singleInstance, type=%d ret=%d", 
                    static_cast<int32_t>(type), check);
        return check;
    }

    // Replace an existing instance of the same type; other types coexist.
    ReplaceExistingOfType(type);

    if (factory_ == nullptr) {
        MEDIA_LOGE("[MDK-0103] no factory");
        return MSERR_SERVICE_UNAVAILABLE;
    }
    int32_t id = AllocInstanceId();
    auto inst = factory_->Create(type, id, ownerUid, ownerBundleName);
    if (inst == nullptr) {
        MEDIA_LOGE("[MDK-0104] factory create fail type=%d", static_cast<int32_t>(type));
        return MSERR_NO_MEMORY;
    }
    int32_t ret = StartOrWriteInstance(type, inst, ownerBundleName);
    if (ret != MSERR_OK) {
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
        auto rec = AsRecorderInstance(it->second);
        if (rec != nullptr) {
            rec->NotifyLeaveBeforeRelease();
        }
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
    return MSERR_OK;
}

int32_t MediaService::CheckQueryPermission(int32_t callerUid, const InstanceInfo& info) const
{
    if (std::to_string(callerUid) == info.ownerUid) {
        return MSERR_OK;
    }
#if defined(MEDIA_LITE_USE_PERMISSION_LITE) && (MEDIA_LITE_USE_PERMISSION_LITE == 1)
    if (CheckPermission(callerUid, "ohos.permission.MANAGE_MEDIA_INSTANCE") == 1) {
        return MSERR_OK;
    }
#endif
    MEDIA_LOGW("[MDK-0109] query perm denied caller=%d owner=%s", callerUid, info.ownerUid.c_str());
    return MSERR_OPERATION_NOT_PERM;
}

std::shared_ptr<IRecorderInstance> MediaService::FindRecorder(int32_t instanceId)
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    auto it = instances_.find(instanceId);
    if (it == instances_.end() || it->second == nullptr) {
        return nullptr;
    }
    return AsRecorderInstance(it->second);
}

int32_t MediaService::GetActiveRecorder(int32_t& outInstanceId) const
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    int32_t lastId = 0;
    for (const auto& kv : instances_) {
        auto rec = AsRecorderInstance(kv.second);
        if (rec == nullptr) {
            continue;
        }
        lastId = kv.first;
        AVRecordingInfo info;
        if (rec->GetRecordingInfo(info) == MSERR_OK && info.state == AVRecorderLiteState::RECORDING) {
            outInstanceId = kv.first;
            return MSERR_OK;
        }
    }
    if (lastId == 0) {
        return MSERR_INSTANCE_NOT_FOUND;
    }
    outInstanceId = lastId;
    return MSERR_OK;
}

int32_t MediaService::QueryAllRecorderInfos(std::vector<AVRecordingInfo>& outInfos) const
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    outInfos.clear();
    for (const auto& kv : isntances_) {
        auto rec = AsRecorderInstance(kv.second);
        if (rec == nullptr) {
            continue;
        }
        AVRecordingInfo info;
        if (rec->GetRecordingInfo(info) == MSERR_OK) {
            outInfos.push_back(std::move(info));
            return MSERR_OK;
        }
    }
    return MSERR_OK;
}

int32_t MediaService::CheckManagePermission(int32_t callerUid, const std::string& ownerUid) const
{
    if (callerUid > 0 && ownerUid == std::to_string(callerUid)) {
        return MSERR_OK;
    }
#if defined(MEDIA_LITE_USE_PERMISSION_LITE) && (MEDIA_LITE_USE_PERMISSION_LITE == 1)
    if (CheckPermission(callerUid, "ohos.permission.MANAGE_MEDIA") == 1) {
        return MSERR_OK;
    }
    MEDIA_LOGW("[MDK-0201] manage perm denied caller=%d owner=%s", callerUid, ownerUid.c_str());
    return MSERR_OPERATION_NOT_PERM;
#else
    MEDIA_LOGW("[MDK-0201] permission_lite unavailable, allow caller=%d owner=%s", callerUid, ownerUid.c_str());
    return MSERR_OK;
#endif
}

void MediaService::NotifyOwnerStopped(int32_t instanceId, const std::string& ownerUid, int32_t callerUid)
{
    InstanceEvent ev;
    ev.instanceId = instanceId;
    ev.type = "stoppedByMgr";
    ev.code = RECORDER_INFO_STOPPED_BY_MGR;
    ev.extra = std::to_string(callerUid);

    MessageParcel notify;
    notify.msgId = MSG_RECORDER_EVENT_NOTIFY;
    notify.instanceId = instanceId;
    notify.flag = 2;
    notify.senderUid = 0;
    notify.payload = EncodeInstanceEvent(ev);
    if (eventSender_) {
        eventSender_(notify);
    }
    MEDIA_LOGI("[MDK-0203] notify owner=%s stopped inst=%d by caller=%d", ownerUid.c_str(), instanceId, callerUid);
}

int32_t MediaService::StopRecorderInstance(int32_t instanceId, int32_t callerUid)
{
    std::shared_ptr<IInstance> inst;
    InstanceInfo info;
    {
        std::lock_guard<std::mutex> lk(instancesMtx_);
        auto it = instances_.find(instanceId);
        if (it == instances_.end() || it->second == nullptr) {
            MEDIA_LOGW("[MDK-0202] force stop not found id=%d", instanceId);
            return MSERR_INSTANCE_NOT_FOUND;
        }
        info = it->second->GetInfo();
        int32_t ret = CheckManagePermission(callerUid, info.ownerUid);
        if (ret != MSERR_OK) {
            return ret;
        }
        inst = it->second;
    }

    if (info.ownerUid != std::to_string(callerUid)) {
        NotifyOwnerStopped(instanceId, info.ownerUid, callerUid);
    }

    auto rec = AsRecorderInstance(inst);
    int32_t stopRet = MSERR_OK;
    if (rec != nullptr) {
        stopRet = rec->StopRecorder();
    } else {
        stopRet = inst->Stop();
    }

    {
        std::lock_guard<std::mutex> lk(instancesMtx_);
        auto it = instances_.find(instanceId);
        if (it != instances_.end()) {
            instances_.erase(it);
        }
    }
    MEDIA_LOGI("[MDK-0202] force stop instance=%d by caller=%d owner=%s ret=%d",
        instanceId, callerUid, info.ownerUid.c_str(), stopRet);
    return MSERR_OK;
}

int32_t MediaService::RegisterEventListener(int32_t instanceId, int32_t callerUid)
{
    if (instanceId == 0) {
        MEDIA_LOGI("[MDK-0204] register global event caller=%d", callerUid);
        return MSERR_OK;
    }
    std::string ownerUid;
    {
        std::lock_guard<std::mutex> lk(instancesMtx_);
        auto it = instances_.find(instanceId);
        if (it == instances_.end() || it->second == nullptr) {
            return MSERR_INSTANCE_NOT_FOUND;
        }
        ownerUid = it->second->GetInfo().ownerUid;
    }

    if (ownerUid != std::to_string(callerUid)) {
        int32_t ret = CheckManagePermission(callerUid, ownerUid);
        if (ret != MSERR_OK) {
            MEDIA_LOGI("[MDK-0204] register event perm denied inst=%d caller=%d owner=%s",
                instanceId, callerUid, ownerUid.c_str());
            return ret;
        }
    }
    MEDIA_LOGI("[MDK-0204] register event inst=%d caller=%d", instanceId, callerUid);
    return MSERR_OK;
}

void MediaService::SetEventSender(const std::function<void(const MessageParcel&)>& sender)
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    eventSender_ = sender;
    instanceNotifier_ = sender;
}

int32_t MediaService::DetachInstance(int32_t instanceId)
{
    std::lock_guard<std::mutex> lk(instancesMtx_);
    auto it = instances_.find(instanceId);
    if (it == instances_.end()) {
        return MSERR_INSTANCE_NOT_FOUND;
    }
    instances_.erase(it);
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