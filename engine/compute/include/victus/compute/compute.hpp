// SPDX-License-Identifier: Apache-2.0
// Remote and local compute jobs (ADR-0508): a provider-independent way to run expensive,
// self-contained workloads (AI texture upscaling, GPU probes, batch renders) on whatever compute
// is available: this machine, or a remote provider such as Kaggle's T4 GPUs.
//
//   JobSpec   what to run: a workload name, JSON parameters, input files, requirements.
//   Job       a JobSpec plus its persistent state. The ID is a content hash of the spec and
//             the input bytes, so the same request is the same job (results are reused).
//   JobStore  one directory per job under <root>/<id>/: job.json (manifest and state, written
//             atomically), log.txt, inputs/ (copies of the inputs, for reproducibility and
//             retries) and outputs/ (downloaded results with result.json).
//   Provider  where jobs run. Providers report capabilities (GPUs, memory, concurrent
//             sessions, quota) and are polled; nothing in here keeps a remote server running.
//   Scheduler assigns queued jobs to providers by priority and capability within each
//             provider's concurrency limit, polls them, downloads and verifies the outputs,
//             retries recoverable failures of idempotent jobs with backoff, and falls back to
//             the local provider when no remote one can take a job.
//
// Credentials never pass through this module's files, logs or manifests: remote providers read
// their token from the environment or the provider's own credential file at request time.
#pragma once
#include "victus/core/fs.hpp"
#include "victus/core/json.hpp"
#include "victus/core/result.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace victus::compute {

// Minimal HTTPS transport for remote providers. compute stays headless and dependency-free; tools
// adapt victus::library::HttpClient (system curl) to it, tests substitute fakes.
struct HttpRequest {
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers; // may carry credentials: never log
    bool no_proxy{false};
    std::uint64_t max_bytes{64ull << 20};
    int timeout_seconds{60};
};

class HttpTransport {
public:
    virtual ~HttpTransport() = default;
    [[nodiscard]] virtual Result<std::string> get(const HttpRequest& request) = 0;
    [[nodiscard]] virtual Result<std::string> post(const HttpRequest& request, std::string_view content_type,
                                                   std::string_view body) = 0;
    [[nodiscard]] virtual Status download(const HttpRequest& request, const fs::Path& destination) = 0;
};
// HTTPS through the system `curl` program (headers via a private temporary file, never argv).
[[nodiscard]] std::unique_ptr<HttpTransport> make_curl_transport();

