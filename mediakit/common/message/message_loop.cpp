#include "message_loop.h"

#include "media_log.h"

namespace OHOS {

namespace Media {

MessageLoop::~MessageLoop()
{
    Stop();
}

void MessageLoop::SetHandler(Handlle h)
{
    std::lock_guard<std::mutex> lk(mtx_);
    handle_ = std::move(h);
}

void MessageLoop::Post(messageParcel msg)
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (stopped_) {
        return;
    }
    queue_.push_back(std::move(msg));
    cv.notify_all();
}

void MessageLoop::Run()
{
    MEDIA_LOGI("[MDK-0240] message loop enter");
    {
        std::lock_guard<std::mutex> lk(mtx_);
        running_ = true;
    }
    while (true) {
        MessageParcel msg;
        Handler h;
        {
            std::unique_lock<std::mutex> lk(mtx_);
            cv_.wait(lk, [this] {return stopped_ || !queue_.empty(); });
            if (stopped_ && queue_.empty()) {
                running_ = false;
                MEDIA_LOGI("[MDK-0241] message loop exit");
                return;
            }
            msg = std::move(queue_.front());
            queue_.pop_front();
            h = handler;
        }
        if (h) {
            h(msg);
        }
    }
}

void MessageLoop::Stop()
{
    MEDIA_LOGI("[MDK-0241] message loop stop");
    std::lock_guard<std::mutex> lk(mtx_);
    stopped_ = true;
    cv.notify_all();
}
}
}