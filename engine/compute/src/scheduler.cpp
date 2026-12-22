// SPDX-License-Identifier: Apache-2.0
// Job scheduler (ADR-0508).
#include "gamut/compute/compute.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <map>
#include <mutex>
#include <thread>

namespace gamut::compute {

namespace {
constexpr std::int64_t kMaxFetchFailures = 6; // download retries of a finished remote session
}

namespace {
std::int64_t wall_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool safe_name(std::string_view n) {
    return !n.empty() && n != "." && n != ".." && n.find_first_of("/\\:") == std::string_view::npos && n != "result.json";
}

// Reads outputs/result.json written by the worker and checks every listed output.
Status ingest_result(Job& job, const JobStore& store) {
    auto text = fs::read_text(store.outputs_dir(job.id) / "result.json", 16ull << 20);
    if (!text) return make_error(ErrorCode::NetworkError, "compute: the job produced no result.json");
    auto v = json::parse(*text);
    if (!v || !v->is_object()) return make_error(ErrorCode::ParseError, "compute: result.json is not valid JSON");
    if ((*v)["protocol"].as_int() != kWorkerProtocol) return make_error(ErrorCode::VersionMismatch, "compute: worker protocol mismatch");
    if ((*v)["job"].as_string_or("") != job.id) return make_error(ErrorCode::ParseError, "compute: result.json belongs to another job");
    if (!(*v)["ok"].as_bool()) return make_error(ErrorCode::ScriptError, "workload failed: " + (*v)["error"].as_string_or("unknown error"));
    job.outputs.clear();
    if ((*v)["outputs"].is_array())
        for (const json::Value& o : (*v)["outputs"].as_array()) {
            JobOutput out{o["name"].as_string_or(""), o["hash"].as_string_or(""), static_cast<std::uint64_t>(o["size"].as_int())};
            if (!safe_name(out.name) || out.hash.size() != 64) return make_error(ErrorCode::ParseError, "compute: result.json lists a bad output");
            job.outputs.push_back(std::move(out));
        }
    const bool fallback = job.metrics["fallback"].as_bool();
    const json::Value before = job.metrics; // scheduler-side observations (queue time) survive
    job.metrics = (*v)["metrics"].is_object() ? (*v)["metrics"] : json::Value{json::Object{}};
    job.metrics.set("fallback", fallback);
    for (const char* k : {"queue_seconds", "remote_running_unix"})
        if (before.find(k)) job.metrics.set(k, before[k]);
    job.metrics.set("worker_seconds", (*v)["seconds"].as_number());
    return store.verify_outputs(job);
}
} // namespace

struct Scheduler::Impl {
    SchedulerOptions options;
    mutable std::mutex mutex;
    std::vector<std::shared_ptr<Provider>> providers;
    std::map<std::string, std::pair<Capabilities, std::int64_t>> caps; // name -> (caps, fetched at)
};

Scheduler::Scheduler(JobStore& store, SchedulerOptions options) : store_(store), impl_(std::make_unique<Impl>()) {
    impl_->options = options;
}
Scheduler::~Scheduler() = default;

void Scheduler::add_provider(std::shared_ptr<Provider> provider) {
    std::lock_guard lock(impl_->mutex);
    impl_->providers.push_back(std::move(provider));
}

std::vector<std::shared_ptr<Provider>> Scheduler::providers() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->providers;
}

std::shared_ptr<Provider> Scheduler::provider(std::string_view name) const {
    std::lock_guard lock(impl_->mutex);
    for (const auto& p : impl_->providers)
        if (p->name() == name) return p;
    return nullptr;
}

Result<Job> Scheduler::submit(const JobSpec& spec) {
    if (!spec.provider.empty() && !provider(spec.provider))
        return make_error(ErrorCode::NotFound, "compute: no provider named " + spec.provider);
    return store_.create(spec);
}

Status Scheduler::cancel(std::string_view id) {
    auto job = store_.load(id);
    if (!job) return job.error();
    if (is_finished(job->state)) return {};
    if (job->state == JobState::Running)
        if (auto p = provider(job->provider)) {
            if (auto st = p->cancel(*job); !st) store_.append_log(job->id, "cancel on " + job->provider + " failed: " + st.error().message);
        }
    job->state = JobState::Cancelled;
    job->finished_unix = wall_now();
    store_.append_log(job->id, "cancelled");
    return store_.save(*job);
}

