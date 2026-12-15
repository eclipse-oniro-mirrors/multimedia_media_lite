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

#ifndef OHOS_MEDIA_FFMPEG_DEMUXER_FFMPEG_DEMUXER_H
#define OHOS_MEDIA_FFMPEG_DEMUXER_FFMPEG_DEMUXER_H

#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "chunked_buffer.h"

struct AVFormatContext;
struct AVStream;
struct AVCodecParameters;
struct AVInputFormat;
struct AVIOContext;

namespace OHOS {
namespace Media {
namespace FfmpegAdapter {

enum class DemuxerStatus {
    STATUS_OK = 0,
    ERROR_INVALID_PARAMETER,
    ERROR_NO_MEMORY,
    ERROR_UNSUPPORTED_FORMAT,
    ERROR_WRONG_STATE,
    ERROR_IO,
    END_OF_STREAM,
    ERROR_UNKNOWN,
};

enum class DemuxMediaType {
    UNKNOWN = 0,
    VIDEO,
    AUDIO,
    SUBTITLE,
    DATA,
    ATTACHMENT,
};

enum class DemuxSeekMode {
    SEEK_PREVIOUS_SYNC = 0,
    SEEK_NEXT_SYNC,
    SEEK_CLOSEST_SYNC,
    SEEK_CLOSEST,
};

struct DemuxerSource {
    std::function<int(uint8_t *buf, int size)> read;
    std::function<int64_t(int64_t offset, int whence)> seek;
    std::function<int64_t()> size;
};

struct StreamInfo {
    int32_t index {0};
    DemuxMediaType type {DemuxMediaType::UNKNOWN};
    int codecId {0};
    std::string codecName {};
    int64_t bitRate {0};

    int width {0};
    int height {0};
    double fps {0.0};
    int pixelFormat {-1};

    int sampleRate {0};
    int channels {0};
    int sampleFormat {-1};
    uint64_t channelLayout {0};

    int64_t durationUs {0};
    int timeBaseNum {0};
    int timeBaseDen {0};
    std::vector<uint8_t> extraData {};
};

struct DemuxMediaInfo {
    std::string formatName {};
    std::string longName {};
    int64_t durationUs {0};
    int64_t bitRate {0};
    std::vector<StreamInfo> streams {};
};

struct FrameInfo {
    uint32_t trackId {0};
    DemuxMediaType type {DemuxMediaType::UNKNOWN};
    // Chunked: a key-frame packet may exceed the 32 KiB single-allocation
    // hardware limit (see chunked_buffer.h).
    ChunkedBuffer data {};
    int64_t ptsUs {0};
    int64_t dtsUs {0};
    int64_t durationUs {0};
    int64_t position {0};
    bool keyFrame {false};
};

class FFmpegDemuxer {
public:
    explicit FFmpegDemuxer(std::string formatName = "");
    ~FFmpegDemuxer();

    DemuxerStatus SetInputPath(const std::string &path);
    DemuxerStatus SetDataSource(const DemuxerSource &source);

    DemuxerStatus Init();
    DemuxerStatus Prepare();
    DemuxerStatus GetMediaInfo(DemuxMediaInfo &mediaInfo);
    size_t GetTrackCount();

    DemuxerStatus SelectTrack(int32_t trackId);
    DemuxerStatus UnselectTrack(int32_t trackId);
    DemuxerStatus GetSelectedTracks(std::vector<int32_t> &trackIds);

    DemuxerStatus ReadFrame(FrameInfo &frame);
    DemuxerStatus SeekTo(int32_t trackId, int64_t seekTimeUs, DemuxSeekMode mode, int64_t &realSeekTimeUs);

    DemuxerStatus Reset();
    DemuxerStatus Release();

private:
    struct IOContext {
        DemuxerSource source {};
        std::FILE *fp {nullptr};
        int64_t offset {0};
        bool eos {false};
    };

    static int IoRead(void *opaque, uint8_t *buf, int bufSize);
    static int IoWrite(void *opaque, const uint8_t *buf, int bufSize);
    static int64_t IoSeek(void *opaque, int64_t offset, int whence);
    static int64_t GetSourceSize(const IOContext &ioCtx);
    static int64_t SeekSourceFile(const IOContext &ioCtx, int64_t offset, int whence);

    AVIOContext *AllocAvIoCtx();
    static void DeInitAvIoCtx(AVIOContext *ptr);
    void ResetIoCtx();

    bool ParseMediaData();
    bool ParseFormatInfo(AVFormatContext *formatContext);
    bool ParseStreamInfo(AVFormatContext *formatContext, unsigned int index, StreamInfo &stream);
    void ParseVideoStreamInfo(AVStream *avStream, AVCodecParameters *par, StreamInfo &stream);
    void ParseAudioStreamInfo(AVStream *avStream, AVCodecParameters *par, StreamInfo &stream);
    void ParseAdtsFallbackInfo(AVCodecParameters *par, StreamInfo &stream);
    bool ParseStreams(AVFormatContext *formatContext);
    void FinalizeMediaInfo(AVFormatContext *formatContext);

    std::string formatName_;
    std::string inputPath_;
    DemuxerSource source_ {};
    std::shared_ptr<AVInputFormat> inputFormat_ {};
    std::shared_ptr<AVFormatContext> formatContext_ {};
    DemuxMediaInfo mediaInfo_ {};
    bool mediaInfoReady_ {false};
    std::vector<int32_t> selectedTrackIds_ {};
    IOContext ioContext_ {};
};
} // FfmpegAdapter
} // Media
} // OHOS

#endif // OHOS_MEDIA_FFMPEG_DEMUXER_FFMPEG_DEMUXER_H
