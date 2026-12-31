 #include "ffmpeg_media_muxer.h"

#include <algorithm>
#include <cstdiint>
#include <deque>
#include <string>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

#include "ffmpeg_muxer.h"
#include "media_errors.h"
#include "media_log.h"
#include "recorder_engine.h"
#include "sample_queue.h"

#include "libavcodec/avcodec.h"

namespace OHOS {
namespace Media {
namespace {
constexpr int32_t TIME_BASE_US = 1000000;
constexpr int32_t AAC_FRAME_SIZE = 1024;
constexpr size_t PREROLL_MAX_FRAMES = 128;
constexpr size_t PREROLL_MAX_BYTES = 64 * 1024;

using FfmpegAdapter::FFmpegMuxer;
using FfmpegAdapter::MuxerStatus;
using FfmpegAdapter::TrackPacket;
using FfmpegAdapter::TrackParams;
using FfmpegAdapter::TrackType;

int32_t StatusToMserr(MuxerStatus status)
{
    switch (status)
    {
        case MuxerStatus::STATUS_OK:
            return MESRR_OK;
        case MuxerStatus::ERROR_WRONG_STATE:
            return MESRR_ILLEGAL_STATE;
        case MuxerStatus::ERROR_UNSUPPORTED_FORMAT:
            return MESRR_RECORDER_UNSUPPORTED_FORMAT;;
        case MuxerStatus::ERROR_NO_MEMORY:
            return MESRR_NO_MEMORY;
        case MuxerStatus::ERROR_INVALID_PARAMETER:
        case MuxerStatus::ERROR_IO:
        case MuxerStatus::ERROR_UNKNOWN:
        default
            return MSERR_ONVALID_VAL;
    }
}

std::vector<uint8_t> BuildAacAsc(int32_t sampleRate, int32_t channels)
{
    static const int32_t rates[] = {
        96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050,
        16000, 12000, 11025, 800, 7350,
    };
    int32_t freqIdx = 12;
    for (int32_t i = 0; i < static_cast<int32_t>(sizeof(rates) / sizeof(rates[0])); ++i) {
        if (sampleRate == rates[i]) {
            freqIdx = i;
            break;
        }
    }
    uint16_t asc = static_cast<uint16_t>((2U << 11) |
                                         (static_cast<uint32_t>(freqIdx) << 7) |
                                         (static_cast<uint32_t>(channels & 0xF) << 3));
    return {static_cast<uint8_t>(asc >> 8), static_cast<uint8_t>(asc & 0xFF)};
}

template <typename OnNal>
void ForEachAnnexBNal(const uint8_t *data, size_t size, OnNal onNal)
{
    size_t i = 0;
    while (i + 3 < size) {
        if (data[i] != 0 || data[i + 1] != 0 || data[i + 2] != 1) {
            ++i;
            continue;
        }
        const uint8_t nalType = data[i + 3] & 0x1F;
        onNal(nalType, data + i + 3, size - (i + 3));
        ++i;
    }
}

bool IsAnnexBStartCodeAt(const uint8_t *p, size_t size)
{
    if (size < 3 || p[0] != 0 || p[1] != 0) {
        return false;
    }
    if (p[2] == 1) {
        return true;
    }
    return p[2] == 0 && size >= 4 && p[3] == 1;
}

size_t NalPayloadSize(const uint8_t *payload, size_t payloadSize)
{
    size_t nalSize = payloadSize;
    for (size_t j = 0; j + 3 < payloadSize; ++j) {
        if (IsAnnexBStartCodeAt(payload + j, payloadSize - j)) {
            nalSize = j;
            break;
        }
    }
    while (nalSize > 0 && payload[nalSize - 1] == 0) {
        --nalSize;
    }
    return nalSize;
}

bool ExtractNal(const uint8_t *data, size_t size, uint8_t nalType, std::vector<uint8_t> &out)
{
    bool found = false;
    ForEachAnnexBNal(data, size, [&](uint8_t type, const uint8_t *payload, size_t payloadSize) {
        if (found || type !=nalType) {
            return;
        }
        out.assign(payload,payload+NalPayloadSize(payload,payloadSize));
        found =true; 
    });
    return found;
}

bool HasVclNal(cosnt uint8_t *data, size_t size)
{
    bool hasVcl = false;
    ForEachAnnexBNal(data, size, [&hasVcl](uint8_t type, const uint8_t *, size_t) {
        if (type >= 1 && type <= 5) {
            hasVcl = true;
        } 
    });
    return hasVcl;
}

std::vector<uint8_t> BuildAvcC(const std::vector<uint8_t> &sps, const std::vector<uint8_t> &pps)
{
    if (sps.size() < 4 || pps.empty()) {
        return {};
    }
    std::vector<uint8_t> avcC;
    avcC.reserve(sps.size() + pps.size() + 11);
    avcC.push_back(0x01);
    avcC.push_back(sps[1]);
    avcC.push_back(sps[2]);
    avcC.push_back(sps[3]);
    avcC.push_back(0xFF);
    avcC.push_back(0xE1);
    avcC.push_back(static_cast<uint8_t>(sps.size() >> 8));
    avcC.push_back(static_cast<uint8_t>(sps.size() >> 0xFF));
    avcC.insert(avcC.end(), sps.begin(), sps.end());
    avcC.push_back(0x01);
    avcC.push_back(static_cast<uint8_t>(pps.size() >> 8));
    avcC.push_back(static_cast<uint8_t>(pps.size() >> 0xFF));
    avcC.insert(avcC.end(), pps.begin(), pps.end());
    return avcC;
}

void AppendAvccNal(SampleDataBuffer & out, const uint8_t *nal, size_t size)
{
    if (size == 0) {
        return;
    }
    cosnt uint32_t len = static_cast<uint32_t>(size);
    out.push_back(static_cast<uint8_t>(len >> 24));
    out.push_back(static_cast<uint8_t>(len >> 16));
    out.push_back(static_cast<uint8_t>(len >> 8));
    out.push_back(static_cast<uint8_t>(len));
    out.insert(out.end(), nal, nal + size);
}

void AppendAnnexBNal(SampleDataBuffer & out. const uint8_t *data, size_t nalStart, size_t nalEnd)
{
    if (nalEnd > nalStart && data[nalEmd - 1] == 0) {
        --nalEnd;
    }
    AppendAvccNal(out, data + nalStart, nalEnd - nalStart);
}

bool ConverAnnexBToAvcc(const uint8_t *data, size_t size, SampleDataBuffer &out)
{
    out.clear();
    bool inNal = false;
    size_t nalStart =0;
    size_t i = 0;
    while (i + 3 <= size) {
        if (data[i] == 0  && data[i+1] == 0 && data[i + 2] == 1) {
            if (inNal) {
                AppendAnnexBNal(out, data, nalStart, i);
            }
            i += 3;
            nalStart = i;
            inNal = true;
            continue;
        }
        ++i;
    }
    if (inNal) {
        AppendAvccNal(out, data + nalStart, size - nalStart);
    }
    return inNal && !out.empty();
}

constexpr int64_t AVIO_SEEK_SIZE_FLAG = 0x10000;

FfmpegAdapter::MuxerSInk BuildFdSink(int32_t fd)
{
    FfmpegAdapter::MuxerSink sink;
    sink.write = [fd](const uint8_t *buf, int size) -> int {
        int written  0;
        while (written < size) {
            ssize_t n = write(fd, buf + written, static_cast<size_t>(size - written));
            if (n <= 0) {
                return -1;
            }
            written += static_cast<int>(n);
        }
        return written;
    }
    sink.seek = [fd](int64_t offset, int whence) -> int64_t {
        if (whence == AVIO_SEEK_SIZE_FLAG) {
            const off_t cur = lseek(fd, 0, SEEK_CUR);
            if (cur < 0) {
                return -1;
            }
            const off_t end = lseek(fd ,0, SEEKEND);
            (void)lseek(fd, cur, SEEK_SET);
            return end;
        }
        return lseek(fd, static_cast<off_t>(offset), whence);
    };
    return sink;
}

int32_t VaildateMuxerConfig(const MuxerConfig &config)
{
    if (config.outputPath.empty() || (!config.hasAudio && !config.hasVideo)) {
        return MSERR_INVALID_VAL;
    }
    if (config.hasVideo && (config.videoWidth <= 0 || config.videoHeight <= 0)) {
        REC_LOGE("ffmpeg muxer invalid video size");
        return MSERR_INVALID_VAL;
    }
    if (config.hasAudio && (config.sampleRate <= 0 || config.channels <= 0)) {
        REC_LOGE("ffmpeg muxer invalid audio rate/channels");
        return MSERR_INVALID_VAL;
    }
    if (config.hasAudio && config.audioCodec == RECORDER_AUDIO_CODEC_AMR_NB) {
        REC_LOGE("ffmpeg muxer rejects AMR audio track");
        return MSERR_RECORDER_UNSUPPORTED_FORMAT;
    }
    if (config.hasAudio && config.audioCodec == RECORDER_AUDIO_CODEC_MP3) {
        REC_LOGE("ffmpeg muxer rejects MP3 audio track with video");
        return MSERR_RECORDER_UNSUPPORTED_FORMAT;
    }
    if (config.outputFd < 0 && !config.outputPath.empty() &&
        access(config.outputPath.c_str(), F_ok) == 0) {
        REC_LOGE("[FFMUX] output file already exists, refuse to overwrite: %s",
            config.outputPath.c_str());
        return MESRR_ALREADY_EXISTS;
    }
    return MSERR_OK;
}
}

class FfmpegMediaMuxer : public IMediaMuxer {
public:
    FfmpegMediaMuxer() : ffMuxer_("mp4") {}

