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
#include "ffmpeg_demuxer.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdarg>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

extern "C" {
#include "libavcodec/avcodec.h"
#include "libavformat/avformat.h"
#include "libavutil/avstring.h"
#include "libavutil/avutil.h"
#include "libavutil/error.h"
#include "libavutil/log.h"
#include "libavutil/mem.h"
}

#define DEMUX_LOGE(fmt, ...) do { } while (0)
static void DemuxAvLogCallback(void *avcl, int level, const char *fmt, va_list vl)
{
    (void)avcl;
    (void)level;
    (void)fmt;
    (void)vl;
}

#define DEMUX_LOGI(fmt, ...) do { } while (0)

namespace {
constexpr int IO_BUFFER_SIZE = 4096;
constexpr int64_t US_PER_SECOND = 1000000;

// Distinguish inaccessible files (missing or no permission, reported as
// ERR_FILE_OPEN_FAILED) from unsupported formats (ERR_FORMAT_NOT_SUPPORTED).
OHOS::Media::FfmpegAdapter::DemuxerStatus MapOpenError(int ret)
{
    using OHOS::Media::FfmpegAdapter::DemuxerStatus;
    if (ret == AVERROR(ENOENT) || ret == AVERROR(EACCES) || ret == AVERROR(EPERM)) {
        return DemuxerStatus::ERROR_IO;
    }
    if (ret == AVERROR(ENOMEM)) {
        return DemuxerStatus::ERROR_NO_MEMORY;
    }
    // AVERROR_INVALIDDATA usually means no matching demuxer in this trimmed build.
    if (ret == AVERROR_INVALIDDATA) {
        return DemuxerStatus::ERROR_UNSUPPORTED_FORMAT;
    }
    return DemuxerStatus::ERROR_UNKNOWN;
}

OHOS::Media::FfmpegAdapter::DemuxMediaType ToMediaType(AVMediaType type)
{
    using OHOS::Media::FfmpegAdapter::DemuxMediaType;
    switch (type) {
        case AVMEDIA_TYPE_VIDEO:
            return DemuxMediaType::VIDEO;
        case AVMEDIA_TYPE_AUDIO:
            return DemuxMediaType::AUDIO;
        case AVMEDIA_TYPE_SUBTITLE:
            return DemuxMediaType::SUBTITLE;
        case AVMEDIA_TYPE_DATA:
            return DemuxMediaType::DATA;
        case AVMEDIA_TYPE_ATTACHMENT:
            return DemuxMediaType::ATTACHMENT;
        default:
            return DemuxMediaType::UNKNOWN;
    }
}

// AMR containers carry no duration/bitrate; estimate duration from the fixed 20ms frame size.
// The stream is at EOF after the call; used only for metadata extraction.
int64_t EstimateAmrDurationUs(AVFormatContext *formatContext)
{
    if (formatContext == nullptr) {
        return 0;
    }
    AVPacket *packet = av_packet_alloc();
    if (packet == nullptr) {
        return 0;
    }
    constexpr int64_t AMR_FRAME_US = 20000;
    int64_t frames = 0;
    while (av_read_frame(formatContext, packet) >= 0) {
        frames++;
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    return frames * AMR_FRAME_US;
}

// Accumulate AMR frames (20ms each) directly from TOC headers in the file,
// bypassing AVIOContext/probesize limits that would skew the estimate.
int64_t EstimateAmrDurationByFile(const std::string &path)
{
    if (path.empty()) {
        return 0;
    }
    FILE *fp = fopen(path.c_str(), "rb");
    if (fp == nullptr) {
        return 0;
    }
    static const int NB_FRAME_BYTES[16] = { 13, 14, 16, 18, 20, 21, 27, 32, 6, 0, 0, 0, 0, 0, 0, 1 };
    static const int WB_FRAME_BYTES[16] = { 18, 24, 33, 37, 41, 47, 51, 59, 61, 6, 0, 0, 0, 0, 1, 1 };
    char magic[9] = { 0 };
    size_t n = fread(magic, 1, sizeof(magic), fp);
    bool isWb = (n >= 9 && memcmp(magic, "#!AMR-WB\n", 9) == 0);
    bool isNb = (n >= 6 && memcmp(magic, "#!AMR\n", 6) == 0);
    if (!isWb && !isNb) {
        fclose(fp);
        return 0;
    }
    if (fseek(fp, isWb ? 9 : 6, SEEK_SET) != 0) {
        fclose(fp);
        return 0;
    }
    const int *frameBytes = isWb ? WB_FRAME_BYTES  : NB_FRAME_BYTES;
    int64_t frames = 0;
    while (true) {
        int toc = fgetc(fp);
        if (toc == EOF){
            break;
        }
        int frameType = (toc >> 3) & 0x0F;
        int size = frameBytes[frameType];
        if (size <= 0) {
            break;
        }
        if (size == 1) {
            // frame_type=15 means no data and is not a frame.
            continue;
        }
        if (fseek(fp, size - 1, SEEK_CUR) != 0) {
            break;
        }
        frames++;
    }
    fclose(fp);
    return frames * 20000;
}

int64_t TimeFromFfmpeg(int64_t timestamp, AVRational timeBase)
{
    if (timestamp == AV_NOPTS_VALUE || timeBase.den == 0) {
        return 0;
    }
    return av_rescale_q(timestamp, timeBase, AVRational { 1, US_PER_SECOND});
}

int64_t TimeToFfmpeg(int64_t timeUs, AVRational timeBase)
{
    if (timeBase.den == 0) {
        return 0;
    }
    return av_rescale_q(timeUs, AVRational { 1, US_PER_SECOND}, timeBase);
}

int SeekFlags(OHOS::Media::FfmpegAdapter::DemuxSeekMode mode)
{
    using OHOS::Media::FfmpegAdapter::DemuxSeekMode;
    switch (mode) {
        case DemuxSeekMode::SEEK_PREVIOUS_SYNC:
            return AVSEEK_FLAG_FRAME | AVSEEK_FLAG_BACKWARD;
        case DemuxSeekMode::SEEK_NEXT_SYNC:
            return AVSEEK_FLAG_FRAME;
        case DemuxSeekMode::SEEK_CLOSEST_SYNC:
        case DemuxSeekMode::SEEK_CLOSEST:
            return AVSEEK_FLAG_FRAME | AVSEEK_FLAG_BACKWARD;
        default:
            return AVSEEK_FLAG_FRAME | AVSEEK_FLAG_BACKWARD;
    }
}

const char *GuessFormatByExtension(const std::string &path)
{
    auto pos = path.find_last_of('.');
    if (pos == std::string::npos) {
        return nullptr;
    }
    std::string ext = path.substr(pos);
    if (av_strcasecmp(ext.c_str(), ".mp3") == 0) {
        return "mp3";
    }
    if (av_strcasecmp(ext.c_str(), ".m4a") == 0 || av_strcasecmp(ext.c_str(), ".mp4") == 0) {
        return "mov";
    }
    if (av_strcasecmp(ext.c_str(), ".aac") == 0) {
        return "aac";
    }
    if (av_strcasecmp(ext.c_str(), ".oga") == 0 || av_strcasecmp(ext.c_str(), ".ogg") == 0 ||
        av_strcasecmp(ext.c_str(), ".opus") == 0) {
        return "ogg";
    }
    if (av_strcasecmp(ext.c_str(), ".flac") == 0) {
        return "flac";
    }
    if (av_strcasecmp(ext.c_str(), ".wav") == 0) {
        return "wav";
    }
    if (av_strcasecmp(ext.c_str(), ".amr") == 0) {
        return "amr";
    }
    if (av_strcasecmp(ext.c_str(), ".flv") == 0) {
        return "flv";
    }
    if (av_strcasecmp(ext.c_str(), ".m3u8") == 0) {
        return "hls";
    }
    return nullptr;
}

// Containers outside the supported scope (flv/webm/mkv) are rejected up front
// as unsupported formats.
bool IsUnsupportedExtension(const std::string &path)
{
    auto pos = path.find_last_of('.');
    if (pos == std::string::npos) {
        return false;
    }
    std::string ext = path.substr(pos);
    return av_strcasecmp(ext.c_str(), ".flv") == 0 ||
           av_strcasecmp(ext.c_str(), ".webm") == 0 ||
           av_strcasecmp(ext.c_str(), ".mkv") == 0;
}

// Parse the ADTS header directly for sample rate and channel count,
// which codecpar may leave empty in this trimmed build.
bool ParseAdtsAudioConfig(const std::string &path, int &sampleRate, int &channels)
{
    static const int ADTS_SAMPLE_RATE[13] = {
        96000, 88200, 64000, 48000, 44100, 32000, 24000,
        22050, 16000, 12000, 11025, 8000, 7350
    };
    if (path.empty()) {
        return false;
    }
    FILE *fp = fopen(path.c_str(), "rb");
    if (fp == nullptr) {
        return false;
    }
    unsigned char buf[64] = { 0 };
    size_t n = fread(buf, 1, sizeof(buf), fp);
    fclose(fp);
    if (n < 7) {
        return false;
    }
    for (size_t i = 0; i + 7 <= n; i++) {
        if (buf[i] != 0xFF || (buf[i + 1] & 0xF0) != 0xF0 || (buf[i + 1] & 0x06) != 0x00) {
            continue;
        }
        int sfIndex = (buf[i + 2] >> 2) & 0x0F;
        int channelConfig = ((buf[i + 2] & 0x01) << 2) | ((buf[i + 3] >> 6) & 0x03);
        if (sfIndex >= 13) {
            continue;
        }
        sampleRate = ADTS_SAMPLE_RATE[sfIndex];
        channels = (channelConfig >= 1 && channelConfig <= 7) ? channelConfig : 0;
        return true;
    }
    return false;
}

// Parse FLAC STREAMINFO directly: open_input fills extradata but sample
// rate/channels only arrive via find_stream_info, which is skipped on this
// build.

bool FillFlacStreamInfo(const AVCodecParameters *par,
                        OHOS::Media::FfmpegAdapter::StreamInfo &stream)
{
    constexpr int FLAC_STREAMINFO_EXTRADATA_SIZE = 18;
    if (par == nullptr || par->codec_id != AV_CODEC_ID_FLAC ||
        par->extradata == nullptr || par->extradata_size < FLAC_STREAMINFO_EXTRADATA_SIZE) {
        return false;
    }
    const uint8_t *info = par->extradata;

    int sampleRate = (info[10] << 12) | (info[11] << 4) | (info[12] >> 4);
    int channels = ((info[12] >> 1) & 0x07) + 1;
    if (sampleRate <= 0) {
        return false;
    }
    stream.sampleRate = sampleRate;
    stream.channels = channels;
    return true;
}
}

namespace OHOS {
namespace Media {
namespace FfmpegAdapter {
FFmpegDemuxer::FFmpegDemuxer(std::string formatName) : formatName_(std::move(formatName)) {}

FFmpegDemuxer::~FFmpegDemuxer()
{
    (void)Release();
}

DemuxerStatus FFmpegDemuxer::SetInputPath(const std::string &path)
{
    inputPath_ = path;
    source_ = DemuxerSource {};
    return DemuxerStatus::STATUS_OK;
}

DemuxerStatus FFmpegDemuxer::SetDataSource(const DemuxerSource &source)
{
    if (source.read == nullptr) {
        return DemuxerStatus::ERROR_INVALID_PARAMETER;
    }
    source_ = source;
    inputPath_.clear();
    return DemuxerStatus::STATUS_OK;
}

DemuxerStatus FFmpegDemuxer::Init()
{
    if (!inputPath_.empty() && IsUnsupportedExtension(inputPath_)) {
        DEMUX_LOGE("[MDK-0602] Init unsupported container by extension: %s", inputPath_.c_str());
        return DemuxerStatus::ERROR_UNSUPPORTED_FORMAT;
    }
    const char *formatName = nullptr;
    if (!formatName_.empty()) {
        formatName = formatName_.c_str();
    } else if (!inputPath_.empty()) {
        formatName = GuessFormatByExtension(inputPath_);
    }

    if (formatName == nullptr) {
        return DemuxerStatus::STATUS_OK;
    }

    auto inputFormat = const_cast<AVInputFormat *>(av_find_input_format(formatName));
    if (inputFormat == nullptr) {
        DEMUX_LOGE("unsupported input format '%s'", formatName);
        return DemuxerStatus::ERROR_UNSUPPORTED_FORMAT; 
    }
    inputFormat_ = std::shared_ptr<AVInputFormat>(inputFormat, [](AVInputFormat *) {});
    return DemuxerStatus::STATUS_OK;
}

AVIOContext *FFmpegDemuxer::AllocAvIoCtx()
{
    ioContext_.offset = 0;
    ioContext_.eos = false;
    bool seekable = false;

    if (source_.read != nullptr) {
        ioContext_.source = source_;
        seekable = source_.seek != nullptr;
    } else if (!inputPath_.empty()) {
        ioContext_.fp = fopen(inputPath_.c_str(), "rb");
        if (ioContext_.fp == nullptr) {
            DEMUX_LOGE("fopen '%s' failed, errno = %d", inputPath_.c_str(), errno);
            return nullptr;
        }
        seekable = true;
    } else {
        DEMUX_LOGE("neither input path nor data source is configured");
        return nullptr;
    }

    auto buffer = static_cast<unsigned char *>(av_malloc(IO_BUFFER_SIZE));
    if (buffer == nullptr) {
        return nullptr;
    }
    AVIOContext *avioContext = avio_alloc_context(buffer, IO_BUFFER_SIZE, 0,
                                                  static_cast<void *>(&ioContext_),
                                                  IoRead, IoWrite, IoSeek);
    if (avioContext == nullptr) {
        av_free(buffer);
        return nullptr;
    }
    avioContext->seekable = seekable ? AVIO_SEEKABLE_NORMAL : 0;
    avioContext->buf_ptr = avioContext->buf_end;
    avioContext->write_flag = 0;
    return avioContext;
}

void FFmpegDemuxer::DeInitAvIoCtx(AVIOContext *ptr)
{
    if (ptr != nullptr) {
        ptr->opaque = nullptr;
        av_freep(&ptr->buffer);
        avio_context_free(&ptr);
    }
}

void FFmpegDemuxer::ResetIoCtx()
{
    if (ioContext_.fp != nullptr) {
        fclose(ioContext_.fp);
        ioContext_.fp = nullptr;
    }
    ioContext_.source = DemuxerSource {};
    ioContext_.offset = 0;
    ioContext_.eos = false;
}

DemuxerStatus FFmpegDemuxer::Prepare()
{
    av_log_set_callback(DemuxAvLogCallback);
    if (formatContext_ != nullptr) {
        return DemuxerStatus::STATUS_OK;
    }

    AVFormatContext *formatContext = avformat_alloc_context();
    if (formatContext == nullptr) {
        return DemuxerStatus::ERROR_NO_MEMORY;
    }

    const bool useCustomIo = (source_.read != nullptr);
    AVIOContext *avioContext = nullptr;
    const char *inputName = nullptr;
    if (useCustomIo) {
        avioContext = AllocAvIoCtx();
        if (avioContext == nullptr) {
            avformat_free_context(formatContext);
            return DemuxerStatus::ERROR_IO;
        }
        formatContext->pb = avioContext;
        formatContext->flags = static_cast<uint32_t>(formatContext->flags) |
                               static_cast<uint32_t>(AVFMT_FLAG_CUSTOM_IO);
    } else if (!inputPath_.empty()) {
        // Check accessibility first so missing/no-permission files are not misreported.
        struct stat st {};
        if (stat(inputPath_.c_str(), &st) != 0) {
            DEMUX_LOGE("[MDK-0608] stat '%s' failed, errno=%d", inputPath_.c_str(), errno);
            avformat_free_context(formatContext);
            return DemuxerStatus::ERROR_IO;
        }
        inputName = inputPath_.c_str();
    } else {
        avformat_free_context(formatContext);
        return DemuxerStatus::ERROR_IO;
    }

    AVDictionary *opts = nullptr;
    av_dict_set(&opts, "probesize", "8192", 0);
    av_dict_set(&opts, "analyzeduration", "0", 0);
    int ret = avformat_open_input(&formatContext, inputName, inputFormat_.get(), &opts);
    av_dict_free(&opts);
    if (ret < 0) {
        DemuxerStatus status = MapOpenError(ret);
        DEMUX_LOGE("[MDK-0608] avformat_open_input failed: %d status=%d", ret, static_cast<int>(status));
        if (useCustomIo) {
            DeInitAvIoCtx(avioContext);
        }
        return status;
    }

    formatContext_ = std::shared_ptr<AVFormatContext>(formatContext, [useCustomIo](AVFormatContext *ptr) {
        if (ptr == nullptr) {
            return;
        }

        AVIOContext *pb = useCustomIo ? ptr->pb : nullptr;
        avformat_close_input(&ptr);
        if (useCustomIo) {
            DeInitAvIoCtx(pb);
        }
    });

    if (!ParseMediaData()) {
        return DemuxerStatus::ERROR_UNKNOWN;
    }
    return DemuxerStatus::STATUS_OK;
}

bool FFmpegDemuxer::ParseMediaData()
{
    auto formatContext = formatContext_.get();
    if (!ParseFormatInfo(formatContext)) {
        return false;
    }
    if (!ParseStreams(formatContext)) {
        return false;
    }
    FinalizeMediaInfo(formatContext);
    mediaInfoReady_ = true;
    DEMUX_LOGI("media info parsed: %s, streams=%u, duration=%lld us",
               mediaInfo_.formatName.c_str(), formatContext->nb_streams,
               static_cast<long long>(mediaInfo_.durationUs));
    return true;
}

bool FFmpegDemuxer::ParseFormatInfo(AVFormatContext *formatContext)
{
    if (formatContext == nullptr) {
        return false;
    }
    // For mov-family containers avformat_open_input() has already parsed the
    // moov box and filled codecpar (codec id, sample rate, channels, extradata)
    // as well as duration/bitrate. avformat_find_stream_info() is not needed
    // and currently traps on this trimmed liteos build, so skip it there.
    // FLAC likewise: STREAMINFO is already parsed by open_input, so skip
    // find_stream_info there as well.
    const char *ifmtName = (formatContext->iformat != nullptr &&
                            formatContext->iformat->name != nullptr) ? formatContext->iformat->name : "";
    bool isMovFamily = std::strstr(ifmtName, "mov") != nullptr;
    bool isFlac = std::strstr(ifmtName, "flac") != nullptr;
    int ret = 0;
    if (!isMovFamily && !isFlac) {
        ret = avformat_find_stream_info(formatContext, nullptr);
    }
    if (ret < 0) {
        DEMUX_LOGE("avformat_find_stream_info failed: %d", ret);
        return false;
    }
    mediaInfo_ = DemuxMediaInfo {};
    if (formatContext->iformat != nullptr) {
        mediaInfo_.formatName =
            formatContext->iformat->name != nullptr ? formatContext->iformat->name : "";
        mediaInfo_.longName = 
            formatContext->iformat->long_name != nullptr ? formatContext->iformat->long_name : "";
    }
    mediaInfo_.durationUs = formatContext->duration > 0 ? formatContext->duration : 0;
    mediaInfo_.bitRate = formatContext->bit_rate;
    return true;
}


void FFmpegDemuxer::ParseVideoStreamInfo(AVStream *avStream, AVCodecParameters *par, StreamInfo &stream)
{
    stream.width = par->width;
    stream.height = par->height;
    stream.pixelFormat = par->format;
    AVRational frameRate = avStream->avg_frame_rate;
    if (frameRate.num <= 0 || frameRate.den <= 0) {
        frameRate = avStream->r_frame_rate;
    }
    if (frameRate.den > 0) {
        stream.fps = (frameRate.num + frameRate.den / 2) / frameRate.den;
    }
}

void FFmpegDemuxer::ParseAdtsFallbackInfo(AVCodecParameters *par, StreamInfo &stream)
{
    if (par->codec_id != AV_CODEC_ID_AAC || stream.sampleRate > 0) {
        return;
    }
    int adtsRate = 0;
    int adtsChannels = 0;
    if (!ParseAdtsAudioConfig(inputPath_, adtsRate, adtsChannels)) {
        return;
    }
    stream.sampleRate = adtsRate;
    if (stream.channels <= 0) {
        stream.channels = adtsChannels;
    }
    DEMUX_LOGI("[MDK-0611] aac adts fallback sampleRate=%d channels=%d",
               stream.sampleRate, stream.channels);
}

void FFmpegDemuxer::ParseAudioStreamInfo(AVStream *avStream, AVCodecParameters *par, StreamInfo &stream)
{
    (void)avStream;
    stream.sampleRate = par->sample_rate;
    stream.channels = par->ch_layout.nb_channels;
    stream.sampleFormat = par->format;
    stream.channelLayout = par->ch_layout.u.mask;
    ParseAdtsFallbackInfo(par, stream);
    if ((stream.sampleRate <= 0 || stream.channels <= 0) && FillFlacStreamInfo(par, stream)) {
        DEMUX_LOGI("[MDK-0612] flac streaminfo fallback sampleRate=%d channels=%d",
                   stream.sampleRate, stream.channels);
    }
}

bool FFmpegDemuxer::ParseStreamInfo(AVFormatContext *formatContext, unsigned int index,
                                    StreamInfo &stream)
{
    if (formatContext->streams[index] == nullptr || formatContext->streams[index]->codecpar == nullptr) {
        return false;
    }
    AVStream *avStream = formatContext->streams[index];
    AVCodecParameters *par = avStream->codecpar;
    stream.index = static_cast<int32_t>(index);
    stream.type = ToMediaType(par->codec_type);
    stream.codecId = static_cast<int>(par->codec_id);
    const char* codecName = avcodec_get_name(par->codec_id);
    stream.codecName = codecName != nullptr ? codecName : "";
    stream.bitRate = par->bit_rate;
    if (par->codec_type == AVMEDIA_TYPE_VIDEO) {
        ParseVideoStreamInfo(avStream, par, stream);
    } else if (par->codec_type == AVMEDIA_TYPE_AUDIO) {
        ParseAudioStreamInfo(avStream, par, stream);
    }
    stream.durationUs = TimeFromFfmpeg(avStream->duration, avStream->time_base);
    stream.timeBaseNum = avStream->time_base.num;
    stream.timeBaseDen = avStream->time_base.den;
    if (par->extradata != nullptr && par->extradata_size > 0) {
        stream.extradata.assign(par->extradata, par->extradata + par->extradata_size);
    } else if (par->extradata_size < 0) {
        DEMUX_LOGE("parse: stream %u invalid extradata_size=%d", index, par->extradata_size);
    }
    return true;
}

bool FFmpegDemuxer::ParseStreams(AVFormatContext *formatContext)
{
    if (formatContext == nullptr) {
        return false;
    }
    for (unsigned int i = 0; i < formatContext->nb_streams; i++) {
        AVStream *avStream = formatContext->streams[i];
        if (avStream != nullptr &&
            (avStream->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0) {
            // Skip embedded cover art so it is not treated as a video track.
            continue;
        }
        StreamInfo stream;
        if (!ParseStreamInfo(formatContext, i, stream)) {
            DEMUX_LOGE("parse: invalid stream at index %u", i);
            return false;
        }
        mediaInfo_.streams.push_back(std::move(stream));
    }
    return true;
}

void FFmpegDemuxer::FinalizeMediaInfo(AVFormatContext *formatContext)
{
    int64_t maxStreamDurationUs = 0;
    int64_t totalStreamBitRate = 0;
    for (const auto &stream : mediaInfo_.streams) {
        if (stream.durationUs > maxStreamDurationUs) {
            maxStreamDurationUs = stream.durationUs;
        }
        if (stream.bitRate > 0) {
            totalStreamBitRate += stream.bitRate;
        }
    }
    if (mediaInfo_.durationUs <= 0) {
        mediaInfo_.durationUs = maxStreamDurationUs;
    }
    if (mediaInfo_.durationUs <= 0 && std::strstr(mediaInfo_.formatName.c_str(), "amr") != nullptr) {
        int64_t estimatedUs = EstimateAmrDurationByFile(inputPath_);
        if (estimatedUs <= 0) {
            estimatedUs = EstimateAmrDurationUs(formatContext);
        }
        mediaInfo_.durationUs = estimatedUs;
        DEMUX_LOGI("[MDK-060f] amr duration estimated by frame count, durUs=%lld",
                    static_cast<long long>(mediaInfo_.durationUs));
    }
    if (mediaInfo_.bitRate > 0) {
        return;
    }
    if (totalStreamBitRate > 0) {
        mediaInfo_.bitRate = totalStreamBitRate;
        return;
    }
    if (mediaInfo_.durationUs <= 0 || formatContext == nullptr || formatContext->pb == nullptr) {
        return;
    }
    int64_t fileSize = avio_size(formatContext->pb);
    if (fileSize > 0) {
        mediaInfo_.bitRate = fileSize * 8 * AV_TIME_BASE / mediaInfo_.durationUs;
    }
}

DemuxerStatus FFmpegDemuxer::GetMediaInfo(DemuxMediaInfo &mediaInfo) 
{
    if (!mediaInfoReady_ && !ParseMediaData()) {
        return DemuxerStatus::ERROR_WRONG_STATE;
    }
    mediaInfo = mediaInfo_;
    return DemuxerStatus::STATUS_OK;
}

size_t FFmpegDemuxer::GetTrackCount()
{
    return mediaInfo_.streams.size();
}

DemuxerStatus FFmpegDemuxer::SelectTrack(int32_t trackId)
{
    if (trackId < 0 || static_cast<size_t>(trackId) >= mediaInfo_.streams.size()) {
        return DemuxerStatus::ERROR_INVALID_PARAMETER;
    }
    if (std::find(selectedTrackIds_.begin(), selectedTrackIds_.end(), trackId) == selectedTrackIds_.end()) {
        selectedTrackIds_.push_back(trackId);
    }
    return DemuxerStatus::STATUS_OK;
}

DemuxerStatus FFmpegDemuxer::UnselectTrack(int32_t trackId)
{
    selectedTrackIds_.erase(std::remove(selectedTrackIds_.begin(), selectedTrackIds_.end(), trackId),
                            selectedTrackIds_.end());
    return DemuxerStatus::STATUS_OK;
}

DemuxerStatus FFmpegDemuxer::GetSelectedTracks(std::vector<int32_t> &trackIds)
{
    trackIds = selectedTrackIds_;
    return DemuxerStatus::STATUS_OK;
}

DemuxerStatus FFmpegDemuxer::ReadFrame(FrameInfo &frame)
{
    if (formatContext_ == nullptr) {
        return DemuxerStatus::ERROR_WRONG_STATE;
    }
    AVPacket *packet = av_packet_alloc();
    if (packet == nullptr) {
        return DemuxerStatus::ERROR_NO_MEMORY;
    }

    int ret = 0;
    do {
        ret = av_read_frame(formatContext_.get(), packet);
    } while (ret >= 0 && !selectedTrackIds_.empty() &&
            std::find(selectedTrackIds_.begin(), selectedTrackIds_.end(), packet->stream_index) ==
                selectedTrackIds_.end());
    
    if (ret < 0) {
        av_packet_free(&packet);
        return ret == AVERROR_EOF ? DemuxerStatus::END_OF_STREAM : DemuxerStatus::ERROR_IO;
    }

    AVStream *avStream = formatContext_->streams[packet->stream_index];
    frame = FrameInfo {};
    frame.trackId = static_cast<uint32_t>(packet->stream_index);
    frame.type = ToMediaType(avStream->codecpar->codec_type);
    if (packet->data != nullptr && packet->size > 0) {
        if (!frame.data.Append(packet->data, static_cast<size_t>(packet->size))) {
            DEMUX_LOGE("append frame data fail, no memory, size=%d", packet->size);
            av_packet_free(&packet);
            return DemuxerStatus::ERROR_NO_MEMORY;
        }
    }
    frame.ptsUs = TimeFromFfmpeg(packet->pts, avStream->time_base);
    frame.dtsUs = TimeFromFfmpeg(packet->dts, avStream->time_base);
    frame.durationUs = TimeFromFfmpeg(packet->duration, avStream->time_base);
    frame.position = packet->pos;
    frame.keyFrame = (packet->flags & AV_PKT_FLAG_KEY) != 0;
    av_packet_free(&packet);
    return DemuxerStatus::STATUS_OK;
}

DemuxerStatus FFmpegDemuxer::SeekTo(int32_t trackId, int64_t seekTimeUs, DemuxSeekMode mode,
                                    int64_t &realSeekTimeUs)
{
    if (formatContext_ == nullptr) {
        return DemuxerStatus::ERROR_WRONG_STATE;
    }
    if (trackId == -1) {
        trackId = av_find_default_stream_index(formatContext_.get());
    }
    if (trackId < 0 || static_cast<unsigned int>(trackId) >= formatContext_->nb_streams) {
        return DemuxerStatus::ERROR_INVALID_PARAMETER;
    }

    AVStream *avStream = formatContext_->streams[trackId];
    int64_t ffTime = TimeToFfmpeg(seekTimeUs, avStream->time_base);
    int flags = SeekFlags(mode);
    int ret = av_seek_frame(formatContext_.get(), trackId, ffTime, flags);
    if (ret < 0) {
        DEMUX_LOGE("av_seek_frame failed: %d", ret);
        return DemuxerStatus::ERROR_IO;
    }
    realSeekTimeUs = TimeFromFfmpeg(ffTime, avStream->time_base);
    return DemuxerStatus::STATUS_OK;
}

DemuxerStatus FFmpegDemuxer::Reset()
{
    mediaInfo_ = DemuxMediaInfo {};
    mediaInfoReady_ = false;
    selectedTrackIds_.clear();
    return DemuxerStatus::STATUS_OK;
}

DemuxerStatus FFmpegDemuxer::Release()
{
    formatContext_.reset();
    ResetIoCtx();
    inputFormat_.reset();
    mediaInfo_ = DemuxMediaInfo {};
    mediaInfoReady_ = false;
    selectedTrackIds_.clear();
    return DemuxerStatus::STATUS_OK;
}

int FFmpegDemuxer::IoRead(void *opaque, uint8_t *buf, int bufSize)
{
    auto ioCtx = static_cast<IOContext *>(opaque);
    if (ioCtx == nullptr || buf == nullptr || bufSize <= 0) {
        return AVERROR(EINVAL);
    }

    int readSize = -1;
    if (ioCtx->fp != nullptr) {
        size_t n = fread(buf, 1, static_cast<size_t>(bufSize), ioCtx->fp);
        if (n == 0) {
            ioCtx->eos = true;
            return AVERROR_EOF;
        }
        readSize = static_cast<int>(n);
    } else if (ioCtx->source.read != nullptr) {
        readSize = ioCtx->source.read(buf, bufSize);
    }

    if (readSize <= 0) {
        return readSize == 0 ? AVERROR_EOF : readSize;
    }
    ioCtx->offset += readSize;
    return readSize;
}

int FFmpegDemuxer::IoWrite(void *opaque, const uint8_t *buf, int bufSize)
{
    (void)opaque;
    (void)buf;
    (void)bufSize;
    return 0;
}

int64_t FFmpegDemuxer::GetSourceSize(const IOContext &ioCtx)
{
    if (ioCtx.source.size != nullptr) {
        return ioCtx.source.size();
    }
    if (ioCtx.fp == nullptr) {
        return -1;
    }
    struct stat st;
    if (fstat(fileno(ioCtx.fp), &st) != 0) {
        return AVERROR(errno);
    }
    return static_cast<int64_t>(st.st_size);
}

int64_t FFmpegDemuxer::SeekSourceFile(const IOContext &ioCtx, int64_t offset, int whence)
{
    if (ioCtx.fp == nullptr) {
        return -1;
    }

    int64_t base = 0;
    if (whence == SEEK_CUR) {
        base = ioCtx.offset;
    } else if (whence == SEEK_END) {
        int64_t size = GetSourceSize(ioCtx);
        if (size < 0) {
            return size;
        }
        base = size;
    } else if (whence != SEEK_SET) {
        return AVERROR(EINVAL);
    }
    if ((offset > 0 && base > INT64_MAX - offset) || (offset < 0 && base < INT64_MIN - offset)) {
        return AVERROR(EOVERFLOW);
    }
    int64_t target = base + offset;
    if (target < 0 || target > static_cast<int64_t>(LONG_MAX)) {
        return AVERROR(EOVERFLOW);
    }
    if (fseek(ioCtx.fp, static_cast<long>(target), SEEK_SET) != 0) {
        return AVERROR(errno);
    }
    return target;
}

int64_t FFmpegDemuxer::IoSeek(void *opaque, int64_t offset, int whence)
{
    auto ioCtx = static_cast<IOContext *>(opaque);
    if (ioCtx == nullptr) {
        return -1;
    }
    if (whence == AVSEEK_SIZE) {
        return GetSourceSize(*ioCtx);
    }
    int64_t newPos = ioCtx->source.seek != nullptr ? ioCtx->source.seek(offset, whence)
                                                   : SeekSourceFile(*ioCtx, offset, whence);
    if (newPos >= 0) {
        ioCtx->offset = newPos;
    }
    return newPos;
}
}
}
}