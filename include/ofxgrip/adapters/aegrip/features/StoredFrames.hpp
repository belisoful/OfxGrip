// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  StoredFrames.hpp
	@brief The records per frame that a feature saves in an effect's keyed data.

	Introduced in OfxGrip 0.5.0. A large record goes to a file in the plug-in's cache folder, and the project
	keeps its name. A project that opens on another machine lacks those records.

	@discussion The keyed data follows undo, so each stored set names files of its own. Undo of an analysis
	then finds the files of the one before it. The files stay in the cache folder until the user or the
	system clears it. A feature that can make its records again also calls `removeOlderThan`.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/InstanceState.hpp>
#include <ofxgrip/core/FrameData.hpp>
#include <ofxgrip/core/Services.hpp>

#include <chrono>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

using ofxgrip::FrameData;
using ofxgrip::PathService;

/*! The sets saved under one key. Safe on several threads at once. */
class StoredFrames {
public:
	/*! `folder` is the folder for large records inside the cache folder. */
	StoredFrames(std::string key, std::shared_ptr<PathService> paths, std::string folder) : key_(std::move(key)), paths_(std::move(paths)), folder_(std::move(folder)) {}

	const std::string& key() const noexcept { return key_; }
	/*! The set in an effect's keyed data, or null for none and for one this version cannot read. Renders ask
	    for the same set again and again, so the last few stay decoded. */
	std::shared_ptr<const FrameData> in(const InstanceState& state) const;
	std::shared_ptr<const FrameData> read(std::span<const std::uint8_t> bytes) const;
	/*! An empty set that writes its large records under a new name. */
	FrameData make() const;
	/*! A copy that writes its large records under a new name. A record whose file is gone is left out. */
	FrameData copy(const FrameData& from) const;
	/*! Removes the files for large records that were written longer ago than `age`. A project that names one
	    reads its record as missing. */
	void removeOlderThan(std::chrono::hours age) const;
	/*! The bytes to save. */
	static Bytes encode(FrameData& data) { return data.encode(); }

private:
	static constexpr std::size_t kMostDecoded = 8;
	std::string key_;
	std::shared_ptr<PathService> paths_;
	std::string folder_;
	mutable std::mutex mutex_;
	mutable std::deque<std::pair<Bytes, std::shared_ptr<const FrameData>>> decoded_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