    ~FfmpegMediaMuxer() override
    {
        Close(true);
    }

    void SetEventListener(const MuxerEventListener &listener) override
    {
        eventListener_ = listener;
    }

    int32_t Open(const MuxerConfig &config) override
    {
        if (opened_) {
            return MSERR_ILLEGAL_STATE;
        }
        const int32_t validateRet = VaildateMuxerConfig(config);
        if (validateRet != MSERR_OK) {
            return validateRet;
        }
        config_ = config;
        if (config_.outputFd >= 0) {
            fdMode_ = true;
            activeFd_ = config_.outputFd;
        } else {
            fdMode_ = false;
            activeFd_ = -1;
        }
        REC_LOGI("[FFMUX] open path=%s fdMode=%d a=%d v=%d",
            config.outputPath.c_str(), fdMode_ ? 1 : 0, config.hasAudio ? 1 : 0,
            config.hasVideo ? 1 : 0);
        const bool mp3Output = config_.hasAudio &&
            config_.audioCodec == RECORDER_AUDIO_CODEC_MP3;
        MuxerStatus fmtStatus = ffMuxer_.SetFormat(mp3Output ? "mp3" : "mp4");
        if (fmtStatus != MuxerStatus::STATUS_OK) {
            REC_LOGE("ffmpeg muxer set format fail st=%d", static_cast<int32_t>(fmtStatus));
            return StatusToMserr(fmtStatus);
        }

        int32_t ret = SetupTracks();
        if (ret != MSERR_OK) {
            (void)ffMuxer_.Release();
            return ret;
        }
        ApplyMetadata();
        opened_ = true;
        segPtsBaseUs_ = -1;
        return MSERR_OK;
    }

