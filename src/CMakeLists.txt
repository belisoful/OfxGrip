include(FetchContent)

FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# ---- ofxgrip_core: host-neutral, no OpenFX include --------------------------------------------

add_library(ofxgrip_core STATIC
  core/Types.cpp
  core/Error.cpp
  core/Value.cpp
  core/Codec.cpp
  core/Flags.cpp
  core/Manifest.cpp
  core/ManifestJson.cpp
  core/Events.cpp
  core/Extension.cpp
  core/HostServices.cpp
  core/Quirks.cpp
  core/HostProfile.cpp
  core/RenderSnapshot.cpp
  core/SharedFile.cpp
  core/Image.cpp
  core/ImageCompression.cpp
  core/CompressedImage.cpp
  core/Plist.cpp
  core/Preset.cpp
  core/Presets.cpp
  core/InstanceChannel.cpp
  core/ChannelRelay.cpp
  core/ChannelNudge.cpp
  core/About.cpp
  core/Debug.cpp
  core/FrameData.cpp
  core/FolderWatcher.cpp
  core/ImageIOCodecs.cpp
  core/WicCodecs.cpp
  core/LinuxCompression.cpp
  core/TextImage.cpp
  core/ObjectTracker.cpp
  core/ObjectTrackerData.cpp
  core/ObjectTrackerAnalysis.cpp
  core/SpaceMath.cpp
  core/ParticleInteraction.cpp
  core/SimulationStore.cpp
  core/SpaceMotion.cpp
  core/Scene.cpp
  core/SceneExtension.cpp
  core/ParticleSystem.cpp
  core/InteractionField.cpp
  core/ParticleEmitter.cpp
  core/SceneEngine.cpp
  core/Fmm.cpp
  core/fmm/FmmTree.cpp
  core/fmm/FmmExpansion.cpp
  core/fmm/FmmKernels.cpp
  core/FontCatalog.cpp
  core/AnalysisExtension.cpp
  core/PhysicsBakeExtension.cpp
  core/I18n.cpp
  core/InstanceTracker.cpp
  core/Regression.cpp
  core/MetaManager.cpp
  core/Rules.cpp
  core/Parameters.cpp
  core/MetaExtension.cpp
  core/VisibilityExtension.cpp
  core/VersioningExtension.cpp
  core/KernelLayout.cpp
  core/KernelMetadata.cpp
  core/KernelTile.cpp
  core/KernelValues.cpp
  core/KernelCatalog.cpp
  core/Overlay.cpp
  core/OverlayPath.cpp
  core/OverlayPoint.cpp
  core/ColorGamut.cpp
  core/Curve.cpp
  core/CustomInterpolation.cpp
  core/ParameterExtension.cpp
  core/Gradient.cpp
  core/Histogram.cpp
  core/Divider.cpp
  core/Telemetry.cpp
  core/MacClassNames.cpp
  core/Path.cpp
  core/Timecode.cpp
  core/UrlWhitelist.cpp
  core/ValueDictionary.cpp
  core/Digest.cpp
  core/Watermark.cpp
  core/Licensing.cpp
  core/LicensingProviders.cpp
  core/FxFactoryLicensing.cpp
  core/StoreKitLicensing.cpp
  core/StoreKitTransaction.cpp
  core/Inference.cpp
  core/InferenceDiskCache.cpp)
