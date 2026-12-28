# A kernel file that appears after the configure step is embedded by the next build.
#
#   cmake -DOFXGRIP_ROOT=<repository> -DWORK_DIR=<folder> -DGENERATOR=<name> [-DMAKE_PROGRAM=<path>] -P KernelFilesTest.cmake
cmake_minimum_required(VERSION 3.24)

set(_kernel_dir "${WORK_DIR}/kernel")
set(_build_dir "${WORK_DIR}/build")
set(_adapter "${_build_dir}/ofxgrip_kernels_kernel_Spot.cpp")
set(_optional Spot.ptx Spot.spv Spot.cl)

function(run)
  execute_process(COMMAND ${ARGV} RESULT_VARIABLE _result OUTPUT_VARIABLE _output ERROR_VARIABLE _output)
  if(NOT _result EQUAL 0)
    message(FATAL_ERROR "${ARGV} failed:\n${_output}")
  endif()
endfunction()

# The adapter holds the files as byte arrays, so its size tells whether it holds one more.
function(build_and_expect relation name)
  file(SIZE "${_adapter}" _before)
  run("${CMAKE_COMMAND}" --build "${_build_dir}")
  file(SIZE "${_adapter}" _after)
  if(NOT _after ${relation} _before)
    message(SEND_ERROR "${name}: the adapter has ${_after} bytes after the build, and had ${_before}")
  endif()
endfunction()

file(MAKE_DIRECTORY "${_kernel_dir}")
foreach(_name IN ITEMS Spot.slang Spot.metal Spot.metal.json Spot.cpp Spot.cpp.json Spot.spirv.json Spot.cuda.json)
  configure_file("${OFXGRIP_ROOT}/plugins/Spot/${_name}" "${_kernel_dir}/${_name}" COPYONLY)
endforeach()
# An earlier run left them.
foreach(_name IN LISTS _optional)
  file(REMOVE "${_kernel_dir}/${_name}")
endforeach()

set(_make_program)
if(MAKE_PROGRAM AND GENERATOR MATCHES "Ninja|Makefiles")
  set(_make_program "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
endif()
run("${CMAKE_COMMAND}" -S "${OFXGRIP_ROOT}/tests/fixtures/kernelfiles" -B "${_build_dir}" -G "${GENERATOR}" ${_make_program}
    "-DOFXGRIP_KERNELS_CMAKE=${OFXGRIP_ROOT}/cmake/OfxGripKernels.cmake" "-DKERNEL_DIR=${_kernel_dir}")

build_and_expect(EQUAL "no new file")
foreach(_name IN LISTS _optional)
  file(WRITE "${_kernel_dir}/${_name}" "a build of the kernel")
  build_and_expect(GREATER "${_name} added")
endforeach()
file(REMOVE "${_kernel_dir}/Spot.ptx")
build_and_expect(LESS "Spot.ptx removed")
