// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/features/Space.hpp>

#include "../EffectAdapter.hpp"
#include "AppliedBakes.hpp"
#include "PremultipliedFrame.hpp"

#include <ofxgrip/adapters/aegrip/SystemServices.hpp>

#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

using Form = SceneParameter::Form;

/*! The request that asks for a layer's extent and no pixels counts from here. */
constexpr int kFirstProbe = 1'000'000;

/*! AEGrip's checkbox for the composition has the first identifier. */
constexpr ParameterId kReservedIds = 1;

/*! The disk IDs. A group takes one for its start and one for its end. */
std::map<std::string, ParameterId, std::less<>> numbered(const std::vector<SceneParameter>& list, ParameterId first)
{
	std::map<std::string, ParameterId, std::less<>> ids;
	first += kReservedIds;
	for (const SceneParameter& each : list) {
		ids.emplace(each.key, first);
		first += each.form == Form::Group ? 2 : 1;
	}
	return ids;
}

std::vector<VisibilityRule> rulesOf(const std::vector<SceneParameter>& list, const std::map<std::string, ParameterId, std::less<>>& ids)
{
	std::vector<VisibilityRule> rules;
	for (const SceneParameter& each : list) {
		if (!each.visibleWhen.empty()) {
			rules.push_back({ids.at(each.key), each.visibleWhen, {}});
		}
	}
	return rules;
}

void declareOne(ParamDeclarations& params, ParameterId id, const SceneParameter& each)
{
	switch (each.form) {
	case Form::Number:
		params.floatSlider(id, each.label).range(each.minimum, each.maximum).slider(each.shownMinimum, each.shownMaximum).precision(each.shownMinimum > 0 && each.shownMinimum < 0.01 ? 4 : 2).defaultValue(each.value).key(each.key);
		return;
	case Form::Angle:
		params.angle(id, each.label).defaultValue(each.value).key(each.key);
		return;
	case Form::Color:
		params.color(id, each.label).defaultValue(RGB{each.value, each.value, each.value}).key(each.key);
		return;
	case Form::Menu: {
		std::vector<PopupEntry> entries;
		for (const auto& [key, label] : kSceneLightKinds) {
			entries.push_back({std::string(key), std::string(label)});
		}
		params.popup(id, each.label, std::move(entries)).key(each.key);
		return;
	}
	case Form::Group:
		return;
	}
}

}  // namespace

struct Space::Applied : AppliedComponents<SpaceStage> {};

/*! The stage of one applied effect. It puts the scene into the snapshots, where OfxGrip's stage reads it. */
class Space::Keeper final : public Component {
public:
	explicit Keeper(const Space& feature) : feature_(feature) {}
	/*! After the bake, whose steps the engine keeps. */
	int priority() const noexcept override { return SimulationBake::kPriority + 1; }
	Error created(ImageEffect& effect) override
	{
		const std::shared_ptr<const InstanceIds> ids = static_cast<EffectAdapter&>(effect).ids();
		if (feature_.options_.bakes != nullptr) {
			bake_ = feature_.options_.bakes->applied_->of(ids);
		}
		std::unique_ptr<SceneEngine> engine = feature_.options_.engine ? feature_.options_.engine() : nullptr;
		if (engine != nullptr && bake_ != nullptr) {
			engine->installSimulationStore(bake_->store());
		}
		// The engine uses the bake until it ends.
		stage_ = std::shared_ptr<SpaceStage>(new SpaceStage(), [bake = bake_](SpaceStage* stage) { delete stage; });
		stage_->setDrawsLayer(feature_.options_.drawsLayer);
		stage_->setSimulationPreroll(feature_.options_.simulationPreroll);
		stage_->setEngine(std::move(engine));
		feature_.applied_->add(ids, stage_);
		return Error::none();
	}
	void destroyed(ImageEffect&) noexcept override { feature_.applied_->remove(stage_); }
	void buildSnapshot(ImageEffect& effect, ofxgrip::RenderSnapshotBuilder& builder) override
	{
		SceneSnapshot scene;
		if (Error error = captureScene(sourceOf(static_cast<EffectAdapter&>(effect)), builder.info().time, builder.info().frameRate, scene)) {
			effect.host().log().warning("The scene parameters could not be read: " + error.describe());
			return;
		}
		builder.setExtra(std::string(ofxgrip::SceneCapture::kSnapshotKey), scene.encode());
	}

private:
	/*! `captureScene` asks for a place as one value, and the parameters are its three sliders. */
	SceneSource sourceOf(EffectAdapter& effect) const
	{
		const auto& ids = feature_.ids_;
		SceneSource source;
		source.has = [&ids](const std::string& name) { return ids.count(name) != 0 || ids.count(name + "X") != 0; };
		source.read = [&ids, &effect](const std::string& name, Time time, Value& out) {
			const auto read = [&](const std::string& key, Value& value) {
				ParamValue found;
				Error error = effect.readFrame(*effect.declaration().params().find(ids.find(key)->second), time, found);
				value = std::move(found.value);
				return error;
			};
			if (ids.count(name) == 0) {
				Point3D place;
				for (const auto& [axis, into] : {std::pair{"X", &place.x}, std::pair{"Y", &place.y}, std::pair{"Z", &place.z}}) {
					Value value;
					if (Error error = read(name + axis, value)) {
						return error;
					}
					*into = value.toDouble();
				}
				out = Value(place);
				return Error::none();
			}
			if (Error error = read(name, out)) {
				return error;
			}
			if (name.ends_with("Kind")) {
				// The adapter counts the entries of a menu from 1.
				out = Value(out.toInt() - 1);
			} else if (name == sceneParameterKey("roll")) {
				// The adapter counts an angle clockwise.
				out = Value(-out.toDouble());
			}
			return Error::none();
		};
		return source;
	}

