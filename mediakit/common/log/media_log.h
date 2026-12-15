#ifndef OHOS_MEDIA_MEDIakit_COMMON_LOG_MEDIA_LOG_H
#define OHOS_MEDIA_MEDIakit_COMMON_LOG_MEDIA_LOG_H

// hilog_lite direct logging, module id HILOG_MODULE_MEDIA.
#include "log.h"

// Numbered log macros (design 6.6).
// Usage: MEDIA_LOGI("[MDK-0001] daemon start, tid=%d", tid);
// Numbering convention:
//   MDK-0001~0099  daemon / lifecycle
//   MDK-0100~0199  instance management
//   MDK-0200~0299  message messenger
//   MDK-0300~0399  client / SDK
//   MDK-0400~0499  So loader
//   MDK-0500~0599  thread
#define MEDIA_LOGI(fmt, ...) HILOG_INFO(HILOG_MODULE_MEDIA, "[MDK][I] " fmt, ##__VA_ARGS__)
#define MEDIA_LOGW(fmt, ...) HILOG_WARN(HILOG_MODULE_MEDIA, "[MDK][W] " fmt, ##__VA_ARGS__)
#define MEDIA_LOGE(fmt, ...) HILOG_ERROR(HILOG_MODULE_MEDIA, "[MDK][E] " fmt, ##__VA_ARGS__)

#endif // OHOS_MEDIA_MEDIakit_COMMON_LOG_MEDIA_LOG_H
