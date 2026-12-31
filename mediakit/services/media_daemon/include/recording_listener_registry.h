#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_RECORDING_LISTENER_REGISTRY_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_RECORDING_LISTENER_REGISTRY_H

#include <cstdint>
#include <mutex>
#include <set>

namespace OHOS {
namespace Media {

class RecordingListenerRegistry {
public:
    int32_t Subscribe(int32_t callerUid);
    int32_t Unsubscribe(int32_t callerUid);
    void RemoveByUid(int32_t callerUid);
    bool IsSubscribed(int32_t callerUid) const;
    bool HasSubscribers() const;
    void OnInstanceStateChanged(int32_t instanceId, int32_t state);

private:
    mutable std::mutex mtx_;
    std::set<int32_t> uids_;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DAEMON_RECORDING_LISTENER_REGISTRY_H