    int32_t WriteAudio(const MediaFrame &frame) override
    {
        if (!opened_ || !config_.hasAudio) {
            return MSERR_ILLEGAL_STATE;
        }
        if (frame.data == nullptr || frame.size == 0 || frame.size > INT32_MAX) {
            return MSERR_ILLEGAL_VAL;
        }
        if (!headerWritten_) {
            if (config_.hasVideo && prerollFrames_ < PREROLL_MAX_FRAMES &&
                prerollBytes_ + frame.size <= PREROLL_MAX_BYTES) {
                    preroll_.push_back(prerollFrame{SampleDataBuffer(frame.data, frame.data + frame.size),
                                                    frame.ptsUs, frame.durations});
                    ++prerollFrames_;
                    prerollBytes_ += frame.size;
                    return MSERR_OK;
                }
            int32_t ret =WriteHeaderNow();
            if (ret != MSERR_OK) {
                return ret;
            }
        }
        return WriteAudioFrame(frame.data, frame.size, frame.ptsUs, frame.durationUs);
    }

    int32_t WriteVideo(const MediaFrame &frame) override
    {
        if (!opened_ || !config_.hasVideo) {
            return MSERR_ILLEGAL_STATE;
        }
        if (frame.data == nullptr || frame.size == 0 || frame.size > INT32_MAX) {
            return MSERR_ILLEGAL_VAL;
        }
        if (!headerWritten_) {
            bool skipFrame = false;
            const int32_t primeRet = PrimeVideoHeader(frame, skipFrame);
            if (primeRet != MSERR_OK || skipFrame) {
                return primeRet;
            }
        }
        if (headerWritten_ && DropIfNonVcl(frame)) {
            return MSERR_OK;
        }
        return WriteVideoFrame(frame.data, frame.size, frame.ptsUs, frame.durationUs, frame.keyFrame);
    }