std::size_t Scheduler::tick(std::int64_t now) {
    if (now == 0) now = wall_now();
    std::size_t changed = 0;
    std::vector<Job> jobs = store_.list();
    const auto providers = this->providers();
    const auto caps_of = [&](Provider& p) -> const Capabilities& {
        std::lock_guard lock(impl_->mutex);
        auto it = impl_->caps.find(p.name());
        if (it == impl_->caps.end() || now - it->second.second >= impl_->options.capability_refresh_seconds) {
            const bool refresh = it != impl_->caps.end();
            impl_->caps[p.name()] = {p.capabilities(refresh), now};
            it = impl_->caps.find(p.name());
        }
        return it->second.first;
    };
    const auto requeue = [&](Job& j, const std::string& why, bool count_attempt) {
        const std::uint32_t n = count_attempt ? j.attempts : 1;
        const std::int64_t delay = std::min<std::int64_t>(impl_->options.retry_base_seconds << std::min<std::uint32_t>(n > 0 ? n - 1 : 0, 10), 1800);
        j.state = JobState::Queued;
        j.retry_at_unix = now + delay;
        j.error = why;
        j.recoverable = true;
        store_.append_log(j.id, std::format("{} (retry in {} s)", why, delay));
    };
    const auto fail = [&](Job& j, const std::string& why) {
        j.state = JobState::Failed;
        j.error = why;
        j.finished_unix = now;
        store_.append_log(j.id, "failed: " + why);
    };

    // 1. Running jobs: poll, fetch, verify.
    std::map<std::string, std::uint32_t> busy;
    for (Job& j : jobs) {
        if (j.state != JobState::Running) continue;
        auto p = provider(j.provider);
        if (!p) {
            requeue(j, "provider " + j.provider + " is no longer configured", false);
            (void)store_.save(j);
            ++changed;
            continue;
        }
        auto pr = p->poll(j, store_);
        if (!pr) {
            ++busy[j.provider]; // unknown: assume the session still holds its slot
            store_.append_log(j.id, "poll failed: " + pr.error().message);
            continue;
        }
        if (pr->state == JobState::Running) {
            ++busy[j.provider];
            // Remote phase (Kaggle: queued -> running). Queue time is not run time: the limit
            // counts from the first poll that saw the session running.
            std::string phase = pr->message;
            for (char& c : phase) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (!phase.empty() && j.metrics["remote_status"].as_string_or("") != phase) {
                const bool was_queued = j.metrics["remote_status"].as_string_or("") == "queued";
                j.metrics.set("remote_status", phase);
                // Only a session seen queued first has a known start; otherwise it may have been
                // running since submission, and the limit keeps counting from there.
                if (phase == "running" && was_queued && !j.metrics.find("remote_running_unix")) {
                    j.metrics.set("remote_running_unix", now);
                    if (j.started_unix) j.metrics.set("queue_seconds", now - j.started_unix);
                }
                store_.append_log(j.id, std::format("{}: {}", j.provider, phase));
                (void)store_.save(j);
            }
            const std::int64_t run_from = j.metrics.find("remote_running_unix") ? j.metrics["remote_running_unix"].as_int()
                                          : phase == "queued" ? now : j.started_unix;
            if (run_from && now - run_from > static_cast<std::int64_t>(j.spec.requirements.max_runtime_s) + 600) {
                (void)p->cancel(j);
                if (j.spec.idempotent && j.attempts < j.spec.max_attempts) requeue(j, "timed out", true);
                else fail(j, "timed out");
                (void)store_.save(j);
                ++changed;
            }
            continue;
        }
        ++changed;
        if (pr->state == JobState::Succeeded) {
            Status st = p->fetch(j, store_);
            const bool fetched = st.ok();
            if (st) st = ingest_result(j, store_);
            if (st) {
                j.state = JobState::Succeeded;
                j.error.clear();
                j.finished_unix = now;
                store_.append_log(j.id, std::format("succeeded on {} with {} output(s)", j.provider, j.outputs.size()));
            } else if (!fetched && j.provider != "local" && j.metrics["fetch_failures"].as_int() + 1 < kMaxFetchFailures) {
                // The remote session finished; only the download failed (network, proxy). Keep
                // the job running and fetch again next tick instead of paying for a new session.
                j.metrics.set("fetch_failures", j.metrics["fetch_failures"].as_int() + 1);
                j.error = "fetching results failed: " + st.error().message;
                store_.append_log(j.id, j.error + " (will fetch again)");
                ++busy[j.provider];
            } else if (is_recoverable(st.error().code) && j.spec.idempotent && j.attempts < j.spec.max_attempts) {
                requeue(j, "fetching results failed: " + st.error().message, true);
            } else {
                fail(j, st.error().message);
            }
        } else if (pr->state == JobState::Cancelled) {
            j.state = JobState::Cancelled;
            j.finished_unix = now;
        } else if (pr->recoverable && j.spec.idempotent && j.attempts < j.spec.max_attempts) {
            requeue(j, j.provider + ": " + pr->message, true);
        } else {
            fail(j, j.provider + ": " + pr->message);
        }
        (void)store_.save(j);
    }

    // 2. Queued jobs by priority (then age): pick a provider with a free slot.
    std::vector<Job*> queued;
    for (Job& j : jobs)
        if (j.state == JobState::Queued && j.retry_at_unix <= now) queued.push_back(&j);
    std::stable_sort(queued.begin(), queued.end(), [](const Job* a, const Job* b) {
        return a->spec.priority != b->spec.priority ? a->spec.priority > b->spec.priority : a->created_unix < b->created_unix;
    });
    for (Job* jp : queued) {
        Job& j = *jp;
        std::shared_ptr<Provider> chosen;
        std::string reasons;
        bool waiting_for_slot = false;
        // GPU jobs prefer remote GPUs; CPU jobs run here (no reason to ship them away).
        std::vector<std::shared_ptr<Provider>> order;
        for (const auto& p : providers)
            if (j.spec.provider.empty() || p->name() == j.spec.provider) order.push_back(p);
        std::stable_sort(order.begin(), order.end(), [&](const auto& a, const auto& b) {
            const bool ra = caps_of(*a).remote, rb = caps_of(*b).remote;
            return j.spec.requirements.gpu ? (ra && !rb) : (!ra && rb);
        });
        for (const auto& p : order) {
            const Capabilities& c = caps_of(*p);
            std::string why;
            if (!can_run(c, j.spec, &why)) {
                reasons += (reasons.empty() ? "" : "; ") + why;
                continue;
            }
            if (busy[p->name()] >= c.max_concurrent) {
                waiting_for_slot = true;
                continue;
            }
            chosen = p;
            break;
        }
        bool fallback = false;
        if (!chosen && !waiting_for_slot && j.spec.allow_local_fallback && j.spec.provider.empty()) {
            for (const auto& p : providers) {
                const Capabilities& c = caps_of(*p);
                if (c.remote) continue;
                JobSpec relaxed = j.spec;
                relaxed.requirements.gpu = false;
                relaxed.requirements.min_gpus = 0;
                if (can_run(c, relaxed) && busy[p->name()] < c.max_concurrent) {
                    chosen = p;
                    fallback = true;
                    break;
                }
            }
        }
        if (!chosen) {
            if (!waiting_for_slot && j.error != reasons) {
                if (reasons.empty()) reasons = "no provider can run " + j.spec.workload;
                j.error = reasons;
                (void)store_.save(j);
                store_.append_log(j.id, "waiting: " + reasons);
            }
            continue;
        }
        j.provider = chosen->name();
        if (fallback) store_.append_log(j.id, "no remote GPU provider can take the job; running the local fallback");
        auto ref = chosen->submit(j, store_);
        ++changed;
        if (!ref) {
            if (ref.error().code == ErrorCode::Pending) { // provider busy (account session limit, quota)
                requeue(j, chosen->name() + " is busy: " + ref.error().message, false);
                busy[chosen->name()] = std::max(busy[chosen->name()], caps_of(*chosen).max_concurrent);
            } else if (is_recoverable(ref.error().code) && j.attempts + 1 < j.spec.max_attempts) {
                ++j.attempts;
                requeue(j, "submit to " + chosen->name() + " failed: " + ref.error().message, true);
            } else {
                fail(j, "submit to " + chosen->name() + " failed: " + ref.error().message);
            }
            (void)store_.save(j);
            continue;
        }
        ++j.attempts;
        j.remote_ref = *ref;
        j.state = JobState::Running;
        j.started_unix = now;
        j.error.clear();
        j.metrics.set("fallback", fallback);
        ++busy[chosen->name()];
        store_.append_log(j.id, std::format("submitted to {} (attempt {}){}", chosen->name(), j.attempts, fallback ? " as a CPU fallback" : ""));
        (void)store_.save(j);
    }
    return changed;
}

Result<Job> Scheduler::wait(std::string_view id, std::int64_t timeout_s, std::int64_t poll_s,
                            const std::function<void(const Job&)>& on_change) {
    const auto start = std::chrono::steady_clock::now();
    std::string last;
    while (true) {
        tick();
        auto j = store_.load(id);
        if (!j) return j.error();
        const std::string sig = std::format("{}|{}|{}|{}", to_string(j->state), j->provider, j->attempts, j->error);
        if (sig != last && on_change) on_change(*j);
        last = sig;
        if (is_finished(j->state)) return j;
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(timeout_s)) return j;
        std::this_thread::sleep_for(std::chrono::seconds(std::max<std::int64_t>(1, poll_s)));
    }
}

} // namespace gamut::compute
