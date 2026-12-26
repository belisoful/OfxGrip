// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/KernelManifest.hpp>

#include <ofxgrip/adapters/fxgrip/ManifestJson.hpp>

#include <algorithm>
#include <string>
#include <utility>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

/*! Copies the keys the scanner derived onto the parameters read from the same records. */
void applyDerivedKeys(const std::vector<KernelParameter>& records, std::vector<ParameterSpec>& specs)
{
	for (std::size_t i = 0; i < records.size() && i < specs.size(); ++i) {
		if (records[i].derivedKey) {
			specs[i].key = records[i].key;
			specs[i].meta[std::string(kKernelMetaDerivedKey)] = Value(true);
		}
		applyDerivedKeys(records[i].children, specs[i].children);
	}
}

}  // namespace

Error kernelParameterSpecs(const std::vector<KernelParameter>& records, std::vector<ParameterSpec>& out)
{
	std::string list = "[";
	for (const KernelParameter& record : records) {
		if (list.size() > 1) {
			list += ",";
		}
		list += record.json;
	}
	list += "]";
	std::vector<ParameterSpec> specs;
	if (Error e = parseParameterListJson(list, specs)) {
		return e;
	}
	applyDerivedKeys(records, specs);
	out = std::move(specs);
	return Error::none();
}

Capabilities kernelCapabilities(const Capabilities& base, const std::vector<GpuApi>& apis)
{
	auto resolves = [&apis](GpuApi api) { return std::find(apis.begin(), apis.end(), api) != apis.end(); };
	Capabilities out = base;
	out.metalRender = base.metalRender && resolves(GpuApi::Metal);
	out.cudaRender = base.cudaRender && resolves(GpuApi::Cuda);
	out.cudaStream = out.cudaRender && base.cudaStream;
	out.openCLRender = base.openCLRender && resolves(GpuApi::OpenCL);
	out.openGLRender = base.openGLRender && resolves(GpuApi::OpenGL);
	out.cpuRender = base.cpuRender && resolves(GpuApi::None);
	return out;
}

OFXGRIP_FXGRIP_NAMESPACE_END
