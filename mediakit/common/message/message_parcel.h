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

#ifndef OHOS_MEDIA_MEDIAKIT_COMMON_MESSAGE_MESSAGE_PARCEL_H
#define OHOS_MEDIA_MEDIAKIT_COMMON_MESSAGE_MESSAGE_PARCEL_H

#include <cstdint>
#include <vector>

#include "media_caller_tag.h"

namespace OHOS {
namespace Media {

// Message id space. Numbered for log correlation.
enum MediaMsgId : int32_t {
    MSG_UNKNOWN           = 0,
    MSG_CREATE_INSTANCE   = 1,
    MSG_RELEASE_INSTANCE  = 2,
    MSG_QUERY_INSTANCE    = 3,
    MSG_QUERY_ALL         = 4,
    MSG_REGISTER_EVENT    = 5,
    MSG_NOTIFY_EVENT      = 6,  // Service -> Client notification
    MSG_HEARTBEAT         = 7,  // Client onDestroy heartbeat
    MSG_GET_MEDIA_INFO    = 8,  // Client -> Daemon: request basic media properties
    MSG_MEDIA_INFO_RESULT = 9,  // Daemon -> Client: MediaInfo or error code response

    MSG_RECORDER_SET_AUDIO_PROFILE = 10,
    MSG_RECORDER_SET_VIDEO_PROFILE = 11,
    MSG_RECORDER_SET_META_INFO = 12,
    MSG_RECORDER_SET_FILE_OUTPUT = 13,
    MSG_RECORDER_PREPAED = 14,
    MSG_RECORDER_GET_SURFACE = 15,
    MSG_RECORDER_START = 16,
    MSG_RECORDER_STOP = 17,
    MSG_RECORDER_RESET = 18,
    MSG_RECORDER_GET_RECORDING_INFO = 19,
    MSG_RECORDER_EVENT_NOTIFY = 20,

    MSG_RECORDER_GET_RECORDING_INFO_REQ = 22,
    MSG_RECORDER_GET_RECORDING_INFO_RSP = 23,

    MSG_EXTRACTOR_INIT    = 24, // AVExtractor Init(filePath, mode)
    MSG_EXTRACT_THUMBNAIL = 25, // ExtractThumbnail(timePointMs)

    MSG_RECORDER_SET_AUDIO_SOURCE = MSG_RECORDER_SET_AUDIO_PROFILE,
    MSG_RECORDER_SET_VIDEO_SOURCE = MSG_RECORDER_SET_VIDEO_PROFILE,
    MSG_RECORDER_SET_FILE_FORMAT = MSG_RECORDER_SET_FILE_OUTPUT,
};

// Generic message envelope exchanged across the unified communication interface.
// Payload is an opaque byte stream; (de)serialization is the caller's responsibility.
struct MessageParcel {
    int32_t msgId      = MSG_UNKNOWN;
    int32_t requestId  = 0;         // correlates request/response pairs
    int32_t senderUid  = 0;         // ownerUid of the calling app
    int32_t instanceId = 0;         // target instance for control messages
    int32_t result     = 0;         // response result code (MSERR_*)
    std::vector<uint8_t> payload;

    int32_t flag = 0;
    int32_t callerTag = CALLER_UNKNOWN;

    MessageParcel() = default;
    MessageParcel(int32_t id, int32_t reqId) : msgId(id), requestId(reqId) {}
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_COMMON_MESSAGE_MESSAGE_PARCEL_H
