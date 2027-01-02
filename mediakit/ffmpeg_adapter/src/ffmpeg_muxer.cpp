/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License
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

#include "ffmpeg_muxer.h"

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstring>

extern "C" {
#include "libavcodec/avcodec.h"
#include "libavformat/avio.h"
#include "libavformat/avformat.h"
#include "libavformat/mux.h"
#include "libavformat/url.h"
#include "libavutil/avutil.h"
#include "libavutil/dict.h"
#include "libavutil/error.h"
#include "libavutil/log.h"
#include "libavutil/mem.h"
}

#define MUXER_LOGE(fmt, ...) do { } while (0)

namespace {
constexpr int IO_BUFFER_SIZE = 4096;

void MuxerAvLogCallback(void *avcl, int level, const char *fmt, va_list vl)
{
    (void)avcl;
    (void)level;
    (void)fmt;
    (void)vl;
}

void EnsureAvLogCallback()
{
    av_log_set_callback(MuxerAvLogCallback);
}
}

extern "C" int ff_rtp_chain_mux_open(AVFormatContext **)
{
    return AVERROR(ENOSYS);
}

namespace OHOS {
namespace Media {
namespace FfmpegAdapter {

FFmpegMuxer::FFmpegMuxer(std::string formatName) : formatName_(std::move(formatName)) {}

FFmpegMuxer::~FFmpegMuxer()
{
    (void)Release();
}

MuxerStatus FFmpegMuxer::SetOutputPath(const std::string &url)
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    url_ = url;
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::SetDataSink(const MuxerSink &sink)
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    sink_ = sink;
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::SetFormat(const std::string &formatName)
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    if (formatName.empty()) {
        return MuxerStatus::ERROR_INVALID_PARAMETER;
    }
    if (formatContext_ != nullptr || outputFormat_ != nullptr) {
        return MuxerStatus::ERROR_WRONG_STATE;
    }
    formatName_ = formatName;
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::Release()
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    outputFormat_.reset();
    cachePacket_.reset();
    formatContext_.reset();
    customIo_ = false;
    ResetIoCtx();
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::Deinit()
{
    return Release();
}

void FFmpegMuxer::ResetIoCtx()
{
    ioContext_.sink = MuxerSink {};
    ioContext_.pos = 0;
    ioContext_.end = 0;
}

MuxerStatus FFmpegMuxer::InitAvIoCtx(AVIOContext **out)
{
    if (out == nullptr) {
        return MuxerStatus::ERROR_INVALID_PARAMETER;
    }
    *out = nullptr;
    if (outputFormat_ != nullptr && (outputFormat_->flags & AVFMT_NOFILE) != 0) {
        return MuxerStatus::STATUS_OK;
    }
    if (sink_.write != nullptr && sink_.seek != nullptr) {
        auto buffer = static_cast<unsigned char *>(av_malloc(IO_BUFFER_SIZE));
        if (buffer == nullptr) {
            MUXER_LOGE("av_malloc io buffer failed");
            return MuxerStatus::ERROR_NO_MEMORY;
        }
        ioContext_.sink = sink_;
        AVIOContext *avioContext = avio_alloc_context(buffer, IO_BUFFER_SIZE, 1,
                                                      static_cast<void *>(&ioContext_),
                                                      IoRead, IoWrite, IoSeek);
        if (avioContext == nullptr) {
            av_free(buffer);
            return MuxerStatus::ERROR_NO_MEMORY;
        }
        avioContext->seekable = AVIO_SEEKABLE_NORMAL;
        customIo_ = true;
        *out = avioContext;
        return MuxerStatus::STATUS_OK;
    }

    if (!url_.empty()) {
        AVIOContext *avioContext = nullptr;
        if (avio_open(&avioContext, url_.c_str(), AVIO_FLAG_WRITE) < 0) {
            MUXER_LOGE("avio_open '%s' failed", url_.c_str());
            return MuxerStatus::ERROR_IO;
        }
        customIo_ = false;
        *out = avioContext;
        return MuxerStatus::STATUS_OK;
    }

    MUXER_LOGE("neither data sink nor output path is configured");
    return MuxerStatus::ERROR_WRONG_STATE;
}

void FFmpegMuxer::DeInitAvIoCtx(AVIOContext *ptr)
{
    if (ptr == nullptr) {
        return;
    }
    if (ptr->opaque == static_cast<void *>(&ioContext_)) {
        ptr->opaque = nullptr;
        av_freep(&ptr->buffer);
        avio_context_free(&ptr);
    } else {
        avio_closep(&ptr);
    }
}

MuxerStatus FFmpegMuxer::InitFormatCtxLocked()
{
    if (formatContext_ == nullptr) {
        AVIOContext *ioCtx = nullptr;
        auto ret = InitAvIoCtx(&ioCtx);
        if (ret != MuxerStatus::STATUS_OK) {
            return ret;
        }
        auto fmt = avformat_alloc_context();
        if (fmt == nullptr) {
            DeInitAvIoCtx(ioCtx);
            return MuxerStatus::ERROR_NO_MEMORY;
        }
        fmt->pb = ioCtx;
        fmt->oformat = outputFormat_.get();
        if (!url_.empty()) {
            fmt->url = av_strdup(url_.c_str());
            if (fmt->url == nullptr) {
                avformat_free_context(fmt);
                DeInitAvIoCtx(ioCtx);
                return MuxerStatus::ERROR_NO_MEMORY;
            }
        }
        if (customIo_) {
            fmt->flags = static_cast<uint32_t>(fmt->flags) | static_cast<uint32_t>(AVFMT_FLAG_CUSTOM_IO);
        }
        formatContext_ = std::shared_ptr<AVFormatContext>(fmt, [this](AVFormatContext *ptr) {
            if (ptr != nullptr) {
                AVIOContext *pb = ptr->pb;
                avformat_free_context(ptr);
                DeInitAvIoCtx(pb);
            }
        });
    }
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::Init()
{
    EnsureAvLogCallback();
    auto outputFormat = const_cast<AVOutputFormat *>(av_guess_format(formatName_.c_str(), nullptr, nullptr));
    if (outputFormat == nullptr) {
        MUXER_LOGE("unsupported muxer '%s'", formatName_.c_str());
        return MuxerStatus::ERROR_UNSUPPORTED_FORMAT;
    }

    auto pkt = av_packet_alloc();
    if (pkt == nullptr) {
        return MuxerStatus::ERROR_NO_MEMORY;
    }

    std::lock_guard<std::mutex> lock(fmtMutex_);
    outputFormat_ = std::shared_ptr<AVOutputFormat>(outputFormat, [](AVOutputFormat *) {});
    cachePacket_ = std::shared_ptr<AVPacket>(pkt, [](AVPacket *packet) { av_packet_free(&packet); });
    return InitFormatCtxLocked();
}

MuxerStatus FFmpegMuxer::AddTrack(uint32_t &trackId)
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    if (formatContext_ == nullptr) {
        return MuxerStatus::ERROR_WRONG_STATE;
    }
    auto stream = avformat_new_stream(formatContext_.get(), nullptr);
    if (stream == nullptr) {
        return MuxerStatus::ERROR_NO_MEMORY;
    }
    stream->codecpar->codec_type = AVMEDIA_TYPE_UNKNOWN;
    stream->codecpar->codec_id = AV_CODEC_ID_NONE;
    trackId = static_cast<uint32_t>(stream->index);
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::SetTrackParameter(uint32_t trackId, const TrackParams &params)
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    if (formatContext_ == nullptr || trackId >= formatContext_->nb_streams) {
        return MuxerStatus::ERROR_INVALID_PARAMETER;
    }
    trackParameters_[trackId] = params;
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::SetParameter(const std::string &key, const std::string &value)
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    generalParameters_[key] = value;
    return MuxerStatus::STATUS_OK;
}

static void ResetCodecParameters(AVStream *stream, const TrackParams &params)
{
    AVCodecParameters *par = stream->codecpar;
    av_freep(&par->extradata);
    *par = AVCodecParameters {};
    par->codec_type = AVMEDIA_TYPE_UNKNOWN;
    par->codec_id = (AVCodecID)params.codecId;
    par->bit_rate = params.bitRate;
    par->format = -1;
    par->profile = FF_PROFILE_UNKNOWN;
    par->level = FF_LEVEL_UNKNOWN;

    par->color_primaries = AVCOL_PRI_UNSPECIIED;
    par->color_trc = AVCOL_TRC_UNSPECIIED;
    par->color_space = AVCOL_SPC_UNSPECIIED;
    par->color_range = AVCOL_RANGE_UNSPECIIED;
    par->chroma_location = AVCHROMA_LOC_UNSPECIIED;
    stream->time_base = AVRational { params.timeBaseNum, params.timeBaseDen };
}


static MuxerStates ApplyTrackTypeParameters(AVCodecParameters *par, const TrackParams &params)
{
    if (params.type == TrackType::AUDIO) {
        if (params.sampleRate <= 0 || params.channels <= 0) {
            return MuxerStatus::ERROR_INVALID_PARAMETER;
        }
        par->profile = params.profile;
        par->level = params.level;
    }
    return MuxerStatus::STATUS_OK;

}
static MuxerStates ApplyExtraData(AVCodecParameters *par, const TrackParams &params)
{
    if (!params.extraData.empty()) {
        auto extraSize = params.extraData.size();
        par->extradata = static_cast<uint8_t *>(av_mallocz(extraSize + AV_INPUT_BUFFER_PADDING_SIZE));
    }
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::ApplyTrackParameters(uint32_t trackId, const TrackParams &params)
{
    auto stream = formatContext_->streams[trackId];
    if (stream == nullptr) {
        return MuxerStatus::ERROR_INVALID_PARAMETER;
    }
    ResetCodecParameters(stream, params);
    MuxerStatus ret = ApplyTrackTypeParameters(stream->codecpar, params);
    if (ret != MuxerStatus::STATUS_OK) {
        return ret;
    }
    return ApplyExtraData(stream->codecpar, params);
}

MuxerStatus FFmpegMuxer::Prepare()
{
    EnsureAvLogCallback();
    std::lock_guard<std::mutex> lock(fmtMutex_);
    if (formatContext_ == nullptr) {
        return MuxerStatus::ERROR_WRONG_STATE;
    }
    for (const auto &pair : trackParameters_) {
        auto ret = ApplyTrackParameters(pair.first, pair.second);
        if (ret != MuxerStatus::STATUS_OK) {
            return ret;
        }
    }
    formatContext_->flags = static_cast<unsigned int>(formatContext_->flags) |
                            static_cast<unsigned int>(AVFMT_TS_NONSTRICT);
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::WriteHeader()
{
    EnsureAvLogCallback();
    std::lock_guard<std::mutex> lock(fmtMutex_);
    if (outputFormat_ == nullptr || (sink_.write == nullptr && url_.empty()) ||
        formatContext_ == nullptr) {
        return MuxerStatus::ERROR_WRONG_STATE;
    }

    for (const auto &pair : generalParameters_) {
        av_dict_set(&formatContext_->metadata, pair.first.c_str(),
                    pair.second.c_str(), 0);
    }
    AVDictionary *opts = nullptr;
    if (formatName_ == "mp3") {
        (void)av_dict_set(&opts, "id3v2_version", "3", 0);
        (void)av_dict_set(&opts, "write_id3v1", "1", 0);
    }
    int ret = avformat_write_header(formatContext_.get(), &opts);
    av_dict_free(&opts);
    if (ret < 0) {
        MUXER_LOGE("avformat_write_header failed: %d", ret);
        return MuxerStatus::ERROR_IO;
    }
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::WriteFrame(const TrackPacket &packet)
{
    if (packet.data == nullptr || packet.size <= 0) {
        return MuxerStatus::ERROR_INVALID_PARAMETER;
    }
    std::lock_guard<std::mutex> lock(fmtMutex_);
    if (formatContext_ == nullptr || packet.trackId >= formatContext_->nb_streams ||
        cachePacket_ == nullptr) {
        return MuxerStatus::ERROR_INVALID_PARAMETER;
    }
    av_packet_unref(cachePacket_.get());
    cachePacket_->data = const_cast<uint8_t *>(packet.data);
    cachePacket_->size = packet.size;
    cachePacket_->stream_index = static_cast<int>(packet.trackId);
    cachePacket_->pts = packet.pts;
    cachePacket_->dts = packet.dts;
    cachePacket_->duration = packet.duration;
    cachePacket_->flags = 0;
    if (packet.keyFrame) {
        cachePacket_->flags |= AV_PKT_FLAG_KEY;
    }
    AVStream *stream = formatContext_->streams[packet.trackId];
    if (stream != nullptr && stream->time_base.num > 0) {
        av_packet_rescale_ts(cachePacket_.get(), AVRational {1, 1000000}, stream->time_base);
    }
    auto ret = av_write_frame(formatContext_.get(), cachePacket_.get());
    if (ret < 0) {
        MUXER_LOGE("av_write_frame failed: %d", ret);
        av_packet_unref(cachePacket_.get());
        return MuxerStatus::ERROR_IO;
    }
    av_packet_unref(cachePacket_.get());
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::WriteTrailer()
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    if (outputFormat_ == nullptr || (sink_.write == nullptr && url_.empty()) ||
        formatContext_ == nullptr) {
        return MuxerStatus::ERROR_WRONG_STATE;
    }
    int ret = av_write_trailer(formatContext_.get());
    if (formatContext_->pb != nullptr) {
        avio_flush(formatContext_->pb);
    }
    if (ret != 0) {
        MUXER_LOGE("av_write_trailer failed: %d", ret);
        return MuxerStatus::ERROR_IO;
    }
    return MuxerStatus::STATUS_OK;
}

MuxerStatus FFmpegMuxer::Reset()
{
    std::lock_guard<std::mutex> lock(fmtMutex_);
    ResetIoCtx();
    generalParameters_.clear();
    trackParameters_.clear();
    formatContext_.reset();
    customIo_ = false;
    return InitFormatCtxLocked();
}

int FFmpegMuxer::IoRead(void *opaque, uint8_t *buf, int bufSize)
{
    (void)opaque;
    (void)buf;
    (void)bufSize;
    return 0;
}

int FFmpegMuxer::IoWrite(void *opaque, const uint8_t *buf, int bufSize)
{
    auto ioCtx = static_cast<IOContext *>(opaque);
    if (ioCtx == nullptr || ioCtx->sink.write == nullptr) {
        return -1;
    }
    int written = ioCtx->sink.write(buf, bufSize);
    if (written < 0) {
        return -1;
    }
    ioCtx->pos += written;
    if (ioCtx->pos > ioCtx->end) {
        ioCtx->end = ioCtx->pos;
    }
    return written;
}

int64_t FFmpegMuxer::IoSeek(void *opaque, int64_t offset, int whence)
{
    auto ioCtx = static_cast<IOContext *>(opaque);
    if (ioCtx == nullptr || ioCtx->sink.seek == nullptr) {
        return -1;
    }
    int64_t newPos = ioCtx->sink.seek(offset, whence);
    if (whence != AVSEEK_SIZE && newPos >= 0) {
        ioCtx->pos = newPos;
    }
    return newPos;
}
}
}
}
