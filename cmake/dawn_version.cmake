# The pinned Dawn revision, read by cmake/cogs_dawn.cmake and tools/dawn/build.py.
# COGS_DAWN_COMMIT is the head of branch chromium/8158 on dawn.googlesource.com and the revision
# of google/dawn's GitHub release COGS_EMDAWNWEBGPU_RELEASE, so native and web share one Dawn.
set(COGS_DAWN_TAG "chromium-8158") # file-safe form of chromium/8158, used in package names
set(COGS_DAWN_COMMIT "e327e2a60b08179ee8a04056f58dad8ca4b69b5f")
set(COGS_EMDAWNWEBGPU_RELEASE "v20261111.144539")
set(COGS_EMSCRIPTEN_VERSION "5.0.6") # the emsdk release COGS_EMDAWNWEBGPU_RELEASE was tested against

# GitHub owner/repo whose Releases hold the native packages; empty until the repo exists
set(COGS_DAWN_RELEASE_REPOSITORY "")
# dawn-<COGS_DAWN_TAG>-<toolchain key> as .github/workflows/dawn.yml names it (eg
# dawn-chromium-8158-msvc14-xcode16-em5.0.6); empty until that workflow has run
set(COGS_DAWN_RELEASE_TAG "")

# SHA-256 of each downloaded package; empty until the package is published
set(COGS_DAWN_SHA256_WINDOWS_X64_MSVC "")
set(COGS_DAWN_SHA256_MACOS_UNIVERSAL_APPLECLANG "")
set(COGS_EMDAWNWEBGPU_SHA256 "6bf198adf90e16c3e67acce310bb48be2716fbd8cd9a4309f7c265358126481b")
