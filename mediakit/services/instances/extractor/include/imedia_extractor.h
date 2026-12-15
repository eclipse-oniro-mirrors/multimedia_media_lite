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
 
#ifndef OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_EXTRACTOR_IMEDIA_EXTRACTOR_H
#define OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_EXTRACTOR_IMEDIA_EXTRACTOR_H


#include "media_info.h"
#include <memory>
#include <string>

namespace OHOS {
namespace Media {

// 基础层元数据提取抽象
// 当前实现为FFmpegDemuxer（裁剪版 FFmpeg libavformat） 接口命名
// 与需求文档保持一致（Open/GetMediaInfo/Close）
class IMediaExtractor {
public:
    virtual ~IMediaExtractor() = default;

    // 打开文件并解析容器头，返回MediaInfoErrCode
    // ERR_FILE_OPEN_FAILED/ ERR_FORMATE_NOT_SUPPORTED / ERR_FILE_CORRUPTED / ERR_NO_MEMORY / ERR_OK
    virtual int32_t Open(const std::string& filePath) = 0;

    // 返回解析后的媒体信息。必须在 Open()成功后调用。
    // 未知或缺失字段使用各自的‘未知’哨兵值
    // (duration/bitrate = -1, codecType = CODEC_TYPE_UNKNOWN)。
    virtual MediaInfo GetMediaInfo() = 0;

    // 释放解复用上下文并关闭文件。可幂等重复调用
    virtual void Close() = 0;
};

// 编译期选择配置的demux引擎的工厂
// （design 3.7.6: 裁剪版 FFmpeg 为主选，轻量版为兜底）
std::unique_ptr<IMediaExtractor> CreateMediaExtractor();

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_EXTRACTOR_IMEDIA_EXTRACTOR_H
