// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/KernelColor.hpp>

OFXGRIP_DECLARE_KERNEL(GripColorConvert);

OFXGRIP_NAMESPACE_BEGIN

namespace {

// The identifiers of the kernel's metadata block.
constexpr ParameterId kRow0 = 1;
constexpr ParameterId kRow1 = 2;
constexpr ParameterId kRow2 = 3;
constexpr ParameterId kDecode = 4;
constexpr ParameterId kEncode = 5;
constexpr ParameterId kPremultiplied = 6;

const KernelBuilds& builds()
{
	static const auto* built = new KernelBuilds(OFXGRIP_KERNEL(GripColorConvert));
	return *built;
}

}  // namespace

const KernelRecord& colorConvertKernelRecord()
{
	return builds().record();
}

const KernelColorBuild* kernelColorBuild(GpuApi api)
{
	return builds().find(api);
}

KernelValueMap colorConvertValues(const ColorConversion& conversion, bool premultiplied)
{
	const ColorMatrix& m = conversion.matrix;
	KernelValueMap values;
	values[kRow0] = Value(RGB{m.at(0, 0), m.at(0, 1), m.at(0, 2)});
	values[kRow1] = Value(RGB{m.at(1, 0), m.at(1, 1), m.at(1, 2)});
	values[kRow2] = Value(RGB{m.at(2, 0), m.at(2, 1), m.at(2, 2)});
	values[kDecode] = Value(static_cast<int>(conversion.decode));
	values[kEncode] = Value(static_cast<int>(conversion.encode));
	values[kPremultiplied] = Value(premultiplied ? 1 : 0);
	return values;
}

OFXGRIP_NAMESPACE_END
