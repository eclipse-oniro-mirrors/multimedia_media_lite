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

#ifndef OHOS_MEDIA_MEDIakit_SERVICES_MEDIA_DAEMON_I_INSTANCE_H
#define OHOS_MEDIA_MEDIakit_SERVICES_MEDIA_DAEMON_I_INSTANCE_H

#include "media_service.h"

#include <memory>

namespace OHOS {
namespace Media {

class IRecorderInstance;

// Internal instance abstraction owned by the service side (design 4.1.3).
// Concrete implementation live in services/instances/{player,recorder,extractor}.
class IInstance {
public:
    virtual ~IInstance() = default;
    virtual int32_t Start() = 0;
    virtual int32_t Stop() = 0;
    virtual InstanceInfo GetInfo() const = 0;
    virtual bool IsBackground() const = 0;
    virtual IRecorderInstance* AsRecorder() { return nullptr; }
};

// Factory that produces


class IInstanceFactory {
public:
    virtual ~IInstanceFactory() = default;
    virtual std::shared_ptr<IInstance> Create(InstanceType type, int32_t instanceId,
                                            const std::string& ownerUid,
                                            const std::string& ownerBundleName = "") = 0;
};

}
}
#include "i_recorder_instance.h"

#endif