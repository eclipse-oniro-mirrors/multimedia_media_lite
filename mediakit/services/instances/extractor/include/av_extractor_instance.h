/*
* Copyright (r) 2026 Huawei Device Co., Ltd.
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
*/

#ifndef OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_EXTRACTOR_AV_EXTRACTOR_INSTANCE_H
#define OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_EXTRACTOR_AV_EXTRACTOR_INSTANCE_H

#include "imedia_extractor.h"
#include "media_info.h"
#include "media_thread.h"
#include "i_instance.h"
#include "i_decoder.h"
#include "i_demuxer.h"
#include "i_image_sink.h"
#include "media_data_types.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace OHOS {
namespace Media {

class AVExtractorInstance : public IInstance, private MediaThread {
public:
    AVExtractorInstance(int32_t id, const std::string& ownerUid, bool isBackground);
    ~AVExtractorInstance() override;

    int32_t Start() override;
    int32_t Stop() override;
    InstanceInfo GetInfo() const override;
    bool IsBackground() const override;

    void SetMode(ExtractMode mode);

    int32_t GetMediaInfo(const std::string& filePath, MediaInfo& outInfo);

    int32_t Init(const std::string& filePath, ExtractMode mode);
    int32_t ExtractThumbnail(int64_t timePointMs, BufferInfo& bufferInfo);
    void Deinit();

private:
    void Run() override;

    int32_t DoGetMediaInfo(const std::string& filePath, MediaInfo& outInfo);

    int32_t EnsureExtractor();

    int32_t OpenAndReadInfo(const std::string& filePath, MediaInfo& outInfo);

    int32_t SubmitAndWait(const std::string& filePath, MediaInfo& outInfo);

    void ReleaseEngine();

    int32_t DoInit(const std::string& filePath, ExtractMode mode);
    int32_t DoExtractThumbnail(int64_t timePointMs, BufferInfo& bufferInfo);
    int32_t CheckInitRequest(const std::string& filePath, ExtractMode mode);
    int32_t CheckExtractRequest(int64_t timePointMs, int& probeChunks);

    void AbortInitSession(std::shared_ptr<IDemuxer>& demuxer, std::shared_ptr<IDecoder>& decoder,
                          int32_t ret, const std::string& filePath);
    
    int32_t CreateDemuxSession(const std::string& filePath, std::shared_ptr<IDemuxer>& demuxer,
                               DemuxMediaInfo& info);
    int32_t CreateDecodeSession(const DemuxMediaInfo& info, std::shared_ptr<IDecoder>& decoder,
                                std::shared_ptr<IImageSink>& sink);
    int32_t RunThumbnailPipeline(int64_t timePointMs, BufferInfo& bufferInfo,
                                  std::shared_ptr<void>& frameOwner);
    int32_t LocateKeyFrame(int64_t timePointMs, Sample& sample);
    void HandleError(int32_t errCode);
    void DoDeinit();

    int32_t EnsureWorkerStarted();
    void StopWorker();

    bool RunOnWorker(const std::function<void()>& task);
    enum class ExtractorState {
        IDLE = 0,
        INITIALIZING = 1,
        READY = 2,
        EXTRACTING = 3,
        ERROR = 4,

    };

    mutable std::mutex mtx_;
    int32_t id_;
    std::string ownerUid_;
    bool isBackground_;

    std::atomic<InstanceState> state_;

    ExtractMode mode_ = ExtractMode::META_ONLY;

    std::unique_ptr<IMediaExtractor> mediaExtractor_;
    std::mutex opMtx_;
    MediaInfo cached_;
    bool hasCached_ = false;
    std::string cachedFilePath_;

    std::shared_ptr<void> pendingFrameOwner_;
    ExtractorState extractorState_ = ExtractorState::IDLE;
    std::string filePath_;
    DemuxMediaInfo mediaInfo_{};
    std::shared_ptr<IDemuxer> demuxer_;
    std::shared_ptr<IDecoder> decoder_;
    std::shared_ptr<IImageSink> sink_;

    std::mutex taskMtx_;
    std::condition_variable taskCv_;
    std::deque<std::function<void()>> tasks_;
    bool threadUp_ = false;
    bool stopping_ = false;
};


}  // namespace Media
}  // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_EXTRACTOR_AV_EXTRACTOR_INSTANCE_H