// ---------------------------------------------------------------------------------------------
// Hashing: BLAKE2b-256 (Monocypher), hex encoded. Python's hashlib.blake2b(digest_size=32)
// produces the same digests, so remote workers can verify inputs and report output hashes.
[[nodiscard]] std::string blake2b_hex(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::string blake2b_hex(std::string_view text);
[[nodiscard]] Result<std::string> hash_file(const fs::Path& path);

// ---------------------------------------------------------------------------------------------
enum class JobState : std::uint8_t {
    Queued,      // waiting for a provider slot (also after a recoverable failure, until retry_at)
    Running,     // submitted; the provider is executing it
    Succeeded,   // outputs downloaded and verified
    Failed,      // gave up (non-recoverable error, or out of attempts)
    Cancelled,
};
[[nodiscard]] const char* to_string(JobState s) noexcept;
[[nodiscard]] std::optional<JobState> job_state_from(std::string_view s) noexcept;
[[nodiscard]] inline bool is_finished(JobState s) noexcept {
    return s == JobState::Succeeded || s == JobState::Failed || s == JobState::Cancelled;
}

struct Requirements {
    bool gpu{false};              // needs a CUDA GPU
    std::uint32_t min_gpus{0};    // with gpu: at least this many (0 = 1)
    std::uint32_t min_vram_mb{0}; // per GPU
    bool internet{false};         // downloads models or packages while running
    std::uint32_t max_runtime_s{3600};
};

struct JobInput {
    std::string name;   // file name the worker sees (no directories)
    fs::Path source;    // where it came from (informational; the store keeps a copy)
    std::string hash;   // blake2b hex of the bytes
    std::uint64_t size{0};
};

struct JobSpec {
    std::string workload;           // e.g. "probe", "texture.upscale"
    json::Value params{json::Object{}};
    std::vector<JobInput> inputs;   // filled by add_input()
    Requirements requirements;
    int priority{0};                // higher runs first; ties run oldest first
    bool idempotent{true};          // safe to run again after a lost session
    std::uint32_t max_attempts{3};
    std::string provider;           // "" = any provider that can run it
    bool allow_local_fallback{true};
    std::string label;              // shown in tools; not part of the ID
};

// Hashes `path` and appends it to `spec.inputs` (name defaults to the file name).
[[nodiscard]] Status add_input(JobSpec& spec, const fs::Path& path, std::string name = {});

// Version of the job manifest and worker protocol. Bumping it changes every job ID.
inline constexpr int kWorkerProtocol = 1;
// Content hash of the workload, parameters, input hashes, requirements and protocol (24 hex
// characters). Labels, priorities and provider choice do not change it.
[[nodiscard]] std::string job_id(const JobSpec& spec);

struct JobOutput {
    std::string name;
    std::string hash;
    std::uint64_t size{0};
};

struct Job {
    std::string id;
    JobSpec spec;
    JobState state{JobState::Queued};
    std::string provider;       // provider currently or last assigned
    std::string remote_ref;     // provider-specific handle (Kaggle kernel slug)
    std::uint32_t attempts{0};  // submissions so far
    std::string error;          // last error, if any
    bool recoverable{false};    // last error may go away on retry
    std::int64_t created_unix{0}, updated_unix{0}, started_unix{0}, finished_unix{0};
    std::int64_t retry_at_unix{0}; // Queued jobs wait until then (backoff)
    std::vector<JobOutput> outputs;
    json::Value metrics{json::Object{}}; // reported by the worker (timings, GPU use, quality)
};

[[nodiscard]] json::Value to_json(const Job& job);
[[nodiscard]] Result<Job> job_from_json(const json::Value& v);

// ---------------------------------------------------------------------------------------------
class JobStore {
public:
    explicit JobStore(fs::Path root);
    [[nodiscard]] const fs::Path& root() const noexcept { return root_; }
    [[nodiscard]] fs::Path dir(std::string_view id) const { return root_ / std::string(id); }
    [[nodiscard]] fs::Path inputs_dir(std::string_view id) const { return dir(id) / "inputs"; }
    [[nodiscard]] fs::Path outputs_dir(std::string_view id) const { return dir(id) / "outputs"; }
    [[nodiscard]] fs::Path log_path(std::string_view id) const { return dir(id) / "log.txt"; }

    // Creates the job (copying and re-verifying its inputs) or returns the existing one with the
    // same ID. A finished Failed/Cancelled job is reset to Queued so asking again retries it.
    [[nodiscard]] Result<Job> create(const JobSpec& spec);
    [[nodiscard]] Status save(Job& job); // stamps updated_unix; atomic
    [[nodiscard]] Result<Job> load(std::string_view id) const;
    [[nodiscard]] std::vector<Job> list() const; // newest first; unreadable entries are skipped
    void append_log(std::string_view id, std::string_view text) const;
    [[nodiscard]] std::string read_log(std::string_view id, std::size_t max_bytes = 256 * 1024) const;
    // Re-hashes every output against result.json; false (with the reason) when anything differs.
    [[nodiscard]] Status verify_outputs(const Job& job) const;
    // Removes a finished job's directory.
    [[nodiscard]] Status remove(std::string_view id);

private:
    fs::Path root_;
};

// ---------------------------------------------------------------------------------------------
struct GpuInfo {
    std::string name;
    std::uint32_t vram_mb{0};
};

struct Capabilities {
    std::string provider;
    bool available{false};
    std::string reason;                  // why not available, or a short status
    bool remote{false};
    std::vector<GpuInfo> gpus;           // per GPU; each has its own memory
    bool cuda{false};
    std::optional<bool> vulkan;          // unknown until probed
    std::uint32_t max_concurrent{1};     // sessions this provider may run at once (account limit)
    std::uint32_t running{0};            // sessions of ours currently running
    double quota_seconds_left{-1};       // GPU time left this period (-1 = unknown/unlimited)
    std::string quota_resets;            // ISO time, when known
    std::vector<std::string> workloads;  // workloads it can run
};

struct PollResult {
    JobState state{JobState::Running}; // Running, Succeeded (ready to fetch), Failed
    std::string message;
    bool recoverable{false};
};

class Provider {
public:
    virtual ~Provider() = default;
    [[nodiscard]] virtual std::string name() const = 0;
    // Cheap after the first call; `refresh` re-queries (network for remote providers).
    [[nodiscard]] virtual Capabilities capabilities(bool refresh = false) = 0;
    // Starts the job; returns the provider's handle. Errors carry `recoverable` semantics through
    // ErrorCode: NetworkError, Pending (busy/quota) and Cancelled are treated as recoverable.
    [[nodiscard]] virtual Result<std::string> submit(const Job& job, const JobStore& store) = 0;
    [[nodiscard]] virtual Result<PollResult> poll(const Job& job, const JobStore& store) = 0;
    [[nodiscard]] virtual Status cancel(const Job& job) = 0;
    // Downloads outputs/ (including result.json) into store.outputs_dir(job.id).
    [[nodiscard]] virtual Status fetch(const Job& job, const JobStore& store) = 0;
};

// True when `caps` describes a provider that can run `spec` (workload and requirements).
[[nodiscard]] bool can_run(const Capabilities& caps, const JobSpec& spec, std::string* why = nullptr);

// ---------------------------------------------------------------------------------------------
// Local provider: runs workloads on this machine, one per worker thread, up to `max_concurrent`.
// Built-in workloads are registered C++ functions (see register_builtin_workloads); they write
// into the context's output directory. Cancellation is cooperative through `cancel`.
struct WorkloadContext {
    const Job& job;
    fs::Path inputs;
    fs::Path outputs;
    const std::atomic<bool>& cancel;
    std::function<void(std::string_view)> log;
    json::Value& metrics; // filled by the workload
};
using WorkloadFn = std::function<Status(WorkloadContext&)>;

class LocalProvider final : public Provider {
public:
    explicit LocalProvider(std::uint32_t max_concurrent = 1);
    ~LocalProvider() override;
    void register_workload(std::string name, WorkloadFn fn);
    [[nodiscard]] std::string name() const override { return "local"; }
    [[nodiscard]] Capabilities capabilities(bool refresh = false) override;
    [[nodiscard]] Result<std::string> submit(const Job& job, const JobStore& store) override;
    [[nodiscard]] Result<PollResult> poll(const Job& job, const JobStore& store) override;
    [[nodiscard]] Status cancel(const Job& job) override;
    [[nodiscard]] Status fetch(const Job& job, const JobStore& store) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// "probe" (machine description), "texture.upscale" (CPU fallback: bicubic, flagged as such in
// the metrics so it is never mistaken for AI output) and "image.compare" (SSIM/PSNR report).
void register_builtin_workloads(LocalProvider& local);

// ---------------------------------------------------------------------------------------------
// Kaggle provider (Kaggle Kernels API over HTTPS). Each job becomes a private script kernel
// "victus-job-<id>" whose source is the VICTUS worker (tools/compute/worker/victus_worker.py,
// embedded at build time) plus the job manifest and inputs, base64 encoded; GPU jobs ask for
// the "NvidiaTeslaT4" machine shape (two T4s, 15 GB each, separate memory). Outputs come back
// through the kernel's output files. Kaggle sessions are temporary: a lost or timed-out session
// is a recoverable failure, and the scheduler resubmits idempotent jobs.
//
// Authentication, first match wins: env KAGGLE_API_TOKEN (bearer); ~/.kaggle/access_token;
// env KAGGLE_USERNAME + KAGGLE_KEY or ~/.kaggle/kaggle.json (legacy basic auth); none (for
// environments where an HTTPS proxy adds the credential). Tokens are passed to curl through a
// private temporary config file, never on the command line or in logs.
struct KaggleOptions {
    std::string api_base{"https://www.kaggle.com/api/v1"};
    std::string username;                  // "" = ask the API (/hello)
    std::uint32_t max_concurrent{2};       // Kaggle's batch GPU session limit per account
    std::uint64_t max_inline_bytes{24ull << 20}; // inputs embedded in the kernel source
    bool direct_downloads{false};          // fetch output files without the HTTPS proxy
};

class KaggleProvider final : public Provider {
public:
    KaggleProvider(HttpTransport& http, KaggleOptions options = {});
    ~KaggleProvider() override;
    [[nodiscard]] std::string name() const override { return "kaggle"; }
    [[nodiscard]] Capabilities capabilities(bool refresh = false) override;
    [[nodiscard]] Result<std::string> submit(const Job& job, const JobStore& store) override;
    [[nodiscard]] Result<PollResult> poll(const Job& job, const JobStore& store) override;
    [[nodiscard]] Status cancel(const Job& job) override;
    [[nodiscard]] Status fetch(const Job& job, const JobStore& store) override;
    // The kernel source submitted for `job` (exposed for tests and `victus compute script`).
    [[nodiscard]] Result<std::string> kernel_source(const Job& job, const JobStore& store) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The embedded Python worker source.
[[nodiscard]] std::string_view worker_source() noexcept;

// ---------------------------------------------------------------------------------------------
struct SchedulerOptions {
    std::int64_t retry_base_seconds{30};  // backoff: base * 2^(attempt-1), capped at 30 minutes
    std::int64_t capability_refresh_seconds{120};
};

class Scheduler {
public:
    explicit Scheduler(JobStore& store, SchedulerOptions options = {});
    ~Scheduler();
    // The first provider named "local" is the fallback.
    void add_provider(std::shared_ptr<Provider> provider);
    [[nodiscard]] std::vector<std::shared_ptr<Provider>> providers() const;
    [[nodiscard]] std::shared_ptr<Provider> provider(std::string_view name) const;

    // Creates or reuses the job (same ID = same request). A Succeeded job is returned as is.
    [[nodiscard]] Result<Job> submit(const JobSpec& spec);
    [[nodiscard]] Status cancel(std::string_view id);
    // One scheduling pass: polls running jobs, fetches finished ones, starts queued ones.
    // `now_unix` is injectable for tests. Returns the number of jobs whose state changed.
    std::size_t tick(std::int64_t now_unix = 0);
    // Ticks until the job finishes or `timeout_s` elapses, sleeping `poll_s` between passes.
    [[nodiscard]] Result<Job> wait(std::string_view id, std::int64_t timeout_s, std::int64_t poll_s = 15,
                                   const std::function<void(const Job&)>& on_change = {});
    [[nodiscard]] JobStore& store() noexcept { return store_; }

private:
    struct Impl;
    JobStore& store_;
    std::unique_ptr<Impl> impl_;
};

// Recoverable: the same request may succeed later (network, provider busy, lost session).
[[nodiscard]] bool is_recoverable(ErrorCode code) noexcept;

// The `victus-compute` / `victus compute` command line (arguments without the program name).
// Returns the process exit code: 0 success, 1 failure, 2 usage, 3 still running after `wait`.
[[nodiscard]] int run_cli(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);

} // namespace victus::compute
