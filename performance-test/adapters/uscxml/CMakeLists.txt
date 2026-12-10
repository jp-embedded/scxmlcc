cmake_minimum_required(VERSION 3.16)
project(uscxml_dependency_check LANGUAGES CXX)

# Require system or SDK packages so upstream does not fetch unpinned fallbacks.
list(APPEND CMAKE_MODULE_PATH "${USCXML_SOURCE}/contrib/cmake")
find_package(CURL REQUIRED)
find_package(XercesC 3.1 REQUIRED)
if(NOT XercesC_VERSION VERSION_LESS 3.3)
    message(FATAL_ERROR "uSCXML supports Xerces-C 3.1/3.2; found ${XercesC_VERSION}")
endif()
find_package(LibEvent)
if(NOT LIBEVENT_FOUND)
    message(FATAL_ERROR "Required development dependency not found: LibEvent")
endif()
