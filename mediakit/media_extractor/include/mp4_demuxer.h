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

#ifndef OHOS_MEDIA_MEDIakit_MEDIA_EXTRACTOR_MP4_DEMUXER_H
#define OHOS_MEDIA_MEDIakit_MEDIA_EXTRACTOR_MP4_DEMUXER_H

#include "ffmpeg_demuxer.h"
#include "i_demuxer.h"

namespace OHOS {
namespace Media {

// MP4 (mov family) implementation of IDemuxer, wrapping the trimmed FFmpeg
// libavformat adapter (SR20260920846006 3.8.3). Locates key frames via
// stss/stts through av_seek_frame and converts H.264 AVCC to Annex-B.
class Mp4Demuxer : public IDemuxer {
public:
    Mp4Demuxer() = default;
    ~Mp4Demuxer() override;

    int32_t Open(const std::string& filePath) override;
    int32_t GetMediaInfo(DemuxMediaInfo& info) override;
    int32_t ReadKeyFrameSample(int64_t timePointMs, Sample& sample) override;
    void Close() override;

private:
    int32_t FindVideoStream(const std::vector<FfmpegAdapter::StreamInfo>& streams,
                            int32_t& videoIndex) const;
    static bool ConvertAvccToAnnexB(const ChunkedBuffer& avcc, const std::vector<uint8_t>& extraData,
                                    ChunkedBuffer& annexB, bool& hasVclNal);
    static int32_t BuildKeyFrame(const FfmpegAdapter::FrameInfo& frame,
                                 const std::vector<uint8_t>& extraData, Sample& sample);

    FfmpegAdapter::FFmpegDemuxer demuxer_;
    DemuxMediaInfo mediaInfo_;
    int32_t videoIndex_ = -1;
    bool opened_ = false;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_MEDIA_EXTRACTOR_MP4_DEMUXER_H