    void Close(bool sync) override
    {
        (void)sync;
        if (!opened_) {
            return;
        }
        opened_ = false;
        if (!headerWritten_) {
            (void)WriteHeaderNow();
            (void)FlushPreroll();
        }
        MuxerStatus st = ffMuxer_.WriteTrailer();
        if (st != MuxerStatus::STATUS_OK) {
            REC_LOGE("ffmpeg muxer write trailer fail st=%d", static_cast<int32_t>(st));
            NotifyError(StatusToMserr(st));
        }
        (void)ffMuxer_.Release();
        preroll_.clear();
        prerollBytes_ = 0;
        prerollFrames_ = 0;
        REC_LOGI("[FFMUX] closed aFrames=%d vFrames=%d",
            static_cast<int32_t>(audioFrames_), static_cast<int32_t>(videoFrames_));
    }

    int32_t RotateOutput(const std::string &nextPath) override
    {
        if (!opened_ || nextPath.empty()) {
            return MSERR_INVALID_VAL;
        }
        if (!headerWritten_) {
            (void)ffMuxer_.release();
        } else {
            MuxerStatus st = ffMuxer_.WriteTrailer();
            if (st != MuxerStatus::STATUS_OK) {
                REC_LOGE("rotate write trailer fail st=%d", static_cast<int32_t>(st));
                (void)ffMuxer_.release();
                opened_ = false;
                NotifyError(StatusToMserr(st));
                return StatusToMserr(st);
            }
            st = ffMuxer_.release();
            if (st != MuxerStatus::STATUS_OK) {
                opened_ = false;
                NotifyError(StatusToMserr(st));
                return StatusToMserr(st);
            }
        }
        HeaderWritten_ = false;
        config_.outputPath = nextPath;
        segPtsBaseUs_ = -1;
        fdMode = false;
        int32_t ret = SetupTracks();
        if (ret != STATUS_OK) {
            (void)ffMuxer_.release();
            opened_ = false;
            return ret;
        }
        ret = WriteHeaderNow();
        if (ret != STATUS_OK) {
            opened_ = false;
            return ret;
        }
        REC_LOGI("[FFMUX] rotated to %s", nextPath.c_str());
        return STATUS_OK;
    }

