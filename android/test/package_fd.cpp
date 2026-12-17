#include "package_fd.h"
#include "fs/package_file_source.h"
#include <cassert>
#include <filesystem>
#include <fcntl.h>
#include <unistd.h>

int main(int argc, char **argv) {
  assert(argc == 2);
  for (bool mapping : {true, false}) {
    char name[] = "/tmp/luna-descriptor-XXXXXX";
    int temporary = mkstemp(name);
    assert(temporary >= 0);
    close(temporary);
    std::filesystem::copy_file(argv[1], name, std::filesystem::copy_options::overwrite_existing);
    int fd = open(name, O_RDONLY);
    assert(fd >= 0);
    assert(lseek(fd, 17, SEEK_SET) == 17);
    auto source = luna::OpenAndroidPackage(fd, mapping);
    auto companions = luna::OpenAndroidCompanions({{"resources.luna", fd}});
    luna::file::FileInfo info;
    assert(companions->Stat("resources.luna", &info));
    assert(!companions->Stat("missing.luna", &info));
    assert(!companions->Stat("../resources.luna", &info));
    // Neither mapping nor pread changes the provider's shared seek position.
    assert(lseek(fd, 0, SEEK_CUR) == 17);
    close(fd);
    assert(unlink(name) == 0);
    // Native source owns its mapping/descriptor, even after provider closure and unlink.
    assert(luna::file::VerifyPackage(*source));
    std::shared_ptr<luna::file::FileSource> companion;
    luna::file::PackageOpenOptions options;
    options.prefer_native_mapping = mapping;
    assert(luna::file::OpenPackageFileSource(*companions, "resources.luna", options, &companion));
    assert(luna::file::VerifyPackage(*companion));
    luna::file::MappedFile file;
    assert(source->MapFile("main.lua", {}, &file));
    assert(file.size() > 0);
    std::unique_ptr<luna::file::FileStream> stream;
    assert(source->OpenFile("main.lua", {}, &stream));
    assert(stream->Seek(-4, std::ios::end));
    std::byte bytes[4];
    size_t read = 0;
    assert(stream->Read(bytes, &read) && read == 4);
  }
}
