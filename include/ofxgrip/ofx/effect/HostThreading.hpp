// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostThreading.hpp
	@brief Parallel work on the host's multithread suite or on the plug-in's own pool.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/api/Suites.hpp>

#include <functional>

OFXGRIP_NAMESPACE_BEGIN

/*! Uses the host's suite unless the profile says it is a stub (Q-RESOLVE-003) or missing
    (Q-OFX-ANY-013). Keeps references to both arguments. */
class HostThreading final : public ThreadingService {
public:
	HostThreading(const Suites& suites, const HostProfile& profile) : suites_(suites), profile_(profile) {}
	unsigned cpuCount() override;
	Error parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work) override;
	bool isSpawnedThread() override;

private:
	bool useHostSuite() const;
	const Suites& suites_;
	const HostProfile& profile_;
};

OFXGRIP_NAMESPACE_END
