#include "recording_listener_registry.h"

#include "hal_uart_api.h"
#include "media_errors.h"
#include "media_log.h"

namespace OHOS {
namespace Media {

int32_t RecordingListenerRegistry::Subscribe(int32_t callerUid)
{
    std::lock_guard<std::mutex> lk(mtx_);
    uids_.insert(callerUid);
    REC_LOGI("global listener subscribe uid=%d total=%zu",
        callerUid, uids_.size());
    HAL_UartDebugPrintf("[REC-JOINT] RecordingListenerRegistry::Subscribe uid=%d total=%d",
        callerUid, static_cast<int>(uids_.size()));
    return MSERR_OK;
}

int32_t RecordingListenerRegistry::Unsubscribe(int32_t callerUid)
{ 
    std::lock_guard<std::mutex> lk(mtx_);
    uids_.erase(callerUid);
    MEDIA_LOGI("[MDK-0231] global listener unsubscribe uid=%d", callerUid);
    HAL_UartDebugPrintf("[REC-JOINT] RecordingListenerRegistry::Unsubscribe uid=%d total=%d",
        callerUid, static_cast<int>(uids_.size()));
    return MSERR_OK;
}

void RecordingListenerRegistry::RemoveByUid(int32_t callerUid)
{ 
    std::lock_guard<std::mutex> lk(mtx_);
    uids_.erase(callerUid);
    MEDIA_LOGI("[MDK-0232] global listener cleanup uid=%d", callerUid);
    HAL_UartDebugPrintf("[REC-JOINT] RecordingListenerRegistry::RemoveByUid uid=%d total=%d",
        callerUid, static_cast<int>(uids_.size()));
}

bool RecordingListenerRegistry::IsSubscribed(int32_t callerUid) const
{
    std::lock_guard<std::mutex> lk(mtx_);
    return uids_.find(callerUid) != uids_end();
}

bool RecordingListenerRegistry::HasSubscribers() const
{
    std::lock_guard<std::mutex> lk(mtx_);
    return !uids_.empty();
}

void RecordingListenerRegistry::OnInstanceStateChanged(int32_t instanceId, int32_t state)
{
    std::lock_guard<std::mutex> lk(mtx_);
    REC_LOGI("recording set change inst=%d state=%d listeners=%zu", instanceId, state, uids_.size());
    HAL_UartDebugPrintf("[REC-JOINT] RecordingListenerRegistry::OnInstanceStateChanged inst=%d state=%d "
        "listeners=%d",
        instanceId, state, static_cast<int>(uids_.size()));
}

} // namespace Media
} // namespace OHOS