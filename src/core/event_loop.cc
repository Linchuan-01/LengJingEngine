#include "src/core/event_loop.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <utility>

namespace {

double SystemNowMs() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count() *
         1000.0;
}

}  // namespace

EventLoop::EventLoop(v8::Isolate* iso, bool logical)
    : iso_(iso), logical_(logical), system_start_(SystemNowMs()) {}

EventLoop::~EventLoop() { Shutdown(); }

void EventLoop::Shutdown() {
  {
    std::lock_guard<std::mutex> lock(thread_tasks_mutex_);
    thread_tasks_.clear();
  }
  net_pending_.clear();
  tasks_.clear();
  timers_.clear();
}

double EventLoop::Now() const {
  if (logical_) return logical_now_;
  return SystemNowMs() - system_start_;
}

uint64_t EventLoop::AddTimer(std::function<void()> fn, double delay_ms,
                             bool repeating, double interval_ms) {
  const double delay = std::isfinite(delay_ms) ? std::max(0.0, delay_ms) : 0.0;
  auto timer = std::make_shared<Timer>();
  timer->id = next_id_++;
  timer->due = Now() + delay;
  timer->interval =
      std::isfinite(interval_ms) ? std::max(1.0, interval_ms) : 1.0;
  timer->repeating = repeating;
  timer->fn = std::move(fn);
  tasks_.emplace(std::make_pair(timer->due, next_seq_++), timer);
  timers_[timer->id] = timer;
  return timer->id;
}

uint64_t EventLoop::PostTask(std::function<void()> fn) {
  return AddTimer(std::move(fn), 0.0, false, 1.0);
}

bool EventLoop::ClearTimer(uint64_t id) {
  auto it = timers_.find(id);
  if (it == timers_.end()) return false;
  it->second->cancelled = true;
  timers_.erase(it);
  return true;
}

void EventLoop::PostTaskThreadSafe(std::function<void()> fn) {
  std::lock_guard<std::mutex> lock(thread_tasks_mutex_);
  thread_tasks_.push_back(std::move(fn));
}

uint64_t EventLoop::RegisterNetPending(
    std::function<void(const NetResponse&)> fn) {
  const uint64_t id = next_net_id_++;
  net_pending_[id] = std::move(fn);
  return id;
}

void EventLoop::ResolveNetPending(uint64_t id, NetResponse response) {
  auto it = net_pending_.find(id);
  if (it == net_pending_.end()) return;
  auto fn = std::move(it->second);
  net_pending_.erase(it);
  fn(response);
}

void EventLoop::CancelNetPending(uint64_t id) { net_pending_.erase(id); }

void EventLoop::DrainThreadTasks() {
  std::vector<std::function<void()>> tasks;
  {
    std::lock_guard<std::mutex> lock(thread_tasks_mutex_);
    tasks.swap(thread_tasks_);
  }
  for (auto& fn : tasks) {
    v8::HandleScope handle_scope(iso_);
    fn();
    iso_->PerformMicrotaskCheckpoint();
  }
}

void EventLoop::RunDue(double limit) {
  while (true) {
    DrainThreadTasks();
    if (tasks_.empty() || tasks_.begin()->first.first > limit) break;

    auto it = tasks_.begin();
    auto timer = it->second;
    tasks_.erase(it);
    if (timer->cancelled) {
      timers_.erase(timer->id);
      continue;
    }
    if (logical_) {
      logical_now_ = std::max(logical_now_, timer->due);
    }
    {
      v8::HandleScope handle_scope(iso_);
      timer->fn();
    }
    iso_->PerformMicrotaskCheckpoint();

    if (timer->repeating && !timer->cancelled) {
      double next_due = timer->due + timer->interval;
      const double now = Now();
      if (next_due < now) next_due = now + timer->interval;
      timer->due = next_due;
      tasks_.emplace(std::make_pair(timer->due, next_seq_++), timer);
      timers_[timer->id] = timer;
    } else {
      timers_.erase(timer->id);
    }
  }
}

void EventLoop::Advance(double ms) {
  iso_->PerformMicrotaskCheckpoint();
  const double delta = std::isfinite(ms) ? std::max(0.0, ms) : 0.0;
  if (logical_) {
    const double target = logical_now_ + delta;
    RunDue(target);
    logical_now_ = std::max(logical_now_, target);
  } else {
    RunDue(SystemNowMs() - system_start_);
  }
  iso_->PerformMicrotaskCheckpoint();
}

void EventLoop::Sleep(double ms) {
  if (logical_) {
    Advance(ms);
    return;
  }
  iso_->PerformMicrotaskCheckpoint();
  const double delta = std::isfinite(ms) ? std::max(0.0, ms) : 0.0;
  if (delta > 0) {
    std::this_thread::sleep_for(
        std::chrono::milliseconds(static_cast<int64_t>(delta)));
  }
  RunDue(SystemNowMs() - system_start_);
  iso_->PerformMicrotaskCheckpoint();
}

void EventLoop::Tick(double ms) { Advance(ms); }

void EventLoop::Drain() {
  iso_->PerformMicrotaskCheckpoint();
  RunDue(Now());
  iso_->PerformMicrotaskCheckpoint();
}

void EventLoop::DrainMicrotasks() { iso_->PerformMicrotaskCheckpoint(); }

