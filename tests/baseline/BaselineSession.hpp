// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  BaselineSession.hpp
	@brief Drives one test plug-in through the mini host under one host profile and writes what
	       happens into a `Record`.

	A step runs one host action or a short group of them. Its section holds the host's actions
	and the plug-in's events in the order they happen, then the parameter properties and values
	that changed. An event shows as `> name` when the first observer sees it and `< name` when
	the last one does. One line without a mark means nothing happened in between and no observer
	changed it. A `>` with no `<` means an observer vetoed the event.
*/
#pragma once

#include "BaselineRecord.hpp"

#include <ofxgrip/ofx/Plugin.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace ofxgrip::baseline {

/*! The ordered log of the running session. Test plug-ins write to it through `note`. */
class Tap {
public:
	static Tap& shared();
	/*! Subscribes both ends of every event's delivery on a bus. */
	std::vector<Subscription> attach(EventBus& bus);
	/*! Adds a line from a test plug-in. */
	void note(const std::string& line);
	void setHost(minihost::MiniHost* host);
	void setKeys(std::map<ParameterId, std::string> keys);
	std::vector<std::string> take();

private:
	void see(const Event& event, bool first);
	void pullHostActions();
	std::string describe(const Event& event) const;
	std::string keyOf(ParameterId id) const;

	std::recursive_mutex mutex_;
	minihost::MiniHost* host_{nullptr};
	std::map<ParameterId, std::string> keys_;
	std::vector<std::string> lines_;
};

/*! An effect class whose instance bus the tap observes from its construction. */
template <typename E>
class Tapped final : public E {
public:
	Tapped() : subscriptions_(Tap::shared().attach(this->bus())) {}

private:
	std::vector<Subscription> subscriptions_;
};

class Session;

/*! A test plug-in and how to drive it. */
struct BaselinePlugin {
	std::string name;
	std::function<std::unique_ptr<EffectFactory>()> make;
	std::string context{"OfxImageEffectContextFilter"};
	std::string language{"en"};
	/*! Parameters the generic edits leave alone: menus whose rows open a URL or a folder, and
	    buttons that draw a random number. */
	std::set<std::string> unedited;
	/*! The build and the machine decide the GPU paths, so the record leaves them out. */
	bool machineDecidesGpu{false};
	/*! The plug-in's own steps, after the generic edits and before the renders. */
	std::function<void(Session&)> steps;
	/*! The render depths beside float. */
	std::vector<BitDepth> depths;
	int width{16};
	int height{9};
};

/*! Each parameter's properties and value, as record text. */
using ParameterState = std::map<std::string, std::map<std::string, std::string>>;

class Session {
public:
	Session(const BaselinePlugin& plugin, const std::string& profile, const minihost::HostOptions& options, Record& record);
	~Session();
	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;

	/*! Runs the whole session. Fails the running test when the plug-in does not load. */
	void run();

	void step(const std::string& title, const std::function<void(std::vector<std::string>& lines)>& work);
	/*! Edits a parameter as a user does: the host stores the value, then reports the change
	    between the begin and end actions. */
	void edit(const std::string& name, const std::vector<double>& value);
	void edit(const std::string& name, const std::string& value);
	void click(const std::string& name);
	void render(const std::string& title, const minihost::RenderRequest& request);

	minihost::Instance& instance() { return *instance_; }
	Effect& effect();
	Record& record() { return record_; }
	const minihost::HostOptions& options() const { return options_; }
	/*! The project file the session opens near its end. */
	std::filesystem::path projectFile() const;
	/*! The parameters the first instance saved, in the project file's form. */
	const std::string& savedProject() const { return savedProject_; }

private:
	void describe();
	void create();
	void editEveryParameter();
	void geometry();
	void renders();
	void persist();
	void openSavedProject();
	void changeOf(const std::string& name);
	ParameterState parameters();
	std::string projectText();
	std::map<std::string, std::string> withoutMachineProperties(std::map<std::string, std::string> props) const;

	const BaselinePlugin& plugin_;
	std::string profile_;
	minihost::HostOptions options_;
	Record& record_;
	int index_{-1};
	std::vector<Subscription> describeTap_;
	std::unique_ptr<minihost::MiniHost> host_;
	std::unique_ptr<minihost::Instance> instance_;
	ParameterState before_;
	std::string savedProject_;
};

/*! Every test plug-in. */
const std::vector<BaselinePlugin>& baselinePlugins();

}  // namespace ofxgrip::baseline
