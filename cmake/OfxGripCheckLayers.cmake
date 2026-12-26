# Fails when a file includes one of a layer above it (Docs/Layering.md).
#
#   cmake -DOFXGRIP_ROOT=<repository> [-DOFXGRIP_STAMP=<file>] -P cmake/OfxGripCheckLayers.cmake
#
# - A layer includes only itself and the layers below it. OfxGripLayers.cmake holds the order.
# - Above the stores, a file includes their registration unit and no store provider (D-010).
# - The tools and the stores include no OpenFX header.
# - An adapter includes no private header of the native layer and nothing of another adapter.
# - No file of the library includes a forwarding header.
#
# Every direct include is checked, so no file reaches a higher layer through another one.
cmake_minimum_required(VERSION 3.24)

if(NOT OFXGRIP_ROOT)
  message(FATAL_ERROR "OFXGRIP_ROOT names no repository")
endif()
include("${OFXGRIP_ROOT}/cmake/OfxGripLayers.cmake")

# The layer of a file named by its path under include/ofxgrip/ or src/, without its extension.
# "former" is the place a header moved away from. It is empty for a file no layer holds.
function(_ofxgrip_layer _name _out)
  set(_layer "")
  if(_name IN_LIST OFXGRIP_LAYER_STORES)
    set(_layer "stores")
  elseif(_name IN_LIST OFXGRIP_LAYER_TOOLS OR _name MATCHES "^(gpu|inference|mac|win|core/fmm)/")
    set(_layer "tools")
  elseif(_name MATCHES "^ofx/(components|interact)/")
    set(_layer "ofx/effect")
  elseif(_name MATCHES "^(ofx/[a-z]+|adapters/[a-z]+|c)/")
    set(_layer "${CMAKE_MATCH_1}")
  elseif(EXISTS "${OFXGRIP_ROOT}/include/ofxgrip/${_name}.hpp")
    file(STRINGS "${OFXGRIP_ROOT}/include/ofxgrip/${_name}.hpp" _moved REGEX "(^\t|\\. )It stays for one minor release\\.$")
    if(_moved)
      set(_layer "former")
    endif()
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

# The place of a layer in the order, or -1.
function(_ofxgrip_rank _layer _out)
  string(REGEX REPLACE "^adapters/.*$" "adapters" _group "${_layer}")
  list(FIND OFXGRIP_LAYER_ORDER "${_group}" _rank)
  set(${_out} "${_rank}" PARENT_SCOPE)
endfunction()

# What is wrong with a file of one layer that includes a file of another, or empty.
function(_ofxgrip_include_problem _layer _target_layer _target_path _out)
  set(_problem "")
  _ofxgrip_rank("${_layer}" _rank)
  _ofxgrip_rank("${_target_layer}" _target_rank)
  if(_target_layer STREQUAL "former")
    set(_problem "a forwarding header")
  elseif(_target_rank GREATER _rank)
    set(_problem "${_target_layer}, a layer above")
  elseif(_target_layer STREQUAL "stores" AND NOT _layer STREQUAL "stores" AND NOT _target_path MATCHES "/StoreProviders\\.hpp$")
    set(_problem "a store provider")
  elseif(_layer MATCHES "^adapters/" AND _target_layer MATCHES "^adapters/" AND NOT _layer STREQUAL _target_layer)
    set(_problem "another adapter")
  elseif(_layer MATCHES "^adapters/" AND _target_path MATCHES "^src/ofx/")
    set(_problem "a private header of the native layer")
  endif()
  set(${_out} "${_problem}" PARENT_SCOPE)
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
  _ofxgrip_rank("${_layer}" _rank)
  if(_layer STREQUAL "former" AND _file MATCHES "^include/")
    continue()
  endif()
  if(_rank EQUAL -1)
    list(APPEND _problems "${_file} belongs to no layer")
    continue()
  endif()
  get_filename_component(_folder "${OFXGRIP_ROOT}/${_file}" DIRECTORY)
  file(STRINGS "${OFXGRIP_ROOT}/${_file}" _lines REGEX "^[ \t]*#[ \t]*(include|import)[ \t]*[<\"]")
  foreach(_line IN LISTS _lines)
    if(NOT _line MATCHES "^[ \t]*#[ \t]*[a-z]+[ \t]*[<\"]([^>\"]+)[>\"]")
      continue()
    endif()
    set(_include "${CMAKE_MATCH_1}")
    set(_path "")
    if(_include MATCHES "^ofxgrip/")
      set(_path "include/${_include}")
    elseif(EXISTS "${_folder}/${_include}")
      get_filename_component(_absolute "${_folder}/${_include}" ABSOLUTE)
      file(RELATIVE_PATH _path "${OFXGRIP_ROOT}" "${_absolute}")
    elseif(_include MATCHES "(^|/)ofx[^/]*\\.h$" AND _layer MATCHES "^(tools|stores)$")
      list(APPEND _problems "${_file} (${_layer}) includes the OpenFX header ${_include}")
    endif()
    _ofxgrip_layer_name("${_path}" _target)
    if(_target STREQUAL "")
      continue()
    endif()
    _ofxgrip_layer("${_target}" _target_layer)
    _ofxgrip_include_problem("${_layer}" "${_target_layer}" "${_path}" _problem)
    if(NOT _problem STREQUAL "")
      list(APPEND _problems "${_file} (${_layer}) includes ${_include} (${_problem})")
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
