#include "av_recorder_lite_instance.h"

#include <chrono>
#include <cerrno>
#include <ctime>
#include <cstdlib>

#include <fcntl.h>
#include <climits>
#include <unistd.h>

#include "media_errors.h"
#include "media_log.h"
#include "media_clock.h"
#include "hal_uart_api.h"
#include "recorder_codec.h"

extern "C" void MediaEventProduceProbe(uint64_t timestampMs) __attribute__ ((weak));

namespace OHOS {
namespace Media {

namespace {
constexpr int32_t MP3_SAMPLE_RATE = 16000;
constexpr int32_t MP3_CHANNELS = 1;
constexpr int32_t AAC_SAMPLE_RATE = 16000;
constexpr int32_t AAC_CHANNELS = 1;
constexpr int32_t PREPARE_WAIT_TIMEOUT_MS = 500;
constexpr int64_t ERROR_REPORT_WINDOW_MS = 100;
constexpr size_t CMD_DISPATCH_STACK_SIZE = 16 * 1024;

std::string BaseName(const std::string& path)
{
    auto pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

} // namespace

AVRecorderLiteInstance::AVRecorderLiteInstance(int32_t id, const std::string& ownerUid, bool isBackground,
                                               const std::string& ownerBundleName = "")
    : id_(id), ownerUid_(ownerUid), ownerBundleName_(ownerBundleName),
      isBackground_(isBackground), state_(AVRecorderLiteState::IDLE)
{
    REC_LOGI("[INST] ctor enter id=%d", id);
    cmdThread_ = std::make_unique<CmdThread>(*this);
    cmdThread_->SetName("Media_CmdDisp");
    cmdThread_->SetStackSize(CMD_DISPATCH_STACK_SIZE);
    if (cmdThread_->Start() != MSERR_OK) {
        REC_LOGE("[INST] cmd dispatch thread start fail id=%d", id);
        cmdThread_.reset();
    } else {
        REC_LOGI("[INST] cmd thread started id=%d", id);
    }
}

AVRecorderLiteInstance::~AVRecorderLiteInstance() override
{
    StopCmdThread();
    std::lock_guard<std::mutex> lk(mutex_);
    if (impl_ != nullptr) {
        if (engineStarted_) {
            impl_->Stop(true);
        }
        engineStarted_ = false;
        ReleaseEngine();
    }
}

int32_t AVRecorderLiteInstance::Start()
{
    return StartRecorder();
}

int32_t AVRecorderLiteInstance::Stop()
{
    return StopRecorder();
}

bool AVRecorderLiteInstance::IsBackground() const
{
    return videoSourceType_ == VIDEO_CAPTRUE_SOURCE_YUV ||
           videoSourceType_ == VIDEO_CAPTRUE_SOURCE_ES;
}

MediaFileFormat AVRecorderLiteInstance::ResolveFileFormat() const
{
    if (outputProfile_.outputFormat != FORMAT_DEFAULT) {
        return outputProfile_.outputFormat;
    }
    if (fileFormat_ != FORMAT_DEFAULT) {
        return fileFormat_;
    }
    return FORMAT_MPEG_4;
}

int32_t AVRecorderLiteInstance::SetAudioSource(AudioCaptureSourceType source)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (preparePending_ || (state_ != AVRecorderLiteState::IDLE &&
        state_ != AVRecorderLiteState::COMPLETED)) {
        return MSERR_ILLEGAL_STATE;
    }
    if (source != AUDIO_CAPTRUE_SOURCE_MIC && source != AUDIO_CAPTRUE_SOURCE_NONOE) {
        return MSERR_INVALID_VAL;
    }
    audioSourceType_ = source;
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::SetAudioProfile(AudioCaptureSourceType type)
{
    return SetAudioSource(type);
}

int32_t AVRecorderLiteInstance::SetVideoSource(VideoCaptureSourceType source)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (preparePending_ || (state_ != AVRecorderLiteState::IDLE &&
        state_ != AVRecorderLiteState::COMPLETED)) {
        return MSERR_ILLEGAL_STATE;
    }
    if (source != VIDEO_CAPTRUE_SOURCE_NONE && source != VIDEO_CAPTRUE_SOURCE_YUV &&
        source != VIDEO_CAPTRUE_SOURCE_ES) {
        return MSERR_INVALID_VAL;
    }
    videoSourceType_ = source;
    return MSERR_OK;
}
int32_t AVRecorderLiteInstance::SetVideoProfile(const VideoCaptureProfile& profile)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (preparePending_ || (state_ != AVRecorderLiteState::IDLE &&
        state_ != AVRecorderLiteState::COMPLETED)) {
        return MSERR_ILLEGAL_STATE;
    }
    if (profile.bitrate < 0 || profile.framerate < 0 ||
        profile.width < 0 || profile.height < 0) {
        return MSERR_INVALID_VAL;
    }
    videoProfile_ = profile;
    return MSERR_OK;
}
int32_t AVRecorderLiteInstance::SetVideoProfile(AudioCaptureSourceType type,
                                                const VideoCaptureProfil& profile)
{
    int32_t ret = SetVideoSource(type);
    if (ret != MSERR_OK) {
        return ret;
    }
    return SetVideoProfile(profile);
}

int32_t AVRecorderLiteInstance::SetFileFormat(MediaFileFormat format)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (preparePending_ || (state_ != AVRecorderLiteState::IDLE &&
        state_ != AVRecorderLiteState::COMPLETED)) {
        return MSERR_ILLEGAL_STATE;
    }
    if (format == FORMAT_AMR) {
        MEDIA_LOGE("[MDK-0180] AMR output format unsupported id=%d", id_);
        return MSERR_RECORDER_UNSUPPORTED_FORMAT;
    }
    if (format != FORMAT_MPEG_4 && format != FORMAT_MP3) {
        return MSERR_INVALID_VAL;
    }
    fileFormat_ = format;
    outputProfile_.outputFormat = static_cast<OutputFormatType>(format);
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::SetMediaInfo(const std::vector<AVMetadataItem>& info)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (preparePending_ || (state_ != AVRecorderLiteState::IDLE &&
        state_ != AVRecorderLiteState::COMPLETED)) {
        return MSERR_ILLEGAL_STATE;
    }
    mediaInfo_ = info;
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::SetFileOutputProfile(const AVFileOutputProfile& profile)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (preparePending_ || (state_ != AVRecorderLiteState::IDLE &&
        state_ != AVRecorderLiteState::COMPLETED)) {
        return MSERR_ILLEGAL_STATE;
    }
    if (profile.outputPath.empty() && outputProfile_.outputPath.empty() &&
        profile.outputFormat == FORMAT_DEFAULT) {
        return MSERR_INVALID_VAL;
    }
    if (profile.outputFormat == FORMAT_AMR) {
        MEDIA_LOGE("[MDK-0181] AMR output profile unsupported id=%d", id_);
        return MSERR_RECORDER_UNSUPPORTED_FORMAT;
    }
    if (profile.outputFormat != FORMAT_DEFAULT &&
        profile.outputFormat != FORMAT_MPEG_4 && profile.outputFormat != FORMAT_MP3) {
        return MSERR_INVALID_VAL;
    }
    // Merge into
    // incoming
    if (!profile.outputPath.empty()) {
        outputProfile_.outputPath = profile.outputPath;
    }
    if (profile.outputFormat != FORMAT_DEFAULT) {
        outputProfile_.outputFormat = profile.outputFormat;
        fileFormat_ = profile.outputFormat;
    }
    if (profile.maxDurationMs > 0) {
        outputProfile_.maxDurationMs = profile.maxDurationMs;
    } else if (profile.maxDurationMs < 0) {
        outputProfile_.maxDurationMs = 0;
    }
    if (profile.segmentIntervalMs > 0) {
        outputProfile_.segmentIntervalMs = profile.segmentIntervalMs;
    } else if (profile.segmentIntervalMs < 0) {
        outputProfile_.segmentIntervalMs = 0;
    }
    REC_LOGI("output profile merged id=%d fmt=%d pathLen=%d maxDur=%d",
                id_, static_cast<int32_t>(outputProfile_.outputFormat),
                static_cast<int32_t>(outputProfile_.outputPath.size()),
                outputProfile_.maxDurationMs);
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::ConfigureVideo()
{
    int32_t sourceType = (videoSourceType_ == VIDEO_CAPTRUE_SOURCE_ES)
                             ? RECORDER_VIDEO_SOURCE_SURFACE_ES
                             : RECORDER_VIDEO_SOURCE_SURFACE_YUV;
    int32_t ret = impl_->SetVideoSource(sourceType, videoSourceId_);
    if (ret != MSERR_OK) {
        return ret;
    }
    ret = impl_->SetVideoEncoder(videoSourceId_, RECORDER_VIDEO_CODEC_H264);
    if (ret != MSERR_OK) {
        return ret;
    }
    if (videoProfile_.width > 0 && videoProfile_.height > 0) {
        ret = impl_->SetVideoSize(videoSourceId_, videoProfile_.width, videoProfile_.height);
        if (ret != MSERR_OK) {
            return ret;
        }
    }
    if (videoProfile_.framerate > 0) {
        ret = impl_->SetVideoFrameRate(videoSourceId_, videoProfile_.framerate);
        if (ret != MSERR_OK) {
            return ret;
        }
    }
    if (videoProfile_.bitrate > 0) {
        ret = impl_->SetVideoEncodingBitRate(videoSourceId_, videoProfile_.bitrate);
    }
    return ret;
}

int32_t AVRecorderLiteInstance::ConfigureAudio(MediaFileFormat format)
{
    int32_t ret = impl_->SetAudioSource(RECORDER_AUDIO_SOURCE_MIC, audioSourceId_);
    if (ret != MSERR_OK) {
        return ret;
    }
    if (format == FORMAT_MP3) {
        ret = impl_->SetAudioEncoder(audioSourceId_, RECORDER_AUDIO_CODEC_MP3);
        if (ret != MSERR_OK) {
            return ret;
        }
        ret = impl_->SetAudioSampleRate(audioSourceId_, MP3_SAMPLE_RATE);
        if (ret != MSERR_OK) {
            return ret;
        }
        return impl_->SetAudioChannels(audioSourceId_, MP3_CHANNELS);
    }
    ret = impl_->SetAudioEncoder(audioSourceId_, RECORDER_AUDIO_CODEC_AAC_LC);
    if (ret != MSERR_OK) {
        return ret;
    }
    ret = impl_->SetAudioSampleRate(audioSourceId_, AAC_SAMPLE_RATE);
    if (ret != MSERR_OK) {
        return ret;
    }
    return impl_->SetAudioChannels(audioSourceId_, AAC_CHANNELS);
}

int32_t AVRecorderLiteInstance::ConfigureOutput(MediaFileFormat format)
{
    int32_t engineFormat = (format == FORMAT_MP3) ? RECORDER_OUTPUT_FORMAT_MP3
                                                  : RECORDER_OUTPUT_FORMAT_MPEG_4;
    int32_t ret = impl_->SetOutputFormat(engineFormat);
    if (ret != MSERR_OK) {
        return ret;
    }
    ret = impl_->SetOutputPath(outputProfile_.outputPath);
    if (ret != MSERR_OK) {
        return ret;
    }
    if (outputProfile_.maxDurationMs > 0) {
        ret = impl_->SetMaxDurationMs(outputProfile_.maxDurationMs);
        if (ret != MSERR_OK) {
            return ret;
        }
    }
    if (outputProfile_.segmentIntervalMs > 0) {
        ret = impl_->SetSegmentIntervalMs(outputProfile_.segmentIntervalMs);
    }
    return ret;
}

int32_t AVRecorderLiteInstance::Prepare()
{
    std::unique_lock<std::mutex> lk(mutex_);
    if (preparePending_ || (state_ != AVRecorderLiteState::IDLE &&
        state_ != AVRecorderLiteState::COMPLETED)) {
        return MSERR_ILLEGAL_STATE;
    }
    if (outputProfile_.outputPath.empty()) {
        return MSERR_RECORDER_INVALID_CONFIG;
    }
    if (audioSourceType_ == AUDIO_CAPTRUE_SOURCE_NONE && !HasVideo()) {
        return MSERR_RECORDER_INVALID_CONFIG;
    }
    bool hasVideo = HasVideo();
    MediaFileFormat format = ResolveFileFormat();
    if (format == FORMAT_AMR) {
        MEDIA_LOGE("[MDK-0182] AMR output format unsupported id=%d", id_);
        return MSERR_RECORDER_UNSUPPORTED_FORMAT;
    }
    if (format == FORMAT_MP3 && hasVideo) {
        return MSERR_RECORDER_UNSUPPORTED_FORMAT;
    }
    if (format == FORMAT_MPEG_4 && !hasVideo &&
        audioSourceType_ != AUDIO_CAPTRUE_SOURCE_MIC) {
        return MSERR_RECORDER_UNSUPPORTED_FORMAT;
    }
    if (outputProfile_.maxDurationMs > 0 && outputProfile_.segmentIntervalMs > 0) {
        REC_LOGI("maxDurationMs and segmentIntervalMs are exclusive id=%d", id_);
        return MSERR_INVALID_VAL;
    }
    // SR
    //
    //
    //
    if (outputProfile_.maxDurationMs < 0 ||
        (outputProfile_.maxDurationMs == 0 && outputProfile_.segmentIntervalMs <= 0)) {
        REC_LOGI("[MDK-0190] invalid maxDurationMs=%d segmentIntervalMs=%d id=%d",
                   outputProfile_.maxDurationMs, outputProfile_.segmentIntervalMs, id_);
        return MSERR_INVALID_VAL;
    }
    prepareDone_ = false;
    //
    //
    preparePending_ = true;
    freshSession_ = true;
    REC_LOGI("recorder prepare accepted id=%d video=%d format=%d",
               id_, hasVideo ? 1 : 0, static_cast<int32_t>(format));
    return MSERR_OK;
}

std::string AVRecorderLiteInstance::GetSurface()
{
    std::unique_lock<std::mutex> lk(mutex_);
    REC_LOGI("[GSURF-INST] get surface enter id=%d state=%d preparedDone=%d",
        id_, static_cast<int32_t>(state_), preparedDone_ ? 1 : 0);
    if (!preparePending_ && state_ != AVRecorderLiteState::PREPARED &&
        state_ != AVRecorderLiteState::RECORDING) {
        return MSERR_ILLEGAL_STATE;
    }
    //
    //
    //
    const auto waitBegin = std::chrono::steady_clock::now();
    WaitPrepareDoneLocked(lk);
    const int64_t waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - waitBegin).count();
    if (surface_ == nullptr || !enginePrepared_) {
        REC_LOGE("[GSURF-INST] get surface null after wait id=%d state=%d preparedDone=%d waitMs=%lld",
            id_, static_cast<int32_t>(state_), preparedDone_ ? 1 : 0,
            static_cast<long long>(waitMs));
        return std::string();
    }
    REC_LOGI("[GSURF-INST] get surface ok id=%d uniqueId=%llu waitMs=%lld",
        id_, static_cast<unsigned long long>(surface_->GetUniqueId()),
        static_cast<long long>(waitMs));
    return std::to_string(surface_->GetUniqueId());
}

