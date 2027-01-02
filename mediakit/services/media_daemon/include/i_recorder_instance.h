#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DEMAIN_I_RECORDER_INSTANCE_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_MEDIA_DEMAIN_I_RECORDER_INSTANCE_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include  "i_instance.h"
#include  "i_recording_info_provider.h"
#include  "message_parcel.h"

namespace OHOS {
namespace Media {

class IRecorderInstance : public IInstance, public IRecordingInfoProvider {
public:
    ~IRecorderInstance() override = default;
    IRecorderInstance* AsRecorder() override { return this; }
    virtual int32_t SetAudioProfile(AudioCaptureSourceType type) = 0;
    virtual int32_t SetVideoProfile(VideoCaptureSourceType type, const VideoCaptureProfile& profile) = 0;
    virtual int32_t SetMediaInfo(const std::vector<AVMetadataItem>& info) = 0;
    virtual int32_t SetFileOutputProfile(const AVFileOutputProfile& profile) = 0;

    virtual int32_t SetAudioSource(AudioCaptureSourceType source) = 0;
    virtual int32_t SetVideoSource(VideoCaptureSourceType source) = 0;
    virtual int32_t SetVideoProfile(const VideoCaptureProfile& profile) = 0;
    virtual int32_t SetFileFormat(MediaFileFormat format) = 0;

    virtual int32_t Prepare() = 0;
    virtual std::string GetSurface() = 0;
    virtual std::shared_ptr<Surface> GetSurfacePtr() = 0;
    virtual int32_t StartRecorder() = 0;
    virtual int32_t StopRecorder() = 0;
    virtual int32_t Reset() = 0;

    virtual void CheckMaxDuration() = 0;
    
    using IRecordingInfoProvider::GetRecordingInfo;
    virtual int32_t GetRecordingInfo(RecordingInfo& outInfo) const = 0;
    virtual void SetOwnerBundleName(std::string& bundleName) = 0;
    virtual std::string GetOutputPath() const = 0;
    virtual int32_t GetElapsedMs() const = 0;
    virtual int32_t GetMaxDuration() const = 0;
    virtual int32_t GetFramentIntervalMs() const = 0;
    virtual int32_t SetRecorderCallback(const std::shared_ptr<RecorderCallback>& cb) = 0;

    virtual int32_t SetEventNotifier(const std::function<void(const MessageParcel&)>& notifier) = 0;

    virtual void NotifyLeaveBeforeRelease() {}
};

} // namespace media
} // namespace OHOS

#endif