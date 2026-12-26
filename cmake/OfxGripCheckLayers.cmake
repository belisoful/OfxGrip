# Fails when a tool or a store provider includes a file of a layer above it (Docs/Layering.md).
#
#   cmake -DOFXGRIP_ROOT=<repository> [-DOFXGRIP_STAMP=<file>] -P cmake/OfxGripCheckLayers.cmake
#
# - A tool includes only tools.
# - A store provider includes only store providers and tools.
# - Neither includes an OpenFX header.
#
# Every direct include is checked, so no file reaches a higher layer through another one.
cmake_minimum_required(VERSION 3.24)

if(NOT OFXGRIP_ROOT)
  message(FATAL_ERROR "OFXGRIP_ROOT names no repository")
endif()
include("${OFXGRIP_ROOT}/cmake/OfxGripLayers.cmake")

# The layer of a file named by its path under include/ofxgrip/ or src/, without its extension.
function(_ofxgrip_layer _name _out)
  if(_name IN_LIST OFXGRIP_LAYER_STORES)
    set(_layer "stores")
  elseif(_name IN_LIST OFXGRIP_LAYER_TOOLS OR _name MATCHES "^(gpu|inference|mac|win|core/fmm)/")
    set(_layer "tools")
  else()
    set(_layer "above")
  endif()
  set(${_out} "${_layer}" PARENT_SCOPE)
endfunction()

# A file's name in the layer lists, or empty for a file outside the two source roots.
function(_ofxgrip_layer_name _path _out)
  set(_name "")
  if(_path MATCHES "^(include/ofxgrip|src)/(.+)$")
    string(REGEX REPLACE "\\.[A-Za-z]+$" "" _name "${CMAKE_MATCH_2}")
  endif()
  set(${_out} "${_name}" PARENT_SCOPE)
endfunction()

file(GLOB_RECURSE _files RELATIVE "${OFXGRIP_ROOT}"
  "${OFXGRIP_ROOT}/include/ofxgrip/*.hpp" "${OFXGRIP_ROOT}/include/ofxgrip/*.h"
  "${OFXGRIP_ROOT}/src/*.hpp" "${OFXGRIP_ROOT}/src/*.h" "${OFXGRIP_ROOT}/src/*.cpp" "${OFXGRIP_ROOT}/src/*.mm")
list(SORT _files)

set(_problems "")
set(_names "")
foreach(_file IN LISTS _files)
  _ofxgrip_layer_name("${_file}" _name)
  list(APPEND _names "${_name}")
  _ofxgrip_layer("${_name}" _layer)
  if(_layer STREQUAL "above")
    continue()
  endif()
  get_filename_component(_folder "${OFXGRIP_ROOT}/${_file}" DIRECTORY)
  file(STRINGS "${OFXGRIP_ROOT}/${_file}" _lines REGEX "^[ \t]*#[ \t]*(include|import)[ \t]*[<\"]")
  foreach(_line IN LISTS _lines)
    if(NOT _line MATCHES "^[ \t]*#[ \t]*[a-z]+[ \t]*[<\"]([^>\"]+)[>\"]")
      continue()
    endif()
    set(_include "${CMAKE_MATCH_1}")
    set(_target "")
    if(_include MATCHES "^ofxgrip/")
      _ofxgrip_layer_name("include/${_include}" _target)
    elseif(EXISTS "${_folder}/${_include}")
      get_filename_component(_absolute "${_folder}/${_include}" ABSOLUTE)
      file(RELATIVE_PATH _relative "${OFXGRIP_ROOT}" "${_absolute}")
      _ofxgrip_layer_name("${_relative}" _target)
    elseif(_include MATCHES "(^|/)ofx[^/]*\\.h$")
      list(APPEND _problems "${_file} (${_layer}) includes the OpenFX header ${_include}")
      continue()
    endif()
    if(_target STREQUAL "")
      continue()
    endif()
    _ofxgrip_layer("${_target}" _target_layer)
    if(_target_layer STREQUAL "above" OR (_layer STREQUAL "tools" AND _target_layer STREQUAL "stores"))
      list(APPEND _problems "${_file} (${_layer}) includes ${_include} (${_target_layer})")
    endif()
  endforeach()
endforeach()

foreach(_name IN LISTS OFXGRIP_LAYER_TOOLS OFXGRIP_LAYER_STORES)
  if(NOT _name IN_LIST _names)
    list(APPEND _problems "cmake/OfxGripLayers.cmake lists ${_name}, which has no file")
  endif()
endforeach()

if(_problems)
  list(JOIN _problems "\n  " _text)
  message(FATAL_ERROR "The layers of Docs/Layering.md are broken:\n  ${_text}\n")
endif()
if(OFXGRIP_STAMP)
  file(TOUCH "${OFXGRIP_STAMP}")
endif()
