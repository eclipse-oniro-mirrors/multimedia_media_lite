#ifndef OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_RECORDER_LITE_INSTANCE_H
#define OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_RECORDER_LITE_INSTANCE_H

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "i_instance.h"
#include "media_thread.h"
#include "message_parcel.h"
#include "recorder_engine.h"

namespace OHOS {
namespace Media {

class AVRecorderLiteInstance : public IRecorderInstance {
public:
    AVRecorderLiteInstance(int32_t id, const std::string& ownerUid, bool isBackground,
                           const std::string& ownerBundleName = "");
    ~AVRecorderLiteInstance() override;

    using IRecorderInstance::GetRecordingInfo;
    using IRecoddingInfoProvider::GetRecordingInfo;

    int32_t Start() override;
    int32_t Stop() override;
    InstanceInfo GetInfo() const override;
    bool IsBackground() const override;

    int32_t SetAudioProfile(AudioCaptureSourceType type) override;
    int32_t SetVideoProfile(AudioCaptureSourceType type, const VideoCaptureProfil& profile) override;
    int32_t SetMediaInfo(const std::vector<AVMetadataItem>& info) override;
    int32_t SetFileOutputProfile(const AVFileOutputProfile& profile) override;

    int32_t SetAudioSource(AudioCaptureSourceType source) override;
    int32_t SetVideoSource(VideoCaptureSourceType source) override;
    int32_t SetVideoProfile(const VideoCaptureProfile& profile) override;
    int32_t SetFileFormat(MediaFileFormat format) override;

    int32_t Prepare() override;
    std::string GetSurface() override;
    std::shared_ptr<Surface> GetSurfacePtr() override;
    int32_t StartRecorder() override;
    int32_t StopRecorder() override;
    int32_t Reset() override;

    void CheckMaxDuration() override;
    int32_t GetRecordingInfo(AVRecordingInfo& outInfo) const override;
    int32_t GetRecordingInfo(RecordingInfo& outInfo) override;
    void SetOwnerBundleName(const std::string& bundleName) override;
    std::string GetOutputPath() const override;
    int32_t GetElapsedMs() const override;
    int32_t GetMaxDurationMs() const override;
    int32_t GetFragmentIntervalMs() const override;
    int32_t SetRecorderCallback(const std::shared_ptr<RecorderCallback>& cb) override;
    void NotifyLeaveBeforeRelease() override;

    int32_t SetEventNotifier(const std::function<void(const MessageParcel&)>& notifier) override;

private:
    struct AsyncCmd {
        enum Type : int32_t { PREPARE = 0, START = 1, STOP = 2, RESET = 3 };
        Type type = PREPARE;
        bool block = true;
    };

    class CmdThread : public MediaThread {
    public:
        explicit CmdThread(AVRecorderLiteInstance& owner) : owner_(owner) {}

    protected:
        void Run() override
        {
            owner_.CmdLoop();
        }

    private:
        AVRecorderLiteInstance& owner_;
    };

    bool HasVideo() const;
    MediaFileFormat ResolveFileFormat() const;
    int32_t ConfigureVideo();
    int32_t ConfigureAudio(MediaFileFormat format);
    int32_t ConfigureOutput(MediaFileFormat format);
    void ReleaseEngine();
    void OnEngineInfo(int32_t infoCode, int32_t extra);
    void OnEngineSegment(int32_t code, const std::string& path);
    int32_t OnProvideSegmentFd(const std::string& path, int32_t& fd);

    bool EnqueueCmdLocked(const AsyncCmd& cmd);
    void NotifyStateChangeLocked();
    void NotifyErrorLocked(int32_t errorType, int32_t errorCode, const std::string& detail);
    void WaitPrepareDoneLocked(std::unique_lock<std::mutex>& lk);
    void FinishStopLocked();

    void CmdLoop();
    void StopCmdThread();
    int32_t ExecutePrepare();
    bool DetectReprepareLocked() const;
    bool ShouldSkipPrepare() const;
    int32_t CreateEngineLocked();
    int32_t ReplayConfigLocked(bool hasVideo, MediaFileFormat format);
    int32_t PrepareEngineAndSurface(std::unique_lock<std::mutex>& lk);
    int32_t FinishPrepareLocked(int32_t ret, bool hasVideo, MediaFileFormat format);
    int32_t ExecuteStart();
    int32_t ExecuteStop();
    int32_t ExecuteReset();
    int64_t NowMs() const;
    int64_t RecordingTimeLocked() const;

    int32_t id_ = 0;
    std::string ownerUid_;
    std::string ownerBundleName_;
    bool isBackground_ = false;
    AVRecorderLiteState state_ = AVRecorderLiteState::IDLE;

    AudioCaptureSourceType audioSourceType_ = AUDIO_CAPTRUE_SOURCE_NONE;
    VideoCaptureSourceType videoSourceType_ = VIDEO_CAPTRUE_SOURCE_NONE;
    VideoCaptureProfile videoProfile_;
    MediaFileFormat fileFormat_ = FORMAT_DEFAULT;
    AVFileOutputProfile outputProfile_;
    std::vector<AVMetadataItem> mediaInfo_;

    std::unique_lock<IRecorderEngine> impl_;
    std::shared_ptr<Surface> surface_;
    int32_t videoSourceId_ = -1;
    int32_t audioSourceId_ = -1;
    int64_t startTsMs_ = 0;
    int64_t lastRecordingMs_ = 0;
    bool enginePrepared_ = false;
    bool engineStarted_ = false;
    bool preparePending_ = false;
    bool startPending_ = false;
    bool stopPending_ = false;
    bool freshSession_ = false;
    mutable std::mutex mutex_;

    std::condition_variable prepareCv_;
    bool prepareDone_ = true;

    static constexpr size_t CMD_QUEUE_CAPACITY = 8;
    std::deque<AsyncCmd> cmdQueue_;
    std::mutex cmdMtx_;
    std::condition_variable cmdCv_;
    std::unique_ptr<CmdThread> cmdThread_;
    bool cmdQuit_ = false;

    std::function<void(const MessageParcel&)> eventNotifier_;
    int32_t lastErrorType_ = -1;
    int64_t lastErrorTsMs_ = 0;
};

}
}

#endif
