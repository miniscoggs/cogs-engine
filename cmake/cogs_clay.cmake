# Clay, the layout solver behind engine/ui: one header, clay.h, compiled by engine/ui/src/clay.c.
set(COGS_CLAY_COMMIT "b25a31c1a152915cd7dd6796e6592273e5a10aac") # tag v0.14
set(COGS_CLAY_SHA256 "1cba69296adf4efb57dbabc46076f0d50912319ed703d372c655e6a45c47129d")

cogs_add_archive(clay
    URL "https://github.com/nicbarker/clay/archive/${COGS_CLAY_COMMIT}.tar.gz"
    SHA256 ${COGS_CLAY_SHA256}
    DOWNLOAD_ONLY YES
)
set(COGS_CLAY_INCLUDE_DIR "${clay_SOURCE_DIR}")
