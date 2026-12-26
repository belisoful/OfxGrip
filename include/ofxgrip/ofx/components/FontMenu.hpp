// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FontMenu.hpp
	@brief A menu of the installed font families.

	Introduced in OfxGrip 0.5.0. A snapshot holds the family's name under the menu's identifier, for
	`TextStyle::family`. A project keeps the name, so the menu finds the family again on a machine
	whose list differs. A host with string choices keeps it in the menu itself. On any other host a
	hidden string beside the menu keeps it (`fontFamilyParameter`).

	- A family the machine lacks → the menu stays where it is, and the project keeps the name.
	- A family whose name a host could not show as it is → left out of the menu.
	- A machine that lists no fonts → the menu holds the default family alone.
*/
#pragma once

#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/components/Priority.hpp>
#include <ofxgrip/ofx/effect/ParamDeclaration.hpp>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

struct FontMenuOptions {
	std::string parameter{"font"};
	std::string label{"Font"};
	/*! The family a new instance starts with. The first of the menu where the machine lacks it. */
	std::string family{};
	GroupParam parent{};
	/*! The menu's identifier, or none for one the framework assigns. */
	ParameterId id{kParameterIdNone};
};

/*! The name of the hidden string that keeps a font menu's family. */
std::string fontFamilyParameter(std::string_view menu);

class FontMenu : public Component {
public:
	explicit FontMenu(FontMenuOptions options = {}) : options_(std::move(options)) {}

	/*! The family the user picked, or an empty name. */
	std::string family(const RenderSnapshot& snapshot) const { return snapshot.string(menu_.id); }
	const ParamHandle& menu() const noexcept { return menu_; }

	/*! First, so the other components read the family's name. */
	int priority() const noexcept override { return kPriorityFirst; }
	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;
	void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) override;

private:
	Error storeFamily(ImageEffect& effect);

	FontMenuOptions options_;
	ParamHandle menu_;
	/*! The hidden string, or an empty handle where the menu keeps the name. */
	ParamHandle stored_;
	/*! The entries of the host's menu. */
	std::vector<std::string> families_;
};

OFXGRIP_NAMESPACE_END
