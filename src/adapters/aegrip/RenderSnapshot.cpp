// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/RenderSnapshot.hpp>

#include <ofxgrip/core/Codec.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

[[noreturn]] void misuse(std::string why)
{
	throw OfxGripException(Error::make(ErrorCode::Render, "The effect failed.", std::move(why)));
}

}  // namespace

const ParamValue& RenderSnapshot::valueOf(ParameterId id) const
{
	const auto found = values_.find(id);
	if (found == values_.end()) {
		misuse("the parameter " + std::to_string(id) + " has no value");
	}
	return found->second;
}

const Value& RenderSnapshot::plain(ParameterId id) const
{
	return valueOf(id).value;
}

const void* RenderSnapshot::arbitrary(ParameterId id, TypeKey key) const
{
	const auto found = values_.find(id);
	const ParamSpec* spec = params_ == nullptr ? nullptr : params_->find(id);
	if (found == values_.end() || spec == nullptr || spec->arbitrary == nullptr || spec->arbitrary->key() != key) {
		misuse("the parameter " + std::to_string(id) + " does not hold this arbitrary type");
	}
	return found->second.arbitrary.get();
}

const std::string& RenderSnapshot::entry(PopupParam popup) const
{
	const int index = value(popup);
	return params_->find(popup.id)->entry(index)->key;
}

const PathData& RenderSnapshot::path(PathParam path) const
{
	const auto found = paths_.find(path.id);
	if (found == paths_.end()) {
		misuse("the parameter " + std::to_string(path.id) + " is no path parameter");
	}
	return found->second;
}

const void* RenderSnapshot::sequence(TypeKey key) const
{
	if (sequenceType_ == nullptr || sequenceType_->key() != key) {
		misuse("the sequence data is of another type than the descriptor declares");
	}
	return sequence_.get();
}

const void* RenderSnapshot::keptValue(TypeKey key) const
{
	const auto found = kept_.find(key);
	if (found == kept_.end()) {
		misuse("preRender kept no value of this type");
	}
	return found->second.get();
}

const LayerCheckout* RenderSnapshot::layer(LayerRequest request) const noexcept
{
	for (const LayerCheckout& checkout : layers_) {
		if (checkout.request == request) {
			return &checkout;
		}
	}
	return nullptr;
}

Sha256Digest RenderSnapshot::digest(std::initializer_list<ParameterId> ids) const
{
	Bytes bytes;
	ByteWriter writer(bytes);
	for (const ParameterId id : ids) {
		const auto found = values_.find(id);
		if (found == values_.end()) {
			misuse("the parameter " + std::to_string(id) + " has no value");
		}
		writer.u32(id);
		if (found->second.arbitrary != nullptr) {
			writer.bytes(params_->find(id)->arbitrary->flatten(found->second.arbitrary.get()));
		} else {
			writeValue(writer, found->second.value);
		}
	}
	return sha256(bytes);
}

OFXGRIP_AEGRIP_NAMESPACE_END
