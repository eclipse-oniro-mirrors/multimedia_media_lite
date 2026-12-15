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

#include "instance_factory.h"

#include "av_extractor_instance.h"
#include "av_player_instance.h"
#include "av_recorder_instance.h"
#include "media_errors.h"
#include "media_log.h"
#include "so_loader.h"

namespace OHOS {
namespace Media {

namespace {

// Scenario So paths (design 3.6 / 6.1). Empty path => statically linked.
const char* kPlayerSoPath    = "";
const char* kRecorderSoPath  = "";
const char* kExtractorSoPath = "";

class DefaultInstanceFactory : public IInstanceFactory {
public:
    std::shared_ptr<IInstance> Create(InstanceType type, int32_t instanceId,
                                       const std::string& ownerUid) override
    {
        switch (type) {
            case InstanceType::AV_PLAYER: {
                EnsureSoLoaded(kPlayerSoPath);
                return std::make_shared<AVPlayerInstance>(instanceId, ownerUid, false);
            }
            case InstanceType::AV_RECORDER: {
                EnsureSoLoaded(kRecorderSoPath);
                return std::make_shared<AVRecorderInstance>(instanceId, ownerUid, false);
            }
            case InstanceType::AV_EXTRACTOR: {
                EnsureSoLoaded(kExtractorSoPath);
                return std::make_shared<AVExtractorInstance>(instanceId, ownerUid, false);
            }
            default:
                MEDIA_LOGE("[MDK-0120] unknown instance type=%d", static_cast<int32_t>(type));
                return nullptr;
        }
    }

private:
    // Returns true on success (including static-link sentinel). Failure here
    // is logged but does not block stub creation in the basic-framework build;
    // production builds should surface MSERR_SO_LOAD_FAIL.
    bool EnsureSoLoaded(const std::string& path)
    {
        // Empty path is the static-link sentinel: the instance is linked into
        // the image directly, so no dynamic .so is expected and no warning
        // should be emitted.
        if (path.empty()) {
            return true;
        }
        void* h = SoLoader::GetInstance().Load(path);
        if (h == nullptr) {
            MEDIA_LOGW("[MDK-0121] so load fail (fallback to stub)");
            return false;
        }
        return true;
    }
};

} // namespace

std::unique_ptr<IInstanceFactory> CreateDefaultInstanceFactory()
{
    return std::make_unique<DefaultInstanceFactory>();
}

} // namespace Media
} // namespace OHOS
