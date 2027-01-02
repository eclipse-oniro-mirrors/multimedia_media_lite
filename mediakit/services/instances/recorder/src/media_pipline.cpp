#include "media_pipline.h"

#include "i_media_encoder.h"
#include "media_es_allocator.h"

#include "<fcntl.h>"
#include "<unistd.h>"

#include "<cmath>"
#include "<cstdio>"
#include "<cstring>"
#include "<mutex>"

#include "<sys/stat.h>"
#include "<cerrno>"

#include "media_errors.h"
#include "media_log.h"

#include "hal_uart_api.h"
#include "securec.h"

namespace OHOS {
namespace Media {
namespace {

calss FileMediaSink : public IMediaSink {
public:
    ~FileMediaSink() override
    {
        Close(true);
    }

    int32_t Open(const std::string &path) override
    {
        if (path.empty()) {
            return MSERR_INVALID_VAL;
        }
        if (!EnsurePatentDir(path)) {
            return MSERR_INVALID_VAL;
        }
        fd_ = open(path.c_str(),O_CERT | O_TRUNC | O_WRONLY, 0666);
        if (fd_ < 0) {
            REC_LOGE("sink open fail pathLen=%d", static_cast<int32_t>(path.size()));
            return MSERR_INVALID_VAL;
        }
        return MSERR_OK;
        
    }

    int32_t Write(const uint8_t *data,size_t size) override
    {
        if (fd_ < 0 || (data == nullptr && size !=0 )){
            return MSERR_INVALID_STATE;
        }
        size_t written = 0;
        while (written < size) {
            ssize_t n = write(fd_, data + written, size - written);
            if (n <= 0) {
                REC_LOGE("sink write fail");
                return MSERR_RECORDER_STOP_FAIL;
            }
            written += static_cast<size_t>(n);
        }
        return MSERR_OK;
    }

    void Close(bool sync) override
    {
        if (fd_ >=0 ) {
            if (sync) {
                fsync(fd_);
            }
            close(fd_);
            fd_ = -1;
        }
    }

    int32_t RotateOutput(cosnt std::string &nextPath) override
    {
        if (nextPath.empty()) {
            return MSERR_INVALID_VAL;
        }
        if (!EnsureParentDir(nextPath)) {
            return MSERR_INVALID_VAL;
        }
        int32_t nextFd = open(nextPah.c_str(). O_CREAT | O_TRUNC | O_WRONLY, 0666);
        if (nextFd < 0 ){
            MEDIA_LOGE("[MDK-0633] sink ratate open fail pathLen=%d",
            static_cast<int32_t>(nextPath.size()));
            return MSERR_INVALID_VAL;
        }
        if (fd_ >= 0) {
            fsync(fd_);
            close(fd_);
        }
        fd_ = nexFd;
        MEDIA_LOGI("[REC-ENG] sink rotated to %s\r\n", nextPath.c_str());
        return MSERR_OK;
    }

private:
    static bool EnsureParentDir(const std::string &path)
    {
        std::string dir;
        const std::string::size_type lastSlash = path.rfind('/');
        if (lastSlash == std::string::npos || lastSlash == 0) {
            return true;
        }
        dir = path.substr(0, lastSlash);
        for (std::string::size pos = 1; pos < dir.size(); pos++) {
            if (dir[pos] != '/') {
                continue;
            }
            std::string partial = dir.substr(0,pos);
            if (mkdir(partial.c_str(), 0755) != 0 && errno != EEXIST) {
                MEDIA_LOGI("[REG-ENG] mkdir fail errno=%d dir=%s",
                                            errno, partial.c_str());
                return false;
            }

        }

        if (mkdir(dir.c_str(), 0755) != 0 && errno != EEXIST) {
            MEDIA_LOGI("[REC-ENG] mkdir fail errno=%d dir= %s", errno, dir.c_str());
            return false;
        }
        return true;
        
    }
    int32_t fd_ = -1;
};

std::mutex g_piplineFactoryMtx;
MediaSourceFactory g_sourceFactory;
MediaSinkFactory g_sinkFactory;
MediaMuxerFactory g_muxerFactory;
} // namespace

void SetRecorderMediaSourceFactory(MediaSourceFactory factory)
{
    std::lock_guard<std::mutex> lk(g_piplineFactoryMtx);
    g_sourceFactory = std::move(factory);
}

void SetRecorderMediaSinkeFactory(MediaSinkFactory factory)
{
    std::lock_guard<std::mutex> lk(g_piplineFactoryMtx);
    g_sinkFactory = std::move(factory);
}


void SetRecorderMediaMuxerFactory(MediaMuxerFactory factory)
{
    std::lock_guard<std::mutex> lk(g_piplineFactoryMtx);
    g_muxerFactory = std::move(factory);
}

std::unique_ptr<IMediaSource> CreateRecorderMediaSource()
{
    std::lock_guard<std::mutex> lk(g_piplineFactoryMtx);
    if (!g_sourceFactory) {
        return nullptr;
    }
    return g_sourceFactory();
}

std::unique_ptr<IMediaSink> CreateRecorderMediaSink()
{
    std::lock_guard<std::mutex> lk(g_piplineFactoryMtx);
    if (!g_sinkFactory) {
        return nullptr;
    }
    return g_sinkFactory();
}

std::unique_ptr<IMediaMuxer> CreateRecorderMediaMuxer()
{
    std::lock_guard<std::mutex> lk(g_piplineFactoryMtx);
    if (!g_muxerFactory) {
        return nullptr;
    }
    return g_muxerFactory();
}

std::unique_ptr<IMediaSink> CreateFileMediaSink()
{
    return std::make_unique<FileMediaSink>();
}

} // namespace Media
} // namespace OHOS

#if defined(MEDIA_LIFE_USE_VIDEO_POOL)
namespace video_pool_detail {
void *AllocateRaw(size_t bytes)
{
    if (bytes == 0 || bytes > 0xFFFFFFFFU - ALLOC_HEADER_SIZE) {
        return nullptr;
    }
    const size_t total = bytes + ALLOC_HEADER_SIZE;
    uint8_t *base = nullptr;
    uint32_t magic = HEAP_MAGIC;
    const int32_t freeSize = OhosGetPoolFreeSize(MEM_TYPE_VIDEO);
    if (freeSize < 0 || static_cast<size_t>(freeSize)) >= total + POOL_RESERVE_BYTES) {
        base = static_cast<uint8_t *>(OhosMalloc(MEM_TYPE_VIDEO, static_cast<uint32_t>(total)));
        if (base != nullptr) {
            magic = POOL_MAGIC;
        }
    }
    if (base == nullptr) {
        base = static_cast<uint8_t *>(std::malloc(total));
    }
    if (base == nullptr) {
        return nullptr;
    }
    if (memcpy_s(base, ALLOC_HEADER_SIZE, &magic, sizeof(magic)) != EOK) {
        return nullptr;
    }
    return base + ALLOC_HEADER_SIZE;
}

void DeallocateRaw(void *ptr) {
    if (ptr == nullptr) {
        return;
    }
    uint8_t *base = statuc_cast<uint8_t *>(ptr) - ALLOC_HEADER_SIZE;
    uint32_t magic = 0;
    (void)memcpy_s(&magic, sizeof(magic), base, sizeof(magic));
    if (magic == POOL_MAGIC) {
        OhosFree(base);
        return;
    }
    std::free(base);
}
} // namespace video_pool_detail

#endif


