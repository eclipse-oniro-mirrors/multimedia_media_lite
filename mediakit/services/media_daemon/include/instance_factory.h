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

#ifndef OHOS_MEDIA_MEDIakit_SERVICES_MEDIA_DEAMON_INSTANCE_FACTORY_H
#define OHOS_MEDIA_MEDIakit_SERVICES_MEDIA_DEAMON_INSTANCE_FACTORY_H

#include "i_instance.h"

#include <memory>

namespace OHOS {
namespace Media {

std::unique_ptr<IInstanceFactory> CreateDefaultInstanceFactory();

}
}
#endif