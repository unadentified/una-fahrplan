file(GLOB_RECURSE LIBS_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_LIST_DIR}/Sources/*.c
    ${CMAKE_CURRENT_LIST_DIR}/Sources/*.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Source/*.c
    ${CMAKE_CURRENT_LIST_DIR}/Source/*.cpp
)

# Vendored, not ours: the DEFLATE decoder that reads the baked abstracts (uzlib's
# tinflate, Zlib licence, 1.5 KB of code and a 1 KiB ring). Kept out of Sources/ so it is
# obvious which files nobody here edits, and so the "do not reformat" rule has an address.
file(GLOB UZLIB_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_LIST_DIR}/../ThirdParty/uzlib/tinflate.c
    ${CMAKE_CURRENT_LIST_DIR}/../ThirdParty/uzlib/crc32.c
    ${CMAKE_CURRENT_LIST_DIR}/../ThirdParty/uzlib/adler32.c
)
list(APPEND LIBS_SOURCES ${UZLIB_SOURCES})

set(LIBS_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/Header
    ${CMAKE_CURRENT_LIST_DIR}/../ThirdParty/uzlib
)