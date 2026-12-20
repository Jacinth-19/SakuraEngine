#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sakura::core {

using SubscriptionId = std::uint64_t;

// A thread-safe, synchronous, type-safe event bus. Handlers run on the
// publishing thread and are invoked outside the registry lock.
class EventBus {
 public:
  EventBus() = default;
  EventBus(const EventBus&) = delete;
  EventBus& operator=(const EventBus&) = delete;

  template <typename Event, typename Handler>
  SubscriptionId subscribe(Handler&& handler) {
    auto subscription = std::make_shared<Subscription<Event>>();
    subscription->handler = std::forward<Handler>(handler);

    std::lock_guard lock(mutex_);
    subscription->id = next_id_++;
    subscriptions_[std::type_index(typeid(Event))].emplace(subscription->id, subscription);
    return subscription->id;
  }

  // Returns false when the token is unknown or has already been removed.
  template <typename Event>
  bool unsubscribe(SubscriptionId id) {
    std::shared_ptr<SubscriptionBase> removed;
    {
      std::lock_guard lock(mutex_);
      auto type_it = subscriptions_.find(std::type_index(typeid(Event)));
      if (type_it == subscriptions_.end()) {
        return false;
      }
      auto subscription_it = type_it->second.find(id);
      if (subscription_it == type_it->second.end()) {
        return false;
      }
      removed = subscription_it->second;
      removed->active.store(false, std::memory_order_release);
      type_it->second.erase(subscription_it);
      if (type_it->second.empty()) {
        subscriptions_.erase(type_it);
      }
    }
    return static_cast<bool>(removed);
  }

  template <typename Event>
  void publish(const Event& event) const {
    std::vector<std::shared_ptr<SubscriptionBase>> snapshot;
    {
      std::lock_guard lock(mutex_);
      const auto type_it = subscriptions_.find(std::type_index(typeid(Event)));
      if (type_it == subscriptions_.end()) {
        return;
      }
      snapshot.reserve(type_it->second.size());
      for (const auto& [id, subscription] : type_it->second) {
        (void)id;
        if (subscription->active.load(std::memory_order_acquire)) {
          snapshot.push_back(subscription);
        }
      }
    }

    for (const auto& base : snapshot) {
      if (!base->active.load(std::memory_order_acquire)) {
        continue;
      }
      const auto subscription = std::static_pointer_cast<Subscription<Event>>(base);
      subscription->handler(event);
    }
  }

  template <typename Event>
  std::size_t subscriber_count() const {
    std::lock_guard lock(mutex_);
    const auto type_it = subscriptions_.find(std::type_index(typeid(Event)));
    return type_it == subscriptions_.end() ? 0 : type_it->second.size();
  }

 private:
  struct SubscriptionBase {
    virtual ~SubscriptionBase() = default;
    SubscriptionId id{0};
    std::atomic<bool> active{true};
  };

  template <typename Event>
  struct Subscription final : SubscriptionBase {
    std::function<void(const Event&)> handler;
  };

  mutable std::mutex mutex_;
  std::unordered_map<std::type_index, std::unordered_map<SubscriptionId, std::shared_ptr<SubscriptionBase>>> subscriptions_;
  SubscriptionId next_id_{1};
};

}  // namespace sakura::core
