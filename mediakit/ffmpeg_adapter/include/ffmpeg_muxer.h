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

#ifndef OHOS_MEDIA_FFMPEG_ADAPTER_FFMPEG_MUXER_H
#define OHOS_MEDIA_FFMPEG_ADAPTER_FFMPEG_MUXER_H

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct AVFormatContext;
struct AVOutputFormat;
struct AVIOContext;
struct AVPacket;

namespace OHOS {
namespace Media {
namespace FfmpegAdapter {

enum class MuxerStatus {
    STATUS_OK = 0,
    ERROR_INVALID_PARAMETER,
    ERROR_NO_MEMORY,
    ERROR_UNSUPPORTED_FORMAT,
    ERROR_WRONG_STATE,
    ERROR_IO,
    ERROR_UNKNOWN,
};

enum class TrackType {
    AUDIO = 0,
    VIDEO = 1,
};

struct TrackParams {
    TrackType type = TrackType::AUDIO;
    int codecId = 0;
    int timeBaseNum = 1;
    int timeBaseDen = 1000;
    int64_t bitRate = 0;

    int sampleRate = 0;
    int channels = 0;
    int sampleFormat = -1;
    int frameSize = 0;
    uint64_t channelLayout = 0;

    int width = 0;
    int height = 0;
    int pixelFormat = -1;
    int profile = 0;
    int level = 0;

    std::vector<uint8_t> extraData;
};

struct TrackPacket {
    uint32_t trackId = 0;
    const uint8_t *data = nullptr;
    int size = 0;
    int64_t pts = 0;
    int64_t dts = 0;
    int64_t duration = 0;
    bool keyFrame = false;
};

struct MuxerSink {
    std::function<int(const uint8_t *buf, int size)> write;
    std::function<int64_t(int64_t offset, int whence)> seek;
};

class FFmpegMuxer {
public:
    explicit FFmpegMuxer(std::string formatName);
    ~FFmpegMuxer();

    MuxerStatus SetOutputPath(const std::string &url);
    MuxerStatus SetDataSink(const MuxerSink &sink);
    MuxerStatus SetFormat(const std::string &formatName);

    MuxerStatus Init();
    MuxerStatus Deinit();

    MuxerStatus AddTrack(uint32_t &trackId);
    MuxerStatus SetTrackParameter(uint32_t trackId, const TrackParams &params);
    MuxerStatus SetParameter(const std::string &key, const std::string &value);

    MuxerStatus Prepare();
    MuxerStatus WriteHeader();
    MuxerStatus WriteFrame(const TrackPacket &packet);
    MuxerStatus WriteTrailer();

    MuxerStatus Reset();
    MuxerStatus Release();

private:
    struct IOContext {
        MuxerSink sink {};
        int64_t pos {0};
        int64_t end {0};
    };

    static int IoRead(void *opaque, uint8_t *buf, int bufSize);
    static int IoWrite(void *opaque, const uint8_t *buf, int bufSize);
    static int64_t IoSeek(void *opaque, int64_t offset, int whence);

    MuxerStatus InitAvIoCtx(AVIOContext **out);
    void DeInitAvIoCtx(AVIOContext *ptr);
    void ResetIoCtx();

    MuxerStatus InitFormatCtxLocked();
    MuxerStatus ApplyTrackParameters(uint32_t trackId, const TrackParams &params);

    std::string formatName_;
    std::string url_;
    MuxerSink sink_ {};
    bool customIo_ {false};

    std::shared_ptr<AVOutputFormat> outputFormat_ {};
    std::map<uint32_t, TrackParams> trackParameters_ {};
    std::map<std::string, std::string> generalParameters_ {};
    std::mutex fmtMutex_ {};
    std::shared_ptr<AVFormatContext> formatContext_ {};
    std::shared_ptr<AVPacket> cachePacket_ {};
    IOContext ioContext_ {};
};
} // FfmpegAdapter
} // Media
} // OHOS

#endif // OHOS_MEDIA_FFMPEG_ADAPTER_FFMPEG_MUXER_H
