// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/FontCatalog.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>

#if defined(__APPLE__)
#include <CoreText/CoreText.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include "Fontconfig.hpp"
#endif

OFXGRIP_NAMESPACE_BEGIN

namespace {

std::atomic<FontCatalogProvider>& providerOverride() noexcept
{
	static std::atomic<FontCatalogProvider> provider{nullptr};
	return provider;
}

std::string folded(const std::string& text)
{
	std::string out = text;
	for (char& c : out) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return out;
}

#if defined(__APPLE__)

std::string utf8(CFStringRef text)
{
	const CFIndex length = CFStringGetLength(text);
	const CFIndex size = CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8) + 1;
	std::string out(static_cast<std::size_t>(size), '\0');
	if (!CFStringGetCString(text, out.data(), size, kCFStringEncodingUTF8)) {
		return {};
	}
	out.resize(std::char_traits<char>::length(out.c_str()));
	return out;
}

std::vector<std::string> operatingSystemFamilies()
{
	std::vector<std::string> out;
	CFArrayRef names = CTFontManagerCopyAvailableFontFamilyNames();
	if (names == nullptr) {
		return out;
	}
	const CFIndex count = CFArrayGetCount(names);
	for (CFIndex i = 0; i < count; ++i) {
		const void* item = CFArrayGetValueAtIndex(names, i);
		if (item == nullptr || CFGetTypeID(item) != CFStringGetTypeID()) {
			continue;
		}
		std::string name = utf8(static_cast<CFStringRef>(item));
		// A leading period marks a family the system keeps for its own interface.
		if (!name.empty() && name.front() != '.') {
			out.push_back(std::move(name));
		}
	}
	CFRelease(names);
	return out;
}

#elif defined(_WIN32)

std::string utf8(const wchar_t* text)
{
	const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
	if (size <= 1) {
		return {};
	}
	std::string out(static_cast<std::size_t>(size), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
	out.resize(static_cast<std::size_t>(size - 1));
	return out;
}

int CALLBACK collectFamily(const LOGFONTW* font, const TEXTMETRICW* metrics, DWORD type, LPARAM context)
{
	// Only outline fonts a text renderer can scale: TrueType and OpenType. GDI reports a
	// PostScript-flavored OpenType font as a device font with NTM_PS_OPENTYPE, and passes a
	// NEWTEXTMETRICEX for it. Raster fonts (Fixedsys, MS Sans Serif) and vector fonts (Modern,
	// Roman) are neither, and `metrics` is only a TEXTMETRIC for them.
	const bool trueType = (type & TRUETYPE_FONTTYPE) != 0;
	const bool postScriptOpenType = (type & DEVICE_FONTTYPE) != 0 && metrics != nullptr && (reinterpret_cast<const NEWTEXTMETRICW*>(metrics)->ntmFlags & NTM_PS_OPENTYPE) != 0;
	if (!trueType && !postScriptOpenType) {
		return 1;
	}
	// A leading @ names the vertical-writing face of a family listed on its own.
	if (font != nullptr && font->lfFaceName[0] != L'\0' && font->lfFaceName[0] != L'@') {
		reinterpret_cast<std::vector<std::string>*>(context)->push_back(utf8(font->lfFaceName));
	}
	return 1;
}

std::vector<std::string> operatingSystemFamilies()
{
	std::vector<std::string> out;
	HDC dc = GetDC(nullptr);
	if (dc == nullptr) {
		return out;
	}
	LOGFONTW query{};
	query.lfCharSet = DEFAULT_CHARSET;
	EnumFontFamiliesExW(dc, &query, collectFamily, reinterpret_cast<LPARAM>(&out), 0);
	ReleaseDC(nullptr, dc);
	return out;
}

#else

std::vector<std::string> operatingSystemFamilies()
{
	std::vector<std::string> out;
	const Fontconfig* fc = Fontconfig::shared();
	if (fc == nullptr) {
		return out;
	}
	FcPattern* pattern = fc->patternCreate();
	FcObjectSet* objects = fc->objectSetBuild("family", static_cast<const char*>(nullptr));
	FcFontSet* fonts = pattern != nullptr && objects != nullptr ? fc->fontList(nullptr, pattern, objects) : nullptr;
	if (fonts != nullptr) {
		for (int i = 0; i < fonts->nfont; ++i) {
			unsigned char* family = nullptr;
			if (fc->patternGetString(fonts->fonts[i], "family", 0, &family) == Fontconfig::kResultMatch && family != nullptr) {
				out.emplace_back(reinterpret_cast<const char*>(family));
			}
		}
		fc->fontSetDestroy(fonts);
	}
	if (objects != nullptr) {
		fc->objectSetDestroy(objects);
	}
	if (pattern != nullptr) {
		fc->patternDestroy(pattern);
	}
	return out;
}

#endif

}  // namespace

std::vector<std::string> normalizedFontFamilies(std::vector<std::string> names)
{
	std::erase_if(names, [](const std::string& name) { return name.empty(); });
	std::stable_sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
		const std::string fa = folded(a);
		const std::string fb = folded(b);
		return fa != fb ? fa < fb : a < b;
	});
	names.erase(std::unique(names.begin(), names.end()), names.end());
	return names;
}

std::vector<std::string> systemFontFamilies()
{
	if (FontCatalogProvider provider = providerOverride().load()) {
		return normalizedFontFamilies(provider());
	}
	return normalizedFontFamilies(operatingSystemFamilies());
}

void setFontCatalogProvider(FontCatalogProvider provider) noexcept
{
	providerOverride().store(provider);
}

OFXGRIP_NAMESPACE_END
