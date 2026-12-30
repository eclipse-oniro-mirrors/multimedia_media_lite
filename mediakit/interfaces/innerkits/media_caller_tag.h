#ifndef OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_CALLER_TAG_H
#define OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_CALLER_TAG_H

#include <csttdint>

namespace OHOS {
namespace Media {

enum MediaCallerTag : int32_t {
    CALLER_UNKNOWN = 0,
    CALLER_CPP     = 1,
    CALLER_JS      = 2,
    CALLER_CAPI    = 3,
};

inline const char* MediaCallerTagName(int32_t tag)
{
    switch (tag) {
        case CALLER_CPP:
            return "cpp";
        case CALLER_JS:
            return "js";
        case CALLER_CAPI:
            return "capi";
        default:
            return "unknown";
    }
}

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_CALLER_TAG_H