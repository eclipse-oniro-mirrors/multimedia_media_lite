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

#include "video_decoder_hal.h"
#include "media_errors.h"
#include "media_log.h"
#include <atomic>
#include <cstring>
#include <new>
#include "securec.h"
#include "video_hal_api.h"
#include "video_hal_buffer_api.h"

namespace OHOS {
namespace Media {

namespace {
constexpr int32_t VDEC_TIMEOUT_MS = 500; // upper bound for one extraction
constexpr uint32_t VDEC_ALIGN = 16;

std::atomic<int32_t>& HalInitRef()
{
    static std::atomic<int32_t> ref {0};
    return ref;
}

void ReleaseHalRef()
{
    if (HalInitRef().fetch_sub(1) == 1) {
        (void)HAL_VdecDeInit();
    }
}

int32_t CheckDecodeCapability(int32_t width, int32_t height, int32_t frameRate)
{
    // Streams beyond the chip decode limit are silently dropped in VFMW SPS
    // parsing, so reject them here with a precise error.
    VdecHalCapability capability;
    (void)memset_s(&capability, sizeof(capability), 0, sizeof(capability));
    if (HAL_VdecQueryCapability(&capability) != 0) {
        return MSERR_OK;
    }
    const VdecHalStandardCapability& h264Cap = capability.stdCapability[GRAPHIC_FRAME_STANDARD_H264];
    if (!capability.standardSupport[GRAPHIC_FRAME_STANDARD_H264] ||
        static_cast<uint32_t>(width) < h264Cap.width.minVal ||
        static_cast<uint32_t>(width) > h264Cap.width.maxVal ||
        static_cast<uint32_t>(height) < h264Cap.height.minVal ||
        static_cast<uint32_t>(height) > h264Cap.height.maxVal) {
        MEDIA_LOGE("[MDK-021c] decode size %dx%d out of capability (%u-%u)x(%u-%u)", width, height,
            h264Cap.width.minVal, h264Cap.width.maxVal, h264Cap.height.minVal, h264Cap.height.maxVal);
        return MSERR_FORMAT_NOT_SUPPORTED;
    }
    if (frameRate > 0) {
        if (static_cast<uint32_t>(frameRate) > h264Cap.frameRate.maxVal) {
            MEDIA_LOGE("frame rate %d over capability max %u (%dx%d)", frameRate,
                h264Cap.frameRate.maxVal, width, height);
            return MSERR_FORMAT_NOT_SUPPORTED;
        }
        constexpr uint64_t MAX_PIXEL_THROUGHPUT = 1280ULL * 720 * 30; // Level 3.1 ceiling, 720p30
        const uint64_t throughput = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) *
            static_cast<uint64_t>(frameRate);
        if (throughput > MAX_PIXEL_THROUGHPUT) {
            MEDIA_LOGE("pixel throughput %llu over level budget %llu (%dx%d@%d)",
                static_cast<unsigned long long>(throughput),
                static_cast<unsigned long long>(MAX_PIXEL_THROUGHPUT), width, height, frameRate);
            return MSERR_FORMAT_NOT_SUPPORTED;
        }
    }
    return MSERR_OK;
}

// Order matters on the hi1a21 driver: Prepare must run before Configure.
int32_t ConfigureHalSession(uint32_t handle, int32_t width, int32_t height)
{
    VdecParamInfo maxParam;
    (void)memset_s(&maxParam, sizeof(maxParam), 0, sizeof(maxParam));
    maxParam.vdecHandle = handle;
    maxParam.paramType = VDEC_PARAM_STREAM_MAX_SIZE;
    uint32_t maxStreamSize = 0;
    if (HAL_VdecGetParam(handle, VDEC_PARAM_STREAM_MAX_SIZE, &maxParam) == 0) {
        maxStreamSize = maxParam.streamInfo.maxSize;
    }

    VdecHalAttr attr;
    (void)memset_s(&attr, sizeof(attr), 0, sizeof(attr));
    attr.standard = GRAPHIC_FRAME_STANDARD_H264;
    attr.picWidth = static_cast<uint32_t>(width);
    attr.picHeight = static_cast<uint32_t>(height);
    attr.pixelFormat = GRAPHIC_FRAME_FORMAT_NV12;
    attr.streamSingle = true;
    attr.expectStreamSize = maxStreamSize;
    if (HAL_VdecConfigure(handle, &attr) != 0) {
        MEDIA_LOGE("[MDK-0211] HAL_VdecConfigure fail");
        return MSERR_DECODE_FAILED;
    }
    if (HAL_VdecStart(handle) != 0) {
        MEDIA_LOGE("[MDK-0212] HAL_VdecStart fail");
        return MSERR_DECODE_FAILED;
    }
    return MSERR_OK;
}

int32_t StartHalSession(uint32_t& handle, int32_t width, int32_t height)
{
    if (HalInitRef().fetch_add(1) == 0 && HAL_VdecInit() != 0) {
        (void)HalInitRef().fetch_sub(1);
        MEDIA_LOGE("[MDK-0210] HAL_VdecInit fail");
        return MSERR_DECODE_FAILED;
    }
    handle = 0;
    if (HAL_VdecCreate(&handle) != 0 || handle == 0) {
        MEDIA_LOGE("[MDK-0211] HAL_VdecCreate fail");
        ReleaseHalRef();
        return MSERR_DECODE_FAILED;
    }
    if (HAL_VdecPrepare(handle) != 0) {
        MEDIA_LOGE("[MDK-0212] HAL_VdecPrepare fail");
        (void)HAL_VdecDestroy(handle);
        ReleaseHalRef();
        return MSERR_DECODE_FAILED;
    }
    if (ConfigureHalSession(handle, width, height) != MSERR_OK) {
        (void)HAL_VdecStop(handle);
        (void)HAL_VdecDestroy(handle);
        ReleaseHalRef();
        return MSERR_DECODE_FAILED;
    }
    return MSERR_OK;
}

int32_t PushSampleToHal(uint32_t handle, const Sample& sample)
{
    int32_t flushRet = HAL_VdecFlush(handle);
    if (flushRet != 0) {
        MEDIA_LOGE("[MDK-021b] HAL_VdecFlush fail ret=%d", flushRet);
        return MSERR_DECODE_FAILED;
    }
    VdecHalBuffer stream;
    (void)memset_s(&stream, sizeof(stream), 0, sizeof(stream));
    stream.frame.drvHandle = handle;
    stream.frame.chunks[0].size = static_cast<uint32_t>(sample.size);
    int32_t reqRet = HAL_VdecRequestBuffer(&stream, VDEC_TIMEOUT_MS);
    if (reqRet != 0) {
        MEDIA_LOGE("[MDK-0214] request stream buffer fail ret=%d", reqRet);
        return MSERR_DECODE_FAILED;
    }
    uint32_t streamCap = stream.frame.chunks[0].size;
    if (stream.frame.chunks[0].virAddr == nullptr ||
        sample.size > static_cast<int32_t>(streamCap)) {
        MEDIA_LOGE("[MDK-0215] stream buffer too small, need=%d got=%u", sample.size, streamCap);
        (void)HAL_VdecReleaseBuffer(&stream);
        return MSERR_DECODE_FAILED;
    }
    if (!sample.data.CopyTo(static_cast<uint8_t*>(stream.frame.chunks[0].virAddr), streamCap)) {
        (void)HAL_VdecReleaseBuffer(&stream);
        return MSERR_DECODE_FAILED;
    }
    stream.frame.chunks[0].size = static_cast<uint32_t>(sample.size);

    // Arm EOS before the push: the HI1A21 driver completes EOS inside PushBuffer.
    VdecParamInfo eosParam;
    (void)memset_s(&eosParam, sizeof(eosParam), 0, sizeof(eosParam));
    eosParam.vdecHandle = handle;
    eosParam.paramType = VDEC_PARAM_STREAM_EOS;
    eosParam.streamInfo.streamEos = true;
    (void)HAL_VdecSetParam(handle, eosParam.paramType, &eosParam);

    if (HAL_VdecPushBuffer(&stream) != 0) {
        MEDIA_LOGE("[MDK-0216] push stream buffer fail");
        (void)HAL_VdecReleaseBuffer(&stream);
        return MSERR_DECODE_FAILED;
    }
    return MSERR_OK;
}

int32_t AcquireDecodedFrame(uint32_t handle, VdecHalBuffer& frame)
{
    (void)memset_s(&frame, sizeof(frame), 0, sizeof(frame));
    frame.frame.drvHandle = handle;
    int32_t acqRet = HAL_VdecAcquireBuffer(&frame, VDEC_TIMEOUT_MS);
    if (acqRet != 0 || frame.frame.chunks[0].virAddr == nullptr) {
        MEDIA_LOGE("[MDK-0217] acquire frame buffer fail");
        return MSERR_DECODE_FAILED;
    }
    return MSERR_OK;
}

size_t CalcYSize(const VdecHalBuffer& frame, int32_t stride, int32_t height)
{
    if (frame.offset > 0) {
        return static_cast<size_t>(frame.offset);
    }
    size_t alignedHeight = (static_cast<size_t>(height) + VDEC_ALIGN - 1) / VDEC_ALIGN * VDEC_ALIGN;
    return static_cast<size_t>(stride) * alignedHeight;
}

static void LogFrameDiagnostics(const YuvBuffer& output, const Sample& sample, size_t frameSize)
{
    uint32_t yChecksum = 2166136261U; // FNV-1a 32 位哈希的初始偏移基准值（0x811C9DC5）
    const size_t yBytes = static_cast<size_t>(output.stride) * static_cast<size_t>(output.height);
    const uint8_t* yPtr = output.yPlane;
    for (size_t i = 0; i < yBytes; ++i) {
        yChecksum ^= yPtr[i]; // 将当前字节异或进哈希值
        yChecksum *= 16777619U; // FNV-1a 32 位哈希的质数乘因子（0x01000193）
    }
    static int64_t lastPtsUs = -1;
    static uint64_t lastPhyAddr = 0;
    static uint32_t lastChecksum = 0;
    MEDIA_LOGI("[MDK-021c] frame pts=%lldus size=%d phy=0x%llx vir=0x%llx",
               static_cast<long long>(sample.ptsUs), sample.size,
               static_cast<unsigned long long>(output.phyAddr),
               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(output.yPlane)));
    MEDIA_LOGI("[MDK-021c] geometry stride=%d uvOffset=%d frameSize=%u ySum=0x%08x",
               output.stride, output.uvOffset, static_cast<uint32_t>(frameSize), yChecksum);
    if (lastPtsUs >= 0 && lastPtsUs != sample.ptsUs) {
        if (lastPhyAddr == output.phyAddr) {
            MEDIA_LOGE("[MDK-021d] same buffer reused for different pts prev=%lldus cur=%lldus phy=0x%llx",
                       static_cast<long long>(lastPtsUs), static_cast<long long>(sample.ptsUs),
                       static_cast<unsigned long long>(output.phyAddr));
        }
        if (lastChecksum == yChecksum) {
            MEDIA_LOGE("[MDK-021e] identical Y content for different pts prev=%lldus cur=%lldus ySum=0x%08x",
                       static_cast<long long>(lastPtsUs), static_cast<long long>(sample.ptsUs), yChecksum);
        }
    }
    lastPtsUs = sample.ptsUs;
    lastPhyAddr = output.phyAddr;
    lastChecksum = yChecksum;
}

bool BuildYuvOutput(const VdecHalBuffer& frame, const Sample& sample,
                    int32_t fallbackWidth, int32_t fallbackHeight, YuvBuffer& output)
{
    int32_t stride = static_cast<int32_t>(frame.frame.chunks[0].stride > 0
        ? frame.frame.chunks[0].stride : frame.frame.width);
    int32_t width = static_cast<int32_t>(frame.frame.width > 0 ? frame.frame.width : fallbackWidth);
    int32_t height = static_cast<int32_t>(frame.frame.height > 0 ? frame.frame.height : fallbackHeight);
    if (stride <= 0 || width <= 0 || height <= 0) {
        MEDIA_LOGE("[MDK-0218] invalid frame geometry %dx%d stride=%d", width, height, stride);
        return false;
    }
    size_t ySize = CalcYSize(frame, stride, height);
    // Bounds check: the UV plane must fit inside the driver-reported frame
    // buffer, otherwise the heuristic Y size is wrong and downstream reads
    // (bmp dump / blit) would run past the buffer.
    const size_t frameSize = static_cast<size_t>(frame.frame.chunks[0].size);
    const size_t uvSize = static_cast<size_t>(stride) * ((static_cast<size_t>(height) + 1) / 2);
    if (frameSize > 0 && (ySize > frameSize || uvSize > frameSize - ySize)) {
        MEDIA_LOGE("[MDK-0219] uv plane out of frame buffer, ySize=%u uvSize=%u frameSize=%u",
                   static_cast<uint32_t>(ySize), static_cast<uint32_t>(uvSize),
                   static_cast<uint32_t>(frameSize));
        return false;
    }

    output = YuvBuffer{};
    VdecHalBuffer* frameHolder = new (std::nothrow) VdecHalBuffer(frame);
    if (frameHolder == nullptr) {
        return false;
    }
    output.owner = std::shared_ptr<void>(frame.frame.chunks[0].virAddr, [frameHolder](void*) {
        (void)HAL_VdecReleaseBuffer(frameHolder);
        delete frameHolder;
    });
    if (ySize == 0 || ySize > 0x7FFFFFFFULL) {
        (void)HAL_VdecReleaseBuffer(frameHolder);
        delete frameHolder;
        return false;
    }
    output.yPlane = static_cast<const uint8_t*>(frame.frame.chunks[0].virAddr);
    output.uvPlane = static_cast<const uint8_t*>(frame.frame.chunks[0].virAddr) + ySize;
    output.uvOffset = static_cast<int32_t>(ySize);
    output.phyAddr = frame.frame.chunks[0].phyAddr;
    output.stride = stride;
    output.width = width;
    output.height = height;
    output.pixelFormat = YuvFormat::YUV420SP_NV12;
    output.ptsUs = sample.ptsUs;
    LogFrameDiagnostics(output, sample, frameSize);
    return true;
}
} // namespace

