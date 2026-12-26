// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  OpenCLKernelBackend.hpp
	@brief The OpenCL kernel backend: compiles a kernel's OpenCL C and runs it over the host's OpenCL
	       buffers.

	Introduced in OfxGrip 0.5.0. `slangc` emits no OpenCL C, so an author writes `<kernel>.cl` beside
	`<kernel>.slang`, and `ofxgrip_add_kernels` embeds it. The metadata, the parameters, and the
	bindings stay the Slang kernel's. The backend puts a header before the source, made from the C++
	target's reflection layout. It declares what the Slang source declares under the same names:

	```c
	GRIP_KERNEL(brighten)
	{
	    const int2 texel = gripTexel();
	    float4 color = gripSample(source, gripImagePixel(texel));
	    color.xyz *= grip.values.brightness;
	    gripWrite(destination, texel, color);
	}
	```

	- `GRIP_KERNEL(entry)` → the signature. The entry has the name of the Slang entry point.
	- `gripTexel()` → the texel to write. The dispatch covers the window exactly.
	- `gripImagePixel(texel)`, `gripImageCoord(imagePixel)`, `gripRect`, `gripEllipse`, `gripCircle` →
	  the functions of `GripKernel.slang`.
	- `gripSample(texture, imagePixel)` → the texture where the output pixel shows it.
	  `gripTexCoord(texture, imagePixel)` gives its normalized coordinate, `gripSampleAt(texture,
	  coordinate)` reads one, and `gripLoad(texture, texel)` reads a texel. A texture without an image
	  reads transparent black.
	- `gripWrite(destination, texel, color)` → the output.
	- `grip.values` → the uniforms. A `half` is a `float`, and a `bool` is an `int`.
	- `grip.destinationBounds`, `grip.imageBounds`, `grip.pixelScale` → the members of `GripTile`.
	- A specialization constant → a macro of its name.

	The functions read `grip` and the pixels from the kernel's arguments, so a helper function takes
	their results. The arguments pass by value. A device takes at least 1024 bytes of them: 48, 64 for
	each texture, and the uniforms.
*/
#pragma once

#include <ofxgrip/gpu/KernelEngine.hpp>

#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class OpenCLKernelBackend final : public KernelBackend {
public:
	GpuApi api() const noexcept override { return GpuApi::OpenCL; }
	/*! Whether the OpenCL library is open. */
	bool available() const noexcept override;
	Error dispatch(const KernelDispatch& dispatch) override;
	Error makeScratch(const KernelImage& like, const RectI& bounds, KernelImage& out) override;
	Error uploadImage(const KernelImage& like, const ImageView& pixels, KernelImage& out) override;

	static void registerWithEngine();
};

/*! The header the backend puts before a kernel's source. */
std::string openCLKernelHeader(const KernelLayout& layout, const std::vector<KernelConstantValue>& constants);

OFXGRIP_NAMESPACE_END
