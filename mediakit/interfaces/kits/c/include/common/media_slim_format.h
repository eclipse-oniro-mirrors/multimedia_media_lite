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

/**
* @file media_slim_format.h
* @brief 轻量媒体组件（mediaslim）通用结构体 C 接口定义。
*
* 本文件定义MediaSlim模块中共用的可扩展结构体机制。
*
* 对应 JS 接口：@ohos.multimedia.media.slim
* syscap: SystemCapability.Multimedia.Media.Slim
*/

#ifndef MEDIA_SLIM_FORMAT_H
#define MEDIA_SLIM_FORMAT_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "media_slim_common.h"

#ifdef __cplusplus
extern "C" {
#endif


/**
* @brief 通用键值容器不透明句柄
*
* 设计目标：
*   - 字段增加：新增一个字符串 key 即可，无需修改任何结构体；
*   - 字段类型增加：一对Set/Get 封装，
*     容器内部统一按 {type， data，size} 存储，ABI 不变。
*/
typedef struct MediaSlim_Format MediaSlim_Format;


/** @brief 创建键值容器。@return 成功返回句柄，失败返回 NULL。 */
MediaSlim_Format *MediaSlim_FormatCreate(void);


/** @brief 销毁键值容器。@param format 容器句柄，可为 NULL。 */
void MediaSlim_FormatDestroy(MediaSlim_Format *format);


/* ========================================================================== */
/* 赋值                                                                    */
/* ========================================================================== */

/** @brief 写入 int32 字段。 */
bool MediaSlim_FormatSetInt32(MediaSlim_Format *format, const char *key, int32_t value);
/** @brief 写入 int64 字段。 */
bool MediaSlim_FormatSetInt64(MediaSlim_Format *format, const char *key, int64_t value);
/** @brief 写入 double 字段。 */
bool MediaSlim_FormatSetDouble(MediaSlim_Format *format, const char *key, double value);

/** @brief 写入字符串字段（内部拷贝）。 */
bool MediaSlim_FormatSetString(MediaSlim_Format *format, const char *key, const char *value);
/** @brief 写入二进制字段（内部拷贝）。 */
bool MediaSlim_FormatSetBuffer(MediaSlim_Format *format, const char *key, const void *data, size_t size);
/** @brief 写入分辨率字段。 */
bool MediaSlim_FormatSetRectSize(MediaSlim_Format *format, const char *key, uint32_t width, uint32_t height);

/* ========================================================================== */
/* 读取                                                                    */
/* ========================================================================== */

/** @brief 读取 int32 字段。 */
bool MediaSlim_FormatGetInt32(const MediaSlim_Format *format, const char *key, int32_t *value);
/** @brief 读取 int64 字段。 */
bool MediaSlim_FormatGetInt64(const MediaSlim_Format *format, const char *key, int64_t *value);
/** @brief 读取 double 字段。 */
bool MediaSlim_FormatGetDouble(const MediaSlim_Format *format, const char *key, double *value);
/** @brief 读取字符串字段（返回内部指针，生命周期同容器）。 */
bool MediaSlim_FormatGetString(const MediaSlim_Format *format, const char *key, const char **value);
/** @brief 读取二进制字段（返回内部指针，生命周期同容器）。 */
bool MediaSlim_FormatGetBuffer(const MediaSlim_Format *format, const char *key, const void **data, size_t *size);
/** @brief 读取分辨率字段。 */
bool MediaSlim_FormatGetMediaSlim_FormatGetRectSize(
    const MediaSlim_Format *format, const char *key, uint32_t *width, uint32_t *height);

/* ========================================================================== */
/* 遍历                                                                    */
/* ========================================================================== */

/** @brief 获取字段数量。 */
uint32_t MediaSlim_FormatGetItemCount(const MediaSlim_Format *format);

/**
* @brief 获取指定索引的键
* @param format 容器句柄
* @param index 索引， 范围 [0, MediaSlim_FormatGetItemCount()).
* @param key 输出参数，返回字段键（内部指针）。
* @return 错误码。
*/
MediaSlimErrorCode MediaSlim_FormatGetKeys(const MediaSlim_Format *format, uint32_t index, const char **key);

#ifdef __cplusplus
}
#endif

#endif /* MEDIA_SLIM_FORMAT_H */