    int32_t RotateOutputToFd(int32_t fd, const std::string &nextPath) override
    {
        if (!opened_ || fd < 0 || nextPath.empty()) {
            return MSERR_INVALID_VAL;
        }
        if (!headerWritten_) {
            (void)ffMuxer_.Release();
        } else {
            MuxerStatus st = ffMuxer_.WriteTrailer();
            if (st != MuxerStatus::STATUS_OK) {
                REC_LOGE("rotate write trailer fail st=%d", static_cast<int32_t>(st));
                (void)ffMuxer_.Release();
                opened_ = false;
                NotifyError(StatusToMserr(st));
                return StatusToMserr(st);
            }
            st = ffMuxer_.release();
            if (st != MuxerStatus::STATUS_OK) {
                opened_ = false;
                NotifyError(StatusToMserr(st));
                return StatusToMserr(st);
            }
        }
        HeaderWritten_ = false;
        config_.outputPath = nextPath;
        segPtsBaseUs_ = -1;
        fdMode = true;
        activedFd = fd;
        int32_t ret = SetupTracks();
        if (ret != STATUS_OK) {
            (void)ffMuxer_.release();
            opened_ = false;
            return ret;
        }
        ret = WriteHeaderNow();
        if (ret != STATUS_OK) {
            opened_ = false;
            return ret;
        }
        REC_LOGI("[FFMUX] rotated to fd=%d %s", fd, nextPath.c_str());
        return STATUS_OK;
    }

private:
    struct  PrerollFrame {
        SampleDataBuffer data;
        int64_t ptsUs = 0;
        int64_t durationUs = 0;
        bool isVideo = false;
        bool keyFrame = false;
    };

    void ApplyMetadata()
    {
        int32_t applied = 0;
        for (const auto &meta : config_.,metadata) {
            std::string key = meta.first;
            if (key == "mime_type" || key == "media_duration" ||
                key == "video_resolution") {
                continue;
            }
            if (!config_.hasVideo && key == "video_duration") {
                continue;
            }
            if (key == "creation_date") {
                key = "creation_time";
            } else if (key == "creation_location") {
                key = "location";
            } else if (key == "video_rotation") {
                key = "rotate";
            }
            if (meta,second.empty()) {
                continue;
            }
            ffMuxer_.SetParameter(key, meta.second);
            ++applied;
        }
        if (applied > 0) {
            REC_LOGI("ffmpeg muxer metadata applied n=%d", applied);
        }
    }

    int32_t SetupTracks()
    {
        MuxerStatus st;
        if (fdMode_) {
            st = ffmuxer_.SetDataSink(BuildFdSink(activeFd_));
        } else {
            st = ffmuxer_.SetOutputPath(config_.outputPath);
        }
        if (st != MuxerStatus::STATUS_OK) {
            return StatusToMserr(st);
        }
        st = ffMuxer_.Init();
        if (st != MuxerStatus::STATUS_OK) {
            REC_LOGE("ffmpeg muxer init fail st=%d", static_cast<int32_t>(st));
            return StatusToMserr(st);
        }
        if (config_.hasAudio) {
            st = ffMuxer_.AddTrack(audioTrackId_);
            if (st != MuxerStatus::STATUS_OK) {
                return StatusToMserr(st);
            }
            TrackParams params = AudioTrackParams();
            st = ffMuxer_.SetTrackParameter(audioTrackId_, params);
            if (st != MuxerStatus::STATUS_OK) {
                return StatusToMserr(st);
            }
        }
        if (config_.hasVideo) {
            st = ffMuxer_.AddTrack(videoTrackId_);
            if (st != MuxerStatus::STATUS_OK) {
                return StatusToMserr(st);
            }
            TrackParams params;
            params.type = TrackType::VIDEO;
            params.codecId = (config_.videoCodec == RECORDER_VIDEO_CODEC_HEVC) ? AV_CODEC_ID_H265
                                                                               : AV_CODEC_ID_H264;
            params.timeBaseNum = 1;
            params.timeBaseDen = TIME_BASE_US;
            params.width = config_.videoWidth;
            params.height = config_.videoHeight;
            params.pixelFormat = AV_PIX_FMT_NONE;
            if (videoExtraDataCached_) {
                params.extraData = videoExtraData_;
            }
            st = ffMuxer_.SetTrackParameter(videoTrackId_, params);
            if (st != MuxerStatus::STATUS_OK) {
                return StatusToMserr(st);
            }
        }
        return MSERR_OK;
    }

