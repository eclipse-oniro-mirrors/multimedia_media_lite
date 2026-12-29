/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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

#include "av_extractor_instance.h"

#include <cstdlib>
#include <unistd.h>
#include "image_sink.h"
#include "gfx_utils/graphic_frame.h"
#include "surface_buffer.h"
#include "media_errors.h"
#include "hal_uart_api.h"
#include "media_log.h"
#include "mp4_demuxer.h"
#include "video_decoder_hal.h"

namespace OHOS {
namespace Media {

namespace {
// ffmpeg libavformat container parsing needs a larger stack than a normal instance.
constexpr size_t EXTRACTOR_THREAD_STACK_SIZE = 32 * 1024;
constexpr const char* EXTRACTOR_THREAD_NAME = "avExtractor";
// Heap headroom probe chunks for DoInit (demux IO + decode session).
constexpr int DEMUX_HEADROOM_PROBE_CHUNKS = 3;
// Key-frame size estimate: ~0.3 byte per pixel.
constexpr int64_t KEYFRAME_BYTES_PER_PIXEL_NUM = 3;
constexpr int64_t KEYFRAME_BYTES_PER_PIXEL_DEN = 10;
// Extra probe chunks beyond the key-frame buffer (demux IO etc.).
constexpr int EXTRA_HEADROOM_PROBE_CHUNKS = 3;

// Logs the extracted media info and track details.
void DumpMediaInfo(const MediaInfo& info, const std::string& filePath)
{
    HAL_UartDebugPrintf("[MDK-0174] getmediainfo ok fmt=%s dur=%lldms bitrate=%lld fileSize=%lld path=%s\r\n",
                        info.format.c_str(),
                        static_cast<long long>(info.duration),
                        static_cast<long long>(info.bitrate),
                        static_cast<long long>(info.fileSize),
                        filePath.c_str());
    if (info.videoTrack.codecType == CodecType::CODEC_TYPE_VIDEO) {
        HAL_UartDebugPrintf("[MDK-0176] video track codec=%s %dx%d fps=%d\r\n",
                            info.videoTrack.codecName.c_str(), info.videoTrack.width,
                            info.videoTrack.height, info.videoTrack.fps);
    }
    if (info.audioTrack.codecType == CodecType::CODEC_TYPE_AUDIO) {
        HAL_UartDebugPrintf("[MDK-0176] audio track codec=%s sampleRate=%d channels=%d\r\n",
                            info.audioTrack.codecName.c_str(), info.audioTrack.sampleRate,
                            info.audioTrack.channels);
    }
}

struct CachedFrame {
    std::shared_ptr<IDecoder> decoder;
    std::shared_ptr<void> owner;
};
CachedFrame gLastFrame;
std::mutex gLastFrameMtx;

void CacheLastFrame(const std::shared_ptr<IDecoder>& decoder, const std::shared_ptr<void>& owner)
{
    std::lock_guard<std::mutex> lk(gLastFrameMtx);
    gLastFrame.owner = owner;
    gLastFrame.decoder = decoder;
    HAL_UartDebugPrintf("[AVExtractor] frame cached, kept alive across deinit\r\n");
}

void DropCachedFrame()
{
    std::lock_guard<std::mutex> lk(gLastFrameMtx);
    if (gLastFrame.owner == nullptr) {
        return;
    }
    gLastFrame.owner.reset();
    gLastFrame.decoder.reset();
    HAL_UartDebugPrintf("[AVExtractor] frame cache released\r\n");
}

bool DecoderLentToCache(const IDecoder* decoder)
{
    std::lock_guard<std::mutex> lk(gLastFrameMtx);
    return decoder != nullptr && gLastFrame.owner != nullptr && gLastFrame.decoder.get() == decoder;
}

// Probes heap headroom with small chunks before demux/decode work so
// callers can fail with MSERR_NO_MEMORY instead of exhausting the heap.
// probeChunks: number of chunks that must be available simultaneously.
bool HeapHeadroomAvailable(int probeChunks)
{
    constexpr int MAX_PROBE_COUNT = 12;
    if (probeChunks < 1) {
        probeChunks = 1;
    }
    if (probeChunks > MAX_PROBE_COUNT) {
        probeChunks = MAX_PROBE_COUNT;
    }
    void* probes[MAX_PROBE_COUNT] = {nullptr};
    int got = 0;
    for (; got < probeChunks; ++got) {
        probes[got] = malloc(MEDIA_CHUNK_ALLOC_MAX);
        if (probes[got] == nullptr) {
            break;
        }
    }
    for (int i = 0; i < got; ++i) {
        free(probes[i]);
    }
    return got == probeChunks;
}
} // namespace

AVExtractorInstance::AVExtractorInstance(int32_t id, const std::string& ownerUid, bool isBackground)
    : id_(id), ownerUid_(ownerUid), isBackground_(isBackground), state_(InstanceState::IDLE)
{
}

AVExtractorInstance::~AVExtractorInstance()
{
    bool workerUp = false;
    {
        std::lock_guard<std::mutex> lk(taskMtx_);
        workerUp = threadUp_;
    }
    if (workerUp) {
        Deinit();
    } else {
        DoDeinit();
    }
    Stop();
}

int32_t AVExtractorInstance::Start()
{
    int32_t ret = EnsureWorkerStarted();
    if (ret != MSERR_OK) {
        return ret;
    }
    state_ = InstanceState::RUN;
    return MSERR_OK;
}

int32_t AVExtractorInstance::Stop()
{
    if (state_ == InstanceState::RELEASED || state_ == InstanceState::STOPPED) {
        return MSERR_OK;
    }
    Deinit();
    StopWorker();
    ReleaseEngine();
    state_ = InstanceState::STOPPED;
    return MSERR_OK;
}

InstanceInfo AVExtractorInstance::GetInfo() const
{
    std::lock_guard<std::mutex> lk(mtx_);
    InstanceInfo info;
    info.instanceId = id_;
    info.type = InstanceType::AV_EXTRACTOR;
    info.ownerUid = ownerUid_;
    info.state = static_cast<int32_t>(state_.load());
    info.isBackground = isBackground_;
    return info;
}

bool AVExtractorInstance::IsBackground() const
{
    return isBackground_;
}

void AVExtractorInstance::SetMode(ExtractMode mode)
{
    std::lock_guard<std::mutex> lk(opMtx_);
    if (mode_ != mode) {
        // Mode change invalidates the cache.
        hasCached_ = false;
        cachedFilePath_.clear();
        cached_ = MediaInfo{};
    }
    mode_ = mode;
}

// ---------------------------------------------------------------------------
// GetMediaInfo (metadata extraction): posted to the avExtractor worker
// thread, parsed via IMediaExtractor, cached by filePath.
// ---------------------------------------------------------------------------
int32_t AVExtractorInstance::GetMediaInfo(const std::string& filePath, MediaInfo& outInfo)
{
    if (filePath.empty()) {
        return ERR_INVALID_PARAMETER;
    }
    int32_t ret = ERR_OK;
    if (!RunOnWorker([this, &filePath, &outInfo, &ret]() { ret = DoGetMediaInfo(filePath, outInfo); })) {
        return ERR_INSTANCE_BUSY;
    }
    return ret;
}

int32_t AVExtractorInstance::DoGetMediaInfo(const std::string& filePath, MediaInfo& outInfo)
{
    {
        std::lock_guard<std::mutex> lk(opMtx_);
        if (state_ == InstanceState::RELEASED){
            return ERR_INSTANCE_BUSY;
        }
        // Compare filePath before reusing a cache hit.
        if (hasCached_ && cachedFilePath_ == filePath) {
            HAL_UartDebugPrintf("[MDK-0175] getmediainfo cache hit path=%s\r\n", filePath.c_str());
            outInfo = cached_;
            return ERR_OK;
        }
        HAL_UartDebugPrintf("[MDK-0175] getmediainfo cache miss path=%s hasCached_=%d\r\n",
                            filePath.c_str(), hasCached_ ? 1 : 0);
        int32_t ensureRet = EnsureExtractor();
        if (ensureRet != ERR_OK) {
            return ensureRet;
        }
    }
    int32_t ret = OpenAndReadInfo(filePath, outInfo);
    {
        std::lock_guard<std::mutex> lk(opMtx_);
        if (ret == ERR_OK && state_ != InstanceState::RELEASED) {
            cached_ = outInfo;
            cachedFilePath_ = filePath;
            hasCached_ = true;
        }
    }
    if (ret == ERR_OK) {
        DumpMediaInfo(outInfo, filePath);
    }
    return ret;
}

// Opens the demux engine, reads metadata, closes the container and checks
// the result is non-empty.
int32_t AVExtractorInstance::OpenAndReadInfo(const std::string& filePath, MediaInfo& outInfo)
{
    HAL_UartDebugPrintf("[MDK-0177] extractor open begin path=%s\r\n", filePath.c_str());
    int32_t ret = mediaExtractor_->Open(filePath);
    if (ret != ERR_OK) {
        HAL_UartDebugPrintf("[MDK-0179] extractor open fail ret=%d path=%s\r\n", ret, filePath.c_str());
        mediaExtractor_->Close();
        return ret;
    }
    HAL_UartDebugPrintf("[MDK-0177] extractor open ok, get media info\r\n");
    outInfo = mediaExtractor_->GetMediaInfo();
    HAL_UartDebugPrintf("[MDK-0178] extractor get media info done, close\r\n");
    mediaExtractor_->Close(); // Metadata only: no need to keep the container open.
    if (outInfo.videoTrack.codecType == CodecType::CODEC_TYPE_UNKNOWN &&
        outInfo.audioTrack.codecType == CodecType::CODEC_TYPE_UNKNOWN &&
        outInfo.format.empty()) {
        // Nothing parsed: treat as unsupported or corrupt payload.
        return ERR_FORMAT_NOT_SUPPORTED;
    }
    return ERR_OK;
}

int32_t AVExtractorInstance::EnsureExtractor()
{
    if (mediaExtractor_ != nullptr) {
        return ERR_OK;
    }
    mediaExtractor_ = CreateMediaExtractor();
    if (mediaExtractor_ == nullptr) {
        return ERR_NO_MEMORY;
    }
    return ERR_OK;
}

void AVExtractorInstance::ReleaseEngine()
{
    std::lock_guard<std::mutex> lk(opMtx_);
    if (mediaExtractor_ != nullptr) {
        mediaExtractor_->Close(); // Releases the demux context and file.
        mediaExtractor_.reset();
    }
    hasCached_ = false;
    cachedFilePath_.clear();
    cached_ = MediaInfo{};
}

// ---------------------------------------------------------------------------
// Thumbnail extraction: Loader/Demuxer -> key frame -> hardware decode
// -> ImageSink -> SurfaceBuffer.
// ---------------------------------------------------------------------------
int32_t AVExtractorInstance::Init(const std::string& filePath, ExtractMode mode)
{
    int32_t ret = MSERR_OK;
    if (!RunOnWorker([this, &filePath, mode, &ret]() { ret = DoInit(filePath, mode); })) {
        return MSERR_IPC_FAIL;
    }
    return ret;
}

int32_t AVExtractorInstance::DoInit(const std::string& filePath, ExtractMode mode)
{
    int32_t ret = CheckInitRequest(filePath, mode);
    if (ret != MSERR_OK) {
        return ret;
    }
    if (!HeapHeadroomAvailable(DEMUX_HEADROOM_PROBE_CHUNKS)) {
        HAL_UartDebugPrintf("[AVExtractor] init fail: low heap id=%d\r\n", id_);
        HandleError(MSERR_NO_MEMORY);
        return MSERR_NO_MEMORY;
    }
    DropCachedFrame();
    std::shared_ptr<IDemuxer> demuxer;
    DemuxMediaInfo info{};
    ret = CreateDemuxSession(filePath, demuxer, info);
    std::shared_ptr<IDecoder> decoder;
    std::shared_ptr<IImageSink> sink;
    if (ret == MSERR_OK && mode == ExtractMode::META_AND_THUMBNAIL) {
        ret = CreateDecodeSession(info, decoder, sink);
    }
    if (ret != MSERR_OK) {
        AbortInitSession(demuxer, decoder, ret, filePath);
        return ret;
    }
    {
        std::lock_guard<std::mutex> lk(mtx_);
        demuxer_ = demuxer;
        mediaInfo_ = info;
        decoder_ = decoder;
        sink_ = sink;
        filePath_ = filePath;
        mode_ = mode;
        extractorState_ = ExtractorState::READY;
    }
    HAL_UartDebugPrintf("[AVExtractor] init ok id=%d mode=%d\r\n", id_, static_cast<int32_t>(mode));
    MEDIA_LOGI("[MDK-0232] extractor init ok id=%d mode=%d", id_, static_cast<int32_t>(mode));
    return MSERR_OK;
}

// Validates an init request under the lock and switches to INITIALIZING.
int32_t AVExtractorInstance::CheckInitRequest(const std::string& filePath, ExtractMode mode)
{
    std::lock_guard<std::mutex> lk(mtx_);
    HAL_UartDebugPrintf("[AVExtractor] init id=%d mode=%d path=%s\r\n", id_,
                        static_cast<int32_t>(mode), filePath.c_str());
    if (extractorState_ == ExtractorState::READY || extractorState_ == ExtractorState::EXTRACTING) {
        HAL_UartDebugPrintf("[AVExtractor] init rejected: already ready id=%d state=%d\r\n",
                            id_, static_cast<int32_t>(extractorState_));
        return MSERR_ALREADY_EXISTS;
    }
    if (filePath.empty()) {
        HAL_UartDebugPrintf("[AVExtractor] init fail: empty path id=%d\r\n", id_);
        return MSERR_INVALID_PARAM;
    }
    extractorState_ = ExtractorState::INITIALIZING;
    return MSERR_OK;
}

// Releases local resources and resets state when session construction fails.
void AVExtractorInstance::AbortInitSession(std::shared_ptr<IDemuxer>& demuxer,
                                           std::shared_ptr<IDecoder>& decoder, int32_t ret,
                                           const std::string& filePath)
{
    MEDIA_LOGE("[MDK-0230] extractor init fail ret=%d path=%s", ret, filePath.c_str());
    if (demuxer != nullptr) {
        demuxer->Close();
    }
    if (decoder != nullptr) {
        decoder->Release();
    }
    HandleError(ret);
}

int32_t AVExtractorInstance::CreateDemuxSession(const std::string& filePath,
                                                std::shared_ptr<IDemuxer>& demuxer, DemuxMediaInfo& info)
{
    demuxer = std::make_shared<Mp4Demuxer>();
    int32_t ret = demuxer->Open(filePath);
    if (ret != MSERR_OK) {
        HAL_UartDebugPrintf("[AVExtractor] init fail: demux open ret=%d path=%s\r\n",
                            ret, filePath.c_str());
        return ret;
    }
    ret = demuxer->GetMediaInfo(info);
    if (ret != MSERR_OK) {
        HAL_UartDebugPrintf("[AVExtractor] init fail: get media info ret=%d\r\n", ret);
        return ret;
    }
    HAL_UartDebugPrintf("[MDK-0237] thumbnail demux ok dur=%lldms %dx%d fps=%d codec=%d path=%s\r\n",
                        static_cast<long long>(info.durationMs),
                        static_cast<int32_t>(info.videoTrack.width),
                        static_cast<int32_t>(info.videoTrack.height),
                        static_cast<int32_t>(info.videoTrack.frameRate),
                        static_cast<int32_t>(info.videoTrack.codec),
                        filePath.c_str());
    if (info.videoTrack.codec != DemuxCodecType::H264) {
        HAL_UartDebugPrintf("[MDK-0239] thumbnail unsupported codec=%d id=%d\r\n",
                            static_cast<int32_t>(info.videoTrack.codec), id_);
    }
    return ret;
}

int32_t AVExtractorInstance::CreateDecodeSession(const DemuxMediaInfo& info,
                                                std::shared_ptr<IDecoder>& decoder,
                                                std::shared_ptr<IImageSink>& sink)
{
    // VDEC 会话在固件侧（vdec_vfmw_stm）销毁存在短暂延迟；连续/多实例场景下
    // HAL_VdecCreate 偶发返回 5400103。这里对 5400103 做有限次退避重试，
    // 每次重试前彻底释放上一轮失败的解码器与 sink，避免残留会话叠加。
    constexpr int MAX_DECODER_INIT_RETRY = 3;
    constexpr unsigned int DECODER_INIT_RETRY_DELAY_US = 100 * 1000;
    int32_t ret = MSERR_DECODE_FAILED;
    for (int attempt = 0; attempt <= MAX_DECODER_INIT_RETRY; ++attempt) {
        decoder = std::make_shared<VideoDecoderHal>();
        sink = std::make_shared<ImageSink>();
        ret = decoder->Init(DemuxCodecType::H264, info.videoTrack.width,
                            info.videoTrack.height, info.videoTrack.frameRate);
        if (ret == MSERR_OK) {
            HAL_UartDebugPrintf("[AVExtractor] decoder init ok %dx%d@%dfps attempt=%d\r\n",
                                info.videoTrack.width, info.videoTrack.height,
                                info.videoTrack.frameRate, attempt);
            return MSERR_OK;
        }
        HAL_UartDebugPrintf("[AVExtractor] decoder init fail ret=%d %dx%d@%dfps attempt=%d\r\n", ret,
                            info.videoTrack.width, info.videoTrack.height,
                            info.videoTrack.frameRate, attempt);
        MEDIA_LOGE("[MDK-0231] decoder init fail ret=%d attempt=%d", ret, attempt);
        sink.reset();
        decoder.reset();
        if (ret != MSERR_DECODE_FAILED || attempt == MAX_DECODER_INIT_RETRY) {
            break;
        }
        (void)usleep(DECODER_INIT_RETRY_DELAY_US);
    }
    return ret;
}

int32_t AVExtractorInstance::LocateKeyFrame(int64_t timePointMs, Sample& sample)
{
    if (demuxer_ == nullptr) {
        return MSERR_INVALID_STATE;
    }
    return demuxer_->ReadKeyFrameSample(timePointMs, sample);
}

// Posts the real work onto the avExtractor worker thread and waits for it.
int32_t AVExtractorInstance::ExtractThumbnail(int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer)
{
    outSurfaceBuffer = nullptr;
    int32_t ret = MSERR_OK;
    if (!RunOnWorker([this, &timePointMs, &outSurfaceBuffer, &ret]() {
            ret = DoExtractThumbnail(timePointMs, outSurfaceBuffer);
        })) {
        return MSERR_IPC_FAIL;
    }
    return ret;
}

int32_t AVExtractorInstance::DoExtractThumbnail(int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer)
{
    int probeChunks = 0;
    int32_t ret = CheckExtractRequest(timePointMs, probeChunks);
    if (ret != MSERR_OK) {
        return ret;
    }
    if (!HeapHeadroomAvailable(probeChunks)) {
        HAL_UartDebugPrintf("[AVExtractor] extract fail: low heap id=%d needChunk=%d\r\n",
                            id_, probeChunks);
        HandleError(MSERR_NO_MEMORY);
        return MSERR_NO_MEMORY;
    }
    DropCachedFrame();
    std::shared_ptr<void> frameOwner;
    ret = RunThumbnailPipeline(timePointMs, outSurfaceBuffer, frameOwner);
    if (ret != MSERR_OK) {
        HandleError(ret);
        return ret;
    }
    {
        std::lock_guard<std::mutex> lk(mtx_);
        pendingFrameOwner_ = std::move(frameOwner);
        CacheLastFrame(decoder_, pendingFrameOwner_);
        extractorState_ = ExtractorState::READY;
    }
    if (outSurfaceBuffer != nullptr) {
        GraphicFrame frame = GraphicFrame();
        if (outSurfaceBuffer->GetFrame(frame) == 0 && frame.chunkCount >= 1) {
            const uint32_t uvHeight = (frame.height + 1U) / 2U;
            const uint32_t uvSize = frame.chunks[0].stride * uvHeight;
            uint32_t uvOffset = frame.chunks[0].stride * frame.height;
            if (frame.chunks[0].size >= uvSize) {
                uvOffset = frame.chunks[0].size - uvSize;
            }
            HAL_UartDebugPrintf("[MDK-0235] thumbnail ok id=%d %dx%d stride=%d mode=%d uvOffset=%d "
                                "vir=0x%llx phy=0x%llx\r\n",
                                id_, static_cast<int32_t>(frame.width), static_cast<int32_t>(frame.height),
                                static_cast<int32_t>(frame.chunks[0].stride),
                                static_cast<int32_t>(ColorMode::YUV420SP),
                                static_cast<int32_t>(uvOffset),
                                static_cast<unsigned long long>(
                                    reinterpret_cast<uintptr_t>(frame.chunks[0].virAddr)),
                                static_cast<unsigned long long>(frame.chunks[0].phyAddr));
        }
    }
    HAL_UartDebugPrintf("[AVExtractor] thumbnail ok id=%d\r\n", id_);
    MEDIA_LOGI("[MDK-0235] thumbnail extracted id=%d", id_);
    return MSERR_OK;
}

// Validates an extract request under the lock, clamps the time point,
// estimates heap headroom and switches to EXTRACTING.
int32_t AVExtractorInstance::CheckExtractRequest(int64_t& timePointMs, int& probeChunks)
{
    std::lock_guard<std::mutex> lk(mtx_);
    HAL_UartDebugPrintf("[AVExtractor] extract id=%d timeMs=%lld\r\n",
                        id_, static_cast<long long>(timePointMs));
    if (extractorState_ != ExtractorState::READY) {
        HAL_UartDebugPrintf("[AVExtractor] extract fail: invalid state id=%d state=%d\r\n",
                            id_, static_cast<int32_t>(extractorState_));
        return MSERR_INVALID_STATE;
    }
    if (mode_ != ExtractMode::META_AND_THUMBNAIL || decoder_ == nullptr || sink_ == nullptr) {
        HAL_UartDebugPrintf("[AVExtractor] extract fail: pipeline not ready id=%d\r\n", id_);
        return MSERR_INVALID_STATE;
    }
    // Clamp the time point into the media duration so any input yields a frame.
    if (timePointMs < 0) {
        HAL_UartDebugPrintf("[AVExtractor] clamp negative time id=%d timeMs=%lld -> 0\r\n",
                            id_, static_cast<long long>(timePointMs));
        timePointMs = 0;
    } else if (mediaInfo_.durationMs > 0 && timePointMs > mediaInfo_.durationMs) {
        HAL_UartDebugPrintf("[AVExtractor] clamp over-duration time id=%d timeMs=%lld -> %lld\r\n",
                            id_, static_cast<long long>(timePointMs),
                            static_cast<long long>(mediaInfo_.durationMs));
        timePointMs = mediaInfo_.durationMs;
    }
    const int64_t keyframeBytes = static_cast<int64_t>(mediaInfo_.videoTrack.width) *
        mediaInfo_.videoTrack.height * KEYFRAME_BYTES_PER_PIXEL_NUM / KEYFRAME_BYTES_PER_PIXEL_DEN;
    probeChunks = static_cast<int>(
        (keyframeBytes + MEDIA_CHUNK_ALLOC_MAX - 1) / MEDIA_CHUNK_ALLOC_MAX) + EXTRA_HEADROOM_PROBE_CHUNKS;
    extractorState_ = ExtractorState::EXTRACTING;
    return MSERR_OK;
}

int32_t AVExtractorInstance::RunThumbnailPipeline(int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer,
                                                  std::shared_ptr<void>& frameOwner)
{
    Sample sample;
    int32_t ret = LocateKeyFrame(timePointMs, sample);
    if (ret != MSERR_OK) {
        HAL_UartDebugPrintf("[MDK-0238] thumbnail locate keyframe fail ret=%d t=%lldms\r\n",
                            ret, static_cast<long long>(timePointMs));
        HAL_UartDebugPrintf("[AVExtractor] extract fail: locate keyframe ret=%d\r\n", ret);
        return ret;
    }
    HAL_UartDebugPrintf("[MDK-0238] thumbnail keyframe pts=%lldus size=%d key=%d t=%lldms\r\n",
                        static_cast<long long>(sample.ptsUs), sample.size,
                        sample.isKeyFrame ? 1 : 0, static_cast<long long>(timePointMs));
    YuvBuffer yuv;
    ret = decoder_->Decode(sample, yuv);
    if (ret != MSERR_OK) {
        HAL_UartDebugPrintf("[AVExtractor] extract fail: decode ret=%d\r\n", ret);
        MEDIA_LOGE("[MDK-0233] decode fail ret=%d", ret);
        return ret;
    }
    ret = sink_->ToSurfaceBuffer(yuv, outSurfaceBuffer);
    if (ret != MSERR_OK) {
        HAL_UartDebugPrintf("[AVExtractor] extract fail: surfacebuffer ret=%d\r\n", ret);
        MEDIA_LOGE("[MDK-0234] wrap surfacebuffer fail ret=%d", ret);
        return ret;
    }
    frameOwner = std::move(yuv.owner);
    return MSERR_OK;
}

void AVExtractorInstance::HandleError(int32_t errCode)
{
    HAL_UartDebugPrintf("[AVExtractor] error id=%d err=%d, releasing resources\r\n", id_, errCode);
    MEDIA_LOGE("[MDK-0236] extractor error=%d id=%d, releasing resources", errCode, id_);
    bool lentToCache = false;
    std::shared_ptr<IDecoder> decoder;
    std::shared_ptr<IImageSink> sink;
    std::shared_ptr<IDemuxer> demuxer;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        lentToCache = DecoderLentToCache(decoder_.get());
        pendingFrameOwner_.reset();
        decoder = std::move(decoder_);
        sink = std::move(sink_);
        demuxer = std::move(demuxer_);
        extractorState_ = ExtractorState::ERROR;
    }
    if (decoder != nullptr && !lentToCache) {
        decoder->Release();
    }
    if (demuxer != nullptr) {
        demuxer->Close();
    }
}

void AVExtractorInstance::Deinit()
{
    (void)RunOnWorker([this]() { DoDeinit(); });
}

void AVExtractorInstance::DoDeinit()
{
    bool lentToCache = false;
    std::shared_ptr<IDecoder> decoder;
    std::shared_ptr<IImageSink> sink;
    std::shared_Ptr<IDemuxer> demuxer;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (extractorState_ == ExtractorState::IDLE) {
            return;
        }
        lentToCache = DecoderLentToCache(decoder_.get());
        pendingFrameOwner_.reset();
        decoder = std::move(decoder_);
        sink = std::move(sink_);
        demuxer = std::move(demuxer_);
        mediaInfo_ = DemuxMediaInfo{};
        filePath_.clear();
        extractorState_ = ExtractorState::IDLE;
    }
    if (decoder != nullptr && !lentToCache) {
        decoder->Release();
    }
    if (demuxer != nullptr) {
        demuxer->Close();
    }
    HAL_UartDebugPrintf("[AVExtractor] deinit id=%d\r\n", id_);
    MEDIA_LOGI("[MDK-0237] extractor deinit id=%d", id_);
}

