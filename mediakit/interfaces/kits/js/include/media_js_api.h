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
 
#ifndef OHOS_MEDIA_MEDIakit_INTERFACES_KITS_JS_MEDIA_JS_API_H
#define OHOS_MEDIA_MEDIakit_INTERFACES_KITS_JS_MEDIA_JS_API_H

#include "jsi.h"

namespace OHOS {
namespace ACELite {

class MediaModule final {
public:
    MediaModule() = delete;

    static JSIValue Bootstrap(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue CreateAVPlayer(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue CreateAVRecorder(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    // AVExtractor 浏览场景统一入口：入参url直接寻址，返回实例id及媒体基本属性
    static JSIValue CreateAVExtractor(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue Release(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue Query(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue QueryAll(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
};

void InitMediaModule(JSIValue exports);

} // namespace ACELite
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_INTERFACES_KITS_JS_MEDIA_JS_API_H