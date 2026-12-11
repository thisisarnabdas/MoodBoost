# SPDX-License-Identifier: GPL-3.0-or-later
# Strict SQLCipher locator (§2.1): NEVER falls back to plain libsqlite3.

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_SQLCIPHER QUIET sqlcipher)
endif()

# Search dedicated sqlcipher subdirectory FIRST so <sqlite3.h> resolves to SQLCipher's header, never system sqlite3.h
find_path(SQLCipher_INCLUDE_DIR
    NAMES sqlite3.h
    HINTS ${PC_SQLCIPHER_INCLUDE_DIRS}
    PATH_SUFFIXES sqlcipher
)

find_library(SQLCipher_LIBRARY
    NAMES sqlcipher libsqlcipher
    HINTS ${PC_SQLCIPHER_LIBRARY_DIRS}
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(SQLCipher
    REQUIRED_VARS SQLCipher_LIBRARY SQLCipher_INCLUDE_DIR
)

if(SQLCipher_FOUND)
    set(SQLCipher_INCLUDE_DIRS "${SQLCipher_INCLUDE_DIR}")
    set(SQLCipher_LIBRARIES "${SQLCipher_LIBRARY}")

    if(NOT TARGET SQLCipher::SQLCipher)
        add_library(SQLCipher::SQLCipher UNKNOWN IMPORTED)
        set_target_properties(SQLCipher::SQLCipher PROPERTIES
            IMPORTED_LOCATION "${SQLCipher_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${SQLCipher_INCLUDE_DIR}"
            INTERFACE_COMPILE_DEFINITIONS "SQLITE_HAS_CODEC=1;SQLITE_TEMP_STORE=2"
        )
    endif()

    # Pre-define SQLite::SQLite3 pointing strictly to SQLCipher so SQLiteCpp (with SQLITECPP_INTERNAL_SQLITE=OFF)
    # compiles and links against libsqlcipher, NEVER unencrypted sqlite3 (§2.1, §9 #1).
    set(SQLite3_FOUND TRUE CACHE BOOL "SQLite3 satisfied strictly by SQLCipher" FORCE)
    set(SQLite3_INCLUDE_DIR "${SQLCipher_INCLUDE_DIR}" CACHE PATH "SQLCipher include dir" FORCE)
    set(SQLite3_INCLUDE_DIRS "${SQLCipher_INCLUDE_DIR}" CACHE PATH "SQLCipher include dirs" FORCE)
    set(SQLite3_LIBRARY "${SQLCipher_LIBRARY}" CACHE FILEPATH "SQLCipher library" FORCE)
    set(SQLite3_LIBRARIES "${SQLCipher_LIBRARY}" CACHE FILEPATH "SQLCipher libraries" FORCE)

    if(NOT TARGET SQLite::SQLite3)
        add_library(SQLite::SQLite3 INTERFACE IMPORTED)
        set_target_properties(SQLite::SQLite3 PROPERTIES
            INTERFACE_LINK_LIBRARIES "SQLCipher::SQLCipher"
        )
    endif()
endif()

mark_as_advanced(SQLCipher_INCLUDE_DIR SQLCipher_LIBRARY)
