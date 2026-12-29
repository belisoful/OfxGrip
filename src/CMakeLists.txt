include(FetchContent)

FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# The three libraries below are the layers of Docs/Layering.md. Each links only the ones under it,
# and OfxGripCheckLayers.cmake fails the build on an include that points up.

# ---- ofxgrip_tools: no host model, no effect model, no OpenFX include --------------------------------

add_library(ofxgrip_tools STATIC
  core/Types.cpp
  core/Services.cpp
  core/Error.cpp
  core/Value.cpp
  core/Codec.cpp
  core/ParameterType.cpp
  core/JsonValue.cpp
  core/Rules.cpp
  core/PathText.cpp
  core/SharedFile.cpp
  core/StringTable.cpp
  core/Image.cpp
  core/ImageCompression.cpp
  core/CompressedImage.cpp
  core/Plist.cpp
  core/Number.cpp
  core/Uuid.cpp
  core/InstanceChannel.cpp
  core/FlatType.cpp
  core/FrameData.cpp
  core/FolderWatcher.cpp
  core/ImageIOCodecs.cpp
  core/WicCodecs.cpp
  core/LinuxCompression.cpp
  core/TextImage.cpp
  core/TextSearch.cpp
  core/TileBrowser.cpp
  core/ObjectTracker.cpp
  core/ObjectTrackerData.cpp
  core/SpaceMath.cpp
  core/ParticleInteraction.cpp
  core/SimulationStore.cpp
  core/SpaceMotion.cpp
  core/Scene.cpp
  core/ParticleSystem.cpp
  core/InteractionField.cpp
  core/ParticleEmitter.cpp
  core/SceneEngine.cpp
  core/Fmm.cpp
  core/fmm/FmmTree.cpp
  core/fmm/FmmExpansion.cpp
  core/fmm/FmmKernels.cpp
  core/FontCatalog.cpp
  core/KernelLayout.cpp
  core/KernelMetadata.cpp
  core/KernelGeometry.cpp
  core/KernelTile.cpp
  core/KernelValues.cpp
  core/KernelCatalog.cpp
  core/Overlay.cpp
  core/OverlayPath.cpp
  core/OverlayPoint.cpp
  core/ColorGamut.cpp
  core/ColorPicker.cpp
  core/Curve.cpp
  core/CurveEditor.cpp
  core/CurveSetEditor.cpp
  core/CustomInterpolation.cpp
  core/Gradient.cpp
  core/GradientEditor.cpp
  core/Histogram.cpp
  core/HistogramEditor.cpp
  core/LiveImage.cpp
  core/TrackerOptionsEditor.cpp
  core/MediaFile.cpp
  core/MediaView.cpp
  core/Divider.cpp
  core/MacClassNames.cpp
  core/InstanceWindow.cpp
  core/NativeWindow.cpp
  core/Path.cpp
  core/PixelF.cpp
  core/Timecode.cpp
  core/Transform2D.cpp
  core/UrlWhitelist.cpp
  core/ValueDictionary.cpp
  core/ViewContent.cpp
  core/Digest.cpp
  core/Watermark.cpp
  core/LicensingSeam.cpp
  core/LicensingProviders.cpp
  core/Inference.cpp
  core/InferenceDiskCache.cpp)
