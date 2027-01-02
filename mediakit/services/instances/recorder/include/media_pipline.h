#ifndef OHOS_MEDIA_MEDIakit_SERVICES_INSTANCE_RECORDER_MEDIA_PIPLINE_H
#define OHOS_MEDIA_MEDIakit_SERVICES_INSTANCE_RECORDER_MEDIA_PIPLINE_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace OHOS {
namespace Media {

enum MediaFrameType : int32_t {
    MEDIA_FRAME_AUDIO = 1,
    MEDIA_FRAME_VIDEO = 2,
};

enum MediaVideoFormat : int32_t {
    MEDIA_VIDEO_FORMAT_YUV2 = 1,
    MEDIA_VIDEO_FORMAT_YUV420P = 2,
    MEDIA_VIDEO_FORMAT_NV12 = 3,
    MEDIA_VIDEO_FORMAT_NV21 = 4,
};

struct MediaFrame {
    MediaFrameType type = MEDIA_FRAME_AUDIO;
    int64_t ptsUs = 0;
    int64_t durationUs = 0;
    bool keyFrame = false;
    const uint8_t *data = nullptr;
    size_t size = 0;
};

struct MediaSourceConfig {
    bool hasAudio = false;
    bool hasVideo = false;
    int32_t sampleRate = 8000;
    int32_t channels = 1;
    int32_t bitsPerSample = 16;
    int32_t audioFrameMs = 20;
    int32_t videoWidth = 0;
    int32_t videoHeight = 0;
    int32_t videoFrameRate =0;
};

constexpr int32_t MEDIA_PIPLINE_EOF = 1;

class IMediaSource {
public:
    virtual ~IMediaSource() = default;
    virtual int32_t Open(const MediaSourceConfig &config) = 0;
    virtual int32_t ReadFrame(MediaFrame &frame) = 0;
    virtual void Close() = 0;
};

class IMediaSink {
public:
    virtual ~IMediaSink() = default;
    virtual int32_t Open(const std::string &path) = 0;
    virtual int32_t Write(const uint8_t *data, size_t size) = 0;
    virtual void Close(bool sync) = 0;
    virtual int32_t RotateOutput(const std::string &nextPath)
    {
        (void)nextPath;
        return -1;
    }
};

struct MuxerConfig {
    std::string outputPath;
    int32_t outputFd = -1;
    bool hasAudio = false;
    bool hasVideo = false;
    int32_t sampleRate = 8000;
    int32_t channels = 1;
    int32_t bitsPerSample = 16;
    int32_t videoWidth = 0;
    int32_t videoWidth = 0;
    int32_t videoFrameRate = 0;
    int32_t videoFormat = MEDIA_VIDEO_FORMAT_YUV2;
    int32_t audioCodec = 0;
    int32_t videoCodec = 0;
    int32_t segmentIntervalMs = 0;
    std::vector<std::pair<std::string,std::string>> metadata;
};

enum MuxerEvent : int32_t {
    MUXER_EVENT_INFO = 1,
    MUXER_EVENT_ERROR = 2,
};

using MuxerEventListerner = std::function<void(int32_t what,int32_t code)>;

class IMediaMuxer {
public:
    virtual ~IMediaMuxer() = default;

    virtual int32_t Open(const MuxerConfig &config) = 0;
    virtual int32_t WriteAudio(const MediaFrame &frame) = 0;
    virtual int32_t WirteVideo(const MediaFrame &frame) = 0;
    virtual void close(bool sync) = 0;

    virtual int32_t RotateOutput(const std::string &nextPath)
    {
        (void)nextPath;
        return -1;
    }

    virtual void SetEventListener(const MuxerEventListerner &listerner)
    {
        (void)listerner;
    }
};

using MediaSourceFactory = std::function<std::unique_ptr<IMediaSource>()>;
using MediaSinkFactory = std::function<std::unique_ptr<IMediaSink>()>;
using MediaMuxerFactory = std::function<std::unique_ptr<IMediaMuxer>()>;

void SetRecorderMediaSourceFactory(MediaSourceFactory factory);
void SetRecorderMediaSinkFactory(MediaSinkFactory factory);
void SetRecorderMediaMuxerFactory(MediaMuxerFactory factory);

std::unique_ptr<IMediaSource> CreateRecorderMediaSource();
std::unique_ptr<IMediaSink> CreateRecorderMediaSink();
std::unique_ptr<IMediaMuxer> CreateRecorderMediaMuxer();

std::unique_ptr<IMediaSink> CreateFileMediaSink();

}
}
#endif