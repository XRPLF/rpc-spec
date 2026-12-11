/** @file */
#pragma once

#include <concepts>
#include <utility>

namespace admission::spec {

/**
 * @brief The charge for one message while it is handled: it can rise, never fall.
 *
 * A handler that finds several faults in one message charges for the worst of them. If each
 * fault set the charge, a cheap fault found after a costly one would lower it, and a sender could
 * add the cheap fault on purpose to pay less. This type offers only @ref raiseTo and cannot be
 * copied or assigned, so no code path can lower the charge before the message is done.
 *
 * @tparam Charge The host's charge type, ordered by cost.
 */
template <std::totally_ordered Charge>
class RisingCharge
{
    Charge charge_;

public:
    /**
     * @param floor The charge before any fault is found.
     */
    explicit constexpr RisingCharge(Charge floor) : charge_{std::move(floor)}
    {
    }

    RisingCharge(RisingCharge const&) = delete;
    RisingCharge&
    operator=(RisingCharge const&) = delete;
    RisingCharge(RisingCharge&&) = delete;
    RisingCharge&
    operator=(RisingCharge&&) = delete;
    constexpr ~RisingCharge() = default;

    /**
     * @brief Raise the charge to @p charge, if that is higher.
     *
     * @return Whether the charge rose, so the caller can record why.
     */
    constexpr bool
    raiseTo(Charge const& charge)
    {
        if (not(charge_ < charge))
        {
            return false;
        }
        charge_ = charge;
        return true;
    }

    /**
     * @brief The charge so far.
     */
    [[nodiscard]] constexpr Charge const&
    charge() const noexcept
    {
        return charge_;
    }
};

}  // namespace admission::spec