add_library(OfxGrip::core ALIAS ofxgrip_core)
target_include_directories(ofxgrip_core PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(ofxgrip_core PUBLIC OfxGrip::options PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(ofxgrip_core PUBLIC cxx_std_20)
# The physics core's output is bit-identical across platforms only without floating-point
# contraction (fused multiply-add), which clang and GCC otherwise apply.
set_source_files_properties(core/SpaceMotion.cpp core/ParticleSystem.cpp core/InteractionField.cpp core/Fmm.cpp core/fmm/FmmTree.cpp core/fmm/FmmExpansion.cpp core/fmm/FmmKernels.cpp
  PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-contract=off>")
find_package(Threads REQUIRED)
target_link_libraries(ofxgrip_core PUBLIC Threads::Threads)
if(APPLE)
  target_link_libraries(ofxgrip_core PUBLIC "-framework CoreText" "-framework CoreServices" "-framework CoreFoundation" "-framework CoreGraphics" "-framework ImageIO" compression)
  # ---- ofxgrip_mac: the Mac platform module (Objective-C++, ARC, no class definitions) ---------
  # A framework Objective-C class compiles into each bundle under the bundle's prefix: add its
  # source (absolute path) to OFXGRIP_MAC_CLASS_SOURCES and its name to OFXGRIP_MAC_CLASSES.
  set_property(GLOBAL PROPERTY OFXGRIP_MAC_CLASS_SOURCES)
  set_property(GLOBAL PROPERTY OFXGRIP_MAC_CLASSES)
  # Core's Mac seams call into it. It reads core headers and needs no core symbol.
  add_library(ofxgrip_mac STATIC mac/VisionTracker.mm mac/SceneKitEngine.mm mac/SceneKitInteraction.mm mac/FxFactoryRuntime.mm mac/StoreKitLauncher.mm
    mac/StoreKitSignature.mm)
  add_library(OfxGrip::mac ALIAS ofxgrip_mac)
  target_include_directories(ofxgrip_mac PRIVATE "${PROJECT_SOURCE_DIR}/include")
  target_link_libraries(ofxgrip_mac PRIVATE OfxGrip::options)
  target_compile_features(ofxgrip_mac PRIVATE cxx_std_20)
  target_compile_options(ofxgrip_mac PRIVATE -fobjc-arc)
  target_link_libraries(ofxgrip_mac PUBLIC "-framework Vision" "-framework Foundation" "-framework CoreGraphics" "-framework SceneKit" "-framework Metal" "-framework AppKit" "-framework Security")
  target_link_libraries(ofxgrip_core PUBLIC ofxgrip_mac)
elseif(WIN32)
  target_link_libraries(ofxgrip_core PUBLIC gdi32 user32 ole32 oleaut32 windowscodecs)
else()
  # fontconfig is opened at run time (FontCatalog), never linked.
  target_link_libraries(ofxgrip_core PRIVATE ${CMAKE_DL_LIBS})
endif()

# ---- metal-cpp: Apple's C++ Metal interface, vendored ---------------------------------------------

if(APPLE)
  add_library(ofxgrip_metal_cpp INTERFACE)
  add_library(OfxGrip::metal_cpp ALIAS ofxgrip_metal_cpp)
  target_include_directories(ofxgrip_metal_cpp SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/external/metal-cpp")
  target_link_libraries(ofxgrip_metal_cpp INTERFACE "-framework Metal" "-framework Foundation")
endif()

# ---- ofxgrip_gpu_metal: the Metal backend over metal-cpp -----------------------------------------
# One static library holds metal-cpp's private implementation, so a binary links it once however
# many of its parts (adapter, mini host, plug-in) use Metal.

if(APPLE)
  add_library(ofxgrip_gpu_metal STATIC
    gpu/MetalBackend.cpp
    gpu/MetalWatermark.cpp
    gpu/MetalCppImpl.cpp)
  add_library(OfxGrip::gpu_metal ALIAS ofxgrip_gpu_metal)
  target_link_libraries(ofxgrip_gpu_metal PUBLIC OfxGrip::core PRIVATE OfxGrip::metal_cpp)
  target_compile_definitions(ofxgrip_gpu_metal PUBLIC OFXGRIP_HAS_METAL=1)
endif()

# ---- ofxgrip_kernels: the kernel engine and the CPU backend over the Slang C++ prelude -------------

add_library(ofxgrip_kernels STATIC
  gpu/KernelEngine.cpp
  gpu/CpuKernelBackend.cpp
  gpu/KernelCpu.cpp
  gpu/KernelColor.cpp
  gpu/KernelScene.cpp)
add_library(OfxGrip::kernels ALIAS ofxgrip_kernels)
target_link_libraries(ofxgrip_kernels PUBLIC OfxGrip::core)
target_include_directories(ofxgrip_kernels SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/slang-prelude")
# The colourspace conversion the engine runs around a kernel (gpu/KernelColor.cpp).
ofxgrip_add_kernels(TARGET ofxgrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripColorConvert.slang" ENTRY gripColorConvert)
# The Space scene renderer (gpu/KernelScene.cpp).
ofxgrip_add_kernels(TARGET ofxgrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripScene.slang" ENTRY gripSceneKernel)

if(APPLE)
  target_sources(ofxgrip_gpu_metal PRIVATE gpu/MetalKernelBackend.cpp)
  target_link_libraries(ofxgrip_gpu_metal PUBLIC OfxGrip::kernels)
endif()

# ---- ofxgrip_gpu_opencl: the OpenCL backend for native kernels ---------------------------------------
# Only the OpenCL headers are needed to build: the library is opened at run time, so a plug-in
# that carries the backend still loads on a machine without OpenCL. macOS ships the headers in
# the OpenCL framework.

if(APPLE)
  set(OFXGRIP_OPENCL_FOUND ON)
  set(OFXGRIP_OPENCL_INCLUDE_DIR "")
else()
  find_path(OFXGRIP_OPENCL_INCLUDE_DIR CL/cl.h
    HINTS ENV OPENCL_ROOT ENV OCL_ROOT
    PATH_SUFFIXES include
    DOC "The folder that holds CL/cl.h")
  if(OFXGRIP_OPENCL_INCLUDE_DIR)
    set(OFXGRIP_OPENCL_FOUND ON)
  else()
    set(OFXGRIP_OPENCL_FOUND OFF)
  endif()
endif()
if(OFXGRIP_OPENCL_FOUND)
  add_library(ofxgrip_gpu_opencl STATIC gpu/OpenCLBackend.cpp gpu/OpenCLWatermark.cpp)
  add_library(OfxGrip::gpu_opencl ALIAS ofxgrip_gpu_opencl)
  target_link_libraries(ofxgrip_gpu_opencl PUBLIC OfxGrip::core PRIVATE ${CMAKE_DL_LIBS})
  if(OFXGRIP_OPENCL_INCLUDE_DIR)
    target_include_directories(ofxgrip_gpu_opencl SYSTEM PRIVATE ${OFXGRIP_OPENCL_INCLUDE_DIR})
  endif()
  target_compile_definitions(ofxgrip_gpu_opencl PUBLIC OFXGRIP_HAS_OPENCL=1)
endif()
set(OFXGRIP_OPENCL_FOUND ${OFXGRIP_OPENCL_FOUND} PARENT_SCOPE)

# ---- ofxgrip_gpu_vulkan: the Vulkan kernel backend over OfxGrip's own device --------------------------
# Only the Vulkan headers are needed to build: the loader is opened at run time, so a plug-in that
# carries the backend still loads on a machine without Vulkan.

option(OFXGRIP_VULKAN "Build the Vulkan kernel backend when the Vulkan headers are found" ON)
if(OFXGRIP_VULKAN)
  find_path(OFXGRIP_VULKAN_INCLUDE_DIR vulkan/vulkan_core.h
    HINTS ENV VULKAN_SDK
    PATH_SUFFIXES include Include)
endif()
if(OFXGRIP_VULKAN AND OFXGRIP_VULKAN_INCLUDE_DIR)
  add_library(ofxgrip_gpu_vulkan STATIC gpu/VulkanBackend.cpp gpu/VulkanKernelBackend.cpp)
  add_library(OfxGrip::gpu_vulkan ALIAS ofxgrip_gpu_vulkan)
  target_link_libraries(ofxgrip_gpu_vulkan PUBLIC OfxGrip::core OfxGrip::kernels PRIVATE ${CMAKE_DL_LIBS})
  target_include_directories(ofxgrip_gpu_vulkan SYSTEM PRIVATE "${OFXGRIP_VULKAN_INCLUDE_DIR}")
  target_compile_definitions(ofxgrip_gpu_vulkan PUBLIC OFXGRIP_HAS_VULKAN=1)
  message(STATUS "OfxGrip: Vulkan kernel backend (headers in ${OFXGRIP_VULKAN_INCLUDE_DIR})")
else()
  message(STATUS "OfxGrip: no Vulkan kernel backend (set OFXGRIP_VULKAN_INCLUDE_DIR or VULKAN_SDK to build it)")
endif()

# ---- ofxgrip_gpu_cuda: the CUDA kernel backend over the driver API ------------------------------------
# No CUDA toolkit is needed to build: CudaDriver declares the driver's interface and opens the
# driver library at run time. The library builds on every platform so the backend's tests run
# against a fake driver; a plug-in links it only where a CUDA host exists.

add_library(ofxgrip_gpu_cuda STATIC gpu/CudaDriver.cpp gpu/CudaKernelBackend.cpp gpu/CudaWatermark.cpp)
add_library(OfxGrip::gpu_cuda ALIAS ofxgrip_gpu_cuda)
target_link_libraries(ofxgrip_gpu_cuda PUBLIC OfxGrip::core OfxGrip::kernels PRIVATE ${CMAKE_DL_LIBS})
target_compile_definitions(ofxgrip_gpu_cuda PUBLIC OFXGRIP_HAS_CUDA=1)

# ---- ofxgrip: the OpenFX adapter ---------------------------------------------------------------

add_library(ofxgrip_openfx_headers INTERFACE)
add_library(OfxGrip::openfx_headers ALIAS ofxgrip_openfx_headers)
target_include_directories(ofxgrip_openfx_headers INTERFACE "${PROJECT_SOURCE_DIR}/external/openfx/include")

add_library(ofxgrip STATIC
  ofx/Suites.cpp
  ofx/PropertySet.cpp
  ofx/Actions.cpp
  ofx/Descriptor.cpp
  ofx/OfxHostServices.cpp
  ofx/Effect.cpp
  ofx/Analysis.cpp
  ofx/KernelEffect.cpp
  ofx/SpaceEffect.cpp
  ofx/GlFunctions.cpp
  ofx/Interact.cpp
  ofx/PointerButtons.cpp
  ofx/RenderWatermark.cpp
  ofx/InferenceEffect.cpp
  ofx/InferenceGenerator.cpp
  ofx/InferenceVideoEffect.cpp
  ofx/Plugin.cpp)
add_library(OfxGrip::ofxgrip ALIAS ofxgrip)
target_link_libraries(ofxgrip PUBLIC OfxGrip::core OfxGrip::openfx_headers OfxGrip::kernels)
if(APPLE)
  target_link_libraries(ofxgrip PUBLIC "-framework CoreFoundation" OfxGrip::gpu_metal)
endif()
if(TARGET ofxgrip_gpu_opencl)
  # The watermark reaches OpenCL frames through the backend; a plug-in without OpenCL frames pays
  # nothing beyond the link.
  target_link_libraries(ofxgrip PUBLIC OfxGrip::gpu_opencl)
endif()
if(TARGET ofxgrip_gpu_vulkan)
  target_link_libraries(ofxgrip PUBLIC OfxGrip::gpu_vulkan)
endif()
if(NOT APPLE)
  target_link_libraries(ofxgrip PUBLIC OfxGrip::gpu_cuda)
endif()
# The OpenGL overlay fallback. macOS and Windows ship OpenGL with the system. Elsewhere the
# library is opened at run time, so a plug-in loads on a machine without it.
if(APPLE)
  target_link_libraries(ofxgrip PRIVATE "-framework OpenGL" "-framework CoreGraphics")
elseif(WIN32)
  target_link_libraries(ofxgrip PRIVATE opengl32 user32)
else()
  target_link_libraries(ofxgrip PRIVATE ${CMAKE_DL_LIBS})
endif()

# ---- ofxgrip_inference: inference backends over engines opened at run time ---------------------------
# The seam itself (Inference.hpp) is in core. A plug-in links this library when it runs models
# through InferKit.

add_library(ofxgrip_inference STATIC inference/InferKitBackend.cpp)
add_library(OfxGrip::inference ALIAS ofxgrip_inference)
target_link_libraries(ofxgrip_inference PUBLIC OfxGrip::core PRIVATE nlohmann_json::nlohmann_json ${CMAKE_DL_LIBS})

# ---- ofxgrip_c: the C contract over the adapter ---------------------------------------------------

add_library(ofxgrip_c STATIC c/ofxgrip_c.cpp)
add_library(OfxGrip::c ALIAS ofxgrip_c)
target_link_libraries(ofxgrip_c PUBLIC OfxGrip::ofxgrip)
target_compile_definitions(ofxgrip_c PRIVATE OFXGRIP_VERSION_STRING="${PROJECT_VERSION}")