add_library(OfxGrip::tools ALIAS ofxgrip_tools)
target_include_directories(ofxgrip_tools PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(ofxgrip_tools PUBLIC OfxGrip::options PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(ofxgrip_tools PUBLIC cxx_std_20)
# The physics core's output is bit-identical across platforms only without floating-point
# contraction (fused multiply-add), which clang and GCC otherwise apply.
set_source_files_properties(core/SpaceMotion.cpp core/ParticleSystem.cpp core/InteractionField.cpp core/Fmm.cpp core/fmm/FmmTree.cpp core/fmm/FmmExpansion.cpp core/fmm/FmmKernels.cpp
  PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-contract=off>")
find_package(Threads REQUIRED)
target_link_libraries(ofxgrip_tools PUBLIC Threads::Threads)
if(APPLE)
  target_link_libraries(ofxgrip_tools PUBLIC "-framework CoreText" "-framework CoreServices" "-framework CoreFoundation" "-framework CoreGraphics" "-framework ImageIO" compression)
  # ---- ofxgrip_mac: the Mac platform module (Objective-C++, ARC, no class definitions) ---------
  # A framework Objective-C class compiles into each bundle under the bundle's prefix: add its
  # source (absolute path) to OFXGRIP_MAC_CLASS_SOURCES and its name to OFXGRIP_MAC_CLASSES.
  set_property(GLOBAL PROPERTY OFXGRIP_MAC_CLASS_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mac/ContentView.mm" "${CMAKE_CURRENT_SOURCE_DIR}/mac/MediaView.mm")
  set_property(GLOBAL PROPERTY OFXGRIP_MAC_CLASSES OGContentView OGMediaView)
  # The Mac seams of the tools call into it. It reads the tools' headers and needs none of their
  # symbols.
  add_library(ofxgrip_mac STATIC mac/VisionTracker.mm mac/SceneKitEngine.mm mac/SceneKitInteraction.mm mac/PanelWindow.mm mac/ColorPanel.mm mac/MovieFile.mm)
  add_library(OfxGrip::mac ALIAS ofxgrip_mac)
  target_include_directories(ofxgrip_mac PRIVATE "${PROJECT_SOURCE_DIR}/include")
  target_link_libraries(ofxgrip_mac PRIVATE OfxGrip::options)
  target_compile_features(ofxgrip_mac PRIVATE cxx_std_20)
  target_compile_options(ofxgrip_mac PRIVATE -fobjc-arc)
  target_link_libraries(ofxgrip_mac PUBLIC "-framework Vision" "-framework Foundation" "-framework CoreGraphics" "-framework SceneKit" "-framework Metal" "-framework AppKit")
  target_link_libraries(ofxgrip_tools PUBLIC ofxgrip_mac)
elseif(WIN32)
  target_sources(ofxgrip_tools PRIVATE win/WindowThread.cpp win/ToolWindow.cpp win/ViewDrawKit.cpp win/ContentView.cpp win/ColorDialog.cpp win/MediaFile.cpp)
  target_link_libraries(ofxgrip_tools PUBLIC gdi32 user32 comdlg32 ole32 oleaut32 windowscodecs d2d1 dwrite dwmapi comctl32 mfuuid)
else()
  # fontconfig is opened at run time (FontCatalog), never linked.
  target_link_libraries(ofxgrip_tools PRIVATE ${CMAKE_DL_LIBS})
endif()

# ---- ofxgrip_stores: the store providers and their registration (D-010) ------------------------------

add_library(ofxgrip_stores STATIC
  core/FxFactoryLicensing.cpp
  core/StoreKitLicensing.cpp
  core/StoreKitTransaction.cpp
  core/StoreProviders.cpp)
add_library(OfxGrip::stores ALIAS ofxgrip_stores)
target_link_libraries(ofxgrip_stores PUBLIC OfxGrip::tools PRIVATE nlohmann_json::nlohmann_json)
if(APPLE)
  # Each store carries its own Mac source.
  set(_store_mac_sources mac/FxFactoryRuntime.mm mac/StoreKitLauncher.mm mac/StoreKitSignature.mm)
  target_sources(ofxgrip_stores PRIVATE ${_store_mac_sources})
  set_source_files_properties(${_store_mac_sources} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(ofxgrip_stores PUBLIC "-framework Foundation" "-framework AppKit" "-framework Security")
endif()

# ---- ofxgrip_core: the effect model over the tools, no OpenFX include --------------------------------

add_library(ofxgrip_core STATIC
  adapters/fxgrip/Flags.cpp
  adapters/fxgrip/Manifest.cpp
  adapters/fxgrip/ManifestJson.cpp
  adapters/fxgrip/Events.cpp
  adapters/fxgrip/Extension.cpp
  adapters/fxgrip/HostServices.cpp
  ofx/host/Quirks.cpp
  ofx/host/HostProfile.cpp
  ofx/effect/RenderSnapshot.cpp
  adapters/fxgrip/Preset.cpp
  adapters/fxgrip/Presets.cpp
  adapters/fxgrip/ChannelRelay.cpp
  ofx/ext/ChannelNudge.cpp
  adapters/fxgrip/ObjectTrackerAnalysis.cpp
  adapters/fxgrip/Regression.cpp
  adapters/fxgrip/MetaManager.cpp
  adapters/fxgrip/Parameters.cpp
  adapters/fxgrip/MetaExtension.cpp
  adapters/fxgrip/WindowExtension.cpp
  adapters/fxgrip/KernelManifest.cpp
  adapters/fxgrip/ParameterExtension.cpp
  adapters/fxgrip/Telemetry.cpp)
add_library(OfxGrip::core ALIAS ofxgrip_core)
target_link_libraries(ofxgrip_core PUBLIC OfxGrip::tools OfxGrip::stores PRIVATE nlohmann_json::nlohmann_json)

# ---- the include check ---------------------------------------------------------------------------------

file(GLOB_RECURSE _layer_files CONFIGURE_DEPENDS
  "${PROJECT_SOURCE_DIR}/include/ofxgrip/*.hpp" "${PROJECT_SOURCE_DIR}/include/ofxgrip/*.h"
  "${PROJECT_SOURCE_DIR}/src/*.hpp" "${PROJECT_SOURCE_DIR}/src/*.h" "${PROJECT_SOURCE_DIR}/src/*.cpp" "${PROJECT_SOURCE_DIR}/src/*.mm")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/layers.stamp"
  COMMAND ${CMAKE_COMMAND} "-DOFXGRIP_ROOT=${PROJECT_SOURCE_DIR}" "-DOFXGRIP_STAMP=${CMAKE_CURRENT_BINARY_DIR}/layers.stamp" -P "${PROJECT_SOURCE_DIR}/cmake/OfxGripCheckLayers.cmake"
  DEPENDS ${_layer_files} "${PROJECT_SOURCE_DIR}/cmake/OfxGripCheckLayers.cmake" "${PROJECT_SOURCE_DIR}/cmake/OfxGripLayers.cmake"
  COMMENT "Checking the includes of every layer"
  VERBATIM)
add_custom_target(ofxgrip_layers ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/layers.stamp")
# Building any part of the framework runs the check.
add_dependencies(ofxgrip_tools ofxgrip_layers)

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
    gpu/MetalLiveImage.cpp
    gpu/MetalCppImpl.cpp)
  add_library(OfxGrip::gpu_metal ALIAS ofxgrip_gpu_metal)
  target_link_libraries(ofxgrip_gpu_metal PUBLIC OfxGrip::tools PRIVATE OfxGrip::metal_cpp)
  target_compile_definitions(ofxgrip_gpu_metal PUBLIC OFXGRIP_HAS_METAL=1)
endif()

# ---- ofxgrip_kernels: the kernel engine and the CPU backend over the Slang C++ prelude -------------

add_library(ofxgrip_kernels STATIC
  gpu/KernelEngine.cpp
  gpu/CpuKernelBackend.cpp
  gpu/KernelBuilds.cpp
  gpu/KernelCpu.cpp
  gpu/KernelColor.cpp
  gpu/KernelScene.cpp
  gpu/PixelStage.cpp
  gpu/ResampleStage.cpp)
add_library(OfxGrip::kernels ALIAS ofxgrip_kernels)
target_link_libraries(ofxgrip_kernels PUBLIC OfxGrip::tools)
target_include_directories(ofxgrip_kernels SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/slang-prelude")
# The colourspace conversion the engine runs around a kernel (gpu/KernelColor.cpp).
ofxgrip_add_kernels(TARGET ofxgrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripColorConvert.slang" ENTRY gripColorConvert)
# The Space scene renderer (gpu/KernelScene.cpp).
ofxgrip_add_kernels(TARGET ofxgrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripScene.slang" ENTRY gripSceneKernel)
# The stage of the native blocks (gpu/PixelStage.cpp).
ofxgrip_add_kernels(TARGET ofxgrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripPixelStage.slang" ENTRY gripPixelStage)
# The stage of the native transform effect (gpu/ResampleStage.cpp).
ofxgrip_add_kernels(TARGET ofxgrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripResample.slang" ENTRY gripResample)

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
  add_library(ofxgrip_gpu_opencl STATIC gpu/OpenCLBackend.cpp gpu/OpenCLWatermark.cpp gpu/OpenCLKernelBackend.cpp gpu/OpenCLLiveImage.cpp gpu/OpenCLPixelStage.cpp gpu/OpenCLResampleStage.cpp)
  add_library(OfxGrip::gpu_opencl ALIAS ofxgrip_gpu_opencl)
  target_link_libraries(ofxgrip_gpu_opencl PUBLIC OfxGrip::tools OfxGrip::kernels PRIVATE ${CMAKE_DL_LIBS})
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
  target_link_libraries(ofxgrip_gpu_vulkan PUBLIC OfxGrip::tools OfxGrip::kernels PRIVATE ${CMAKE_DL_LIBS})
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

add_library(ofxgrip_gpu_cuda STATIC gpu/CudaDriver.cpp gpu/CudaKernelBackend.cpp gpu/CudaWatermark.cpp gpu/CudaLiveImage.cpp gpu/CudaHostWork.cpp)
add_library(OfxGrip::gpu_cuda ALIAS ofxgrip_gpu_cuda)
target_link_libraries(ofxgrip_gpu_cuda PUBLIC OfxGrip::tools OfxGrip::kernels PRIVATE ${CMAKE_DL_LIBS})
target_compile_definitions(ofxgrip_gpu_cuda PUBLIC OFXGRIP_HAS_CUDA=1)

# ---- ofxgrip: the OpenFX adapter ---------------------------------------------------------------

add_library(ofxgrip_openfx_headers INTERFACE)
add_library(OfxGrip::openfx_headers ALIAS ofxgrip_openfx_headers)
target_include_directories(ofxgrip_openfx_headers INTERFACE "${PROJECT_SOURCE_DIR}/external/openfx/include")

add_library(ofxgrip STATIC
  ofx/host/HostProbe.cpp
  adapters/aegrip/Command.cpp
  adapters/aegrip/ContentControl.cpp
  adapters/aegrip/Effect.cpp
  adapters/aegrip/EffectAdapter.cpp
  adapters/aegrip/EffectControl.cpp
  adapters/aegrip/EffectDescriptor.cpp
  adapters/aegrip/EntryPoint.cpp
  adapters/aegrip/FrameKernel.cpp
  adapters/aegrip/FrameStage.cpp
  adapters/aegrip/HostProfile.cpp
  adapters/aegrip/HostTime.cpp
  adapters/aegrip/InputFrames.cpp
  adapters/aegrip/Instance.cpp
  adapters/aegrip/InstanceState.cpp
  adapters/aegrip/LayerGrid.cpp
  adapters/aegrip/Overlays.cpp
  adapters/aegrip/ParamEdit.cpp
  adapters/aegrip/ParameterMap.cpp
  adapters/aegrip/Parameters.cpp
  adapters/aegrip/PreRender.cpp
  adapters/aegrip/RenderFrame.cpp
  adapters/aegrip/RenderSnapshot.cpp
  adapters/aegrip/RowContent.cpp
  adapters/aegrip/SystemServices.cpp
  adapters/aegrip/ValueControls.cpp
  adapters/aegrip/features/About.cpp
  adapters/aegrip/features/Analysis.cpp
  adapters/aegrip/features/Channel.cpp
  adapters/aegrip/features/Debug.cpp
  adapters/aegrip/features/EffectWindow.cpp
  adapters/aegrip/features/FontMenu.cpp
  adapters/aegrip/features/Inference.cpp
  adapters/aegrip/features/InstanceTracker.cpp
  adapters/aegrip/features/Licensing.cpp
  adapters/aegrip/features/Localization.cpp
  adapters/aegrip/features/MenuFeature.cpp
  adapters/aegrip/features/PremultipliedFrame.cpp
  adapters/aegrip/features/SceneReading.cpp
  adapters/aegrip/features/SimulationBake.cpp
  adapters/aegrip/features/Space.cpp
  adapters/aegrip/features/StoredFrames.cpp
  adapters/aegrip/features/Versioning.cpp
  adapters/aegrip/features/Visibility.cpp
  ofx/archetypes/FilterEffect.cpp
  ofx/archetypes/GeneratorEffect.cpp
  ofx/archetypes/InferenceClip.cpp
  ofx/archetypes/InferenceImageEffect.cpp
  ofx/archetypes/InferencePass.cpp
  ofx/archetypes/KernelImageEffect.cpp
  ofx/archetypes/KernelProgram.cpp
  ofx/archetypes/MultiPlaneEffect.cpp
  ofx/archetypes/RetimerEffect.cpp
  ofx/archetypes/SpaceImageEffect.cpp
  ofx/archetypes/SpaceStage.cpp
  ofx/archetypes/TransformEffect.cpp
  ofx/archetypes/TransitionEffect.cpp
  ofx/components/ChannelSelect.cpp
  ofx/components/ColorSpaceMenu.cpp
  ofx/components/FontMenu.cpp
  ofx/components/GeneratorExtent.cpp
  ofx/components/MaskMix.cpp
  ofx/components/Shutter.cpp
  ofx/components/TransformParameters.cpp
  ofx/components/Unpremultiply.cpp
  ofx/api/Names.cpp
  ofx/api/SuiteApi.cpp
  ofx/effect/BinaryState.cpp
  ofx/effect/ClipInstance.cpp
  ofx/effect/ClipPreferences.cpp
  ofx/effect/DialogRequest.cpp
  ofx/effect/EffectDescriptor.cpp
  ofx/effect/FileLogger.cpp
  ofx/effect/FrameImages.cpp
  ofx/effect/EffectLock.cpp
  ofx/effect/HostInstance.cpp
  ofx/effect/HostThreading.cpp
  ofx/effect/ImageEffect.cpp
  ofx/effect/InputImage.cpp
  ofx/effect/InstanceActions.cpp
  ofx/effect/InstanceStateCodec.cpp
  ofx/effect/KernelBackends.cpp
  ofx/effect/Lowering.cpp
  ofx/effect/NativeSlot.cpp
  ofx/interact/OverlayInteract.cpp
  ofx/effect/ParamAccess.cpp
  ofx/effect/ParamDeclaration.cpp
  ofx/effect/ParamSet.cpp
  ofx/effect/ParamSetDescriptor.cpp
  ofx/effect/PluginRegistry.cpp
  ofx/effect/ProjectScale.cpp
  ofx/effect/RenderFrame.cpp
  ofx/effect/RenderStage.cpp
  ofx/effect/Replies.cpp
  ofx/ext/Natron.cpp
  ofx/ext/Nuke.cpp
  ofx/ext/Resolve.cpp
  ofx/features/About.cpp
  ofx/features/ActionMenu.cpp
  ofx/features/Analysis.cpp
  ofx/features/Channel.cpp
  ofx/features/Debug.cpp
  ofx/features/EffectWindow.cpp
  ofx/features/InstanceTracker.cpp
  ofx/features/Localization.cpp
  ofx/features/Menu.cpp
  ofx/features/Licensing.cpp
  ofx/features/PhysicsBake.cpp
  ofx/features/SceneCapture.cpp
  ofx/features/StoredFrames.cpp
  ofx/features/TrackerPass.cpp
  ofx/features/Versioning.cpp
  ofx/features/Visibility.cpp
  ofx/api/Suites.cpp
  ofx/api/PropertySet.cpp
  ofx/api/Actions.cpp
  adapters/fxgrip/Analysis.cpp
  adapters/fxgrip/KernelEffect.cpp
  adapters/fxgrip/SpaceEffect.cpp
  ofx/interact/GlFunctions.cpp
  ofx/interact/PointerButtons.cpp
  ofx/effect/RenderComposite.cpp
  ofx/effect/RenderWatermark.cpp
  ofx/effect/RenderLiveImage.cpp
  adapters/fxgrip/InferenceEffect.cpp
  adapters/fxgrip/InferenceGenerator.cpp
  adapters/fxgrip/InferenceVideoEffect.cpp
  adapters/fxgrip/Effect.cpp
  adapters/fxgrip/EventBusComponent.cpp
  adapters/fxgrip/ManifestFeatures.cpp
  adapters/fxgrip/ManifestLocalization.cpp
  adapters/fxgrip/ManifestLowering.cpp
  adapters/fxgrip/ManifestParameters.cpp
  adapters/fxgrip/ManifestPlugin.cpp
  adapters/fxgrip/OfxHostServices.cpp)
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
# The seam itself (Inference.hpp) is in the tools. A plug-in links this library when it runs models
# through InferKit.

add_library(ofxgrip_inference STATIC inference/InferKitBackend.cpp)
add_library(OfxGrip::inference ALIAS ofxgrip_inference)
target_link_libraries(ofxgrip_inference PUBLIC OfxGrip::tools PRIVATE nlohmann_json::nlohmann_json ${CMAKE_DL_LIBS})

# ---- ofxgrip_c: the C contract over the adapter ---------------------------------------------------

add_library(ofxgrip_c STATIC c/ofxgrip_c.cpp)
add_library(OfxGrip::c ALIAS ofxgrip_c)
target_link_libraries(ofxgrip_c PUBLIC OfxGrip::ofxgrip)
target_compile_definitions(ofxgrip_c PRIVATE OFXGRIP_VERSION_STRING="${PROJECT_VERSION}")
