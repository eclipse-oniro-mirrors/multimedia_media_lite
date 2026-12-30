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

#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_EXTRACTOR_AV_EXTRACTOR_INSTANCE_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_EXTRACTOR_AV_EXTRACTOR_INSTANCE_H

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
class SurfaceBuffer;

namespace Media {

// AVExtractor scenario instance. GetMediaInfo runs on the IMediaExtractor
// engine; thumbnails run on the Demuxer/Decoder/ImageSink pipeline. Both
// paths share a dedicated avExtractor worker thread.
class AVExtractorInstance : public IInstance, private MediaThread {
public:
    AVExtractorInstance(int32_t id, const std::string& ownerUid, bool isBackground);
    ~AVExtractorInstance() override;

    // IInstance
    int32_t Start() override;
    int32_t Stop() override;
    InstanceInfo GetInfo() const override;
    bool IsBackground() const override;

    // Sets the extraction scope. Defaults to META_ONLY.
    void SetMode(ExtractMode mode);

    // Posts a metadata task onto the avExtractor worker thread and waits
    // for the result, cached while READY. Returns a MediaInfoErrCode
    // (see media_info.h).
    int32_t GetMediaInfo(const std::string& filePath, MediaInfo& outInfo);

    // Internal APIs. Each posts the real work onto
    // the avExtractor worker thread and blocks until it completes.
    int32_t Init(const std::string& filePath, ExtractMode mode);
    int32_t ExtractThumbnail(int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer);
    void Deinit();

private:
    // MediaThread override: task loop of the avExtractor worker thread.
    void Run() override;

    // ---- GetMediaInfo (IMediaExtractor engine) ----
    int32_t DoGetMediaInfo(const std::string& filePath, MediaInfo& outInfo);
    // Creates the demux engine on demand.
    int32_t EnsureExtractor();
    // Opens the container, reads metadata, closes it and checks the result.
    int32_t OpenAndReadInfo(const std::string& filePath, MediaInfo& outInfo);
    // Queues the task and waits for completion.
    int32_t SubmitAndWait(const std::string& filePath, MediaInfo& outInfo);
    // Releases the engine and cache after stopping the worker.
    void ReleaseEngine();

    // ---- Thumbnail extraction ----
    int32_t DoInit(const std::string& filePath, ExtractMode mode);
    int32_t DoExtractThumbnail(int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer);
    // Validates an init request under the lock and switches to INITIALIZING.
    int32_t CheckInitRequest(const std::string& filePath, ExtractMode mode);
    // Validates an extract request under the lock, clamps the time point,
    // estimates heap headroom and switches to EXTRACTING.
    int32_t CheckExtractRequest(int64_t& timePointMs, int& probeChunks);
    void AbortInitSession(std::shared_ptr<IDemuxer>& demuxer, std::shared_ptr<IDecoder>& decoder,
                          int32_t ret, const std::string& filePath);
    int32_t CreateDemuxSession(const std::string& filePath, std::shared_ptr<IDemuxer>& demuxer,
                               DemuxMediaInfo& info);
    int32_t CreateDecodeSession(const DemuxMediaInfo& info, std::shared_ptr<IDecoder>& decoder,
                                std::shared_ptr<IImageSink>& sink);
    // Runs key-frame locate -> decode -> zero-copy SurfaceBuffer wrap.
    int32_t RunThumbnailPipeline(int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer,
                                 std::shared_ptr<void>& frameOwner);
    int32_t LocateKeyFrame(int64_t timePointMs, Sample& sample);
    void HandleError(int32_t errCode);
    void DoDeinit();

    // ---- Shared worker thread ----
    int32_t EnsureWorkerStarted();
    void StopWorker();
    // Posts 'task' to the worker and waits for completion. If the worker
    // thread cannot be started, falls back to inline execution so the
    // functionality never regresses. Returns false only on usage error.
    bool RunOnWorker(const std::function<void()>& task);

    enum class ExtractorState {
        IDLE         = 0,
        INITIALIZING = 1,
        READY        = 2,
        EXTRACTING   = 3,
        ERROR        = 4,
    };

    mutable std::mutex mtx_;
    int32_t id_;
    std::string ownerUid_;
    bool isBackground_;
    std::atomic<InstanceState> state_;

    ExtractMode mode_ = ExtractMode::META_ONLY;

    // GetMediaInfo engine and cache (worker-thread only, guarded by opMtx_).
    std::unique_ptr<IMediaExtractor> mediaExtractor_;
    std::mutex opMtx_;
    MediaInfo cached_;
    bool hasCached_ = false;
    std::string cachedFilePath_; // source path of the cache entry, compared before reuse

    // HAL frame buffer backing the last returned SurfaceBuffer:
    // released on the next extraction, deinit or error (single address space,
    // the consumer reads it directly).
    std::shared_ptr<void> pendingFrameOwner_;
    ExtractorState extractorState_ = ExtractorState::IDLE;
    std::string filePath_;
    DemuxMediaInfo mediaInfo_{};
    std::shared_ptr<IDemuxer> demuxer_;
    std::shared_ptr<IDecoder> decoder_;
    std::shared_ptr<IImageSink> sink_;

    // Worker-thread plumbing (guarded by taskMtx_ unless noted).
    std::mutex taskMtx_;
    std::condition_variable taskCv_;
    std::deque<std::function<void()>> tasks_;
    bool threadUp_ = false;   // worker thread started and not joined yet
    bool stopping_ = false;   // ask Run() to exit
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_EXTRACTOR_AV_EXTRACTOR_INSTANCE_H
