cmake_minimum_required(VERSION 3.16)

# FAN hardware profile — mandatory build selection (D16).  Pass it as a CMake
# cache entry (idf.py -D FAN_PROFILE=stella) or as an environment variable
# (FAN_PROFILE=stella idf.py build).  A missing or unknown profile is a
# configuration error; the selected profile is normalized into a cache variable
# so the main component can consume it.  Exactly one provider of `fan_profile`
# is compiled (FAN_PROFILE_SRC).
if(NOT DEFINED FAN_PROFILE OR FAN_PROFILE STREQUAL "")
    set(FAN_PROFILE "$ENV{FAN_PROFILE}")
endif()
if(NOT FAN_PROFILE MATCHES "^(bft|stella)$")
    message(FATAL_ERROR "FAN_PROFILE must be 'bft' or 'stella' (got '${FAN_PROFILE}') — pass -D FAN_PROFILE=bft to idf.py")
endif()
set(FAN_PROFILE "${FAN_PROFILE}" CACHE STRING "Fan profile (bft|stella)" FORCE)
set(FAN_PROFILE_SRC "profiles/profile_${FAN_PROFILE}.c" CACHE STRING "" FORCE)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(fan_firmware)
