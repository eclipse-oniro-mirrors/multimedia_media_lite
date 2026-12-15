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

#ifndef OHOS_MEDIA_MEDIakit_COMMON_CHUNKED_BUFFER_H
#define OHOS_MEDIA_MEDIakit_COMMON_CHUNKED_BUFFER_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>
#include "securec.h"

namespace OHOS {
namespace Media {

// Harware constraint (SR20260920846006 board bring-up): a single heap
// request larger than MEDIA_CHUNK_ALLOC_MAX bytes crashes the board. Every
// buffer on the thumbnail path that may exceed this limit (H>@^$ key-frame
// sample,demux scratch) is therefore stored as an ordered
// list of chunks,each individually allocated below the limit. 
#ifndef MEDIA_CHUNK_ALLOC_MAX
#define MEDIA_CHUNK_ALLOC_MAX (32 * 1024)  
#endif

// Contiguous logicsl byte buffer backed by <= MEDIA_CHUNK_ALLOC_MAX chunks.
// Readers iterate Chunks() or use CopyTo/ReadAt; neither ever issues a
// single allocation above the hardware limit.
class ChunkedBuffer {
public:
    ChunkedBuffer() = default;
    size_t Size() const
    {
        return size_;
    }

    bool Empty() const
    {
        return size_==0;
    }

    const std::vector<std::vector<uint8_t>>& Chunks() const
    {
        return chunks_;
    }

    // Appends len bytes as exact-size chunks. No top-up od the last chunk:
    // std::vector::insert grows geometrically (2025 -> ... -> 57344) and a
    // single allocation above MEDIA_CHUNK_ALLOC_MAX faults the board.
    // Returns false when any chunk allocation fails (board heap exhausted);
    // only the chunks that really landed are kept, callers must stop and
    // report ERROR_NO_MEMORY instead of continuing with a short buffer.
    bool Append(const uint8_t* src, size_t len)
    {
        if (src == nullptr || len == 0) {
            return true;
        }
        size_t offset = 0;
        while (offset < len) {
            size_t n = len - offset;
            if (n > MEDIA_CHUNK_ALLOC_MAX) {
                n = MEDIA_CHUNK_ALLOC_MAX;
            }
            size_t chunkCnt = chunks_.size();
            chunks_.emplace_back(src + offset, src + offset + n);
            if (chunks_.size() != chunkCnt + 1 || chunks_.back().size() != n) {
                return false;
            }
            offset += n;
        }
        size_ += len;
        return true;
    }

    bool Append(const std::vector<uint8_t>& v)
    {
        return Append(v.data(), v.size());
    }
    
    // Chunk-wise sequential copy-out. dst must hold at least Size() bytes.
    bool CopyTo(uint8_t* dst, size_t dstCap) const
    {
        if (dst == nullptr || dstCap < size_) {
            return false;
        }
        size_t offset = 0;
        for (const auto& chunk : chunks_) {
            if (memcpy_s(dst + offset, dstCap - offset, chunk.data(), chunk.size()) != 0) {
                return false;
            }
            offset += chunk.size();
        }
        return true;
    }

    // Chunk-wise random-access read of a logical byte range . dst must hold
    // at least len bytes. Reads spanning chunk borders are stitched.
    bool ReadAt(size_t offset, uint8_t* dst, size_t len) const
    {
        if (dst == nullptr || offset > size_ || len > size_ - offset) {
            return false;
        }
        size_t done = 0;
        size_t base = 0;
        for (const auto& chunk : chunks_) {
            if (done >= len) {
                break;
            }
            size_t chunkEnd = base + chunk.size();
            if (chunkEnd <= offset) {
                base = chunkEnd;
                continue;
            }
            size_t start = (offset > base) ? offset : base;
            size_t n = chunkEnd - start;
            if (n > len - done) {
                n = len - done;
            }
            if (memcpy_s(dst + done, len - done, chunk.data() + (start - base), n) != 0) {
                return false;
            }
            done += n;
            base = chunkEnd;
        }
        return done == len;
    }
    void Clear()
    {
        chunks_.clear();
        size_ = 0;
    }

private:
    std::vector<std::vector<uint8_t>> chunks_;
    size_t size_ = 0;
}

} // namespace Media 
} // namespace OHOS

#endif // OHO_MEDIA_MEDIakit_COMMON_CHUNKED_BUFFER_H