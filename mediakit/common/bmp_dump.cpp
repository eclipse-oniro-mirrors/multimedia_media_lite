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

#include "bmp_dump.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include "securec.h"
#include "gfx_utils/graphic_frame.h"
#include "surface_buffer.h"

namespace OHOS {
namespace Media {
namespace {

constexpr uint32_t DUMP_IO_CHUNK = 16 * 1024;
constexpr uint32_t BMP_HEADER_SIZE = 54;
constexpr uint32_t BMP_FILE_HDR_SIZE = 14;
constexpr uint32_t BMP_INFO_HDR_SIZE = 40;

// Dump-path whitelist: only user-writable data directories are allowed.
const char* const DUMP_PATH_WHITELIST[] = {"/userdata/", "/user/data/", "/storage/"};

bool IsAllowedDumpPath(const char* filePath)
{
    if ((filePath == nullptr) || (strstr(filePath, "..") != nullptr)) {
        return false;
    }
    for (const char* prefix : DUMP_PATH_WHITELIST) {
        if (strncmp(filePath, prefix, strlen(prefix)) == 0) {
            return true;
        }
    }
    return false;
}

uint8_t ClipPixel(int32_t v)
{
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

void PutLE32(uint8_t* p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}
void Nv21RowToBgr(const uint8_t* y, const uint8_t* uv, uint32_t width, uint8_t* bgr)
{
    for (uint32_t x = 0; x < width; ++x) {
        const int32_t yv = y[x] - 16;
        const int32_t v = uv[(x & ~1U)] - 128;
        const int32_t u = uv[(x & ~1U) + 1] - 128;
        bgr[x * 3 + 0] = ClipPixel((298 * yv + 516 * u + 128) >> 8);
        bgr[x * 3 + 1] = ClipPixel((298 * yv - 100 * u - 208 * v + 128) >> 8);
        bgr[x * 3 + 2] = ClipPixel((298 * yv + 409 * v + 128) >> 8);
    }
}

void FillFileHeader(uint8_t (&hdr)[BMP_FILE_HDR_SIZE], uint32_t fileSize)
{
    (void)memset_s(hdr, sizeof(hdr), 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    PutLE32(hdr + 2, fileSize);
    PutLE32(hdr + 10, BMP_HEADER_SIZE);
}

void FillInfoHeader(uint8_t (&hdr)[BMP_INFO_HDR_SIZE], uint32_t width, uint32_t height,
                    uint32_t dataSize)
{
    (void)memset_s(hdr, sizeof(hdr), 0, sizeof(hdr));
    PutLE32(hdr, BMP_INFO_HDR_SIZE);
    PutLE32(hdr + 4, width);
    PutLE32(hdr + 8, height);
    hdr[12] = 1;  // planes
    hdr[14] = 24; // bits per pixel
    PutLE32(hdr + 20, dataSize);
}

bool WriteAll(int32_t fd, const uint8_t* buf, uint32_t len, int32_t& written);

bool WriteHeaders(int32_t fd, const GraphicFrame& frame, uint32_t rowSize)
{
    const uint32_t dataSize = rowSize * frame.height;
    uint8_t fileHdr[BMP_FILE_HDR_SIZE];
    uint8_t infoHdr[BMP_INFO_HDR_SIZE];
    FillFileHeader(fileHdr, BMP_HEADER_SIZE + dataSize);
    FillInfoHeader(infoHdr, frame.width, frame.height, dataSize);
    int32_t hdrWritten = 0;
    return WriteAll(fd, fileHdr, sizeof(fileHdr), hdrWritten) &&
           WriteAll(fd, infoHdr, sizeof(infoHdr), hdrWritten);
}

void FillRowPadding(uint8_t* dst, uint32_t width, uint32_t rowSize)
{
    const uint32_t pad = rowSize - width * 3;
    if (pad != 0) {
        (void)memset_s(dst + width * 3, pad, 0, pad);
    }
}

bool WriteAll(int32_t fd, const uint8_t* buf, uint32_t len, int32_t& written)
{
    uint32_t done = 0;
    while (done < len) {
        const ssize_t n = write(fd, buf + done, len - done);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        done += static_cast<uint32_t>(n);
    }
    written += static_cast<int32_t>(len);
    return true;
}

bool DumpRows(int32_t fd, const GraphicFrame& frame, uint8_t* ioBuf, int32_t& written)
{
    // Single-chunk layout: Y plane first, UV plane follows at its real byte
    // offset. The decoder Y plane may be row-aligned, so derive the offset
    // from the descriptor size (uvOffset = size - stride*ceil(height/2)).
    const uint8_t* yPlane = static_cast<const uint8_t*>(frame.chunks[0].virAddr);
    const uint32_t uvHeight = (frame.height + 1U) / 2U;
    const uint32_t uvSize = frame.chunks[0].stride * uvHeight;
    uint32_t uvOffset = frame.chunks[0].stride * frame.height;
    if (frame.chunks[0].size >= uvSize) {
        uvOffset = frame.chunks[0].size - uvSize;
    }
    const uint8_t* uvPlane = yPlane + uvOffset;
    const uint32_t rowSize = (frame.width * 3 + 3U) & ~3U;
    uint32_t fill = 0;
    for (uint32_t row = 0; row < frame.height; ++row) {
        const uint32_t srcRow = frame.height - 1 - row;
        Nv21RowToBgr(yPlane + srcRow * frame.chunks[0].stride,
                     uvPlane + (srcRow / 2) * frame.chunks[0].stride,
                     frame.width, ioBuf + fill);
        FillRowPadding(ioBuf + fill, frame.width, rowSize);
        fill += rowSize;
        if (DUMP_IO_CHUNK - fill < rowSize) {
            if (!WriteAll(fd, ioBuf, fill, written)) {
                return false;
            }
            fill = 0;
        }
    }
    return fill == 0 || WriteAll(fd, ioBuf, fill, written);
}

} // namespace

int32_t DumpSurfaceBufferToFile(SurfaceBuffer& surfaceBuffer, const char* filePath)
{
    if (filePath == nullptr) {
        return -1;
    }
    GraphicFrame frame = GraphicFrame();
    if (surfaceBuffer.GetFrame(frame) != 0 || frame.chunkCount < 1 ||
        frame.chunks[0].virAddr == nullptr || frame.chunks[0].stride == 0 ||
        frame.width == 0 || frame.height == 0) {
        return -1;
    }
    const uint32_t rowSize = (frame.width * 3 + 3U) & ~3U;
    if (rowSize > DUMP_IO_CHUNK) {
        MEDIA_BMP_DUMP_LOG("dump row too big %u\r\n", rowSize);
        return -1;
    }
    if (!IsAllowedDumpPath(filePath)) {
        MEDIA_BMP_DUMP_LOG("dump path %s not allowed\r\n", filePath);
        return -1;
    }
    int32_t fd = open(filePath, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        MEDIA_BMP_DUMP_LOG("dump open %s fail\r\n", filePath);
        return -1;
    }
    uint8_t* ioBuf = static_cast<uint8_t*>(malloc(DUMP_IO_CHUNK));
    if (ioBuf == nullptr) {
        close(fd);
        MEDIA_BMP_DUMP_LOG("dump malloc fail\r\n");
        return -1;
    }
    int32_t written = 0;
    bool ok = WriteHeaders(fd, frame, rowSize) && DumpRows(fd, frame, ioBuf, written);
    free(ioBuf);
    if (ok) {
        (void)fsync(fd);
    }
    close(fd);
    if (!ok) {
        (void)unlink(filePath);
        return -1;
    }
    MEDIA_BMP_DUMP_LOG("dump %s ok %d bytes (BMP %ux%u)\r\n", filePath,
        written + static_cast<int32_t>(BMP_HEADER_SIZE), frame.width, frame.height);
    return 0;
}

} // namespace Media
} // namespace OHOS
