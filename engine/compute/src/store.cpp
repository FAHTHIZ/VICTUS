// SPDX-License-Identifier: Apache-2.0
// Persistent job store: one directory per job (ADR-0508).
#include "victus/compute/compute.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <mutex>

namespace victus::compute {
namespace {
std::int64_t now_unix() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
std::mutex g_log_mutex;
} // namespace

JobStore::JobStore(fs::Path root) : root_(std::move(root)) {}

Result<Job> JobStore::create(const JobSpec& spec) {
    if (spec.workload.empty()) return make_error(ErrorCode::InvalidArgument, "compute: a job needs a workload");
    const std::string id = job_id(spec);
    if (auto existing = load(id); existing) {
        Job j = std::move(*existing);
        // Scheduling preferences may change between requests without changing the job.
        j.spec.priority = spec.priority;
        j.spec.label = spec.label.empty() ? j.spec.label : spec.label;
        j.spec.provider = spec.provider;
        j.spec.allow_local_fallback = spec.allow_local_fallback;
        j.spec.max_attempts = spec.max_attempts;
        if (j.state == JobState::Failed || j.state == JobState::Cancelled) {
            j.state = JobState::Queued;
            j.attempts = 0;
            j.error.clear();
            j.retry_at_unix = 0;
            append_log(id, "requeued by a new request");
        }
        if (auto st = save(j); !st) return st.error();
        return j;
    }
    std::error_code ec;
    std::filesystem::create_directories(inputs_dir(id), ec);
    std::filesystem::create_directories(outputs_dir(id), ec);
    if (ec) return make_error(ErrorCode::IoError, "compute: cannot create " + dir(id).string() + ": " + ec.message());
    for (const JobInput& in : spec.inputs) {
        const fs::Path dst = inputs_dir(id) / in.name;
        std::filesystem::copy_file(in.source, dst, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) return make_error(ErrorCode::IoError, "compute: cannot copy input " + in.source.string() + ": " + ec.message());
        auto h = hash_file(dst);
        if (!h) return h.error();
        if (*h != in.hash) return make_error(ErrorCode::InvalidArgument, "compute: input " + in.name + " changed while the job was created");
    }
    Job j;
    j.id = id;
    j.spec = spec;
    j.created_unix = now_unix();
    if (auto st = save(j); !st) return st.error();
    append_log(id, std::format("created: {} with {} input(s)", spec.workload, spec.inputs.size()));
    return j;
}

Status JobStore::save(Job& job) {
    job.updated_unix = now_unix();
    std::error_code ec;
    std::filesystem::create_directories(dir(job.id), ec);
    return fs::write_text_atomic(dir(job.id) / "job.json", json::stringify(to_json(job)));
}

Result<Job> JobStore::load(std::string_view id) const {
    if (id.size() != 24 || id.find_first_not_of("0123456789abcdef") != std::string_view::npos)
        return make_error(ErrorCode::InvalidArgument, "compute: '" + std::string(id) + "' is not a job ID");
    auto text = fs::read_text(dir(id) / "job.json", 16ull << 20);
    if (!text) return text.error();
    auto v = json::parse(*text);
    if (!v) return v.error();
    return job_from_json(*v);
}

std::vector<Job> JobStore::list() const {
    std::vector<Job> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(root_, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory()) continue;
        if (auto j = load(it->path().filename().string()); j) out.push_back(std::move(*j));
    }
    std::sort(out.begin(), out.end(), [](const Job& a, const Job& b) {
        return a.created_unix != b.created_unix ? a.created_unix > b.created_unix : a.id < b.id;
    });
    return out;
}

void JobStore::append_log(std::string_view id, std::string_view text) const {
    std::lock_guard lock(g_log_mutex);
    std::error_code ec;
    std::filesystem::create_directories(dir(id), ec);
    std::FILE* f = std::fopen(log_path(id).string().c_str(), "ab");
    if (!f) return;
    const std::string line = std::format("[{}] {}\n", now_unix(), text);
    std::fwrite(line.data(), 1, line.size(), f);
    std::fclose(f);
}

std::string JobStore::read_log(std::string_view id, std::size_t max_bytes) const {
    std::error_code ec;
    const auto size = std::filesystem::file_size(log_path(id), ec);
    if (ec) return {};
    std::FILE* f = std::fopen(log_path(id).string().c_str(), "rb");
    if (!f) return {};
    const std::size_t n = static_cast<std::size_t>(std::min<std::uintmax_t>(size, max_bytes));
    std::fseek(f, static_cast<long>(size - n), SEEK_SET);
    std::string s(n, '\0');
    s.resize(std::fread(s.data(), 1, n, f));
    std::fclose(f);
    return s;
}

Status JobStore::verify_outputs(const Job& job) const {
    for (const JobOutput& o : job.outputs) {
        auto h = hash_file(outputs_dir(job.id) / o.name);
        if (!h) return h.error();
        if (*h != o.hash) return make_error(ErrorCode::ParseError, "compute: output " + o.name + " does not match its recorded hash");
    }
    return {};
}

Status JobStore::remove(std::string_view id) {
    auto j = load(id);
    if (j && !is_finished(j->state)) return make_error(ErrorCode::InvalidArgument, "compute: cancel the job before removing it");
    std::error_code ec;
    std::filesystem::remove_all(dir(id), ec);
    if (ec) return make_error(ErrorCode::IoError, "compute: cannot remove " + dir(id).string());
    return {};
}

} // namespace victus::compute