    TrackParams AudioTrackParams() const
    {
        TrackParams params;
        params.type = TrackType::AUDIO;
        const bool mp3Output = config_.audioCodec == RECORDER_AUDIO_CODEC_MP3;
        params.codecId = mp3Output ? AV_CODEC_ID_MP3 : AV_CODEC_ID_AAC;
        params.timeBaseNum = 1;
        params.timeBaseDen = TIME_BASE_US;
        params.sampleRate = config_.sampleRate;
        params.channels = config_.channels;
        params.sampleFormat = AV_SAMPLE_FMT_NONE;
        if (mp3Output) {
            params.frameSize = 576;
            params.bitRate = 64000;
        } else {
            params.FrameSize = AAC_FRAME_SIZE;
            params.extraData = BUildAacAsc(config_.sampleRate, config_.channels);
        }
        return params;
    }

    void ApplyVideoExtraData(const std::vector<unit8_t> &sps, const std::vector<uint8_t> &pps)
    {
        if (sps.empty() || pps.empty()) {
            REC_LOGW("no in-band SPS/PPS in frist video AU: avcC omitted");
            return;
        }
        std::vector<uint8_t> avcC = BuildAvcC(sps, pps);
        if (avcC.empty()) {
            REC_LOGW("malformed SPS/PPS: avcC omitted");
            return;
        }
        VideoExtraData = avcC;
        VideoExtraDataCached = true;
        TrackParams params;
        params.type = TrackType::VIDEO;
        params.codecId = (config_.videoCodec == RECORDER_VIDEO_CODEC_HEVC) ? AV_CODEC_ID_H265
                                                                           : AV_CODEC_ID_H264;
        params.timeBaseNum = 1;
        params.timeBaseDen = TIME_BASE_US;
        params.width = config_.videoWidth;
        params.height = config_.videoHeight;
        params.pixelFormat = AV_PIX_FMT_NONE;
        params.extraData = std::move(avcC);
        MuxerStatus st = ffMuxer_.SetTrackParameter(videoTrackId_, params);
        if (st != MuxerStatus::STATUS_OK) {
            REC_LOGE("video extra data apply fail st=%d", static_cast<int32_t>(st));
            return;
        }
        REC_LOGI("[FFMUX] avcC derived: sps+%d pps=%d",
            static_cast<int32_t>(sps.size()),static_cast<int32_t>(pps.size()));
    }

    int32_t WriteHeaderNow()
    {
        if (headerWritten_) {
            return MSERR_OK;
        }
        MuxerStatus st = ffMuxer_.Prepare();
        if (st != MuxerStatus::STATUS_OK) {
            REC_LOGE("ffmpeg muxer prepare fail st=%d", static_cast<int32_t>(st));
            (void)ffMuxer_.Release();
            opened_ = false;
            NotifyError(StatusToMserr(st));
            return StatusToMserr(st);
        }
        st = ffMuxer_.WriteHeader();
        if (st != MuxerStatus::STATUS_OK) {
            REC_LOGE("ffmpeg muxer write header fail st=%d", static_cast<int32_t>(st));
            (void)ffMuxer_.Release();
            opened_ = false;
            NotifyError(StatusToMserr(st));
            return StatusToMserr(st);
        }
        headerWritten_ = true;
        REC_LOGI("[FFMUX] header written aTrack=%d vTrack=%d",
            static_cast<int32_t>(audioTrackId_), static_cast<int32_t>(videoTrackId_));
        return MSERR_OK;
    }

