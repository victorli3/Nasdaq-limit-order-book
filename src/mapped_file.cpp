#include "mapped_file.hpp"

#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace itch {

MappedFile::MappedFile(const char* path) {
    const int fd = open(path, O_RDONLY);
    if (fd < 0) {
        throw std::system_error(errno, std::generic_category(), path);
    }

    struct stat info {};
    const int status = fstat(fd, &info);
    if (status < 0 || !S_ISREG(info.st_mode)) {
        const int error = status < 0 ? errno : EINVAL;
        close(fd);
        throw std::system_error(error, std::generic_category(), path);
    }

    size_ = info.st_size;
    if (size_ != 0) {
        address_ = mmap(nullptr, size_, PROT_READ, MAP_PRIVATE, fd, 0);
    }
    const int error = errno;
    close(fd);
    if (address_ == MAP_FAILED) {
        throw std::system_error(error, std::generic_category(), path);
    }
}

MappedFile::~MappedFile() {
    if (size_ != 0) {
        munmap(address_, size_);
    }
}

} // namespace itch
