// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The part of FreeType's interface the text renderer uses, declared here so the build needs no FreeType
// header. FreeType keeps the layout of its public records within libfreetype.so.6. The library opens at
// run time.
#pragma once

#include "Fontconfig.hpp"

OFXGRIP_NAMESPACE_BEGIN

using FtLibrary = struct FtLibraryRec*;

struct FtVector {
	long x;
	long y;
};
struct FtGeneric {
	void* data;
	void (*finalizer)(void*);
};
struct FtBitmap {
	unsigned rows;
	unsigned width;
	int pitch;
	unsigned char* buffer;
	unsigned short grayLevels;
	unsigned char pixelMode;
	unsigned char paletteMode;
	void* palette;
};
/*! `FT_GlyphSlotRec`, to the last member read here. */
struct FtGlyphSlot {
	FtLibrary library;
	struct FtFace* face;
	FtGlyphSlot* next;
	unsigned glyphIndex;
	FtGeneric generic;
	long metrics[8];
	long linearHorizontalAdvance;
	long linearVerticalAdvance;
	FtVector advance;
	int format;
	FtBitmap bitmap;
	int bitmapLeft;
	int bitmapTop;
};
/*! `FT_SizeRec`, to the last member read here. */
struct FtSize {
	struct FtFace* face;
	FtGeneric generic;
	unsigned short xPixelsPerEm;
	unsigned short yPixelsPerEm;
	long xScale;
	long yScale;
	long ascender;
	long descender;
	long height;
};
/*! `FT_FaceRec`, to the last member read here. */
struct FtFace {
	long faceCount;
	long faceIndex;
	long faceFlags;
	long styleFlags;
	long glyphCount;
	char* familyName;
	char* styleName;
	int fixedSizeCount;
	void* fixedSizes;
	int charmapCount;
	void* charmaps;
	FtGeneric generic;
	long boundingBox[4];
	unsigned short unitsPerEm;
	short ascender;
	short descender;
	short height;
	short maxAdvanceWidth;
	short maxAdvanceHeight;
	short underlinePosition;
	short underlineThickness;
	FtGlyphSlot* glyph;
	FtSize* size;
};

struct FreeType {
	static constexpr long kStyleItalic = 1;
	static constexpr long kStyleBold = 2;
	static constexpr int kLoadNoHinting = 2;
	static constexpr int kLoadNoBitmap = 8;
	static constexpr unsigned char kPixelModeGray = 2;

	int (*initialize)(FtLibrary*){nullptr};
	int (*finish)(FtLibrary){nullptr};
	int (*newFace)(FtLibrary, const char*, long, FtFace**){nullptr};
	int (*doneFace)(FtFace*){nullptr};
	int (*setCharSize)(FtFace*, long, long, unsigned, unsigned){nullptr};
	void (*setTransform)(FtFace*, void*, FtVector*){nullptr};
	unsigned (*charIndex)(FtFace*, unsigned long){nullptr};
	int (*loadGlyph)(FtFace*, unsigned, int){nullptr};
	int (*renderGlyph)(FtGlyphSlot*, int){nullptr};
	int (*kerning)(FtFace*, unsigned, unsigned, unsigned, FtVector*){nullptr};
	void (*embolden)(FtGlyphSlot*){nullptr};
	void (*oblique)(FtGlyphSlot*){nullptr};

	/*! The library, or null when the system lacks it. */
	static const FreeType* shared() noexcept
	{
		static const FreeType library = [] {
			FreeType f;
			void* handle = dlopen("libfreetype.so.6", RTLD_NOW | RTLD_LOCAL);
			f.complete_ = handle != nullptr && Fontconfig::load(handle, "FT_Init_FreeType", f.initialize) && Fontconfig::load(handle, "FT_Done_FreeType", f.finish) && Fontconfig::load(handle, "FT_New_Face", f.newFace)
			              && Fontconfig::load(handle, "FT_Done_Face", f.doneFace) && Fontconfig::load(handle, "FT_Set_Char_Size", f.setCharSize) && Fontconfig::load(handle, "FT_Set_Transform", f.setTransform)
			              && Fontconfig::load(handle, "FT_Get_Char_Index", f.charIndex) && Fontconfig::load(handle, "FT_Load_Glyph", f.loadGlyph) && Fontconfig::load(handle, "FT_Render_Glyph", f.renderGlyph)
			              && Fontconfig::load(handle, "FT_Get_Kerning", f.kerning) && Fontconfig::load(handle, "FT_GlyphSlot_Embolden", f.embolden) && Fontconfig::load(handle, "FT_GlyphSlot_Oblique", f.oblique);
			return f;
		}();
		return library.complete_ ? &library : nullptr;
	}

private:
	bool complete_{false};
};

OFXGRIP_NAMESPACE_END
