/** @file */
#pragma once

#include <admissionspec/Discharge.hpp>
#include <admissionspec/SpecLookup.hpp>

#include <atomic>
#include <cstdint>
#include <optional>
#include <utility>

namespace admission::spec {

struct HoldsQueueSlot;

template <typename T>
    requires Owes<T, HoldsQueueSlot>
class QueueSlots;

/**
 * @brief The duty of a handler that defers its work to a queue: the work holds one of a capped
 * number of slots for as long as it is queued or running.
 *
 * Without it, a sender whose messages are each cheap to admit can fill the queue with work that
 * costs far more than it was charged. The proof is a @ref QueueSlots::Lease, which gives its slot
 * back when the work is done.
 */
struct HoldsQueueSlot
{
    template <typename T>
    using ProofFor = QueueSlots<T>::Lease;
};

/**
 * @brief The slots of one queue of work for messages of type @p T: how many are taken, and the only
 * way to take one.
 *
 * It compiles only for a type whose spec declares @ref HoldsQueueSlot, so a queue and the spec's
 * list cannot drift apart. Take and check are one atomic step, so two threads cannot both take the
 * last slot. A host keeps one per queue it bounds, such as one per connection, and must outlive
 * every lease it gives out.
 */
template <typename T>
    requires Owes<T, HoldsQueueSlot>
class QueueSlots
{
    std::atomic<int32_t> taken_;

public:
    /**
     * @brief One taken slot, and the proof of @ref HoldsQueueSlot. Only @ref reserve makes one, and
     * it gives the slot back when destroyed.
     */
    class Lease
    {
        friend QueueSlots;

        std::atomic<int32_t>* taken_;

        explicit Lease(std::atomic<int32_t>& taken) : taken_{&taken}
        {
        }

    public:
        Lease(Lease const&) = delete;
        Lease&
        operator=(Lease const&) = delete;
        Lease&
        operator=(Lease&&) = delete;

        Lease(Lease&& other) noexcept : taken_{std::exchange(other.taken_, nullptr)}
        {
        }

        ~Lease()
        {
            if (taken_ != nullptr)
            {
                taken_->fetch_sub(1, std::memory_order_acq_rel);
            }
        }
    };

    QueueSlots() = default;
    QueueSlots(QueueSlots const&) = delete;
    QueueSlots&
    operator=(QueueSlots const&) = delete;
    QueueSlots(QueueSlots&&) = delete;
    QueueSlots&
    operator=(QueueSlots&&) = delete;
    ~QueueSlots() = default;

    /**
     * @brief Take a slot, if fewer than @p cap are taken.
     *
     * @param cap How many slots may be taken at once.
     * @return The lease, or nothing when all @p cap are taken.
     */
    [[nodiscard]] std::optional<Lease>
    reserve(int32_t cap)
    {
        auto taken = taken_.load(std::memory_order_relaxed);
        do
        {
            if (taken >= cap)
            {
                return std::nullopt;
            }
        } while (not taken_.compare_exchange_weak(
            taken, taken + 1, std::memory_order_acq_rel, std::memory_order_relaxed));
        return Lease{taken_};
    }

    /**
     * @brief How many slots are taken.
     */
    [[nodiscard]] int32_t
    taken() const
    {
        return taken_.load(std::memory_order_acquire);
    }
};

}  // namespace admission::spec