std::shared_ptr<Surface> AVRecorderLiteInstance::GetSurfacePtr()
{
    std::unique_lock<std::mutex> lk(mutex_);
    if (!preparePending_ && state_ != AVRecorderLiteState::PREPARED &&
        state_ != AVRecorderLiteState::RECORDING) {
        return nullptr;
    }
    WaitPrepareDoneLocked(lk);
    return surface_;
}

int32_t AVRecorderLiteInstance::StartRecorder()
{
    std::unique_lock<std::mutex> lk(mutex_);
    if (preparePending_) {
        WaitPrepareDoneLocked(lk);
    }
    if (state_ != AVRecorderLiteState::PREPARED) {
        REC_LOGW("[INST] start rejected id=%d state=%d", id_, static_cast<int32_t>(state_));
        return MSERR_ILLEGAL_STATE;
    }
    if (!EnqueueCmdLocked(AsyncCmd{AsyncCmd::START, true})) {
        REC_LOGE("cmd queue full, start rejected id=%d", id_);
        return MSERR_INTERNAL;
    }
    startPending_ = true;
    REC_LOGI("recorder start accepted id=%d", id_);
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::StopRecorder()
{
    std::unique_lock<std::mutex> lk(mutex_);
    if (state_ == AVRecorderLiteState::COMPLETED) {
        return MSERR_OK;
    }
    if (state_ != AVRecorderLiteState::RECORDING && state_ != AVRecorderLiteState::ERROR &&
        !startPending_) {
        return MSERR_ILLEGAL_STATE;
    }
    if (!EnqueueCmdLocked(AsyncCmd{AsyncCmd::STOP, true})) {
        REC_LOGE("cmd queue full, stop rejected id=%d", id_);
        return MSERR_INTERNAL;
    }
    if (startTsMs_ != 0) {
        lastRecordingMs_ = NowMs() - startTsMs_;
    }
    startTsMs_ = 0;
    stopPending_ = true;
    REC_LOGI("recorder stop accepted id=%d elapsed=%lld", id_,
        static_cast<long long>(lastRecordingMs_));
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::Reset()
{
    std::unique_lock<std::mutex> lk(mutex_);
    if (!preparePending_ && state_ != AVRecorderLiteState::RECORDING &&
        state_ != AVRecorderLiteState::PREPARED&& state_ != AVRecorderLiteState::COMPLETED &&
        state_ != AVRecorderLiteState::ERROR) {
        return MSERR_ILLEGAL_STATE;
    }
    if (!EnqueueCmdLocked(AsyncCmd{AsyncCmd::RESET, true})) {
        REC_LOGE("cmd queue full, reset rejected id=%d", id_);
        return MSERR_INTERNAL;
    }
    //
    audioSourceType_ = AUDIO_CAPTRUE_SOURCE_NONE;
    videoSourceType_ = VIDEO_CAPTRUE_SOURCE_NONE;
    videoProfile_ = VideoCaptureProfile{};
    fileFormat_ = FORMAT_DEFAULT;
    outputProfile_ = AVFileOutputProfile{};
    mediaInfo_.clear();
    state_ = AVRecorderLiteState::IDLE;
    lastRecordingMs_ = 0;
    preparePending_ = false;
    startPending_ = false;
    stopPending_ = false;
    freshSession_ = false;
    REC_LOGI("recorder reset accepted id=%d", id_);
    NotifyStateChangeLocked();
    return MSERR_OK;
}
void AVRecorderLiteInstance::OnEngineInfo(int32_t infoCode, int32_t extra)
{
    std::unique_lock<std::mutex> lk(mutex_, std::try_to_lock);
    if (!lk.owns_lock()) {
        return;
    }
    if (infoCode < 0) {
        REC_LOGE("recorder engine async error id=%d code=%d", id_, extra);
        if (state_ == AVRecorderLiteState::RECORDING || state_ == AVRecorderLiteState::PREPARED ||
            preparePending_) {
            preparePending_ = false;
            NotifyErrorLocked(RECORDER_ERROR_WRITE_FILE_FAIL, extra, "engine async error");
        }
        return;
    }
    if (infoCode == RECORDER_ENGINE_INFO_SOURCE_ENDED) {
        MEDIA_LOGI("[INST] source ended, auto stop id=%d locked=%d\r\n",
                            id_, lk.owns_lock() ? 1 : 0);
        if (!lk.owns_lock()) {
            return;
        }
        MEDIA_LOGI("[MDK-0627] recorder source ended id=%d", id_);
        lk.unlock();
        StopRecorder();
        return;
    }
    if (infoCode == RECORDER_ENGINE_INFO_MAX_DURATION_REACHED) {
        return;
    }
    REC_LOGE("recorder max duration reached id=%d ms=%d", id_, extra);
    lk.unlock();
    StopRecorder();
}

void AVRecorderLiteInstance::OnEngineSegment(int32_t code, const std::string& path)
{
    std::unique_lock<std::mutex> lk(mutex_, std::try_to_lock);
    if (!lk.owns_lock()) {
        return;
    }
    if (eventNotifier_ == nullptr) {
        return;
    }
    REC_LOGI("recorder segment event id=%d code=%d path=%s",
                id_, code, path.c_str());
    InstanceEvent ev;
    ev.instanceId = id_;
    ev.type = "split";
    ev.code = code;
    ev.extra = path;
    MessageParcel evt;
    ev.msgId = MSG_RECORDER_EVENT_NOTIFY;
    ev.instanceId = id_;
    ev.result = MSERR_OK;
    ev.flag = 2;
    ev.payload = EncodeInstanceEvent(ev);
    eventNotifier_(ev);
}

int32_t AVRecorderLiteInstance::OnProvideSegmentFd(const std::string& path, int32_t& fd)
{
    if (path.empty() || path.size() > PATH_MAX) {
        return MSERR_INVALID_VAL;
    }
    fd = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0666);
    if (fd < 0) {
        REC_LOGE("client create output file fail pathLen=%d errno=%d",
            static_cast<int32_t>(path.size()), errno);
        return MSERR_INVALID_VAL;
    }
    REC_LOGI("client create output fd=%d path=%d", fd, path.c_str());
    return MSERR_OK;
}

void AVRecorderLiteInstance::ReleaseEngine()
{
    if (impl != nullptr) {
        impl->Reset();
        impl->Release();
        impl.reset();
    }
    surface_.reset();
    videoSourceId_ = -1;
    audioSourceId_ = -1;
    enginePrepared_ = false;
    engineStarted_ = false;
}

int64_t AVRecorderLiteInstance::NowMs() const
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

int32_t AVRecorderLiteInstance::GetElapsedMs() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (state_ != AVRecorderLiteState::RECORDING || startTsMs_ == 0) {
        return 0;
    }
    return static_cast<int32_t>(NowMs() - startTsMs_);
}