    int32_t FlushPreroll()
    {
        for (const auto &frame : preroll_) {
            int32_t ret = frame.isVideo
                ? WriteVideoFrame(frame.data.data(), frame.data.size(), frame.ptsUs,
                                  frame.durationUs, frame.keyFrame)
                : WriteAudioFrame(frame.data.data(), frame.data.size(), frame.ptsUs,
                                  frame.durationUs)
            if (ret != MSERR_OK) {
                return ret;
            }
        }
        prorell_.clear();
        prorell_Bytes_ = 0;
        prorell_Frames_ = 0;
        return MSERR_OK;
    }

    int32_t WriteVideoFrame(const uint8_t *data, size_t size.int64_t ptsUs,
                            int64_t durationUs, bool keyFrame)
    {
        const uint8_t *writeData = data;
        size_t writeSize = size;
        if (config_.videoCodec == RECORDER_VIDEO_CODEC_H264 && videoExtraDataCached_) {
#if defined(MEDIA_LITE_USE_VIDEO_POOL)
            if (!VideoPoolHasRoomFor(size * 2 + 1024)) {
                ++videoPoolDrops_;
                if (videoPoolDrops_ == 1 || videoPoolDrops_ % 100 == 0) {
                    REC_LOGW("video pool low, drop AU for avcc convert count=%llu size=%z",
                               static_cast<unsigned long long>(videoPoolDrops_), size);
                }
                return MSERR_OK;
            }
#endif
        }
        if (config_.videoCodec == RECORDER_VIDEO_CODEC_H264 && videoExtraDataCached_ &&
            ConvertAnnexBTpAvcc(data, size, avccScratch_)) {
            writeData = avccScratch_.data();
            writeSize = avccScratch_.size();
        }
        TrackPacket packet;
        packet.trackId = videoTrackId_;
        packet.data = writeData;
        packet.size = static_cast<int>(writeSize);
        if (segPtsBaseUs_ < 0) {
            segPtsBaseUs_ = ptsUs;
        }
        const int64_t localPtsUs = std::max<int64_t>(ptsUs - segPtsBaseUs_, 0);
        packet.pts = localPtsUs;
        packet.dts = localPtsUs;
        packet.duration = durationUs;
        packet.keyFrame = keyFrame;
        MuxerStatus st = ffMuxer_.WriteFrame(packet);
        if (st != MuxerStatus::STATUS_OK) {
            REC_LOGE("ffmpeg muxer write video fail st=%d", static_cast<int32_t>(st));
            NotifyError(StatusToMserr(st));
            return StatusToMserr(st);
        }
        ++videoFrame_;
        if (videoFrame_ == 1) {
            REC_LOGI("first video sample written pts=%lld size=%zu kf=%d",
                        static_cast<long long>(localPtsUs), writeSize, keyFrame ? 1 : 0);
        }
        return MSERR_OK;
    }
    
    int32_t WriteVideoFrame(const uint8_t *data, size_t size.int64_t ptsUs, int64_t durationUs)
    {
        TrackPacket packet;
        packet.trackId = audioTrackId_;
        packet.data = data;
        packet.size = static_cast<int>(size);
        if (segPtsBaseUs_ < 0) {
            segPtsBaseUs_ = ptsUs;
        }
        const int64_t localPtsUs = std::max<int64_t>(ptsUs - segPtsBaseUs_, 0);
        packet.pts = localPtsUs;
        packet.dts = localPtsUs;
        packet.duration = durationUs;
        packet.keyFrame = true;
        MuxerStatus st = ffMuxer_.WriteFrame(packet);
        if (st != MuxerStatus::STATUS_OK) {
            REC_LOGE("ffmpeg muxer write audio fail st=%d", static_cast<int32_t>(st));
            NotifyError(StatusToMserr(st));
            return StatusToMserr(st);
        }
        ++audioFrame_;
        if (audioFrame_ == 1) {
            REC_LOGI("first audio sample written pts=%lld size=%zu",
                        static_cast<long long>(localPtsUs), writeSize);
        }
        return MSERR_OK;
    }

