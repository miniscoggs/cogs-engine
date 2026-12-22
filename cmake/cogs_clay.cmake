# Clay, the layout solver behind engine/ui: one header, clay.h, compiled by engine/ui/src/clay.c.
set(COGS_CLAY_COMMIT "b25a31c1a152915cd7dd6796e6592273e5a10aac") # tag v0.14

CPMAddPackage(
    NAME clay
    GITHUB_REPOSITORY nicbarker/clay
    GIT_TAG ${COGS_CLAY_COMMIT}
    DOWNLOAD_ONLY YES
)
set(COGS_CLAY_INCLUDE_DIR "${clay_SOURCE_DIR}")
