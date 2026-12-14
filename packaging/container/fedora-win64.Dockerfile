# Build image for the Windows zip.
#
# Fedora and not Ubuntu/Arch: it is the only one of the three that packages the
# MinGW libraries this build wants. Arch ships five mingw packages in total (no
# zlib, no libjpeg), Ubuntu has zlib but no jpeg, Fedora has both *and* keeps
# the runtime DLLs in separate packages, which is why they are listed here
# explicitly - mingw64-gcc-c++ alone does not install libstdc++-6.dll, and
# without it the zip starts and immediately fails to load the DLLs.
#
# gcc-c++ (the native compiler) is needed for two things: the native engine
# tests release.sh runs before packing, and the host reswrap that generates
# FOX's icon table (scripts/build-fox2-win32.sh), since the cross build has no
# way to run the Windows reswrap.exe.
FROM fedora:42

RUN dnf -y install \
      git \
      cmake \
      ninja-build \
      gcc-c++ \
      zip \
      unzip \
      tar \
      xz \
      curl \
      mingw64-filesystem \
      mingw64-gcc-c++ \
      mingw64-libstdc++ \
      mingw64-libgcc \
    && dnf clean all

WORKDIR /src

RUN cmake --version && ninja --version && g++ --version | head -1 \
    && x86_64-w64-mingw32-g++ --version | head -1 \
    && ls /usr/x86_64-w64-mingw32/sys-root/mingw/bin/*.dll
