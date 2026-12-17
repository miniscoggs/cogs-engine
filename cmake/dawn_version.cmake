# The pinned Dawn revision, read by cmake/cogs_dawn.cmake and tools/dawn/build.py.
# COGS_DAWN_COMMIT is the head of branch chromium/8158 on dawn.googlesource.com and the revision
# of google/dawn's GitHub release COGS_EMDAWNWEBGPU_RELEASE, so native and web share one Dawn.
set(COGS_DAWN_TAG "chromium-8158") # file-safe form of chromium/8158, used in package names
set(COGS_DAWN_COMMIT "e327e2a60b08179ee8a04056f58dad8ca4b69b5f")
set(COGS_EMDAWNWEBGPU_RELEASE "v20261111.144539")
set(COGS_EMSCRIPTEN_VERSION "5.0.6") # the emsdk release COGS_EMDAWNWEBGPU_RELEASE was tested against

# GitHub owner/repo whose Releases hold the native packages
set(COGS_DAWN_RELEASE_REPOSITORY "miniscoggs/cogs-engine")
# dawn-<COGS_DAWN_TAG>-<toolchain key>, as .github/workflows/dawn.yml names it
set(COGS_DAWN_RELEASE_TAG "dawn-chromium-8158-msvc14-xcode26-em5.0.6")

# SHA-256 of each downloaded package, from the release's SHA256SUMS
set(COGS_DAWN_SHA256_WINDOWS_X64_MSVC "4bad2880eeff8148adce132f43dc4120fe608d6cd2810be6cc1122c5ba6d5f19")
set(COGS_DAWN_SHA256_MACOS_UNIVERSAL_APPLECLANG "2ed00fe53aa55e4358d4eaa4f5e7ebeaf2a1b355116467100517d341609159e7")
set(COGS_EMDAWNWEBGPU_SHA256 "6bf198adf90e16c3e67acce310bb48be2716fbd8cd9a4309f7c265358126481b")
