#ifndef OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SURFACE_H
#define OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SURFACE_H

#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>

namespace OHOS {
class Surface {
public:
    static constexpr uint32_t MAX_SLOT_COUNT = 3;

    using AvailableListener = std::function<void()>;

    using ReleaseListener = std::function<void(const uint8_t *data, uint32_t size, int64_t timestampUs)>;

    explicit Surface(uint64_t uniqueId) : uniqueId_(uniqueId) {}
    ~Surface() = default;

    void SetAvailableListener(AvailableListener listener)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        availableListener_ = std::move(listener);
    }

    void SetReleaseListener(ReleaseListener listener)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        releaseListener_ = std::move(listener);
    }

    uint64_t GetUniqueId() const
    {
        return uniqueId_;
    }

    bool FlushBuffer(const uint8_t *data, uint32_t size, int64_t timestampUs)
    {
        if (data == nullptr || size == 0) {
            return false;
        }
        AvailableListener available;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            if (queuedCount_ >= MAX_SLOT_COUNT) {
                return false;
            }
            Slot &slot = slots_[writeIndex_ % MAX_SLOT_COUNT];
            slot.data = data;
            slot.size = size;
            slot.timestampUs = timestampUs;
            writeIndex_ = (writeIndex_ + 1) % MAX_SLOT_COUNT;
            ++queuedCount_;
            available = availableListener_;
        }

        if (available) {
            available();
        }
        return true;
    }

    bool AcquireBuffer(const uint8_t **data, uint32_t *size, int64_t *timestampUs)
    {
        if (data == nullptr || size == nullptr || timestampUs == nullptr) {
            return false;
        }
        std::lock_guard<std::mutex> lk(mutex_);
        if (queuedCount_ == 0) {
            return false;
        }
        Slot &slot = slots_[readIndex_ % MAX_SLOT_COUNT];
        *data = slot.data;
        *size = slot.size;
        *timestampUs = slot.timestampUs;
        acquired_ = true;
        return true;
    }

    void ReleaseBuffer()
    {
        ReleaseListener release;
        const uint8_t *data = nullptr;
        uint32_t size = 0;
        int64_t timestampUs = 0;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            if (!acquired_ || queuedCount_ == 0) {
                return;
            }
            Slot &slot = slots_[readIndex_ % MAX_SLOT_COUNT];
            data = slot.data;
            size = slot.size;
            timestampUs = slot.timestampUs;
            readIndex_ = (readIndex_ + 1) % MAX_SLOT_COUNT;
            --queuedCount_;
            acquired_ = false;
            release = releaseListener_;
        }

        if (release) {
            release(data, size, timestampUs);
        }
    }

    uint32_t GetQueuedCount() const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return queuedCount_;
    }

private:
    struct Slot {
        const uint8_t *data = nullptr;
        uint32_t size = 0;
        int64_t timestampUs = 0;
    };

    uint64_t uniqueId_ = 0;
    mutable std::mutex mutex_;
    Slot slots_[MAX_SLOT_COUNT];
    uint32_t writeIndex_ = 0;
    uint32_t readIndex_ = 0;
    uint32_t queuedCount_ = 0;
    bool acquired_ = false;
    AvailableListener availableListener_;
    ReleaseListener releaseListener_;
};

} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SURFACE_H