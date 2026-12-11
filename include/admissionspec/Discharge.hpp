/** @file */
#pragma once

#include <admissionspec/Obligations.hpp>
#include <admissionspec/SpecLookup.hpp>

#include <concepts>
#include <functional>
#include <type_traits>
#include <utility>

namespace admission::spec {

/**
 * @brief Every duty the handler of type @p T owes: @ref Admitted, then those its spec declares.
 */
template <typename T>
    requires HasAdmissionSpec<T>
using ObligationsOf = SpecOf<T>::Obligations;

/**
 * @brief Whether the handler of type @p T owes the duty @p Duty.
 */
template <typename T, typename Duty>
    requires HasAdmissionSpec<T>
[[nodiscard]] consteval bool
owes()
{
    return detail::ListsDuty<Duty, ObligationsOf<T>>::value;
}

/**
 * @brief Whether the handler of type @p T owes the duty @p Duty, as a constraint.
 */
template <typename T, typename Duty>
concept Owes = owes<T, Duty>();

namespace detail {

template <typename... Ts>
struct Types
{
};

template <typename T, typename List>
struct ProofsOf;

template <typename T, typename... Duties>
struct ProofsOf<T, DutyList<Duties...>>
{
    using type = Types<ProofOf<Duties, T>...>;
};

}  // namespace detail

/**
 * @brief Whether @p Proofs are exactly the proofs the handler of type @p T owes, in the order its
 * spec lists the duties (@ref Admitted first).
 */
template <typename T, typename... Proofs>
concept ProvesAll = HasAdmissionSpec<T> and
    std::same_as<detail::Types<std::remove_cvref_t<Proofs>...>,
                 typename detail::ProofsOf<T, ObligationsOf<T>>::type>;

/**
 * @brief Call @p handler with @p message and one proof for each duty the handler of type @p T owes.
 *
 * A missing, extra or misordered proof does not compile, so a host cannot reach a handler without
 * meeting every duty the spec lists, and adding a duty to a spec breaks every call site until it is
 * met. A handler that names its proofs as parameter types checks the same thing without this call;
 * this one also catches a handler that takes its proofs generically.
 *
 * @code
 * auto body = admitBody<Inventory>(walker, connection, sink);
 * if (not body.admitted)
 * {
 *     return refuse(body);
 * }
 * auto slot = inventorySlots.reserve(kMaxQueued);
 * if (not slot)
 * {
 *     return busy();
 * }
 * discharge<Inventory>(onInventory, message, std::move(*body.admitted), std::move(*slot));
 * @endcode
 *
 * @param handler Called as `handler(message, proofs...)`.
 * @param message The parsed message, or whatever the handler takes in its place.
 * @param proofs The proofs, as rvalues.
 * @return What the handler returns.
 */
template <typename T, typename Handler, typename Message, typename... Proofs>
    requires ProvesAll<T, Proofs...> and (not std::is_lvalue_reference_v<Proofs> and ...) and
    std::invocable<Handler, Message, Proofs...>
decltype(auto)
discharge(Handler&& handler, Message&& message, Proofs&&... proofs)
{
    return std::invoke(
        std::forward<Handler>(handler),
        std::forward<Message>(message),
        std::forward<Proofs>(proofs)...);
}

}  // namespace admission::spec
