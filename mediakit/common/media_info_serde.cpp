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

#include "media_info_serde.h"

#include <cstring>

namespace OHOS {
namespace Media {

namespace {
constexpr size_t MAX_STRING_LEN = 1024;

void AppendU16(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void AppendU32(std::vector<uint8_t>& out, uint32_t v)
{
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
    }
}

void AppendU64(std::vector<uint8_t>& out, uint64_t v)
{
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
    }
}

bool ReadU16(const uint8_t* data, size_t len, size_t& pos, uint16_t& out)
{
    if (pos + 2 > len) {
        return false;
    }
    out = static_cast<uint16_t>(data[pos]) |
          (static_cast<uint16_t>(data[pos + 1]) << 8);
    pos += 2;
    return true;
}

bool ReadU32(const uint8_t* data, size_t len, size_t& pos, uint32_t& out)
{
    if (pos + 4 > len) {
        return false;
    }
    out = 0;
    for (int i = 0; i < 4; ++i) {
        out |= static_cast<uint32_t>(data[pos + i]) << (i * 8);
    }
    pos += 4;
    return true;
}

bool ReadU64(const uint8_t* data, size_t len, size_t& pos, uint64_t& out)
{
    if (pos + 8 > len) {
        return false;
    }
    out = 0;
    for (int i = 0; i < 8; ++i) {
        out |= static_cast<uint64_t>(data[pos + i]) << (i * 8);
    }
    pos += 8;
    return true;
}

bool ReadString(const uint8_t* data, size_t len, size_t& pos, std::string& out)
{
    uint16_t strLen = 0;
    if (!ReadU16(data, len, pos, strLen) || strLen > MAX_STRING_LEN || pos + strLen > len) {
        return false;
    }
    out.assign(reinterpret_cast<const char*>(data + pos), strLen);
    pos += strLen;
    return true;
}

void SerializeTrack(const TrackInfo& t, std::vector<uint8_t>& out)
{
    AppendU32(out, static_cast<uint32_t>(t.codecType));
    AppendU16(out, static_cast<uint16_t>(t.codecName.size()));
    out.insert(out.end(), t.codecName.begin(), t.codecName.end());
    // Signed 32-bit fields are bit-cast to u32 for a stable wire ABI.
    AppendU32(out, static_cast<uint32_t>(t.width));
    AppendU32(out, static_cast<uint32_t>(t.height));
    AppendU32(out, static_cast<uint32_t>(t.fps));
    AppendU32(out, static_cast<uint32_t>(t.sampleRate));
    AppendU32(out, static_cast<uint32_t>(t.channels));
}

bool DeserializeTrack(const uint8_t* data, size_t len, size_t& pos, TrackInfo& out)
{
    uint32_t codecType = 0;
    if (!ReadU32(data, len, pos, codecType)) {
        return false;
    }
    out.codecType = static_cast<CodecType>(codecType);
    if (!ReadString(data, len, pos, out.codecName)) {
        return false;
    }
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fps = 0;
    uint32_t sampleRate = 0;
    uint32_t channels = 0;
    if (!ReadU32(data, len, pos, width) ||
        !ReadU32(data, len, pos, height) ||
        !ReadU32(data, len, pos, fps) ||
        !ReadU32(data, len, pos, sampleRate) ||
        !ReadU32(data, len, pos, channels)) {
        return false;
    }
    out.width = static_cast<int32_t>(width);
    out.height = static_cast<int32_t>(height);
    out.fps = static_cast<int32_t>(fps);
    out.sampleRate = static_cast<int32_t>(sampleRate);
    out.channels = static_cast<int32_t>(channels);
    return true;
}
} // namespace

bool SerializeMediaInfo(const MediaInfo& info, std::vector<uint8_t>& out)
{
    out.clear();
    if (info.format.size() > MAX_STRING_LEN ||
        info.videoTrack.codecName.size() > MAX_STRING_LEN ||
        info.audioTrack.codecName.size() > MAX_STRING_LEN) {
        return false;
    }
    AppendU16(out, static_cast<uint16_t>(info.format.size()));
    out.insert(out.end(), info.format.begin(), info.format.end());
    AppendU64(out, static_cast<uint64_t>(info.duration));
    AppendU64(out, static_cast<uint64_t>(info.bitrate));
    AppendU64(out, static_cast<uint64_t>(info.fileSize));
    SerializeTrack(info.videoTrack, out);
    SerializeTrack(info.audioTrack, out);
    return true;
}

bool DeserializeMediaInfo(const uint8_t* data, size_t len, MediaInfo& out)
{
    if (data == nullptr) {
        return false;
    }
    out = MediaInfo{};
    size_t pos = 0;
    if (!ReadString(data, len, pos, out.format)) {
        return false;
    }
    uint64_t durationRaw = 0;
    uint64_t bitrateRaw = 0;
    uint64_t fileSizeRaw = 0;
    if (!ReadU64(data, len, pos, durationRaw) ||
        !ReadU64(data, len, pos, bitrateRaw) ||
        !ReadU64(data, len, pos, fileSizeRaw)) {
        return false;
    }
    out.duration = static_cast<int64_t>(durationRaw);
    out.bitrate = static_cast<int64_t>(bitrateRaw);
    out.fileSize = static_cast<int64_t>(fileSizeRaw);
    if (!DeserializeTrack(data, len, pos, out.videoTrack) ||
        !DeserializeTrack(data, len, pos, out.audioTrack)) {
        return false;
    }
    return true;
}

} // namespace Media
} // namespace OHOS