int64_t AVRecorderLiteInstance::RecordingTimeLocked() const
{
    if (state_ == AVRecorderLiteState::RECORDING || startTsMs_ != 0) {
        return NowMs() - startTsMs_;
    }
    if (state_ == AVRecorderLiteState::COMPLETED) {
        return lastRecordingMs_;
    }
    return 0;
}

std::string AVRecorderLiteInstance::GetOutputPath() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    return outputProfile_.outputPath;
}

int32_t AVRecorderLiteInstance::GetMaxDurationMs() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    return outputProfile_.maxDurationMs;
}

int32_t AVRecorderLiteInstance::GetFragmentIntervalMs() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    return outputProfile_.segmentIntervalMs;
}

void AVRecorderLiteInstance::CheckMaxDuration()
{
    int32_t maxDurationMs = 0;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (state_ != AVRecorderLiteState::RECORDING || outputProfile_.maxDurationMs <= 0) {
            return;
        }
        maxDurationMs = outputProfile_.maxDurationMs;
    }
    if (GetElapsedMs() >= maxDurationMs) {
        REC_LOGI("recorder max duration reached id=%d ms=%d", id_, maxDurationMs);
        StopRecorder();
    }
}

int32_t AVRecorderLiteInstance::GetRecordingInfo(AVRecordingInfo& outInfo) const
{
    std::lock_guard<std::mutex> lk(mutex_);
    std::string currentPath = outputProfile_.outputPath;
    if (impl_ != nullptr && !freshSession_) {
        std::string enginePath = impl_->GetCurrentOutputPath();
        if (!enginePath.empty()) {
            currentPath = enginePath;
        }
    }
    outInfo.instanceId = id_;
    outInfo.name = BaseName(currentPath);
    outInfo.path = currentPath;
    outInfo.state = state_;
    outInfo.recordingTime = RecordingTimeLocked();
    outInfo.maxDurationMs = outputProfile_.maxDurationMs;
    outInfo.fragmentIntervalMs = outputProfile_.segmentIntervalMs;
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::GetRecordingInfo(RecordingInfo& outInfo)
{
    std::lock_guard<std::mutex> lk(mutex_);
    outInfo.instanceId = id_;
    outInfo.ownerBundleName = ownerBundleName_;
    outInfo.state = state_;
    return MSERR_OK;
}

void AVRecorderLiteInstance::SetOwnerBundleName(const std::string& bundleName)
{
    std::lock_guard<std::mutex> lk(mutex_);
    ownerBundleName_ = bundleName;
}

InstanceInfo AVRecorderLiteInstance::GetInfo() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    InstanceInfo info;
    info.instanceId = id_;
    info.type = InstanceType::AV_RECORDER;
    info.ownerUid = ownerUid_;
    switch (state_) {
        case AVRecorderLiteState::RECORDING:
            info.state = static_cast<int32_t>(InstanceState::RUN);
            break;
        case AVRecorderLiteState::COMPLETED:
        case AVRecorderLiteState::ERROR:
            info.state = static_cast<int32_t>(InstanceState::STOPPED);
            break;
        default:
            info.state = static_cast<int32_t>(InstanceState::IDLE);
            break;
    }
    info.isBackground = isBackground_;
    info.outputPath = outputProfile_.outputPath;
    info.outputName = BaseName(outputProfile_.outputPath);
    info.elapsedMs = (state_ == AVRecorderLiteState::RECORDING && startTsMs_ != 0)
                         ? static_cast<int32_t>(NowMs() - startTsMs_) : 0;
    info.maxDurationMs = outputProfile_.maxDurationMs;
    info.fragmentIntervalMs = outputProfile_.segmentIntervalMs;
    return info;
}

