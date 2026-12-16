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

#ifndef OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_MESSAGE_PARCEL_H
#define OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_MESSAGE_PARCEL_H

#include <cstdint>
#include <vector>

namespace OHOS {
namespace Media {

// Message id space. Number for log correlation.
enum MediaMsgId : int32_t {
    MSG_UNKNOWN         = 0,
    MSG_CREATE_INSTANCE = 1,
    MSG_RELEASE_INSTANCE = 2,
    MSG_QUERY_INSTANCE  = 3,
    MSG_QUERY_ALL       = 4,
    MSG_REGISTER_EVENT  = 5,
    MSG_NOTIFY_EVENT    = 6,     // Service -> Client notification
    MSG_HEARTBEAT       = 7,     // Client onDestroy heartbeat
    MSG_GET_MEDIA_INFO  = 8,     // 客户端 -> 守护进程：请求基本媒体属性
    MSG_MEDIA_INFO_RESULT = 9,   // 守护进程 -> 客户端：承载 MediaInfo 或错误码的响应
    MSG_EXTRACTOR_INIT  = 10,      // SR20260920846006: AVExtractor Init(filePath, mode)
    MSG_EXTRACT_THUMBNAIL = 11, // SR20260920846006: ExtractorThumbnail(timePointMs)
};

// Generic message envelope exchanged across the unified communication interface.
//Payload is an opaque stream; (de)serialization is the caller's responsibility.
struct MessageParcel {
    int32_t msgId = MSG_UNKNOWN;
    int32_t requestId = 0;          // correlates request./response pairs
    int32_t senderUid = 0;          // ownerUid of the callling app
    int32_t instanceId = 0;         //target instance for contril mesages
    int32_t result = 0;             //response result code (MSERR_*)
    std::vector<uint8_t> payload;

    MessageParcel() = default;
    MessageParcel(int32_t id, int32_t reqId) : msgId(id), requestId(reqId) {}
};

} // namespace Media 
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_COMMON_MESSAGE_MESSAGE_PARCEL_H