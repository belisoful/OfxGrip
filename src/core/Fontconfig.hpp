// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// fontconfig's interface, declared here so the build needs no fontconfig header. The library opens at
// run time.
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <dlfcn.h>

OFXGRIP_NAMESPACE_BEGIN

struct FcPattern;
struct FcObjectSet;
struct FcConfig;
struct FcCharSet;
struct FcFontSet {
	int nfont;
	int sfont;
	FcPattern** fonts;
};

struct Fontconfig {
	static constexpr int kResultMatch = 0;
	static constexpr int kMatchPattern = 0;
	static constexpr int kWeightRegular = 80;
	static constexpr int kWeightBold = 200;
	static constexpr int kSlantRoman = 0;
	static constexpr int kSlantItalic = 100;

	FcPattern* (*patternCreate)(){nullptr};
	void (*patternDestroy)(FcPattern*){nullptr};
	int (*patternAddString)(FcPattern*, const char*, const unsigned char*){nullptr};
	int (*patternAddInteger)(FcPattern*, const char*, int){nullptr};
	int (*patternGetString)(const FcPattern*, const char*, int, unsigned char**){nullptr};
	int (*patternGetInteger)(const FcPattern*, const char*, int, int*){nullptr};
	FcObjectSet* (*objectSetBuild)(const char*, ...){nullptr};
	void (*objectSetDestroy)(FcObjectSet*){nullptr};
	FcFontSet* (*fontList)(FcConfig*, FcPattern*, FcObjectSet*){nullptr};
	FcFontSet* (*fontSort)(FcConfig*, FcPattern*, int, FcCharSet**, int*){nullptr};
	void (*fontSetDestroy)(FcFontSet*){nullptr};
	int (*configSubstitute)(FcConfig*, FcPattern*, int){nullptr};
	void (*defaultSubstitute)(FcPattern*){nullptr};

	/*! The library, or null when the system lacks it. It stays open: fontconfig keeps process-wide state
	    that outlives a call. */
	static const Fontconfig* shared() noexcept
	{
		static const Fontconfig library = [] {
			Fontconfig f;
			void* handle = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
			f.complete_ = handle != nullptr && load(handle, "FcPatternCreate", f.patternCreate) && load(handle, "FcPatternDestroy", f.patternDestroy) && load(handle, "FcPatternAddString", f.patternAddString)
			              && load(handle, "FcPatternAddInteger", f.patternAddInteger) && load(handle, "FcPatternGetString", f.patternGetString) && load(handle, "FcPatternGetInteger", f.patternGetInteger)
			              && load(handle, "FcObjectSetBuild", f.objectSetBuild) && load(handle, "FcObjectSetDestroy", f.objectSetDestroy) && load(handle, "FcFontList", f.fontList)
			              && load(handle, "FcFontSort", f.fontSort) && load(handle, "FcFontSetDestroy", f.fontSetDestroy) && load(handle, "FcConfigSubstitute", f.configSubstitute)
			              && load(handle, "FcDefaultSubstitute", f.defaultSubstitute);
			return f;
		}();
		return library.complete_ ? &library : nullptr;
	}

	/*! Reads a function of an open library. */
	template <typename F>
	static bool load(void* library, const char* name, F& function) noexcept
	{
		function = reinterpret_cast<F>(dlsym(library, name));
		return function != nullptr;
	}

private:
	bool complete_{false};
};

OFXGRIP_NAMESPACE_END
