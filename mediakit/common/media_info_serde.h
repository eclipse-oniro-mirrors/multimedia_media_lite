#ifndef OHOS_MEDIA_MEDIAKIT_COMMON_MEDIA_INFO_SERDE_H
#define OHOS_MEDIA_MEDIAKIT_COMMON_MEDIA_INFO_SERDE_H

#include "media_info.h"

#include <cstdint>
#include <vector>

namespace OHOS {
namespace Media {

bool SerializeMediaInfo(const MediaInfo& info, std::vector<uint8_t>& out);
bool DeserializeMediaInfo(const uint8_t* data, size_t len, MediaInfo& out);

}
}

#endif