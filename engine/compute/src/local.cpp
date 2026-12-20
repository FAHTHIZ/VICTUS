// SPDX-License-Identifier: Apache-2.0
// Local provider and built-in CPU workloads (ADR-0508).
#include "victus/compute/compute.hpp"
#include "victus/compute/image_qa.hpp"
#include "victus/core/process.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <map>
#include <mutex>
#include <thread>

namespace victus::compute {

namespace {
struct Running {
    std::thread thread;
    std::atomic<bool> cancel{false};
    std::atomic<bool> done{false};
    Status status;
    std::mutex mutex;
};

Status write_result(const fs::Path& out_dir, const Job& job, const std::vector<std::string>& names, const json::Value& metrics,
                    const Status& st, double seconds) {
    json::Value r{json::Object{}};
    r.set("protocol", kWorkerProtocol);
    r.set("job", job.id);
    r.set("workload", job.spec.workload);
    r.set("ok", static_cast<bool>(st));
    json::Value outs{json::Array{}};
    if (st)
        for (const std::string& n : names) {
            auto h = hash_file(out_dir / n);
            if (!h) return h.error();
            std::error_code ec;
            json::Value o{json::Object{}};
            o.set("name", n);
            o.set("hash", *h);
            o.set("size", static_cast<std::uint64_t>(std::filesystem::file_size(out_dir / n, ec)));
            outs.push(std::move(o));
        }
    r.set("outputs", std::move(outs));
    r.set("metrics", metrics);
    if (!st) r.set("error", st.error().message);
    r.set("seconds", seconds);
    return fs::write_text_atomic(out_dir / "result.json", json::stringify(r));
}
} // namespace

struct LocalProvider::Impl {
    std::uint32_t max_concurrent{1};
    std::map<std::string, WorkloadFn> workloads;
    std::mutex mutex;
    std::map<std::string, std::unique_ptr<Running>> running;
};

LocalProvider::LocalProvider(std::uint32_t max_concurrent) : impl_(std::make_unique<Impl>()) {
    impl_->max_concurrent = std::max<std::uint32_t>(1, max_concurrent);
}

LocalProvider::~LocalProvider() {
    std::lock_guard lock(impl_->mutex);
    for (auto& [id, r] : impl_->running) {
        r->cancel = true;
        if (r->thread.joinable()) r->thread.join();
    }
}

void LocalProvider::register_workload(std::string name, WorkloadFn fn) { impl_->workloads[std::move(name)] = std::move(fn); }

Capabilities LocalProvider::capabilities(bool) {
    Capabilities c;
    c.provider = "local";
    c.available = true;
    c.reason = "this machine";
    c.max_concurrent = impl_->max_concurrent;
    std::lock_guard lock(impl_->mutex);
    for (auto& [id, r] : impl_->running)
        if (!r->done) ++c.running;
    for (auto& [name, fn] : impl_->workloads) c.workloads.push_back(name);
    return c; // local CUDA is not used by the built-in workloads, so none is reported
}

Result<std::string> LocalProvider::submit(const Job& job, const JobStore& store) {
    std::lock_guard lock(impl_->mutex);
    const auto fn = impl_->workloads.find(job.spec.workload);
    if (fn == impl_->workloads.end()) return make_error(ErrorCode::Unsupported, "local: no workload " + job.spec.workload);
    std::uint32_t busy = 0;
    for (auto& [id, r] : impl_->running)
        if (!r->done) ++busy;
    if (busy >= impl_->max_concurrent) return make_error(ErrorCode::Pending, "local: all workers are busy");
    if (auto old = impl_->running.find(job.id); old != impl_->running.end()) {
        if (!old->second->done) return job.id;
        if (old->second->thread.joinable()) old->second->thread.join();
        impl_->running.erase(old);
    }
    auto r = std::make_unique<Running>();
    Running* rp = r.get();
    const fs::Path out = store.outputs_dir(job.id), in = store.inputs_dir(job.id);
    std::error_code ec;
    std::filesystem::remove_all(out, ec);
    std::filesystem::create_directories(out, ec);
    rp->thread = std::thread([rp, job, out, in, fnc = fn->second, store_copy = store] {
        json::Value metrics{json::Object{}};
        std::vector<std::string> names;
        const auto t0 = std::chrono::steady_clock::now();
        WorkloadContext ctx{job, in, out, rp->cancel, [&](std::string_view m) { store_copy.append_log(job.id, m); }, metrics};
        Status st = fnc(ctx);
        if (st && rp->cancel) st = make_error(ErrorCode::Cancelled, "cancelled");
        if (st) {
            std::error_code dir_ec;
            for (std::filesystem::directory_iterator it(out, dir_ec), end; !dir_ec && it != end; it.increment(dir_ec))
                if (it->is_regular_file() && it->path().filename() != "result.json") names.push_back(it->path().filename().string());
        }
        std::sort(names.begin(), names.end());
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        Status wr = write_result(out, job, names, metrics, st, secs);
        std::lock_guard l(rp->mutex);
        rp->status = st ? wr : st;
        rp->done = true;
    });
    impl_->running[job.id] = std::move(r);
    return job.id;
}

Result<PollResult> LocalProvider::poll(const Job& job, const JobStore&) {
    std::lock_guard lock(impl_->mutex);
    auto it = impl_->running.find(job.id);
    if (it == impl_->running.end())
        return PollResult{JobState::Failed, "local: the job is not running in this process (Studio or the CLI restarted)", true};
    Running& r = *it->second;
    if (!r.done) return PollResult{JobState::Running, {}, false};
    if (r.thread.joinable()) r.thread.join();
    std::lock_guard l(r.mutex);
    if (r.status) return PollResult{JobState::Succeeded, {}, false};
    return PollResult{r.status.error().code == ErrorCode::Cancelled ? JobState::Cancelled : JobState::Failed, r.status.error().message, false};
}

Status LocalProvider::cancel(const Job& job) {
    std::lock_guard lock(impl_->mutex);
    if (auto it = impl_->running.find(job.id); it != impl_->running.end()) it->second->cancel = true;
    return {};
}

Status LocalProvider::fetch(const Job&, const JobStore&) { return {}; } // outputs are written in place

// ---------------------------------------------------------------------------------------------
namespace {
Status probe(WorkloadContext& ctx) {
    json::Value r{json::Object{}};
    r.set("provider", "local");
    r.set("cpus", static_cast<std::uint32_t>(std::thread::hardware_concurrency()));
#if defined(_WIN32)
    r.set("os", "windows");
#elif defined(__APPLE__)
    r.set("os", "macos");
#elif defined(__ANDROID__)
    r.set("os", "android");
#else
    r.set("os", "linux");
#endif
    json::Value gpus{json::Array{}};
    if (auto smi = process::find_executable("nvidia-smi"); smi) {
        process::LaunchOptions lo;
        lo.args = {smi.value(), "--query-gpu=name,memory.total", "--format=csv,noheader,nounits"};
        lo.discard_stderr = true;
        if (auto child = process::ChildProcess::spawn(lo); child) {
            (*child)->close_stdin();
            while (true) {
                auto line = (*child)->read_line(5000);
                if (!line || !line->has_value()) break;
                const std::string& l = **line;
                const auto comma = l.rfind(',');
                json::Value g{json::Object{}};
                g.set("name", l.substr(0, comma));
                g.set("vram_mb", comma == std::string::npos ? 0 : std::atoi(l.c_str() + comma + 1));
                gpus.push(std::move(g));
            }
        }
    }
    r.set("gpus", gpus);
    ctx.metrics.set("gpus", gpus);
    return fs::write_text_atomic(ctx.outputs / "probe.json", json::stringify(r));
}

Result<Image> load_image(const fs::Path& p) {
    auto bytes = fs::read_binary(p, 512ull << 20);
    if (!bytes) return bytes.error();
    return decode_image(*bytes);
}

// CPU fallback for texture.upscale: bicubic, never AI. The metrics say so ("method": "bicubic")
// so tools never present it as a super-resolution result.
Status upscale_bicubic(WorkloadContext& ctx) {
    const int scale = static_cast<int>(ctx.job.spec.params["scale"].as_int(4));
    if (scale != 2 && scale != 4) return make_error(ErrorCode::InvalidArgument, "texture.upscale: scale must be 2 or 4");
    ctx.metrics.set("method", "bicubic");
    ctx.metrics.set("devices", json::Value{json::Array{json::Value{"cpu"}}});
    json::Value images{json::Array{}};
    for (const JobInput& in : ctx.job.spec.inputs) {
        if (ctx.cancel) return make_error(ErrorCode::Cancelled, "cancelled");
        const auto t0 = std::chrono::steady_clock::now();
        auto img = load_image(ctx.inputs / in.name);
        if (!img) return img.error();
        const Image up = resize_bicubic(*img, img->width * static_cast<std::uint32_t>(scale), img->height * static_cast<std::uint32_t>(scale));
        const std::string out_name = std::format("{}_x{}.png", fs::Path(in.name).stem().string(), scale);
        const auto png = encode_png(up);
        if (auto st = fs::write_atomic(ctx.outputs / out_name, png); !st) return st;
        auto back = compare(*img, resize_box(up, img->width, img->height));
        json::Value rec{json::Object{}};
        rec.set("source", in.name);
        rec.set("output", out_name);
        rec.set("device", "cpu");
        rec.set("seconds", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        rec.set("consistency_ssim", back ? back->ssim : 0.0);
        rec.set("consistency_psnr", back ? back->psnr : 0.0);
        rec.set("accepted", true);
        images.push(std::move(rec));
        ctx.log(std::format("{}: bicubic x{} on the CPU", in.name, scale));
    }
    ctx.metrics.set("images", images);
    ctx.metrics.set("rejected", 0);
    return {};
}

// image.compare: inputs "a" and "b" (any names; the first two inputs), writes compare.json and
// diff.png.
Status image_compare(WorkloadContext& ctx) {
    if (ctx.job.spec.inputs.size() != 2) return make_error(ErrorCode::InvalidArgument, "image.compare needs exactly two inputs");
    auto a = load_image(ctx.inputs / ctx.job.spec.inputs[0].name);
    if (!a) return a.error();
    auto b = load_image(ctx.inputs / ctx.job.spec.inputs[1].name);
    if (!b) return b.error();
    const Image bb = (b->width == a->width && b->height == a->height) ? *b : resize_box(*b, a->width, a->height);
    auto s = compare(*a, bb, static_cast<int>(ctx.job.spec.params["threshold"].as_int(8)));
    if (!s) return s.error();
    json::Value r{json::Object{}};
    r.set("ssim", s->ssim);
    r.set("psnr", s->psnr);
    r.set("max_abs", s->max_abs);
    r.set("changed", s->changed);
    r.set("resized", b->width != a->width || b->height != a->height);
    ctx.metrics.set("compare", r);
    auto d = difference_image(*a, bb);
    if (!d) return d.error();
    if (auto st = fs::write_atomic(ctx.outputs / "diff.png", encode_png(*d)); !st) return st;
    return fs::write_text_atomic(ctx.outputs / "compare.json", json::stringify(r));
}
} // namespace

void register_builtin_workloads(LocalProvider& local) {
    local.register_workload("probe", probe);
    local.register_workload("texture.upscale", upscale_bicubic);
    local.register_workload("image.compare", image_compare);
}

} // namespace victus::compute
