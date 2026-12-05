# RakNet finder for the original TES3MP transport.
# RakNet_ROOT / RAKNET_ROOT may point at an installation or source tree.
include(FindPackageHandleStandardArgs)
find_path(RakNet_INCLUDES NAMES RakPeer.h
    HINTS ${RakNet_ROOT} ENV RAKNET_ROOT
    PATH_SUFFIXES include/raknet include Source raknet)
find_library(RakNet_LIBRARY_RELEASE NAMES RakNetLibStatic RakNet
    HINTS ${RakNet_ROOT} ENV RAKNET_ROOT
    PATH_SUFFIXES lib lib64 Lib)
find_library(RakNet_LIBRARY_DEBUG NAMES RakNetLibStaticd RakNetd
    HINTS ${RakNet_ROOT} ENV RAKNET_ROOT
    PATH_SUFFIXES lib lib64 Lib)
find_package_handle_standard_args(RakNet
    REQUIRED_VARS RakNet_INCLUDES RakNet_LIBRARY_RELEASE)
if(RakNet_FOUND)
    find_package(Threads REQUIRED)
    if(NOT TARGET RakNet::RakNet)
        add_library(RakNet::RakNet UNKNOWN IMPORTED)
        set_target_properties(RakNet::RakNet PROPERTIES
            IMPORTED_LOCATION "${RakNet_LIBRARY_RELEASE}"
            INTERFACE_INCLUDE_DIRECTORIES "${RakNet_INCLUDES}"
            INTERFACE_LINK_LIBRARIES "Threads::Threads")
        if(RakNet_LIBRARY_DEBUG)
            set_property(TARGET RakNet::RakNet PROPERTY IMPORTED_CONFIGURATIONS "RELEASE;DEBUG")
            set_property(TARGET RakNet::RakNet PROPERTY IMPORTED_LOCATION_RELEASE "${RakNet_LIBRARY_RELEASE}")
            set_property(TARGET RakNet::RakNet PROPERTY IMPORTED_LOCATION_DEBUG "${RakNet_LIBRARY_DEBUG}")
            set_property(TARGET RakNet::RakNet PROPERTY MAP_IMPORTED_CONFIG_RELWITHDEBINFO RELEASE)
            set_property(TARGET RakNet::RakNet PROPERTY MAP_IMPORTED_CONFIG_MINSIZEREL RELEASE)
        endif()
        if(WIN32)
            set_property(TARGET RakNet::RakNet APPEND PROPERTY INTERFACE_LINK_LIBRARIES ws2_32)
            if(MSVC AND NOT RakNet_LIBRARY_DEBUG)
                message(STATUS "RakNet debug library not found; use Release for MSVC validation.")
            endif()
        endif()
    endif()
    # Legacy server code can use this variable as a target link item.
    set(RakNet_LIBRARY RakNet::RakNet)
endif()
mark_as_advanced(RakNet_INCLUDES RakNet_LIBRARY_RELEASE RakNet_LIBRARY_DEBUG)
