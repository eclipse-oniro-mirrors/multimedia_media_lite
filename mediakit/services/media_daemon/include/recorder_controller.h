#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_RECORDER_CONTROLLER_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_RECORDER_CONTROLLER_H

#include <cstdint>
#include <vector>

#include "media_service.h"
#include "recording_listener_registry.h"

namespace OHOS {
namespace Media {

class RecorderController {
public:
    explicit RecorderController(RecordingListenerRegistry& registry);

    int32_t QueryRecordingInfo(int32_t callerUid, std::vector<RecordingInfo>& outInfos);

    int32_t Subscribe(int32_t callerUid);
    int32_t Unsubscribe(int32_t callerUid);

    bool  HasGlobalSubscribers() const { return registry_.HasSubscribers(); }

    int32_t CheckManageMediaPermission(int32_t callerUid);

private:
    RecordingListenerRegistry& registry_;
};

} // namespace Media
} // namespace OHOS

#endif OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_RECORDER_CONTROLLER_H