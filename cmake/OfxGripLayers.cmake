# The layers of Docs/Layering.md that the include check enforces, read by OfxGripCheckLayers.cmake.
# A name is a file's path under include/ofxgrip/ or src/, without its extension. The folders gpu/,
# inference/, mac/, win/, and core/fmm/ hold tools unless a name is listed as a store. The folders of
# ofx/ and adapters/, and c/, are layers of their own.

# From the lowest to the highest. ofx/effect includes ofx/components and ofx/interact.
set(OFXGRIP_LAYER_ORDER tools stores ofx/api ofx/host ofx/effect ofx/ext ofx/features ofx/archetypes adapters c)

set(OFXGRIP_LAYER_TOOLS
  core/Codec
  core/ColorGamut
  core/CompressedImage
  core/Curve
  core/CurveEditor
  core/CurveSetEditor
  core/CustomInterpolation
  core/Digest
  core/Divider
  core/Error
  core/FlatType
  core/Fmm
  core/FolderWatcher
  core/FontCatalog
  core/Fontconfig
  core/FrameData
  core/FreeType
  core/Gradient
  core/GradientEditor
  core/Histogram
  core/HistogramEditor
  core/LiveImage
  core/TrackerOptionsEditor
  core/MediaView
  core/Image
  core/ImageCompression
  core/ImageIOCodecs
  core/Inference
  core/InferenceDiskCache
  core/InstanceChannel
  core/InteractionField
  core/JsonValue
  core/KernelCatalog
  core/InstanceWindow
  core/KernelLayout
  core/KernelMetadata
  core/KernelGeometry
  core/KernelTile
  core/KernelValues
  core/LicensingProviders
  core/LicensingSeam
  core/LinuxCompression
  core/MacClassNames
  core/NativeWindow
  core/Number
  core/ObjectTracker
  core/ObjectTrackerData
  core/Overlay
  core/OverlayPath
  core/OverlayPoint
  core/ParameterType
  core/ParticleEmitter
  core/ParticleInteraction
  core/ParticleSystem
  core/Path
  core/PathText
  core/Plist
  core/Rules
  core/Scene
  core/SceneEngine
  core/Services
  core/SharedFile
  core/SimulationStore
  core/SpaceMath
  core/SpaceMotion
  core/StringTable
  core/SystemImageCodecs
  core/TextImage
  core/Timecode
  core/Transform2D
  core/Types
  core/UrlWhitelist
  core/Uuid
  core/Value
  core/ValueDictionary
  core/ViewContent
  core/Watermark
  core/WicCodecs)

set(OFXGRIP_LAYER_STORES
  core/FxFactoryLicensing
  core/StoreKitLicensing
  core/StoreKitTransaction
  core/StoreProviders
  mac/FxFactoryRuntime
  mac/StoreKitLauncher
  mac/StoreKitSignature)
