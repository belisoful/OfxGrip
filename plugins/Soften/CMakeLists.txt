ofxgrip_add_plugin(NAME OfxGripSoften IDENTIFIER com.belisoful.ofxgrip.soften SOURCES SoftenEffect.cpp)
ofxgrip_add_kernels(TARGET ofxgrip_plugin_OfxGripSoften KERNELS Soften.slang)