	const Space& feature_;
	std::shared_ptr<SimulationBake> bake_;
	std::shared_ptr<SpaceStage> stage_;
};

Space::Space(SpaceOptions options) : options_(std::move(options)), list_(sceneParameters(options_.lightCount)), ids_(numbered(list_, options_.firstId)), visibility_(rulesOf(list_, ids_)), applied_(std::make_unique<Applied>()) {}

Space::~Space() = default;

ParameterId Space::parameterCount(unsigned lightCount)
{
	ParameterId count = kReservedIds;
	for (const SceneParameter& each : sceneParameters(lightCount)) {
		count += each.form == Form::Group ? 2 : 1;
	}
	return count;
}

void Space::declare(ParamDeclarations& params)
{
	for (std::size_t i = 0; i < list_.size(); ++i) {
		const ParameterId id = ids_.at(list_[i].key);
		if (list_[i].form != Form::Group) {
			declareOne(params, id, list_[i]);
			continue;
		}
		params.topic(id, id + 1, list_[i].label, [&] {
			for (; i + 1 < list_.size() && list_[i + 1].form != Form::Group; ++i) {
				declareOne(params, ids_.at(list_[i + 1].key), list_[i + 1]);
			}
		}, true);
	}
}

void Space::setup(EffectDescriptor& descriptor)
{
	visibility_.setup(descriptor);
	descriptor.readsOtherTimes = true;
	// Particles move while every parameter stands still.
	descriptor.variesOverTime = true;
	descriptor.rendersOnGpu = descriptor.rendersOnGpu && !options_.engine;
	descriptor.gpuRenderers.push_back(&SpaceStage::runsOn);
	descriptor.components.push_back([this](ContextDescriptor& context) { static_cast<void>(context.add<Keeper>(*this)); });
}

std::shared_ptr<SpaceStage> Space::stage(const std::string& instanceId) const
{
	std::shared_ptr<SpaceStage> found = applied_->find(instanceId);
	return found != nullptr ? found : std::make_shared<SpaceStage>();
}

Error Space::request(PreRender& pre, std::optional<LayerRequest> source) const
{
	const RenderInfo& info = pre.info();
	pre.setResult(pre.requested().intersect(info.layerRect()), info.layerRect());
	if (source) {
		// A camera can show any part of the layer in any part of the output.
		pre.request(*source, pre.request({kFirstProbe + source->number}, {}).largest);
	}
	const ofxgrip::RenderSnapshot* native = pre.native();
	pre.keep(native == nullptr ? SceneSnapshot{} : ofxgrip::sceneFrom(*native).value_or(SceneSnapshot{}));
	return Error::none();
}

Error Space::render(const RenderFrame& frame, std::optional<LayerRequest> source, const SpaceStage::Particles& particles) const
{
	std::optional<std::string> simulation;
	if (options_.simulation) {
		simulation = options_.simulation(frame.snapshot());
	}
	const auto none = [](const SceneSnapshot&, std::vector<ParticleSprite>&) { return Error::none(); };
	return renderPremultiplied(frame, source, {}, [&](ofxgrip::RenderFrame& native) {
		return stage(frame)->render(native, frame.log(), particles ? particles : SpaceStage::Particles(none), std::move(simulation));
	});
}

OFXGRIP_AEGRIP_NAMESPACE_END
