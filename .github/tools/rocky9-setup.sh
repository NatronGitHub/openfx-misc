#!/bin/bash
# The build environment of the Rocky Linux 9 builds (release.yml's Linux release, and ci.yml's
# Natron testing bundles), in the digest-pinned rockylinux/rockylinux:9 container of their jobs:
# Natron 2.6's Linux baseline (EL9, glibc 2.34, VFX Reference Platform CY2027), with
# gcc-toolset-14 (the system GCC is 11). gcc-toolset-14 links the system's libstdc++.so.6 (plus
# libstdc++_nonshared.a) and libgomp.so.1, so that the system libraries (glibc, libstdc++,
# libgcc_s, libgomp, libGL) are never bundled; openfx's linuxCheckBundle.sh checks it.
#   .github/tools/rocky9-setup.sh base   the build tools (as root, in the container), the
#                                        gcc-toolset-14 environment for the next steps (appended
#                                        to $GITHUB_ENV), and git's safe.directory for the
#                                        checkouts (run it after them)
#   .github/tools/rocky9-setup.sh gl     the OpenGL headers (mesa-libGL-devel): release.yml
#                                        installs them after building OSMesa, since they require
#                                        libdrm-devel, which the OSMesa build must not find
# git must be installed before actions/checkout (else it downloads the sources without the
# submodules), so the jobs install it before running this script.
# The packages are not pinned (dnf installs Rocky 9's latest): a rolling toolchain.
set -eo pipefail

case "$1" in
    base)
        # tar and zstd for actions/cache; python3.11 and perl for smoketest.sh; zlib; expat-devel
        # for hostDemo; clang (22.1.8 on 2027-01-01, with the NVPTX target) for the CUDA kernels only
        # (OFXMISC_GPU_CUDA: no CUDA Toolkit), not for the C++ code. (The OSMesa build tools are
        # release.yml's, only without the prebuilt OSMesa.)
        dnf -y -q install dnf-plugins-core epel-release
        dnf config-manager --set-enabled crb
        dnf -y -q install gcc-toolset-14-gcc-c++ cmake ninja-build git patch xz bzip2 tar zstd \
            python3.11 zlib-devel clang \
            pkgconf-pkg-config perl file which diffutils findutils binutils expat-devel
        ln -sf /usr/bin/python3.11 /usr/local/bin/python3 # (EL9's python3 is 3.9)
        # The container runs as root, and the workspace belongs to the runner's user: let git use
        # the checkouts (and their submodules), else "detected dubious ownership"
        if [ -n "$GITHUB_WORKSPACE" ]; then
            find "$GITHUB_WORKSPACE" -maxdepth 4 -name .git | while IFS= read -r g; do
                git config --global --add safe.directory "$(dirname "$g")"
            done
        fi
        # gcc-toolset-14 in the next steps
        if [ -n "$GITHUB_ENV" ]; then
            # shellcheck disable=SC2016 # expanded by the inner bash, after enable
            bash -c 'source /opt/rh/gcc-toolset-14/enable; echo "PATH=$PATH"; echo "LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-}"; echo "PKG_CONFIG_PATH=${PKG_CONFIG_PATH:-}"' >> "$GITHUB_ENV"
        fi
        ;;
    gl)
        dnf -y -q install mesa-libGL-devel
        ;;
    *)
        echo "Usage: $0 base|gl"
        exit 2
        ;;
esac
