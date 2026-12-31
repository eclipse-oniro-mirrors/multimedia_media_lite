#ifndef OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_RECORDER_FFMPEG_MEDIA_MUXER_H 
#define OHOS_MEDIA_MEDIakit_SERVICES_INSTANCES_RECORDER_FFMPEG_MEDIA_MUXER_H

#include <memory>

#include "meida_pipeline.h"

namespace OHOS {
namespace Media {

std::unique_ptr<IMediaMuxer> CreatFfmpegMediaMuxer();
    
}
}

#endif