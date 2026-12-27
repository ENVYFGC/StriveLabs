#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <utility>

namespace editor_view {
  // The producer builds each frame privately. Readers keep it alive for a whole
  // draw, even if the next frame arrives in the middle of that draw.
  template<class View> class Store {
    mutable std::mutex mutex_;
    std::shared_ptr<const View> current_ = std::make_shared<const View>();

  public:
    std::shared_ptr<const View> read() const {
      std::lock_guard lock(mutex_);
      return current_;
    }

    bool isOpen() const {
      std::lock_guard lock(mutex_);
      return current_->open;
    }

    // Fill the final allocation directly. No other writer can copy the draft
    // or retain a mutable owner after publication.
    class Draft {
      friend class Store;
      std::shared_ptr<View> next_ = std::make_shared<View>();
    public:
      Draft() = default;
      Draft(const Draft&) = delete;
      Draft& operator=(const Draft&) = delete;
      View& get() { return *next_; }
    };

    void publish(Draft&& draft, const std::atomic<bool>* open = nullptr) {
      std::shared_ptr<const View> retired;
      {
        std::lock_guard lock(mutex_);
        // A close can race a frame already being assembled on the game thread.
        if (open) draft.next_->open = open->load();
        retired.swap(current_);
        current_ = std::move(draft.next_);
      } // Release the old frame and its nested containers outside the lock.
    }

    // Rare metadata changes between frames (open/close, database reload).
    // The edit must be repeatable if another writer publishes in the meantime.
    template<class Edit> void update(Edit edit) {
      for (;;) {
        const auto base = read();
        auto next = std::make_shared<View>(*base);
        edit(*next);
        std::lock_guard lock(mutex_);
        if (current_ != base) continue;
        current_ = std::move(next); // base owns the old frame until after unlock.
        return;
      }
    }
  };
}
