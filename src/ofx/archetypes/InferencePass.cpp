// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/InferencePass.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Digest.hpp>

#include <cmath>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

void InferencePass::setBackend(std::shared_ptr<InferenceBackend> backend)
{
	std::lock_guard<std::mutex> lock(mutex_);
	backend_ = backend ? std::move(backend) : std::make_shared<PassthroughInferenceBackend>();
}

std::shared_ptr<InferenceBackend> InferencePass::backend() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return backend_;
}

void InferencePass::setDiskCacheLimit(std::uint64_t bytes)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (bytes != diskLimit_) {
		diskLimit_ = bytes;
		disk_.reset();
	}
}

std::uint64_t InferencePass::diskCacheLimit() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return disk_ ? disk_->byteLimit() : diskLimit_;
}

void InferencePass::setDiskCache(std::shared_ptr<InferenceDiskCache> cache)
{
	std::lock_guard<std::mutex> lock(mutex_);
	diskLimit_ = cache ? cache->byteLimit() : 0;
	disk_ = std::move(cache);
}

std::shared_ptr<InferenceDiskCache> InferencePass::diskCache() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return disk_;
}

std::shared_ptr<InferenceDiskCache> InferencePass::diskTier(PathService& paths)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (!disk_ && diskLimit_ > 0) {
		disk_ = std::make_shared<InferenceDiskCache>(paths.cacheDirectory() / "inference", diskLimit_);
	}
	return disk_;
}

std::string InferencePass::exactText(const Value& value)
{
	Bytes bytes;
	ByteWriter writer(bytes);
	writeValue(writer, value);
	return hexDigest(sha256(bytes));
}

std::string InferencePass::signature(const RenderSnapshot& snapshot, const InferenceBackend& backend, const std::map<std::string, Value>& parameters)
{
	const RenderInfo& info = snapshot.info();
	std::string out = backend.identifier();
	out += "|" + exactText(Value(info.renderScale.x)) + "x" + exactText(Value(info.renderScale.y));
	if (info.transition) {
		out += "|transition=" + exactText(Value(*info.transition));
	}
	if (info.sourceTime) {
		out += "|sourceTime=" + exactText(Value(*info.sourceTime));
	}
	for (const auto& [key, value] : parameters) {
		out += "|" + key + "=" + exactText(value);
	}
	return out;
}

std::string InferencePass::inputsSignature(const std::map<std::string, InferenceItem>& inputs)
{
	std::string out;
	for (const auto& [key, item] : inputs) {
		out += "|in:" + key + "=";
		out += item.isImage() ? "#" + InferenceDiskCache::key({}, item.image->view()) : exactText(item.value);
	}
	return out;
}

InferencePass::Builder InferencePass::copying(const ImageView& source, std::string inputName)
{
	return [source, name = std::move(inputName)](InferenceRequest& request) {
		auto input = std::make_shared<ImageBuffer>(source.desc);
		if (Error e = input->view().copyFrom(source)) {
			return e;
		}
		request.inputs[name] = InferenceItem(InferenceImage(std::move(input)));
		return Error::none();
	};
}

bool InferencePass::readable(const InputImage* image) noexcept
{
	return image != nullptr && image->connected && !image->isGpu() && image->view.valid();
}

RectI InferencePass::window(const RenderFrame& frame) noexcept
{
	return frame.args.renderWindow.empty() ? frame.output.desc.bounds : frame.args.renderWindow.intersect(frame.output.desc.bounds);
}

Error InferencePass::clear(RenderFrame& frame, const RectI& window)
{
	const ImageView target = frame.output.subView(window);
	if (target.valid()) {
		target.clear();
	}
	return Error::none();
}

Error InferencePass::render(RenderFrame& frame, Run run, LogService& log, PathService& paths)
{
	// Milliframes: two renders of one frame agree, and a fractional time stays distinct.
	const std::int64_t number = static_cast<std::int64_t>(std::llround(frame.args.time * 1000.0));
	const bool caching = cacheEnabled_;
	const std::uint64_t source = caching ? pixelFingerprint(run.source) : 0;
	if (caching) {
		if (InferenceImage stored = cache_.find(number, run.signature, source)) {
			return convertInferenceImage(stored->view(), frame.output, run.window);
		}
	}
	const std::shared_ptr<InferenceDiskCache> disk = caching ? diskTier(paths) : nullptr;
	std::string diskKey;
	if (disk) {
		ImageView key = run.source;
		if (!key.valid()) {
			key = {};
			key.desc = frame.output.desc;
		}
		// A pass without a source can depend on the time alone.
		diskKey = InferenceDiskCache::key(run.source.valid() ? run.signature : run.signature + "|at=" + std::to_string(number), key);
		if (InferenceImage stored = disk->find(diskKey)) {
			cache_.store(number, run.signature, stored, source);
			return convertInferenceImage(stored->view(), frame.output, run.window);
		}
	}
	InferenceRequest request;
	if (Error e = run.build(request)) {
		return e;
	}
	request.parameters = std::move(run.parameters);
	InferenceRunner::Completion keep;
	if (caching) {
		keep = [this, number, source, signature = run.signature, output = run.outputName, disk, diskKey, &log](const Error& error, const InferenceResult& finished) {
			if (!error.ok()) {
				return;
			}
			const InferenceImage image = finished.image(output);
			cache_.store(number, signature, image, source);
			if (disk && image) {
				if (Error e = disk->store(diskKey, image->view())) {
					log.warning("The inference output was not kept on disk: " + e.describe());
				}
			}
		};
	}
	InferenceResult result;
	if (Error e = runner_.run(run.backend, std::move(request), result, [&frame]() { return frame.abortRequested(); }, std::move(keep))) {
		return e;
	}
	const InferenceImage output = result.image(run.outputName);
	if (!output) {
		return Error::make(ErrorCode::Render, "The inference result has no image output").with("output", run.outputName).with("backend", run.backend->identifier());
	}
	return convertInferenceImage(output->view(), frame.output, run.window);
}

OFXGRIP_NAMESPACE_END
