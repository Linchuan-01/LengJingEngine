#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <v8.h>

#include "src/net/net_service.h"

// HTML-like event loop: microtasks (V8) + macro task heap (timers, rAF,
// message ports, network callbacks). Logical mode advances a virtual clock.
class EventLoop {
 public:
  EventLoop(v8::Isolate* iso, bool logical);
  ~EventLoop();

  EventLoop(const EventLoop&) = delete;
  EventLoop& operator=(const EventLoop&) = delete;

  double Now() const;
  bool IsLogical() const { return logical_; }

  uint64_t AddTimer(std::function<void()> fn, double delay_ms, bool repeating,
                    double interval_ms);
  uint64_t PostTask(std::function<void()> fn);
  void PostTaskThreadSafe(std::function<void()> fn);
  bool ClearTimer(uint64_t id);

  // Network worker threads post only plain (id, response) pairs here. The
  // V8 handles stay on the event-loop thread until the completion runs.
  uint64_t RegisterNetPending(std::function<void(const NetResponse&)> fn);
  void ResolveNetPending(uint64_t id, NetResponse response);
  void CancelNetPending(uint64_t id);

  void Advance(double ms);
  void Sleep(double ms);
  void Tick(double ms);
  void Drain();
  void DrainMicrotasks();
  // Clears timers/tasks and V8-handle owning net callbacks on the JS thread
  // while the isolate is locked. Safe to call before dropping the last owner.
  void Shutdown();

 private:
  struct Timer {
    uint64_t id = 0;
    double due = 0;
    double interval = 0;
    bool repeating = false;
    bool cancelled = false;
    std::function<void()> fn;
  };

  void RunDue(double limit);
  void DrainThreadTasks();

  v8::Isolate* iso_ = nullptr;
  bool logical_ = true;
  double logical_now_ = 0;
  double system_start_ = 0;
  uint64_t next_id_ = 1;
  uint64_t next_net_id_ = 1;
  uint64_t next_seq_ = 0;
  std::map<std::pair<double, uint64_t>, std::shared_ptr<Timer>> tasks_;
  std::unordered_map<uint64_t, std::shared_ptr<Timer>> timers_;
  std::map<uint64_t, std::function<void(const NetResponse&)>> net_pending_;
  std::mutex thread_tasks_mutex_;
  std::vector<std::function<void()>> thread_tasks_;
};
