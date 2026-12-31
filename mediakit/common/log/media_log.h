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
#if defined(MEDIA_LITE_UART_LOG) && MEDIA_LITE_UART_LOG
#include "hal_uart_api.h"

#define MEDIA_LOGI(fmt, ...) HAL_UartDebugPrintf("[MDK][I] " fmt, ##__VA_ARGS__)
#define MEDIA_LOGW(fmt, ...) HAL_UartDebugPrintf("[MDK][W] " fmt, ##__VA_ARGS__)
#define MEDIA_LOGE(fmt, ...) HAL_UartDebugPrintf("[MDK][E] " fmt, ##__VA_ARGS__)
#else
#define MEDIA_LOGI(fmt, ...) HILOG_INFO(HILOG_MODULE_MEDIA, "[MDK][I] " fmt, ##__VA_ARGS__)
#define MEDIA_LOGW(fmt, ...) HILOG_WARN(HILOG_MODULE_MEDIA, "[MDK][W] " fmt, ##__VA_ARGS__)
#define MEDIA_LOGE(fmt, ...) HILOG_ERROR(HILOG_MODULE_MEDIA, "[MDK][E] " fmt, ##__VA_ARGS__)
#endif

#if defined(__FILE_NAME__)
#define MEDIA_LOG_FILE __FILE_NAME__
#else
#include <string.h>
#define MEDIA_LOG_FILE (strrchr(__FILE__, '/') != NULL ? strrchr(__FILE__, '/') + 1 : __FILE__)
#endif
#if defined(MEDIA_LITE_UART_LOG) && MEDIA_LITE_UART_LOG
#define REC_LOGI(fmt, ...) \
    HAL_UartDebugPrintf("MediaSlim_AVRecorder [I][%s: %d] " fmt, MEDIA_LOG_FILE, __LINE__, ##__VA_ARGS__)
#define REC_LOGW(fmt, ...) \
    HAL_UartDebugPrintf("MediaSlim_AVRecorder [W][%s: %d] " fmt, MEDIA_LOG_FILE, __LINE__, ##__VA_ARGS__)
#define REC_LOGE(fmt, ...) \
    HAL_UartDebugPrintf("MediaSlim_AVRecorder [E][%s: %d] " fmt, MEDIA_LOG_FILE, __LINE__, ##__VA_ARGS__)
#else
#if defined(__FILE_NAME__)
#define REC_LOGI(fmt, ...) \
    HILOG_INFO(HILOG_MODULE_MEDIA, "MediaSlim_AVRecorder [I][" __FILE_NAME__ ": %d] " fmt, __LINE__, ##__VA_ARGS__)
#define REC_LOGW(fmt, ...) \
    HILOG_WARN(HILOG_MODULE_MEDIA, "MediaSlim_AVRecorder [W][" __FILE_NAME__ ": %d] " fmt, __LINE__, ##__VA_ARGS__)
#define REC_LOGE(fmt, ...) \
    HILOG_ERROR(HILOG_MODULE_MEDIA, "MediaSlim_AVRecorder [E][" __FILE_NAME__ ": %d] " fmt, __LINE__, ##__VA_ARGS__)
#else
#define REC_LOGI(fmt, ...) \
    HILOG_INFO(HILOG_MODULE_MEDIA, "MediaSlim_AVRecorder [I][line %d] " fmt, __LINE__, ##__VA_ARGS__)
#define REC_LOGW(fmt, ...) \
    HILOG_WARN(HILOG_MODULE_MEDIA, "MediaSlim_AVRecorder [W][line %d] " fmt, __LINE__, ##__VA_ARGS__)
#define REC_LOGE(fmt, ...) \
    HILOG_ERROR(HILOG_MODULE_MEDIA, "MediaSlim_AVRecorder [E][line %d] " fmt, __LINE__, ##__VA_ARGS__)
#endif
#endif

#endif // OHOS_MEDIA_MEDIakit_COMMON_LOG_MEDIA_LOG_H