// ---------------------------------------------------------------------------
// avExtractor worker thread: keeps the heavy demux/decode/convert work off
// the Media_Daemon thread; the GetMediaInfo engine and the thumbnail
// pipeline share this single thread.
// ---------------------------------------------------------------------------

int32_t AVExtractorInstance::EnsureWorkerStarted()
{
    std::lock_guard<std::mutex> lk(taskMtx_);
    if (threadUp_) {
        return MSERR_OK;
    }
    stopping_ = false;
    SetName(EXTRACTOR_THREAD_NAME);
    SetStackSize(EXTRACTOR_THREAD_STACK_SIZE);
    int32_t ret = MediaThread::Start();
    if (ret != MSERR_OK) {
        MEDIA_LOGE("[MDK-0240] avextractor worker start fail id=%d ret=%d", id_, ret);
        return ret;
    }
    threadUp_ = true;
    return MSERR_OK;
}

void AVExtractorInstance::StopWorker()
{
    {
        std::lock_guard<std::mutex> lk(taskMtx_);
        if (!threadUp_) {
            return;
        }
        stopping_ = true;
        taskCv_.notify_all();
    }
    (void)Join();
    {
        std::lock_guard<std::mutex> lk(taskMtx_);
        threadUp_ = false;
    }
    MEDIA_LOGI("[MDK-0241] avextractor worker stopped id=%d", id_);
}