VideoDecoderHal::~VideoDecoderHal()
{
    Release();
}

int32_t VideoDecoderHal::Init(DemuxCodecType codec, int32_t width, int32_t height, int32_t frameRate)
{
    if (codec != DemuxCodecType::H264) {
        return MSERR_FORMAT_NOT_SUPPORTED;
    }
    if (width <= 0 || height <= 0) {
        return MSERR_INVALID_PARAM;
    }
    int32_t capRet = CheckDecodeCapability(width, height, frameRate);
    if (capRet != MSERR_OK) {
        return capRet;
    }
    if (inited_) {
        return MSERR_ALREADY_EXISTS;
    }
    uint32_t handle = 0;
    int32_t ret = StartHalSession(handle, width, height);
    if (ret != MSERR_OK) {
        return ret;
    }
    handle_ = handle;
    width_ = width;
    height_ = height;
    inited_ = true;
    MEDIA_LOGI("[MDK-0213] decoder session ready, %dx%d", width, height);
    return MSERR_OK;
}

int32_t VideoDecoderHal::Decode(const Sample& sample, YuvBuffer& output)
{
    if (!inited_) {
        return MSERR_INVALID_STATE;
    }
    if (sample.data.Empty() || sample.size <= 0 ||
        static_cast<size_t>(sample.size) > sample.data.Size()) {
        return MSERR_INVALID_PARAM;
    }
    int32_t ret = PushSampleToHal(handle_, sample);
    if (ret != MSERR_OK) {
        return ret;
    }
    VdecHalBuffer frame;
    ret = AcquireDecodedFrame(handle_, frame);
    if (ret != MSERR_OK) {
        return ret;
    }
    if (!BuildYuvOutput(frame, sample, width_, height_, output)) {
        (void)HAL_VdecReleaseBuffer(&frame);
        return MSERR_DECODE_FAILED;
    }
    MEDIA_LOGI("[MDK-0219] frame decoded, %dx%d stride=%d", output.width, output.height, output.stride);
    return MSERR_OK;
}

void VideoDecoderHal::Release()
{
    if (!inited_) {
        return;
    }
    (void)HAL_VdecStop(handle_);
    (void)HAL_VdecDestroy(handle_);
    handle_ = 0;
    inited_ = false;
    ReleaseHalRef();
    MEDIA_LOGI("[MDK-021a] decoder session released");
}

} // namespace Media
} // namespace OHOS
