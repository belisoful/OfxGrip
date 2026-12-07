if(APPLE)
  ofxgrip_add_plugin(NAME OfxGripHostDump IDENTIFIER com.belisoful.ofxgrip.hostdump SOURCES HostDump.cpp WindowProbe.mm LIBRARIES OfxGrip::gpu_metal "-framework Cocoa"
                     MAC_CLASSES OGWindowProbeController)
else()
  ofxgrip_add_plugin(NAME OfxGripHostDump IDENTIFIER com.belisoful.ofxgrip.hostdump SOURCES HostDump.cpp WindowProbeNone.cpp)
endif()