int32_t AVRecorderLiteInstance::SetRecorderCallback(const std::shared_ptr<RecorderCallback>& cb)
{
    if (cb == nullptr) {
        return MSERR_INVALID_VAL;
    }
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::SetEventNotifier(const std::function<void(const MessageParcel&)>& notifier)
{
    std::lock_guard<std::mutex> lk(mutex_);
    eventNotifier_ = notifier;
    return MSERR_OK;
}

bool AVRecorderLiteInstance::EnqueueCmdLocked(const AsyncCmd& cmd)
{
    std::lock_guard<std::mutex> lk(cmdMtx_);
    if (cmdQuit_ || cmdQueue_.size() >= CMD_QUEUE_CAPACITY) {
        return false;
    }
    cmdQueue_.push_back(cmd);
    cmdCv_.notify_all();
    return true;
}

void AVRecorderLiteInstance::CmdLoop()
{
    REC_LOGI("[INST] cmd dispatch thread enter id=%d", id_);
    while (true) {
        AsyncCmd& cmd;
        {
            std::unique_lock<std::mutex> lk(cmdMtx_);
            cmdCv_.wait(lk, [this] { return cmdQuit_ || cmdQueue_.empty(); });
            if (cmdQuit_ && cmdQueue_.empty()) {
                break;
            }
            cmd = cmdQueue_.front();
            cmdQueue_.pop_front();
        }
        REC_LOGI("[INST] cmd pop id=%d type=%d", id_, static_cast<int32_t>(cmd.type));

        switch (cmd.type) {
            case AsyncCmd::PREPARE:
                ExecutePrepare();
                break;
            case AsyncCmd::START:
                ExecuteStart();
                break;
            case AsyncCmd::STOP:
                ExecuteStop();
                break;
            case AsyncCmd::RESET:
                ExecuteReset();
                break;
            default:
                break;
        }
        REC_LOGI("[INST] cmd done id=%d type=%d", id_, static_cast<int32_t>(cmd.type));
    }
    REC_LOGI("[INST] cmd dispatch thread exit id=%d", id_);
}

void AVRecorderLiteInstance::StopCmdThread()
{
    {
        std::lock_guard<std::mutex> lk(cmdMtx_);
        cmdQuit_ = true;
    }
    cmdCv_.notify_all();
    if (cmdThread_ != nullptr) {
        cmdThread_->join();
    }
}

bool AVRecorderLiteInstance::DetectReprepareLocked() const
{
    return impl_ != nullptr && enginePrepared_ && !engineStarted_;
}

bool AVRecorderLiteInstance::ShouldSkipPrepare() const
{
    return impl_ != nullptr && !preparePending_ && state_ == AVRecorderLiteState::COMPLETED ||
    state_ == AVRecorderLiteState::ERROR;
}


int32_t AVRecorderLiteInstance::CreateEngineLocked()
{
    impl_ = CreateRecorderEngine();
    REC_LOGI("[INST] engine create id=%d impl=%d video=%d format=%d",
        id_, impl_ != nullptr ? : 1 : 0, HasVideo() ? 1 : 0,
        static_cast<int32_t>(ResolveFileFormat()));
    if (impl_ == nullptr) {
        prepareDone_ = true;
        prepareCv_.notify_all();
        NotifyErrorLocked(RECORDER_ERROR_INTERNAL_OPERATION_FAIL, MSERR_NO_MEMORY,
                          "create recorder engine fail");
        return MSERR_NO_MEMORY;
    }
    impl_->SetRecorderCallback([this](int32_t infoCode, int32_t extra) {
        OnEngineInfo(infoCode, extra);
    });
    impl_->SetSegmentCallback([this](int32_t code, const std::string& path) {
        OnEngineSegment(code, path);
    });
    impl_->SetSegmentProvider([this](const std::string& path, int32_t& fd) {
        return OnProvideSegmentFd(path, fd);
    });
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::ReplayConfigLocked(bool hasVideo, MediaFileFormat format)
{
    int32_t ret = MSERR_OK;
    if (!mediaInfo_.empty()) {
        ret = impl->SetMediaInfo(mediaInfo_);
        REC_LOGI("[INST] set media info id=%d ret=%d", id_, ret);
    }
    if (ret == MSERR_OK && hasVideo) {
        ret = ConfigureVideo();
        REC_LOGI("[INST] configure video id=%d ret=%d", id_, ret);
    }
    if (ret == MSERR_OK && audioSourceType_ == AUDIO_CAPTRUE_SOURCE_MIC) {
        ret = ConfigureAudio(format);
        REC_LOGI("[INST] configure audio id=%d ret=%d", id_, ret);
    }
    if (ret == MSERR_OK) {
        ret = ConfigureOutput(format);
        REC_LOGI("[INST] configure output id=%d ret=%d", id_, ret);
    }
    return ret;
}

int32_t AVRecorderLiteInstance::PrepareEngineAndSurface(std::unique_lock<std::mutex>& lk)
{
    lk.unloick();
    REC_LOGI("[INST] engine impl prepare begin id=%d", id_);
    int32_t ret = impl_->Prepare();
    REC_LOGI("[INST] engine impl prepare end id=%d ret=%d", id_, ret);
    lk.lock();
    if (ret != MSERR_OK) {
        return ret;
    }
    if (!HasVideo()) {
        return MSERR_OK;
    }
    lk.unlock();
    surface_ = impl->GetSurface(videoSourceId_);
    lk.lock();
    if (surface_ == nullptr) {
        REC_LOGE("recorder get surface fail id=%d", id_);
        return MSERR_RECORDER_GET_SURFACE_FAIL;
    }
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::FinishPrepareLocked(int32_t ret, bool hasVideo,
                                                    MediaFileFormat format)
{
    REC_LOGI("[INST] prepare chain done id=%d ret=%d surface=%d",
        id_, ret, surface_ != nullptr ? 1 : 0);
    prepareDone_ = true;
    preparePending_ = false;
    prepareCv_.notify_all();
    if (ret != MSERR_OK) {
        REC_LOGE("recorder engine prepare fail id=%d ret=%d", id_, ret);
        ReleaseEngine();
        NotifyErrorLocked(RECORDER_ERROR_CREATE_FILE_FAIL, MSERR_RECORDER_PREPARE_FAIL,
                          "engine prepare fail");
        return MSERR_RECORDER_PREPARE_FAIL;
    }
    enginePrepared_ = true;
    state_ = AVRecorderLiteState::PREPARED;
    NotifyStateChangeLocked();
    REC_LOGE("recorder engine prepared id=%d video=%d format=%d pathLen=%d",
                id_, hasVideo ? 1 : 0, static_cast<int32_t>(outputProfile_.outputPath.size()));
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::ExecutePrepare()
{
    std::unique_lock<std::mutex> lk(mutex_);
    const bool reprepare = DetectReprepareLocked();
    if (!reprepare && ShouldSkipPrepare()) {
        REC_LOGI("[INST] prepare skip id=%d state=%d", id_, static_cast<int32_t>(state_));
        preparePending_ = false;
        prepareDone_ = true;
        prepareCv_.notify_all();
        return MSERR_ILLEGAL_STATE;
    }
    if (reprepare) {
        REC_LOGI("[INST] re-prepare keep engine+surface id=%d state=%d surfaceId=%llu",
            id_, static_cast<int32_t>(state_),
            surface_ != nullptr ? static_cast<unsigned long long>(surface_->GetUniqueId()) : 0ULL);
    }
    REC_LOGI("[INST] prepare enter id=%d state=%d reprepare=%d",
        id_, static_cast<int32_t>(state_), reprepare ? 1 : 0);
    const bool hasVideo = HasVideo();
    const MediaFileFormat format = ResolveFileFormat();
    if (!reprepare) {
        const int32_t createRet = CreateEngineLocked();
        if (createRet != MSERR_OK) {
            return createRet;
        }
    }
    int32_t ret = ReplayConfigLocked(hasVideo, format);
    if (ret == MSERR_OK) {
        ret = PrepareEngineAndSurface(lk);
    }
    return FinishPrepareLocked(ret, hasVideo, format);
}

int32_t AVRecorderLiteInstance::ExecuteStart()
{
    std::unique_lock<std::mutex> lk(mutex_);
    if (!startPending_ || impl == nullptr || !enginePrepared_) {
        REC_LOGW("[INST] start reject id=%d state=%d pending=%d", id_, static_cast<int32_t>(state_),
                 startPending_ ? 1 : 0);
        startPending_ = false;
        return MSERR_ILLEGAL_STATE;
    }
    startPending_ = false;
    REC_LOGI("[INST] engine start begin id=%d", id_);
    int32_t ret = impl->Start();
    REC_LOGI("[INST] engine start end id=%d ret=%d", id_, ret);
    if (ret != MSERR_OK) {
        NotifyErrorLocked(RECORDER_ERROR_INTERNAL_OPERATION_FAIL, MSERR_RECORDER_START_FAIL,
                          "engine start fail");
        return MSERR_RECORDER_START_FAIL;
    }
    engineStarted_ = true;
    startTsMs_ = NowMs();
    lastRecordingMs_ = 0;
    freshSession_ = false;
    state_ = AVRecorderLiteState::RECORDING;
    REC_LOGI("recorder engine started id=%d", id_);
    NotifyStateChangeLocked();
    return MSERR_OK;
}

void AVRecorderLiteInstance::FinishStopLocked(){
    stopPending_ = false;
    freshSession_ = false
    if (state_ == AVRecorderLiteState::IDLE) {
        REC_LOGI("[INST] stop finished after reset, keep idle id=%d", id_);
        return;
    }
    state_ = AVRecorderLiteState::COMPLETED;
    REC_LOGI("recorder stop completed id=%d", id_);
    NotifyStateChangeLocked();
}

int32_t AVRecorderLiteInstance::ExecuteStop()
{
    std::unique_lock<std::mutex> lk(mutex_);
    if (impl_ == nullptr) {
        FinishStopLocked();
        return MSERR_OK;
    }
    if (!engineStarted_) {
        REC_LOGI("[INST] stop finished after reset, keep idle id=%d", id_);
        ReleaseEngine();
        FinishStopLocked();
        return MSERR_OK;
    }
    REC_LOGI("[INST] engine stop begin id=%d", id_);
    int32_t ret = impl->Stop();
    REC_LOGI("[INST] engine stop end id=%d ret=%d", id_, ret);
    engineStarted_ = false;
    if (ret != MSERR_OK) {
        REC_LOGI("[INST] recorder engine stop fail id=%d ret=%d", id_, ret);
        NotifyErrorLocked(RECORDER_ERROR_INTERNAL_OPERATION_FAIL, MSERR_RECORDER_STOP_FAIL,
            "engine stop fail");
        FinishStopLocked();
        return MSERR_RECORDER_STOP_FAIL;
    }
    REC_LOGI("recorder engine stopped id=%d", id_);
    FinishStopLocked();
    return MSERR_OK;
}

int32_t AVRecorderLiteInstance::ExecuteReset()
{
    std::unique_lock<std::mutex> lk(mutex_);
    REC_LOGI("[INST] reset enter id=%d impl=%d started=%d",
        id_, impl_ != nullptr ? 1 : 0, engineStarted_ ? 1 : 0);
    int32_t ret = MSERR_OK;
    if (impl_ != nullptr) {
        engineStarted_ = false;
        REC_LOGI("[INST] reset release engine begin id=%d", id_);
        ReleaseEngine();
        REC_LOGI("[INST] reset release engine done id=%d", id_);
    }
    startTsMs_ = 0;
    if (state_ == AVRecorderLiteState::IDLE) {
        prepareDone_ = true;
        prepareCv_.notify_all();
    }
    REC_LOGI("recorder engine reset id=%d ret=%d", id_, ret);
    return ret;
}

void AVRecorderLiteInstance::WaitPrepareDoneLocked(std::unique_lock<std::mutex>& lk)
{
    if (prepareDone_) {
        return;
    }
    prepareCv_.wait_for(lk, std::chrono::milliseconds(PREPARE_WAIT_TIMEOUT_MS),
                        [this] { return prepareDone_; });
}

void AVRecorderLiteInstance::NotifyLeaveBeforeRelease()
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (state_ != AVRecorderLiteState::RECORDING &&
        state_ != AVRecorderLiteState::ERROR) {
        return;
    }
    HAL_UartDebugPrintf(
        "[REC-JOINT] AVRecorderLiteInstance::NotifyLeaveBeforeRelease id=%d state=%d",
        id_, static_cast<int>(state_));
    state_ = AVRecorderLiteState::COMPLETED;
    NotifyStateChangeLocked();
}

void AVRecorderLiteInstance::NotifyStateChangeLocked()
{
    if (eventNotifier_ == nullptr) {
        return;
    }
    AVRecordingInfo info;
    info.instanceId = id_;
    std::string currentPath = outputProfile_.outputPath;
    if (impl_ != nullptr && !freshSession_) {
        std::string enginePath = impl->GetCurrentOutputPath();
        if (!enginePath.empty()) {
            currentPath = enginePath;
        }
    }
    info.name = BaseName(currentPath);
    info.path = currentPath;
    info.state = state_;
    info.recordingTime = RecordingTimeLocked();
    info.maxDurationMs = outputProfile_.maxDurationMs;
    info.fragmentIntervalMs = outputProfile_.segmentIntervalMs;
    MessageParcel evt;
    evt.msgId = MSG_RECORDER_EVENT_NOTIFY;
    evt.instanceId = id_;
    evt.result = MSERR_OK;
    evt.flag = 0;
    evt.payload = EncodeAVRecordingInfo(info);
    if (MediaEventProduceProbe != nullptr) {
        struct timespec ts {};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        MediaEventProduceProbe(static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
                               static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL);
    }
    HAL_UartDebugPrintf(
        "[REC-JOINT] AVRecorderLiteInstance::NotifyStateChangeLocked id=%d state=%d"
        "recMs=%lld",
        id_, static_cast<int>(info.lstate_), static_cast<long long>(info.recordingTime));
    HAL_UartDebugPrintf("[REC-T] evt-gen inst=%d state=%d ts=%llu",
        id_, static_cast<int>(info.state_),
        static_cast<unsigned long long>(TraceNowMs()));
    eventNotifier_(evt);
}

void AVRecorderLiteInstance::NotifyErrorLocked(int32_t errorType, int32_t errorCode,
                                               const std::string& detail)
{
    REC_LOGE("recorder error id=%d type=%d code=%d detail=%s",
                id_, errorType, errorCode, detail.c_str());
    bool wasError = (state_ == AVRecorderLiteState::ERROR);
    state_ = AVRecorderLiteState::ERROR;
    int64_t nowMs = NowMs();
    bool suppress = (errorType == lastErrorType_) &&
                    (nowMs - lastErrorTsMs_ < ERROR_REPORT_WINDOW_MS);
    lastErrorType_ = errorType;
    lastErrorTsMs_ = nowMs;
    if (eventNotifier_ != nullptr && !suppress) {
        MessageParcel evt;
        evt.msgId = MSG_RECORDER_EVENT_NOTIFY;
        evt.instanceId = id_;
        evt.result = MSERR_OK;
        evt.flag = 1;
        evt.payload = EncodeRecordingError(errorType, errorCode, detail);
        HAL_UartDebugPrintf(
            "[REC-JOINT] AVRecorderLiteInstance::NotifyErrorLocked id=%d type=%d code=%d",
            id_, errorType, errorCode);
        eventNotifier_(evt);
    }
    if (!wasError) {
        NotifyStateChangeLocked();
    }
}

}
}
