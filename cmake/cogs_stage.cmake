# cmake -DFROM=<folder> -DTO=<folder> -P cogs_stage.cmake
# Makes TO hold the files of FROM and nothing else, without the font sources and notes that
# cogs_preload_directory leaves out of a web build. TO is a folder even when nothing is left.
cmake_policy(VERSION 3.28) # a script run with -P has none set
file(MAKE_DIRECTORY "${TO}")
foreach(folder IN ITEMS FROM TO)
    file(GLOB_RECURSE ${folder}_files LIST_DIRECTORIES false RELATIVE "${${folder}}"
        "${${folder}}/*")
endforeach()
list(FILTER FROM_files EXCLUDE REGEX "\\.(ttf|md)$")

list(REMOVE_ITEM TO_files ${FROM_files})
foreach(file IN LISTS TO_files)
    file(REMOVE "${TO}/${file}")
endforeach()
foreach(file IN LISTS FROM_files)
    cmake_path(GET file PARENT_PATH parent)
    file(MAKE_DIRECTORY "${TO}/${parent}")
    file(COPY_FILE "${FROM}/${file}" "${TO}/${file}" ONLY_IF_DIFFERENT)
endforeach()
