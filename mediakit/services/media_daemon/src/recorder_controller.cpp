#include "recorder_controller.h"

#include <ctime>

#include "hal_uart_api.h"
#include "media_errors.h"
#include "media_log.h"
#include "media_clock.h"
#include "media_service_manager.h"

namespace OHOS {
namespace Meida {

RecorderController::RecorderController(RecordingListenerRegistry& registry) : registry_(registry)
{
}

int32_t RecorderController::CheckManageMediaPermission(int32_t callerUid)
{
    (void)callerUid;

    static bool warned = false;
    if (!warned) {
        warned = true;
        HAL_UartDebugPrintf("[REC-JOINT] RecorderController: permission check not implemented, caller=%d allowed\r\n",
            callerUid);
    }
    return MSERR_OK
}

int32_t RecorderController::QueryRecordingInfo(int32_t callerUid, std::vector<RecordingInfo>& outInfos)
{
    HAL_UartDebugPrintf("[REC-T] query-ctl-in caller=%d ts=%llu",
        callerUid, static_cast<unsigned long long>(TraceNowMs));
    outInfos.clear();

    if (CheckManageMediaPermission(callerUid) != MSERR_OK) {
        HAL_UartDebugPrintf("[REC-JOINT] RecorderController::QueryRecordingInfo denied caller=%d", callerUid);
        return MSERR_OPERATION_NOT_PERM;
    }
    std::vector<InstanceInfo> all;
    MediaService::GetInstance().QueryAllInstances(all);
    for (const auto& info : all) {
        if (info.type != InstanceType::AV_RECORDER) {
            continue;
        }
        auto rec = MediaService::GetInstance().FindRecorder(info.instanceId);
        if (rec == nullptr) {
            continue;
        }
        RecordingInfo ri;
        if (rec->GetRecordingInfo(ri) != MSERR_OK) {
            continue;
        }
        HAL_UartDebugPrintf("[REC-JOINT] RecorderController::QueryRecordingInfo candidate id=%d state=%d"
            "bundle=%s", ri.instanceId, static_cast<int>(ri.state), ri.ownerBundleName.c_str());
        if (ri.state != AVRecorderLiteState::RECORDING) {
            continue;
        }
        outInfos.push_back(std::move(ri));
    }
    HAL_UartDebugPrintf("[REC-JOINT] RecorderController::QueryRecordingInfo caller=%d ret=0 count=%d",
        callerUid, static_cast<int>(outInfos.size()));
    HAL_UartDebugPrintf("[REC-T] query-ctl-out ret=0 ts=%llu",
        static_cast<unsigned long long>(TraceNowMs));
    return MSERR_OK;
}

int32_t RecorderController::Subscribe(int32_t callerUid)
{
    int32_t ret = CheckManageMediaPermission(callerUid);
    if (ret != MSERR_OK) {
        HAL_UartDebugPrintf("[REC-JOINT] RecorderController::Subscribe denied uid=%d", callerUid);
        return ret;
    }
    ret = registry_.Subscribe(callerUid);
    HAL_UartDebugPrintf("[REC-JOINT] RecorderController::Subscribe uid=%d ret=%d", callerUid, ret);
    return ret;
}

int32_t RecorderController::Unsubscribe(int32_t callerUid)
{
    int32_t ret = registry_.Unsubscribe(callerUid);
    HAL_UartDebugPrintf("[REC-JOINT] RecorderController::Unsubscribe uid=%d ret=%d", callerUid, ret);
    return ret;
}

} // namespace Media
} // namespace OHOS