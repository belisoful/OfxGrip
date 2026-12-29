include(FetchContent)
FetchContent_Declare(googletest
  URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
  URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(INSTALL_GTEST OFF CACHE INTERNAL "")
set(BUILD_GMOCK OFF CACHE INTERNAL "")
set(gtest_force_shared_crt ON CACHE INTERNAL "")
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

# Every test program logs, keeps its support files, and caches under the build tree, so a test
# never reads or writes the developer's own OfxGrip folders. The program's `main` sets the three
# folder variables (TestMain.cpp), so a test run from ctest and one run by hand use the same
# folders. A ctest `ENVIRONMENT` property is not used: `gtest_discover_tests` splits a list
# value into property names and values, which drops every variable after the first.
add_library(ofxgrip_test_main STATIC TestMain.cpp)
target_link_libraries(ofxgrip_test_main PUBLIC GTest::gtest)
target_compile_definitions(ofxgrip_test_main PUBLIC OFXGRIP_TEST_ROOT="${CMAKE_BINARY_DIR}")

# A test file that this list lacks would never run, and nothing else would tell.
file(READ CMakeLists.txt OFXGRIP_TEST_LIST)
file(GLOB_RECURSE OFXGRIP_TEST_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS *Tests.cpp *Tests.mm)
foreach(test_file IN LISTS OFXGRIP_TEST_FILES)
  string(FIND "${OFXGRIP_TEST_LIST}" "${test_file}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "tests/CMakeLists.txt does not list tests/${test_file}, so its tests would never run")
  endif()
endforeach()

add_executable(ofxgrip_core_tests
  core/TypesTests.cpp
  core/ErrorTests.cpp
  core/ValueTests.cpp
  core/FlagsTests.cpp
  core/ManifestTests.cpp
  core/ManifestJsonTests.cpp
  core/EventsTests.cpp
  core/ExtensionTests.cpp
  core/ParameterExtensionTests.cpp
  core/HostProfileTests.cpp
  core/RenderSnapshotTests.cpp
  core/PathTextTests.cpp
  core/SharedFileTests.cpp
  core/ImageTests.cpp
  core/ImageCompressionTests.cpp
  core/CompressedImageTests.cpp
  core/CodecTests.cpp
  core/JsonValueTests.cpp
  core/NumberTests.cpp
  core/PlistTests.cpp
  core/StringTableTests.cpp
  core/PresetTests.cpp
  core/PresetsTests.cpp
  core/PresetBrowserTests.cpp
  core/InstanceChannelTests.cpp
  core/ChannelRelayTests.cpp
  core/ChannelNudgeTests.cpp
  core/FrameDataTests.cpp
  core/I18nTests.cpp
  core/MenusTests.cpp
  core/MetaManagerTests.cpp
  core/RulesTests.cpp
  core/ParametersTests.cpp
  core/FrameworkExtensionsTests.cpp
  core/KernelTests.cpp
  core/InferenceTests.cpp
  core/InferenceDiskCacheTests.cpp
  core/OverlayTests.cpp
  core/OverlayPathTests.cpp
  core/OverlayPointTests.cpp
  core/WatermarkTests.cpp
  core/LicensingTests.cpp
  core/LicensingProvidersTests.cpp
  core/MutationTests.cpp
  core/FxFactoryLicensingTests.cpp
  core/StoreKitLicensingTests.cpp
  core/StoreKitTransactionTests.cpp
  core/ColorGamutTests.cpp
  core/ColorPickerTests.cpp
  core/CurveTests.cpp
  core/CurveEditorTests.cpp
  core/CurveSetEditorTests.cpp
  core/CustomInterpolationTests.cpp
  core/FlatTypeTests.cpp
  core/FolderWatcherTests.cpp
  core/FontCatalogTests.cpp
  core/TextImageTests.cpp
  core/TextSearchTests.cpp
  core/TileBrowserTests.cpp
  core/MediaFileTests.cpp
  core/ObjectTrackerTests.cpp
  core/ObjectTrackerDataTests.cpp
  core/ObjectTrackerAnalysisTests.cpp
  core/SimulationStoreTests.cpp
  core/SpaceMotionTests.cpp
  core/SceneTests.cpp
  core/ParticleSystemTests.cpp
  core/InteractionFieldTests.cpp
  core/ParticleEmitterTests.cpp
  core/SceneEngineTests.cpp
  core/SceneKitEngineTests.cpp
  core/FmmTests.cpp
  core/FmmTreeTests.cpp
  core/FmmExpansionTests.cpp
  core/FmmKernelsTests.cpp
  core/GradientTests.cpp
  core/GradientEditorTests.cpp
  core/HistogramTests.cpp
  core/HistogramEditorTests.cpp
  core/LiveImageTests.cpp
  core/TrackerOptionsEditorTests.cpp
  core/MediaViewTests.cpp
  core/DividerTests.cpp
  core/TelemetryTests.cpp
  core/MacClassNamesTests.cpp
  core/NativeWindowTests.cpp
  core/PathTests.cpp
  core/PixelFTests.cpp
  core/TimecodeTests.cpp
  core/Transform2DTests.cpp
  core/UrlWhitelistTests.cpp
  core/ValueDictionaryTests.cpp)
target_link_libraries(ofxgrip_core_tests PRIVATE OfxGrip::core ofxgrip_test_main nlohmann_json::nlohmann_json)
if(APPLE)
  # The SceneKit engine's physics test builds its scene content in Objective-C++.
  target_sources(ofxgrip_core_tests PRIVATE core/SceneKitPhysicsTests.mm core/SceneKitInteractionTests.mm core/PanelWindowTests.mm core/ContentViewTests.mm core/MediaViewMacTests.mm)
  # The framework's view classes, under their own names: a test program is no bundle and has no prefix.
  file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/classes/OfxGripClassNames.h" CONTENT "")
  target_include_directories(ofxgrip_core_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/classes")
  get_property(_framework_class_sources GLOBAL PROPERTY OFXGRIP_MAC_CLASS_SOURCES)
  target_sources(ofxgrip_core_tests PRIVATE ${_framework_class_sources})
  set_source_files_properties(core/SceneKitPhysicsTests.mm core/SceneKitInteractionTests.mm core/PanelWindowTests.mm core/ContentViewTests.mm core/MediaViewMacTests.mm ${_framework_class_sources} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
if(WIN32)
  target_sources(ofxgrip_core_tests PRIVATE core/ToolWindowTests.cpp core/ContentViewWinTests.cpp)
  target_include_directories(ofxgrip_core_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/win")
endif()
target_compile_definitions(ofxgrip_core_tests PRIVATE OFXGRIP_KERNEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/kernels" OFXGRIP_MEDIA_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/media")
gtest_discover_tests(ofxgrip_core_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

add_executable(ofxgrip_ofx_tests
  ofx/FileLoggerTests.cpp
  ofx/ActionsTests.cpp
  ofx/ContextTests.cpp
  ofx/PropertySetTests.cpp
  ofx/DescriptorTests.cpp
  ofx/PluginTests.cpp
  ofx/Phase2Tests.cpp
  ofx/GlFunctionsTests.cpp
  ofx/InteractTests.cpp
  ofx/NativeDescriptionTests.cpp
  ofx/NativeEffectTests.cpp
  ofx/EffectLockTests.cpp
  ofx/BlockTests.cpp
  ofx/ArchetypeTests.cpp
  ofx/HostModuleTests.cpp
  ofx/ModelArchetypeTests.cpp
  ofx/VersioningTests.cpp
  ofx/VisibilityTests.cpp
  ofx/MenuFeatureTests.cpp
  ofx/EffectWindowTests.cpp
  ofx/InstanceTrackerTests.cpp
  ofx/LocalizationTests.cpp
  ofx/AnalysisTests.cpp
  ofx/AuthorHelperTests.cpp
  ofx/CompanionFeatureTests.cpp
  ofx/OutsideWritesTests.cpp
  ofx/SceneCaptureTests.cpp
  core/PhysicsBakeExtensionTests.cpp
  ofx/LicensingEffectTests.cpp
  ofx/LicensingFeatureTests.cpp
  ofx/InferenceEffectTests.cpp
  ofx/InferenceTemplateTests.cpp
  ofx/ObjectTrackerEffectTests.cpp
  ofx/SpaceEffectTests.cpp
  ofx/KernelCurvesTests.cpp
  ofx/CudaHostTests.cpp
  ofx/RenderCompositeTests.cpp
  ofx/RenderLiveImageTests.cpp)
target_link_libraries(ofxgrip_ofx_tests PRIVATE OfxGrip::ofxgrip OfxGrip::minihost ofxgrip_test_main)
ofxgrip_add_kernels(TARGET ofxgrip_ofx_tests KERNELS fixtures/kernels/GripCurves.slang fixtures/kernels/GripInspect.slang)
# These tests share the support, cache, and log folders (user presets, the trial record, a
# plug-in's log), so `ctest -j` runs them one at a time.
gtest_discover_tests(ofxgrip_ofx_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120 PROPERTIES RESOURCE_LOCK ofxgrip_test_folders)

# The AEGrip adapter.
add_executable(ofxgrip_aegrip_tests
  aegrip/AdapterTests.cpp
  aegrip/AnalysisTests.cpp
  aegrip/DeclarationTests.cpp
  aegrip/DrawingTests.cpp
  aegrip/EditTests.cpp
  aegrip/EncodedValueTests.cpp
  aegrip/FeatureHookTests.cpp
  aegrip/FeatureTests.cpp
  aegrip/HostTimeTests.cpp
  aegrip/InferenceTests.cpp
  aegrip/InstanceFeatureTests.cpp
  aegrip/InstanceTests.cpp
  aegrip/LayerGridTests.cpp
  aegrip/ParamEditTests.cpp
  aegrip/PixelRectTests.cpp
  aegrip/PreRenderTests.cpp
  aegrip/RowControlTests.cpp
  aegrip/SpaceTests.cpp
  aegrip/TextTests.cpp)
target_link_libraries(ofxgrip_aegrip_tests PRIVATE OfxGrip::ofxgrip OfxGrip::minihost ofxgrip_test_main)
ofxgrip_add_kernels(TARGET ofxgrip_aegrip_tests KERNELS fixtures/kernels/GripCurves.slang fixtures/kernels/GripTrail.slang "${PROJECT_SOURCE_DIR}/plugins/Soften/Soften.slang")
if(TARGET ofxgrip_gpu_opencl)
  target_link_libraries(ofxgrip_aegrip_tests PRIVATE OfxGrip::gpu_opencl)
endif()
gtest_discover_tests(ofxgrip_aegrip_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120 PROPERTIES RESOURCE_LOCK ofxgrip_test_folders)

add_executable(ofxgrip_integration_tests
  integration/MiniHostTests.cpp
  integration/GainBundleTests.cpp
  integration/CheckerBundleTests.cpp
  integration/NativeBundleTests.cpp
  integration/SoftenBundleTests.cpp)
target_link_libraries(ofxgrip_integration_tests PRIVATE OfxGrip::minihost OfxGrip::ofxgrip ofxgrip_test_main)
get_target_property(_gain_bundle ofxgrip_plugin_OfxGripGain OFXGRIP_BUNDLE_DIR)
get_target_property(_checker_bundle ofxgrip_plugin_OfxGripChecker OFXGRIP_BUNDLE_DIR)
get_target_property(_dump_bundle ofxgrip_plugin_OfxGripHostDump OFXGRIP_BUNDLE_DIR)
get_target_property(_soften_bundle ofxgrip_plugin_OfxGripSoften OFXGRIP_BUNDLE_DIR)
get_target_property(_spot_bundle ofxgrip_plugin_OfxGripSpot OFXGRIP_BUNDLE_DIR)
# The native effect of Docs/Layering.md step 4. It also loads in a real host (Docs/Testing.md).
ofxgrip_add_plugin(NAME OfxGripNativeProbe
  IDENTIFIER com.belisoful.ofxgrip.test.nativeprobe
  SOURCES integration/NativeProbe/NativeProbe.cpp)
get_target_property(_native_bundle ofxgrip_plugin_OfxGripNativeProbe OFXGRIP_BUNDLE_DIR)
# The plug-in window with the curve editors, for a live run (Docs/Testing.md).
ofxgrip_add_plugin(NAME OfxGripCurvesProbe
  IDENTIFIER com.belisoful.ofxgrip.test.curvesprobe
  SOURCES integration/CurvesProbe/CurvesProbe.cpp
  RESOURCES integration/CurvesProbe/Resources)
get_target_property(_curves_bundle ofxgrip_plugin_OfxGripCurvesProbe OFXGRIP_BUNDLE_DIR)
# The plug-in window with every other view, for a live run (Docs/Testing.md).
ofxgrip_add_plugin(NAME OfxGripViewsProbe
  IDENTIFIER com.belisoful.ofxgrip.test.viewsprobe
  SOURCES integration/ViewsProbe/ViewsProbe.cpp)
get_target_property(_views_bundle ofxgrip_plugin_OfxGripViewsProbe OFXGRIP_BUNDLE_DIR)
target_sources(ofxgrip_integration_tests PRIVATE integration/SpotBundleTests.cpp integration/CurvesProbeTests.cpp
  integration/ViewsProbeTests.cpp)
target_compile_definitions(ofxgrip_integration_tests PRIVATE
  OFXGRIP_GAIN_BUNDLE="${_gain_bundle}"
  OFXGRIP_CHECKER_BUNDLE="${_checker_bundle}"
  OFXGRIP_HOSTDUMP_BUNDLE="${_dump_bundle}"
  OFXGRIP_SOFTEN_BUNDLE="${_soften_bundle}"
  OFXGRIP_SPOT_BUNDLE="${_spot_bundle}"
  OFXGRIP_NATIVE_BUNDLE="${_native_bundle}"
  OFXGRIP_CURVES_BUNDLE="${_curves_bundle}"
  OFXGRIP_VIEWS_BUNDLE="${_views_bundle}")
add_dependencies(ofxgrip_integration_tests ofxgrip_plugin_OfxGripChecker ofxgrip_plugin_OfxGripGain ofxgrip_plugin_OfxGripHostDump ofxgrip_plugin_OfxGripSoften ofxgrip_plugin_OfxGripSpot ofxgrip_plugin_OfxGripNativeProbe ofxgrip_plugin_OfxGripCurvesProbe ofxgrip_plugin_OfxGripViewsProbe)
if(TARGET ofxgrip_gpu_opencl)
  target_link_libraries(ofxgrip_integration_tests PRIVATE OfxGrip::gpu_opencl)
endif()
if(APPLE)
  # Two bundles compile one Objective-C class; each must define it under its own prefix. Probe B
  # also carries the FxFactory update policy.
  foreach(_probe IN ITEMS A B)
    string(TOLOWER "${_probe}" _probe_lower)
    set(_probe_options)
    if(_probe STREQUAL "B")
      set(_probe_options FXFACTORY)
    endif()
    ofxgrip_add_plugin(NAME OfxGripClassProbe${_probe}
      IDENTIFIER com.belisoful.ofxgrip.test.classprobe${_probe_lower}
      SOURCES integration/ClassProbe/ClassProbe.mm
      MAC_CLASSES OGClassProbe
      ${_probe_options})
    get_target_property(_probe_prefix ofxgrip_plugin_OfxGripClassProbe${_probe} OFXGRIP_CLASS_PREFIX)
    target_compile_definitions(ofxgrip_integration_tests PRIVATE
      OFXGRIP_PROBE_${_probe}_BINARY="$<TARGET_FILE:ofxgrip_plugin_OfxGripClassProbe${_probe}>"
      OFXGRIP_PROBE_${_probe}_PREFIX="${_probe_prefix}")
    add_dependencies(ofxgrip_integration_tests ofxgrip_plugin_OfxGripClassProbe${_probe})
  endforeach()
  target_compile_definitions(ofxgrip_integration_tests PRIVATE OFXGRIP_PROBE_VERSION="${PROJECT_VERSION}")
  target_sources(ofxgrip_integration_tests PRIVATE integration/MacClassPrefixTests.cpp integration/FxFactoryBundleTests.cpp)
  target_link_libraries(ofxgrip_integration_tests PRIVATE objc)
endif()
if(OFXGRIP_BUILD_RUST)
  target_sources(ofxgrip_integration_tests PRIVATE integration/RustGainBundleTests.cpp)
  target_compile_definitions(ofxgrip_integration_tests PRIVATE OFXGRIP_GAINRS_BUNDLE="${OFXGRIP_RUST_BUNDLE_DIR}")
  add_dependencies(ofxgrip_integration_tests ofxgrip_rust)
endif()
# These tests share the support, cache, and log folders (user presets, the trial record, a
# plug-in's log), so `ctest -j` runs them one at a time.
gtest_discover_tests(ofxgrip_integration_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120 PROPERTIES RESOURCE_LOCK ofxgrip_test_folders)

# The baseline (Docs/Testing.md): the test plug-ins against the records under tests/baseline.
add_executable(ofxgrip_baseline_tests
  baseline/BaselineTests.cpp
  baseline/BaselineRecord.cpp
  baseline/BaselineSession.cpp
  baseline/BaselinePlugins.cpp)
target_link_libraries(ofxgrip_baseline_tests PRIVATE OfxGrip::ofxgrip OfxGrip::minihost GTest::gtest)
target_compile_definitions(ofxgrip_baseline_tests PRIVATE
  OFXGRIP_TEST_ROOT="${CMAKE_BINARY_DIR}"
  OFXGRIP_BASELINE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/baseline")
ofxgrip_add_kernels(TARGET ofxgrip_baseline_tests KERNELS fixtures/kernels/GripBlur.slang)
gtest_discover_tests(ofxgrip_baseline_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120 PROPERTIES RESOURCE_LOCK ofxgrip_test_folders)

if(APPLE)
  add_executable(ofxgrip_gpu_tests gpu/MetalBackendTests.cpp gpu/MetalLiveImageTests.cpp)
  target_link_libraries(ofxgrip_gpu_tests PRIVATE OfxGrip::gpu_metal ofxgrip_test_main)
  gtest_discover_tests(ofxgrip_gpu_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)
endif()

add_executable(ofxgrip_kernel_tests gpu/KernelEngineTests.cpp)
target_link_libraries(ofxgrip_kernel_tests PRIVATE OfxGrip::kernels ofxgrip_test_main)
if(APPLE)
  target_link_libraries(ofxgrip_kernel_tests PRIVATE OfxGrip::gpu_metal)
endif()
target_sources(ofxgrip_kernel_tests PRIVATE gpu/KernelColorTests.cpp gpu/KernelSceneTests.cpp gpu/PixelStageTests.cpp gpu/ResampleStageTests.cpp gpu/CudaBackendTests.cpp gpu/CudaDeviceContext.cpp)
target_link_libraries(ofxgrip_kernel_tests PRIVATE OfxGrip::gpu_cuda ${CMAKE_DL_LIBS})
target_compile_definitions(ofxgrip_kernel_tests PRIVATE OFXGRIP_KERNEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/kernels")
if(TARGET ofxgrip_gpu_opencl)
  target_link_libraries(ofxgrip_kernel_tests PRIVATE OfxGrip::gpu_opencl)
endif()
if(TARGET ofxgrip_gpu_vulkan)
  target_sources(ofxgrip_kernel_tests PRIVATE gpu/VulkanBackendTests.cpp)
  target_link_libraries(ofxgrip_kernel_tests PRIVATE OfxGrip::gpu_vulkan)
endif()
ofxgrip_add_kernels(TARGET ofxgrip_kernel_tests KERNELS fixtures/kernels/GripBlur.slang fixtures/kernels/GripInspect.slang fixtures/kernels/GripShapes.slang "${PROJECT_SOURCE_DIR}/plugins/Soften/Soften.slang")
gtest_discover_tests(ofxgrip_kernel_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

if(TARGET ofxgrip_gpu_opencl)
  add_executable(ofxgrip_opencl_tests gpu/OpenCLBackendTests.cpp gpu/OpenCLLiveImageTests.cpp gpu/OpenCLPixelStageTests.cpp gpu/OpenCLResampleStageTests.cpp)
  target_link_libraries(ofxgrip_opencl_tests PRIVATE OfxGrip::gpu_opencl OfxGrip::kernels ofxgrip_test_main)
  gtest_discover_tests(ofxgrip_opencl_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)
  # A machine without OpenCL: the program names a library that does not exist before anything
  # opens the runtime, then loads the Gain bundle as an OpenCL host.
  add_executable(ofxgrip_opencl_absent_tests gpu/OpenCLRuntimeAbsentTests.cpp)
  target_link_libraries(ofxgrip_opencl_absent_tests PRIVATE OfxGrip::minihost GTest::gtest)
  target_compile_definitions(ofxgrip_opencl_absent_tests PRIVATE OFXGRIP_TEST_ROOT="${CMAKE_BINARY_DIR}")
  target_compile_definitions(ofxgrip_opencl_absent_tests PRIVATE OFXGRIP_GAIN_BUNDLE="${_gain_bundle}")
  add_dependencies(ofxgrip_opencl_absent_tests ofxgrip_plugin_OfxGripGain)
  gtest_discover_tests(ofxgrip_opencl_absent_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120 PROPERTIES RESOURCE_LOCK ofxgrip_test_folders)
endif()

add_executable(ofxgrip_c_tests c/CContractTests.cpp)
target_link_libraries(ofxgrip_c_tests PRIVATE OfxGrip::c OfxGrip::minihost ofxgrip_test_main)
gtest_discover_tests(ofxgrip_c_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

# The InferKit backend against a stand-in library that exports InferKit's C interface.
add_library(ofxgrip_fake_inferkit MODULE fixtures/inferkit/FakeInferKit.cpp)
target_link_libraries(ofxgrip_fake_inferkit PRIVATE nlohmann_json::nlohmann_json)
set_target_properties(ofxgrip_fake_inferkit PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden)
add_executable(ofxgrip_inference_tests inference/InferKitBackendTests.cpp)
target_link_libraries(ofxgrip_inference_tests PRIVATE OfxGrip::inference ofxgrip_test_main)
target_compile_definitions(ofxgrip_inference_tests PRIVATE OFXGRIP_FAKE_INFERKIT="$<TARGET_FILE:ofxgrip_fake_inferkit>")
add_dependencies(ofxgrip_inference_tests ofxgrip_fake_inferkit)
gtest_discover_tests(ofxgrip_inference_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

# Configures and builds a small project of its own, with this build's generator.
add_test(NAME KernelFiles.ABuildEmbedsAFileAddedAfterTheConfigure
  COMMAND ${CMAKE_COMMAND} "-DOFXGRIP_ROOT=${PROJECT_SOURCE_DIR}" "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/kernelfiles"
          "-DGENERATOR=${CMAKE_GENERATOR}" "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/KernelFilesTest.cmake")

# The layers (Docs/Layering.md). The include check runs in the build; this runs it on a fixture
# that breaks each rule once, and expects every report.
add_test(NAME Layers.TheIncludeCheckReportsEachBrokenRule
  COMMAND ${CMAKE_COMMAND} "-DOFXGRIP_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/layers" -P "${PROJECT_SOURCE_DIR}/cmake/OfxGripCheckLayers.cmake")
string(JOIN "[^A-Za-z]+" _layer_reports
  "src/adapters/fxgrip/Effect.cpp .adapters/fxgrip. includes ofxgrip/adapters/aegrip/Effect.hpp .another adapter"
  "src/adapters/fxgrip/Effect.cpp .adapters/fxgrip. includes ofxgrip/core/Model.hpp .a forwarding header"
  "src/adapters/fxgrip/Effect.cpp .adapters/fxgrip. includes ofxgrip/core/Store.hpp .a store provider"
  "src/adapters/fxgrip/Effect.cpp .adapters/fxgrip. includes ../../ofx/effect/Instance.hpp .a private header of the native layer"
  "src/core/ModelPrivate.hpp belongs to no layer"
  "src/core/Tool.cpp .tools. includes ofxgrip/core/Store.hpp .stores, a layer above"
  "src/core/Tool.cpp .tools. includes the OpenFX header ofxImageEffect.h"
  "src/gpu/Backend.cpp .tools. includes ../ofx/effect/Instance.hpp .ofx/effect, a layer above"
  "src/mac/StoreRuntime.mm .stores. includes ofxgrip/adapters/aegrip/Effect.hpp .adapters/aegrip, a layer above"
  "cmake/OfxGripLayers.cmake lists core/Missing, which has no file")
set_tests_properties(Layers.TheIncludeCheckReportsEachBrokenRule PROPERTIES PASS_REGULAR_EXPRESSION "${_layer_reports}")

# A forward declaration passes the include check. Linking every object of a layer with only the
# layers under it finds the symbols that point up.
add_executable(ofxgrip_tools_link_test link/Main.cpp)
# The kernels, the tools, and the Mac module arrive as dependencies of these. Naming one here too
# would list it twice, and GNU ld loads a whole archive again each time.
target_link_libraries(ofxgrip_tools_link_test PRIVATE OfxGrip::gpu_cuda OfxGrip::inference)
set(_whole ofxgrip_tools ofxgrip_kernels ofxgrip_gpu_cuda ofxgrip_inference)
if(APPLE)
  list(APPEND _whole ofxgrip_mac)
endif()
foreach(_library IN ITEMS ofxgrip_gpu_metal ofxgrip_gpu_opencl ofxgrip_gpu_vulkan)
  if(TARGET ${_library})
    target_link_libraries(ofxgrip_tools_link_test PRIVATE ${_library})
    list(APPEND _whole ${_library})
  endif()
endforeach()
list(JOIN _whole "," _whole)
set_target_properties(ofxgrip_tools_link_test PROPERTIES LINK_LIBRARY_OVERRIDE "WHOLE_ARCHIVE,${_whole}")
add_test(NAME Layers.TheToolsLinkAlone COMMAND ofxgrip_tools_link_test)

add_executable(ofxgrip_stores_link_test link/Main.cpp)
target_link_libraries(ofxgrip_stores_link_test PRIVATE OfxGrip::stores)
set_target_properties(ofxgrip_stores_link_test PROPERTIES LINK_LIBRARY_OVERRIDE "WHOLE_ARCHIVE,ofxgrip_stores")
add_test(NAME Layers.TheStoresLinkOverTheTools COMMAND ofxgrip_stores_link_test)
