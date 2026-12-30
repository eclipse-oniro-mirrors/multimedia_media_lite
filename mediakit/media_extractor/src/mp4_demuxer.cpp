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
 
#include "mp4_demuxer.h"

#include "media_errors.h"
#include "media_log.h"

#include <algorithm>
#include <cstring>

namespace OHOS {
namespace Media {

namespace {
using FfmpegAdapter::DemuxMediaType;
using FfmpegAdapter::DemuxerStatus;
using FfmpegAdapter::DemuxSeekMode;

constexpr int AVC_CODEC_ID_H264 = 27;
constexpr int64_t US_PER_MS = 1000;
constexpr size_t ANNEXB_START_CODE_LEN = 4;
constexpr uint8_t ANNEXB_START_CODE[ANNEXB_START_CODE_LEN] = {0, 0, 0, 1};
constexpr size_t MAX_KEY_FRAME_READ_RETRY = 64;

bool isMovFamily(const std::string& name)
{
    return name.find("mov") != std::string::npos || name.find("mp4") != std::string::npos;
}

bool IsMp4Path(const std::string& path)
{
    auto pos = path.find_last_of('.');
    if (pos == std::string::npos) {
        return false;
    }
    std::string ext = path.substr(pos);
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    return ext == ".mp4" || ext == ".mov" || ext ==".m4v";
}

int32_t PrepareDemuxer(FfmpegAdapter::FFmpegDemuxer& demuxer, const std::string& filePath,
                        FfmpegAdapter::DemuxMediaInfo& info)
{
    DemuxerStatus st = demuxer.SetInputPath(filePath);
    if (st != DemuxerStatus::STATUS_OK) {
        return MSERR_INVALID_PARAM;
    }
    st = demuxer.Init();
    if (st != DemuxerStatus::STATUS_OK) {
        return MSERR_FORMAT_NOT_SUPPORTED;
    }
    st = demuxer.Prepare();
    if (st != DemuxerStatus::STATUS_OK) {
        MEDIA_LOGE("[MDK-0201] demuxer prepare fail");
        return MSERR_FILE_OPEN_FAILED;
    }
    st = demuxer.GetMediaInfo(info);
    if (st != DemuxerStatus::STATUS_OK) {
        return MSERR_FORMAT_NOT_SUPPORTED;
    }
    if (!IsMovFamily(info.formatName)) {
        MEDIA_LOGE("[MDK-0202] container '%s' not supported", info.formatName.c_str());
        return MSERR_FORMAT_NOT_SUPPORTED;
    }
    return MSERR_OK;
}

void FillMediaInfo(const FfmpegAdapter::DemuxMediaInfo& info, DemuxMediaInfo& out)
{
    out = DemuxMediaInfo{};
    out.format = ContainerFormat::MP4;
    out.formatName = "mp4";
    out.durationMs = info.durationUs / US_PER_MS;
    out.bitRate = info.bitRate;

    int64_t videoStreamDurUs = 0;
    for (const auto& stream : info.streams) {
        if (stream.type == DemuxMediaType::VIDEO && stream.durationUs > videoStreamDurUs) {
            videoStreamDurUs = stream.durationUs;
        }
    }
    // Fall back to the video stream duration when mvhd duration is abnormally small.
    if (videoStreamDurUs > 0 && (info.durationUs <= 0 || info.durationUs < videoStreamDurUs)) {
        out.durationMs = videoStreamDurUs / US_PER_MS;
    }

    for (const auto& stream : info.streams) {
        if (stream.type == DemuxMediaType::VIDEO) {
            out.hasVideo = true;
            out.videoTrack.codec = stream.codecId == AVC_CODEC_ID_H264 
                ? DemuxCodecType::H264 : DemuxCodecType::UNKNOWN;
            out.videoTrack.codecName = stream.codecName;
            out.videoTrack.width = stream.width;
            out.videoTrack.height = stream.height;
            out.videoTrack.frameRate = stream.fps > 0.0 ? static_cast<int32_t>(stream.fps + 0.5) : 0;
            out.videoTrack.durationMs = stream.durationUs / US_PER_MS;
            out.videoTrack.extraData = stream.extraData;
        } else if (stream.type == DemuxMediaType::AUDIO) {
            out.hasAudio = true;
            out.audioTrack.codecName = stream.codecName;
            out.audioTrack.sampleRate = stream.sampleRate;
            out.audioTrack.channels = stream.channels;
            out.audioTrack.durationMs = stream.durationUs / US_PER_MS;
            out.audioTrack.extraData = stream.extraData;
        }
    }

}

bool AppendStartCode(ChunkedBuffer& out)
{
    return out.Append(ANNEXB_START_CODE, ANNEXB_START_CODE_LEN);
}

// Copies a logical range of the chunked source into the chunked destination
// without any single allocation above the hardware limit.
bool AppendRange(const ChunkedBuffer& src, size_t offset, size_t len,
                ChunkedBuffer& dst, std::vector<uint8_t>& tmp)
{
    constexpr size_t SPILL = MEDIA_CHUNK_ALLOC_MAX;
    if (tmp.size() < SPILL) {
        tmp.resize(SPILL);
    }
    size_t done = 0;
    while (done < len) {
        size_t n = len - done;
        if (n > SPILL) {
            n = SPILL;
        }
        if (!src.ReadAt(offset + done, tmp.data(), n)) {
            return false;
        }
        if (!dst.Append(tmp.data(), n)) {
            return false;
        }
        done += n;
    }
    return true;

}

bool AppendParamSets(const std::vector<uint8_t>& extraData, ChunkedBuffer& annexB)
{
    size_t pos = 5;
    uint8_t numSps = static_cast<uint8_t>(extraData[pos] & 0x1F);
    pos++;
    for (uint8_t i = 0; i < numSps && pos + 2 <= extraData.size(); i++){
        uint16_t len = (static_cast<uint16_t>(extraData[pos]) << 8) | extraData[pos + 1];
        pos += 2;
        if (len == 0 || pos + len >extraData.size()) {
            return false;
        }
        if (!AppendStartCode(annexB) || !annexB.Append(extraData.data() + pos, len)) {
            return false;
        }
        pos += len;
    }
    if (pos >= extraData.size()) {
        return true;
    }
    uint8_t numPps = extraData[pos];
    pos ++;
    for (uint8_t i = 0; i < numPps && pos + 2 <= extraData.size(); i++){
        uint16_t len = (static_cast<uint16_t>(extraData[pos]) << 8) | extraData[pos + 1];
        pos += 2;
        if (len == 0 || pos + len >extraData.size()) {
            return false;
        }
        if (!AppendStartCode(annexB) || !annexB.Append(extraData.data() + pos, len)) {
            return false;
        }
        pos += len;
    }
    return true;
}

bool AppendNalUnits(const ChunkedBuffer& avcc, size_t nalLenBytes,
                    ChunkedBuffer& annexB, bool& hasVclNal)
{
    const size_t avccSize = avcc.Size();
    size_t pos = 0;
    uint8_t lenBuf[4] = {0};
    std::vector<uint8_t> tmp;
    while (pos + nalLenBytes <= avccSize) {
        if (!avcc.ReadAt(pos, lenBuf, nalLenBytes)) {
            return !annexB.Empty();
        }
        uint32_t len = 0;
        for (size_t i = 0; i < nalLenBytes; i++) {
            len = (len <<8 ) | lenBuf[i];
        }
        pos += nalLenBytes;
        if (len == 0 || pos + len > avccSize) {
            return !annexB.Empty();
        }
        uint8_t nalHeader = 0;
        if (avcc.ReadAt(pos, &nalHeader, 1)) {
            uint8_t nalType = nalHeader & 0x1F;
            if (nalType == 1 || nalType == 5) {
                hasVclNal = true;
            }
        }
        if (!AppendStartCode(annexB) || !AppendRange(avcc, pos, len, annexB, tmp)) {
            return false;
        }
        pos += len;
    }
    return !annexB.Empty();
}

} // namespace

int32_t Mp4Demuxer::BuildKeyFrame(const FfmpegAdapter::FrameInfo& frame,
                    const std::vector<uint8_t>& extraData, Sample& sample)
{
    ChunkedBuffer annexB;
    bool hasVclNal = false;
    if (!ConvertAvccToAnnexB(frame.data, extraData, annexB, hasVclNal)) {
        MEDIA_LOGE("[MDK-0209] avcc to annexb convert fail");
        return -1;
    }
    if (!hasVclNal) {
        // SPS/PPS-only samples would stall the decoder; skip and keep searching for a real IDR.
        return 1;
    }
    sample.data = std::move(annexB);
    sample.size = static_cast<int32_t>(sample.data.Size());
    sample.ptsUs = frame.ptsUs;
    sample.dtsUs = frame.dtsUs;
    sample.isKeyFrame = true;
    return 0;
}

Mp4Demuxer::~Mp4Demuxer()
{
    Close();
}

int32_t Mp4Demuxer::Open(const std::string& filePath)
{
    if (filePath.empty()) {
        return MSERR_INVALID_PARAM;
    }
    if (!IsMp4Path(filePath)) {
        MEDIA_LOGE("[MDK-0200] not an mp4 path");
        return MSERR_FORMAT_NOT_SUPPORTED;
    }
    FfmpegAdapter::DemuxMediaInfo info;
    int32_t ret = PrepareDemuxer(demuxer_, filePath, info);
    if (ret != MSERR_OK) {
        return ret;
    }
    FillMediaInfo(info, mediaInfo_);

    int32_t videoIndex = -1;
    ret = FindVideoStream(info.streams, videoIndex);
    if (ret == MSERR_OK && demuxer_.SelectTrack(videoIndex) != DemuxerStatus::STATUS_OK) {
        ret = MSERR_FORMAT_NOT_SUPPORTED;
    }
    if (ret != MSERR_OK) {
        Close();
        return ret;
    }
    videoIndex_ = videoIndex;
    opened_ = true;
    MEDIA_LOGI("[MDK-0203] mp4 open ok, %dx%d dur=%dms", mediaInfo_.videoTrack,width,
                mediaInfo_.videoTrack.height, static_castM<int32_t>(mediaInfo_.durationMs));
    return MSERR_OK;
}

int32_t Mp4Demuxer::FindVideoStream(const std::vector<FfmpegAdapter::StreamInfo>& streams,
                                    int32_t& videoIndex) const
{
    // Use real stream indices, not list positions, so SelectTrack/SeekTo hit the right track.
    for (const auto& stream : streams) {
        if (stream.type != DemuxMediaType::VIDEO) {
            continue;
        }
        if (stream.codecId != AVC_CODEC_ID_H264) {
            MEDIA_LOGE("[MDK-0205] codec id=%d not supported", stream.codecId);
            return MSERR_FORMAT_NOT_SUPPORTED;
        }
        if (stream.width <= 0 || stream.height <= 0) {
            MEDIA_LOGE("[MDK-0206] invalid video size %dx%d", stream.width, stream.height);
            return MSERR_FORMAT_NOT_SUPPORTED;
        }
        videoIndex = stream.index;
        return MSERR_OK;
    }
    MEDIA_LOGE("[MDK-0204] no video track");
    return MSERR_FORMAT_NOT_SUPPORTED;
}

int32_t Mp4Demuxer::GetMediaInfo(DemuxMediaInfo& info)
{
    if (!opened_) {
        return MSERR_INVALID_STATE;
    }
    info = mediaInfo_;
    return MSERR_OK;
}

bool Mp4Demuxer::ConvertAvccToAnnexB(const ChunkedBuffer& avcc, const std::vector<uint8_t>& extraData,
                                    ChunkedBuffer& annexB, bool& hasVclNal)
{
    annexB.Clear();
    hasVclNal = false;
    size_t nalLenBytes = 4;
    if (extraData.size() >= 6 && extraData[0] == 1) {
        nalLenBytes = static_cast<size_t>((extraData[4] & 0x03) + 1);
        if (!AppendParamSets(extraData, annexB)) {
            return !annexB.Empty();
        }
    }
    return AppendNalUnits(avcc, nalLenBytes, annexB, hasVclNal);
}

int32_t Mp4Demuxer::ReadKeyFrameSample(int64_t timePointMs, Sample& sample)
{
    if (!opened_ || videoIndex_ < 0) {
        return MSERR_INVALID_STATE;
    }
    if (timePointMs < 0 || (mediaInfo_.durationMs > 0 && timePointMs > mediaInfo_.durationMs)) {
        return MSERR_INVALID_PARAM;
    }

    int64_t realTimeUs = 0;
    DemuxerStatus seekSt = demuxer_.SeekTo(videoIndex_, timePointMs * US_PER_MS,
                                            DemuxSeekMode::SEEK_PREVIOUS_SYNC, realTimeUs);
    if (seekSt != DemuxerStatus::STATUS_OK) {
        MEDIA_LOGE("[MDK-0207] seek to %dms fail", static_cast<int>(timePointMs));
        return MSERR_SEEK_FAILED;
    }

    FfmpegAdapter::FrameInfo frame;
    for (size_t retry = 0; retry < MAX_KEY_FRAME_READ_RETRY; retry++) {
        DemuxerStatus st = demuxer_.ReadFrame(frame);
        if (st == DemuxerStatus::END_OF_STREAM) {
            break;
        }
        if (st != DemuxerStatus::STATUS_OK) {
            MEDIA_LOGE("[MDK-0208] read frame fail st=%d", static_cast<int>(st));
            return MSERR_FILE_OPEN_FAILED;
        }
        if (frame.type != DemuxMediaType::VIDEO || !frame.keyFrame) {
            continue;
        }
        int32_t build = BuildKeyFrame(frame, mediaInfo_.videoTrack.extraData, sample);
        if (build < 0) {
            return MSERR_FORMAT_NOT_SUPPORTED;
        }
        if (build > 0) {
            continue;
        }
        MEDIA_LOGI("[MDK-020a] key frame got, size=%d pts=%dus", sample.size,
                    static_cast<int>(sample.ptsUs));
        return MSERR_OK;
    }
    MEDIA_LOGE("[MDK-020b] no video key frame found");
    return MSERR_SEEK_FAILED;
}

void Mp4Demuxer::Close()
{
    if(opened_) {
        (void)demuxer_.Release();
        opened_ = false;
        videoIndex_ = -1;
    }
}

} // namespace Media
} // namespace OHOS