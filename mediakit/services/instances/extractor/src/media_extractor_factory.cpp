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

#include "imedia_extractor.h"

#include <memory>
#include <string>
#include <sys/stat.h>

#include "media_log.h"

// FfmpegAdapter wrapper from mediakit/ffmpeg_demuxer (8KB probesize, 4KB IO buffer).
// Relative path disambiguates from the same-named header in the extractor directory.
#include "../../../../ffmpeg_demuxer/include/ffmpeg_demuxer.h"

namespace OHOS{
namespace Media {

namespace {

using FfmpegAdapter::DemuxMediaInfo;
using FfmpegAdapter::DemuxMediaType;
using FfmpegAdapter::DemuxerStatus;
using FfmpegAdapter::FFmpegDemuxer;

int32_t MapStatus(DemuxerStatus status)
{
    switch (status) {
        case DemuxerStatus::STATUS_OK:
            return ERR_OK;
        case DemuxerStatus::ERROR_INVALID_PARAMETER:
            return ERR_INVALID_PARAMETER;
        case DemuxerStatus::ERROR_NO_MEMORY:
            return ERR_NO_MEMORY;
        case DemuxerStatus::ERROR_UNSUPPORTED_FORMAT:
            return ERR_FORMAT_NOT_SUPPORTED;
        case DemuxerStatus::ERROR_IO:
            return ERR_FILE_OPEN_FAILED;
        default:
            return ERR_FILE_CORRUPTED;
    }
}

// Adapts FfmpegAdapter::FFmpegDemuxer to IMediaExtractor.
class FFmpegExtractorAdapter : public IMediaExtractor {
public:
    FFmpegExtractorAdapter() = default;

    ~FFmpegExtractorAdapter() override
    {
        Close();
    }

    int32_t Open(const std::string &filePath) override
    {
        if (filePath.empty() || demuxer_ != nullptr) {
            return ERR_INVALID_PARAMETER;
        }
        filePath_ = filePath;
        MEDIA_LOGI("[MDK-0620] adapter Open enter path =%s", filePath.c_str());
        demuxer_ = std::make_unique<FFmpegDemuxer>();
        int32_t ret = MapStatus(demuxer_->SetInputPath(filePath));
        MEDIA_LOGI("[MDK-0621] adapter SetInputPath ret=%d", ret);
        if (ret != ERR_OK) {
            MEDIA_LOGW("[MDK-0624] adapter Open fail ret=%d path = %s", ret, filePath.c_str());
            demuxer_.reset();
            return ret;
        }
        ret = MapStatus(demuxer_->Init());
        MEDIA_LOGI("[MDK-0622] adapter Init ret=%d", ret);
        if (ret != ERR_OK) {
            MEDIA_LOGW("[MDK-0624] adapter Open fail ret=%d path = %s", ret, filePath.c_str());
            demuxer_.reset();
            return ret;
        }
        ret = MapStatus(demuxer_->Prepare());
        MEDIA_LOGI("[MDK-0623] adapter Prepare ret=%d", ret);
        if (ret != ERR_OK) {
            MEDIA_LOGW("[MDK-0624] adapter Open fail ret=%d path = %s", ret, filePath.c_str());
            demuxer_.reset();
            return ret;
        }
        return ERR_OK;
    }
    MediaInfo GetMediaInfo() override
    {
        MediaInfo info;
        struct stat st {};
        if (!filePath_.empty() && stat(filePath_.c_str(), &st) == 0) {
            info.fileSize = static_cast<int64_t>(st.st_size);
        }
        if (demuxer_ == nullptr) {
            return info;
        }
        DemuxMediaInfo demuxInfo;
        if (demuxer_->GetMediaInfo(demuxInfo) != DemuxerStatus::STATUS_OK) {
            MEDIA_LOGW("[MDK-0625] adapter GetMediaInfo fail");
            return info;
        }
        MEDIA_LOGI("[MDK-0625] adapter GetMediaInfo ok fmt=%s durUs=%lld bitrate=%lld streams=%u",
                   demuxInfo.formatName.c_str(), static_cast<long long>(demuxInfo.durationUs),
                   static_cast<long long>(demuxInfo.bitRate), static_cast<unsigned>(demuxInfo.streams.size()));
        info.format = demuxInfo.formatName;
        if (demuxInfo.durationUs > 0) {
            info.duration = demuxInfo.durationUs / 1000;
        }
        if (demuxInfo.bitRate > 0) {
            info.bitrate = demuxInfo.bitRate;
        }
        for (const auto &stream : demuxInfo.streams) {
            if (stream.type == DemuxMediaType::VIDEO) {
                if (stream.width <= 0 || stream.height <=0) {
                    continue;
                }
                info.videoTrack.codecType = CodecType::CODEC_TYPE_VIDEO;
                info.videoTrack.codecName = stream.codecName;
                info.videoTrack.width = stream.width;
                info.videoTrack.height = stream.height;
                // Prefer container-reported fps; the timeBase check is a fallback.
                if (stream.fps > 0.0) {
                    info.videoTrack.fps = static_cast<int32_t>(stream.fps + 0.5);
                } else if (stream.timeBaseNum == 1 &&stream.timeBaseDen >= 15 &&
                           stream.timeBaseDen <= 120) {
                    info.videoTrack.fps = stream.timeBaseDen;
                }
            } else if (stream.type == DemuxMediaType::AUDIO) {
                info.audioTrack.codecType = CodecType::CODEC_TYPE_AUDIO;
                info.audioTrack.codecName = stream.codecName;
                info.audioTrack.sampleRate = stream.sampleRate;
                info.audioTrack.channels = stream.channels;
            }
        }
        return info;
    }
    void Close() override
    {
        if (demuxer_ != nullptr) {
            MEDIA_LOGI("[MDK-0626] adapter Close release demuxer");
            demuxer_.reset();
        }
        filePath_.clear();
    }
private:
    std::string filePath_;
    std::unique_ptr<FFmpegDemuxer> demuxer_;
};
}

std::unique_ptr<IMediaExtractor> CreateMediaExtractor()
{
    return std::make_unique<FFmpegExtractorAdapter>>();
}
}
}