// Task loop of the avExtractor thread: pop one posted task at a time and
// run it to completion (serialized).
void AVExtractorInstance::Run()
{
    MEDIA_LOGI("[MDK-0242] avextractor worker enter id=%d", id_);
    std::unique_lock<std::mutex> lk(taskMtx_);
    while (!stopping_) {
        if (tasks_.empty()) {
            taskCv_.wait(lk);
            continue;
        }
        auto task = std::move(tasks_.front());
        tasks_.pop_front();
        lk.unlock();
        task();
        lk.lock();
    }
    MEDIA_LOGI("[MDK-0243] avextractor worker exit id=%d", id_);
}

bool AVExtractorInstance::RunOnWorker(const std::function<void()>& task)
{
    if (task == nullptr) {
        return false;
    }
    int32_t ret = EnsureWorkerStarted();
    if (ret != MSERR_OK) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lk(taskMtx_);
        if (!threadUp_) {
            MEDIA_LOGW("[MDK-0244] worker unavailable, run inline id=%d", id_);
            task();
            return true;
        }
    }
    std::mutex doneMtx;
    std::condition_variable doneCv;
    bool done = false;
    {
        std::lock_guard<std::mutex> lk(taskMtx_);
        tasks_.emplace_back([&doneMtx, &doneCv, &done, &task]() {
            task();
            std::locK_guard<std::mutex> dlk(doneMtx);
            done = true;
            doneCv.notify_one();
        });
        taskCv_.notify_one();
    }
    std::unique_lock<std::mutex> dlk(doneMtx);
    doneCv.wait(dlk, [&done]() { return done; });
    return true;
}
} // namespace Media
} // namespace OHOS