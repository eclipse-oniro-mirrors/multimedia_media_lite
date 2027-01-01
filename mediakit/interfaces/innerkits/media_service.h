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

#ifndef OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SERVICE_H
#define OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SERVICE_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "media_info.h"
#include "media_data_types.h"

#include "media_caller_tag.h"
#include "media_surface.h"

namespace OHOS {
class SurfaceBuffer;

namespace Media {

// Instance categories managed by MediaService.
enum class InstanceType : int32_t {
    AV_PLAYER    = 0,
    AV_RECORDER  = 1,
    AV_EXTRACTOR = 2,
};

// Instance runtime state.
enum class InstanceState : int32_t {
    IDLE = 0,
    RUN = 1,
    STOPPED = 2,
    RELEASED = 3,
};

enum AudioCaptureSourceType : int32_t {
    AUDIO_CAPTURE_SOURCE_NONE = 0,
    AUDIO_CAPTURE_SOURCE_MIC = 1,
};

enum VideoCaptureSourceType : int32_t {
    VIDEO_CAPTURE_SOURCE_NONE = 0,
    VIDEO_CAPTURE_SOURCE_YUV = 1,
    VIDEO_CAPTURE_SOURCE_ES = 2,
};

enum class AVRecorderLiteState : int32_t {
    IDLE = 0,
    PREPARED = 1,
    RECORDING = 2,
    COMPLETED = 3,
    ERROR = 4,
};

constexpr AVRecorderLiteState AV_RECORDER_LITE_IDLE = AVRecorderLiteState::IDLE;
constexpr AVRecorderLiteState AV_RECORDER_LITE_PREPARED = AVRecorderLiteState::PREPARED;
constexpr AVRecorderLiteState AV_RECORDER_LITE_RECORDING = AVRecorderLiteState::RECORDING;
constexpr AVRecorderLiteState AV_RECORDER_LITE_COMPLETED = AVRecorderLiteState::COMPLETED;
constexpr AVRecorderLiteState AV_RECORDER_LITE_ERROR = AVRecorderLiteState::ERROR;

enum OutputFormatType : int32_t {
    FORMAT_DEFAULT = 0,
    FORMAT_MPEG_4 = 1,
    FORMAT_AMR = 2,
    FORMAT_MP3 = 3,
};

using MediaFileFormat = OutputFormatType;
constexpr OutputFormatType FORMAT_MP4 = FORMAT_MPEG_4;

struct VideoCaptureProfile {
    int32_t bitrate = 0;
    int32_t framerate = 0;
    int32_t width = 0;
    int32_t height = 0;
};

struct AVFileOutputProfile {
    std::string outputPath;
    OutputFormatType OutputFormat = FORMAT_DEFAULT;
    int32_t maxDurationMs = 0;
    int32_t segmentIntervalMs = 0;
};

struct AVMetadataItem {
    int32_t key = 0;
    std::string keyName;
    std::string strValue;
    int32_t intValue = 0;
    bool isString = false;
};

struct AVRecordingInfo {
    int32_t instanceId = 0;
    std::string name;
    std::string path;

    AVRecorderLiteState state = AVRecorderLiteState::IDLE;
    int64_t recordingTime = 0;
    int64_t maxDurationMs = 0;
    int64_t fragmentIntervalMs = 0;
};

struct RecodringInfo {
    int32_t instanceId = 0;
    std::string ownerBundleName;
    AVRecorderLiteState state = AVRecorderLiteState::IDLE;
};

struct InstanceInfo {
    int32_t instanceId     = 0;
    InstanceType type      = InstanceType::AV_PLAYER;
    std::string ownerUid;    // UID of the creating app
    int32_t state          = static_cast<int32_t>(InstanceState::IDLE);
    bool isBackground      = false;
    std::string outputPath;
    std::string ouputName;
    int32_t elapsedMs = 0;
    int32_t maxDurationMs = 0;
    int32_t fragmentIntervalMs = 0;
};

enum RecorderInfoType : int32_t {
    RECORDER_INFO_STOPPED_BY_MGR = 9,
};

enum RecorderErrorType : int32_t { 
    RECORDER_ERROR_CREATE_FILE_FAIL = 0,
    RECORDER_ERROR_WRITE_FILE_FAIL = 1,
    RECORDER_ERROR_CLOSE_FILE_FAIL = 2,
    RECORDER_ERROR_READ_DATE_ERROR = 3,
    RECORDER_ERROR_INTERNAL_OPERATION_FAIL = 4,
    RECORDER_ERROR_UNKNOWN = 5,
};

// Event callback delivered to the client.
struct InstanceEvent {
    int32_t instanceId = 0;
    std::string type;      // "stateChange", "error", "info", ...
    int32_t code       = 0;
    std::string extra;
};

using EventListener = std::function<void(const InstanceEvent&)>;

// Legacy media info struct for the old AVExtractor browsing API.
// Prefer MediaInfo from media_info.h in new code.
struct ExtractorMediaInfo {
    std::string fileType;
    int64_t durationMs = 0;
    uint32_t bitRate   = 0;
    uint32_t width     = 0;
    uint32_t height    = 0;
    uint32_t fps       = 0;
    int64_t fileSize   = 0;
};

struct RecorderCallback {
    std::function<void(const AVRecordingInfo&)> onStateChange;
    std::function<void(int32_t, int32_t, const std::string&)> onError;
};


// Inner API exposed to system applications.
// In single-process mode this directly drives the in-process MediaService;
// in multi-process mode it serializes requests through IpcMessenger.
class MediaServiceClient {
public:
    static MediaServiceClient& GetInstance();

