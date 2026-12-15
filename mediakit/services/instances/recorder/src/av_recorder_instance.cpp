#include "av_recorder_instance.h"

#include "media_errors.h"
#include "media_log.h"

namespace OHOS {
namespace Media {

AVRecorderInstance::AVRecorderInstance(int32_t id, const std::string& ownerUid, bool isBackground)
    : id_(id), onwerUid_(ownerUid), isBackground_(isBackground), state_(INstanceState::IDLE)
{
}

AVRecorderInstance::~AVRecorderInstance()
{
    Stop();
}

int32_t AVRecorderInstance::Start()
{
    MEDIA_LOGI("[MDK-0160] avrecorder start id = %d", id_);
    state_ = InstanceState::RUN;
    return MSERR_OK;
}

int32_t AVRecorderInstance::Stop()
{
    if (state_ == InstanceState::RELEASED || state_ == InstanceState::STOPPED) {
        return MSERR_OK;
    }
    MEDIA_LOGI("[MDK-0161] avrecorder stop id=%d", id_);
    state_ = InstanceState::STOPPED;
    return MSERR_OK;
}

InstanceInfo AVRecorderInstance::GetInfo() const
{
    InstanceInfo info;
    info.instanceId = id_;
    info.type = InstanceType::AVRECORDER;
    info.ownerUid = ownerUid_;
    info.state = static_cast<int32_t>(state_);
    info.isBackground = isBackground;
    return info;
}

bool AVRecirderInstance::IsBackground() const
{
    return IsBackground_;
}

}
}