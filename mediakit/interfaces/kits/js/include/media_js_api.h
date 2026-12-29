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

#ifndef OHOS_MEDIA_MEDIAKIT_INTERFACES_KITS_JS_MEDIA_JS_API_H
#define OHOS_MEDIA_MEDIAKIT_INTERFACES_KITS_JS_MEDIA_JS_API_H

#include "jsi.h"

namespace OHOS {
namespace ACELite {

// JS binding for the MediaKit basic framework.
//
// The lite JerryScript build has no Promise support, so the JS-facing API uses
// the standard success/fail/complete callback convention instead of the
// Promise signatures:
//
//   requireNative('ohos.media').createAVPlayer({ success: fn, fail: fn, complete: fn })
//
// Note: a bare require('media') is rejected by ACE Lite ModuleManager because
// the resolved category is not one of system/ohos/hms; always use the
// requireNative('ohos.media') form above.
//
// Each handler receives an object carrying the numeric result, e.g.
//   { ret: 0, instanceId: 1 }   // on success
//   { ret: -X }                 // on failure
class MediaModule final {
public:
    MediaModule() = delete;

    static JSIValue Bootstrap(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue CreateAVPlayer(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue CreateAVRecorder(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    // createAVExtractor(callback) returns an AVExtractor object;
    // setMediaSource takes a url. Legacy form createAVExtractor(url, options)
    // is still accepted.
    static JSIValue CreateAVExtractor(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue Release(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue Query(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
    static JSIValue QueryAll(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum);
};

// Module entry registered in the product JS module table
void InitMediaModule(JSIValue exports);

} // namespace ACELite
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_INTERFACES_KITS_JS_MEDIA_JS_API_H