    int32_t CreateInstance(InstanceType type, int32_t& outInstanceid);
    int32_t ReleaseInstance(int32_t instanceId);
    int32_t QueryInstance(int32_t instanceId, InstanceInfo& outInfo);
    int32_t QueryAllInstances(std::vector<InstanceInfo>& outInfos);
    int32_t RegisterEventListener(int32_t instanceId, const EventListener& listener);
    int32_t UnRegisterEventListener(int32_t instanceId);

    // Returns basic media properties of a local file (container/duration/
    // bitrate/tracks), creating an AV_EXTRACTOR instance on demand.
    // Returns a MediaInfoErrCode (see media_info.h).
    int32_t GetMediaInfo(const std::string& filePath, MediaInfo& outInfo);

    // Thumbnail scenario entry points.
    int32_t InitExtractor(int32_t instanceId, const std::string& filePath, ExtractMode mode);
    int32_t ExtractThumbnail(int32_t instanceId, int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer);
    
    int32_t SetAudioProfile(int32_t instanceId, AudioCaptureSourceType type);
    int32_t SetVideoProfile(int32_t instanceId, VideoCaptureSourceType type,
                            const VideoCaptureProfile& profile);
    int32_t SetMediaInfo(int32_t instanceId, const std::vector<AVMetadataItem>& info);
    int32_t SetFileOutputProfile(int32_t instanceId, const AVFileOutputProfile& profile);
    int32_t PrepareRecorder(int32_t instanceId);
    std::string GetRecorderSurface(int32_t instanceId);
    int32_t StartRecorder(int32_t instanceId);
    int32_t StopRecorder(int32_t instanceId);
    int32_t ResetRecorder(int32_t instanceId);
    int32_t QueryRecordingInfo(int32_t instanceId, AVRecordingInfo& outinfo);
    int32_t SetRecorderCallback(int32_t instanceId, const std::shared_ptr<RecorderCallback>& cb);
    int32_t GetActiveRecorder(int32_t& outInstanceId);

    int32_t QueryAllRecorderLite(std::vector<AVRecordingInfo>& outInfos);
    int32_t StopRecorderLite(int32_t instanceId);
    int32_t GetActiveRecorderLite(int32_t& outInstanceId);

    int32_t GetRecordingInfo(std::vector<RecordingInfo>& outInfos);

    int32_t SetVideoSource(int32_t instanceId, VideoCaptureSourceType source);
    int32_t SetVideoProfile(int32_t instanceId, const VideoCaptureProfile& profile);
    int32_t SetFileFormat(int32_t instanceId, MediaFileFormat format);
    int32_t RecorderGetInputSurface(int32_t instanceId, std::shared_ptr<Surface>& outSurface);

    void SetCallerUid(int32_t uid);
    void SetCallerTag(int32_t tag);

    int32_t GetCallerTag() const;

private:
    MediaServiceClient();
    ~MediaServiceClient();
    MediaServiceClient(const MediaServiceClient&) = delete;
    MediaServiceClient& operator=(const MediaServiceClient&) = delete;

    struct ClientContext;
    std::unique_ptr<ClientContext> context_;
    int32_t callerUid = 0;
};

// Internal media-browsing API for system apps, with an async (callback)
// variant and a sync variant. Defined here to keep the header-only inner
// API consistent with MediaServiceClient.
class MediaBrowserInnerApi {
public:
    using MediaInfoCallback = std::function<void(int32_t errCode, const MediaInfo& info)>;

    // Async variant: submits the request on a worker thread and invokes the
    // callback there when extraction completes. errCode follows
    // MediaInfoErrCode.
    static void GetMediaInfo(const std::string& filePath, const MediaInfoCallback& callback);

    // Sync variant: blocks the calling thread until extraction completes.
    // Returns a MediaInfoErrCode; fills info on success.
    static int32_t GetMediaInfoSync(const std::string& filePath, MediaInfo& info);

    MediaBrowserInnerApi() = delete;
    ~MediaBrowserInnerApi() = delete;
};
} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SERVICE_H