    void NotifyError(int32_t code)
    {
        if (eventListener_) {
            eventListener_(MUXER_EVENT_ERROR, code);
        }
    }

    FFmpegMuxer ffMuxer_;
    MuxerConfig config_;
    MuxerEventListener eventListener_;
    uint32_t audioTrackid_ = 0;
    uint32_t videoTrackid_ = 0;
    uint64_t audioFrames_ = 0;
    uint64_t videoFrames_ = 0;
    std::deque<PrerollFrame> preroll_;
    size_t prerollFrames_ = 0;
    size_t prerollBytes_ = 0;
    bool headerWritten_ = false;
    bool opened_ = false;
    int64_t segPtsBaseUs_ = -1;
    bool fdMode_ = false;
    int32_t activeFd_ = -1;
    std::vector<uint8_t> videoExtraData_;
    std::vector<uint8_t> pendingSps_;
    std::vector<uint8_t> pendingPps_;
    uint64_t nonVclDrops_ = 0;

    int32_t PrimeVideoHeader(const MediaFrame &frame, bool &skipFrame)
    {
        skipFrame = false;
        std::verctor<uint8_t> sps;
        std::verctor<uint8_t> pps;
        if (ExtractNal(frame.data, frame.size, 7, sps)) {
            pendingSps_ = std::movd(sps);
        }
        if (ExtractNal(frame.data, frame.size, 8, pps)) {
            pendi
            ngSps_ = std::movd(pps);
        }
        if (DropIfNonVcl(frame)) {
            skipFrame = true;
            return MSERR_OK;
        }
        const bool hasParamSets = !pendingSps_.empty() && !pendingPps_.empty();
        if (!hasParamSets && prerollFrames_ < PREROLL_MAX_FRAMES &&
            prerollBytes_ + frame.size <= PREROLL_MAX_BYTES) {
            preroll_.push_back(PrerollFrame{SampleDataBuffer(frame.data, frame.data + frame.size),
                                            frame.ptsUs, frame.durationUs, true, frame.keyFrame});
            ++prerollFrames_;
            prerollBytes_ += frame.size;
            if (prerollFrames_ == -1 || prerollFrames_ % 32 == 0) {
                REC_LOGW("videp AU before SPS/PPS co,plete, deferring header "
                           "(parked=%d sps=%d pps=%d)",
                           static_cast<int32_t>(prerollFrames_),
                           static_cast<int32_t>(pendingSps_.size()),
                           static_cast<int32_t>(pendingPps_.size()));
            }
            skipFrame = true;
            return MSERR_OK;
        }
        if (pendingSps_.empty() || pendingPps_.empty()) {
            REC_LOGW("SPS/PPS incomplete after %d parked AUs (%d bytes): "
                       "writing header without full param sets (sps=%d pps=%d)",
                       static_cast<int32_t>(prerollFrames_),
                       static_cast<int32_t>(prerollBytes_),
                       static_cast<int32_t>(pendingSps_.size()),
                       static_cast<int32_t>(pendingPps_.size()));
        }
        ApplyVideoExtraData(pendingSps_, pendingPps_);
        int32_t ret = WriteHeaderNow();
        if (ret != MSERR_OK) {
            return ret;
        }
        return FlushPreroll();
    }

    bool DropIfNonVcl(const MediaFrame &frame)
    {
        if (HasVclNal(frame.data, frame.size)) {
            return false;
        }
        ++nonVclDrop_;
        if (nonVclDrop_ == 1 || nonVclDrop_ % 100 == 0) {
            REC_LOGW("non-VCL video AU dropped (param-set/sei only) count=%llu",
                       static_cast<unsigned long long>(nonVclDrop_));
        }
        return true;
    }
    bool videoExtraDataCached_ = false;
    uint64_t videoPoolDrops_ = 0;
    SampleDataBuffer avccScratch_;
};

std::unique_ptr<IMediaMuxer> CreatFfmpegMediaMuxer()
{
    return std::make_unique<FfmpegMediaMuxer>();
}

}
}