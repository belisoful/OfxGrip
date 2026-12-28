# The project of KernelFilesTest.cmake: one kernel in a target that compiles nothing.
cmake_minimum_required(VERSION 3.24)
project(kernelfiles LANGUAGES NONE)
include("${OFXGRIP_KERNELS_CMAKE}")
# The kernels library itself links no other library, so its name keeps the project alone.
add_custom_target(ofxgrip_kernels ALL)
ofxgrip_add_kernels(TARGET ofxgrip_kernels KERNELS "${KERNEL_DIR}/Spot.slang")
