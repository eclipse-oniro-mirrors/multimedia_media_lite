#ifndef OHOS_MEDIA_MEDIakit_COMMON_ERROR_MEDIA_ERRORS_H
#define OHOS_MEDIA_MEDIakit_COMMON_ERROR_MEDIA_ERRORS_H

#include <cstdint>

namespace OHOS {

namespace Media {
enum MediaServiceErrCode : int32_t {
    MSERR_OK                  = 0,
    MSERR_INVALID_VAL         = -1,
    MSERR_ALREADY_EXISTS      = -2,
    MSERR_SERVICE_UNAVAILABLE = -3,
    MSERR_NO_MEMORY           = -4,
    MSERR_OPERATION_NOT_PERM  = -5,
    MSERR_IPC_FAIL            = -6,
    MSERR_INSTANCE_NOT_FOUND  = -7,
    MSERR_SO_LOAD_FAIL        = -8,
    MSERR_INVALID_STATE       = -9,
    MSERR_INTERNAL            = -100,


    MS_ERR_INVALID_PARAM      = 401,
    MSERR_FILE_OPEN_FAILED    = 5400101,
    MSERR_FORMATE_NOT_SUPPORTED = 5400102,
    MSERR_DECODE_FAILED       = 5400103,
    MSERR_NO_MEMORY_EXT       = 5400104,
    MSERR_INSTANCE_BUSY       = 5400105,
    MSERR_SEEK_FAILED         = 5400106,
};

const char* MediaErrString(int32_t code);

}
}
#endif