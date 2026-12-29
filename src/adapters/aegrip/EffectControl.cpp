// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/EffectControl.hpp>

#include <algorithm>
#include <set>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr double kDegreesPerRadian = 57.295779513082320877;

/*! The host of an event. It reports the first write of each parameter before it passes the write on. A write
    of the instance state is the framework's and does not count. */
class ReportingHost final : public ParamHost {
public:
	explicit ReportingHost(ControlHost& control) : control_(control), host_(control.params()) {}
	const HostProfile& profile() const noexcept override { return host_.profile(); }
	LayerGrid grid() const override { return host_.grid(); }
	Error readCurrent(const ParamSpec& spec, ParamValue& out) override { return host_.readCurrent(spec, out); }
	Error write(const ParamSpec& spec, const ParamValue& value) override
	{
		const Error refused = report(spec);
		return refused ? refused : host_.write(spec, value);
	}
	Error editKeys(const ParamSpec& spec, const ParamKeyEdit& edit) override
	{
		const Error refused = report(spec);
		return refused ? refused : host_.editKeys(spec, edit);
	}
	Error setHidden(const ParamSpec& spec, bool hidden) override { return host_.setHidden(spec, hidden); }
	Error setEnabled(const ParamSpec& spec, bool enabled) override { return host_.setEnabled(spec, enabled); }
	Error setName(const ParamSpec& spec, const std::string& name) override { return host_.setName(spec, name); }
	Error setEntries(const ParamSpec& spec, const std::vector<PopupEntry>& entries) override { return host_.setEntries(spec, entries); }
	Error readAt(const ParamSpec& spec, HostTime time, ParamValue& out) override { return host_.readAt(spec, time, out); }
	Result<std::vector<HostTime>> keyTimes(const ParamSpec& spec) override { return host_.keyTimes(spec); }
	HostTime currentTime() const override { return host_.currentTime(); }
	Rational frameRate() const override { return host_.frameRate(); }
	HostTime duration() const override { return host_.duration(); }
	double pixelAspect() const override { return host_.pixelAspect(); }
	void showMessage(std::string text) override { host_.showMessage(std::move(text)); }
	Error readInput(HostTime time, const InputUse& use) override { return host_.readInput(time, use); }
	std::unique_ptr<ProgressDialog> startProgress(const std::string& title) override { return host_.startProgress(title); }
	Error movePlayhead(HostTime time) override { return host_.movePlayhead(time); }
	Result<std::vector<HostTime>> effectStarts() override { return host_.effectStarts(); }
	Result<std::optional<RGB>> pickColor(const std::string& title, const RGB& start) override { return host_.pickColor(title, start); }
	ImageEffect* native() const noexcept override { return host_.native(); }

private:
	Error report(const ParamSpec& spec)
	{
		if (spec.id != kParameterIdInstanceState && reported_.insert(spec.id).second) {
			if (Error error = control_.controlWrites(spec.id)) {
				reported_.erase(spec.id);
				return error;
			}
		}
		return Error::none();
	}
	ControlHost& control_;
	ParamHost& host_;
	std::set<ParameterId> reported_;
};

}  // namespace

UiParameters::~UiParameters() = default;

UiParameters::UserEvent::UserEvent(UiParameters& params) : params_(params), outermost_(params.event_ == nullptr)
{
	if (outermost_) {
		params_.event_ = std::make_unique<ReportingHost>(params_.host_);
	}
}

UiParameters::UserEvent::~UserEvent()
{
	if (outermost_) {
		params_.event_ = nullptr;
	}
}

const ParamSpec* UiParameters::find(ParameterId id, std::initializer_list<ParamType> types) const noexcept
{
	const ParamSpec* spec = params_.find(id);
	return spec != nullptr && std::find(types.begin(), types.end(), spec->type) != types.end() ? spec : nullptr;
}

bool UiParameters::getPoint(ParameterId id, Time, Point2D& out)
{
	if (find(id, {ParamType::Point}) == nullptr) {
		return false;
	}
	out = host_.params().grid().toCanonical(value(PointParam{id}));
	return true;
}

bool UiParameters::setPoint(ParameterId id, Time, const Point2D& value)
{
	return find(id, {ParamType::Point}) != nullptr && set(PointParam{id}, host_.params().grid().fromCanonical(value)).ok();
}

bool UiParameters::getNumber(ParameterId id, Time, double& out)
{
	const ParamSpec* spec = find(id, {ParamType::FloatSlider, ParamType::Angle, ParamType::Checkbox, ParamType::Popup});
	if (spec == nullptr) {
		return false;
	}
	switch (spec->type) {
	case ParamType::Angle:
		out = -value(AngleParam{id}) / kDegreesPerRadian;
		break;
	case ParamType::Checkbox:
		out = value(CheckboxParam{id}) ? 1 : 0;
		break;
	case ParamType::Popup:
		out = value(PopupParam{id});
		break;
	default:
		out = value(FloatSliderParam{id});
		break;
	}
	return true;
}

bool UiParameters::setNumber(ParameterId id, Time, double value)
{
	const ParamSpec* spec = find(id, {ParamType::FloatSlider, ParamType::Angle, ParamType::Checkbox, ParamType::Popup});
	if (spec == nullptr) {
		return false;
	}
	switch (spec->type) {
	case ParamType::Angle:
		return set(AngleParam{id}, -value * kDegreesPerRadian).ok();
	case ParamType::Checkbox:
		return set(CheckboxParam{id}, value != 0).ok();
	case ParamType::Popup:
		return set(PopupParam{id}, static_cast<int>(value)).ok();
	default:
		return set(FloatSliderParam{id}, value).ok();
	}
}

bool UiParameters::hostDrawsHandle(ParameterId id)
{
	return panel_ == ControlPanel::Composition && find(id, {ParamType::Point}) != nullptr;
}

Error UiParameters::refusal() const
{
	return isWritable() ? Error::none() : Error::make(ErrorCode::WrongPhase, "The value cannot change now.", "a control changes a value outside a click, a drag, or a key event");
}

Result<std::optional<RGB>> UiParameters::pickColor(const std::string& title, const RGB& start)
{
	if (Error error = refusal()) {
		return error;
	}
	return event_->pickColor(title, start);
}

ParamWriter UiParameters::writer() const
{
	if (Error error = refusal()) {
		throw OfxGripException(std::move(error));
	}
	return {params_, *event_};
}

Instance& UiParameters::editInstance()
{
	if (Error error = refusal()) {
		throw OfxGripException(std::move(error));
	}
	return host_.editInstance();
}

Cursor EffectControl::cursor(const Point2D& canvasPoint, OverlayModifiers, const OverlayGeometry& geometry)
{
	return hitTest(canvasPoint, geometry) != 0 ? Cursor::Finger : Cursor::Host;
}

OFXGRIP_AEGRIP_NAMESPACE_END
