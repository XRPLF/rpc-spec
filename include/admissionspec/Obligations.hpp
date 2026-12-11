/** @file */
#pragma once

#include <concepts>
#include <type_traits>

namespace admission::spec {

/**
 * @brief Evidence that the duty @p Duty was met for one message of type @p T.
 *
 * Only @p Issuer can make one. A handler that takes the proof as a parameter cannot be called
 * until the issuer has run, so the order "meet the duty, then handle" is checked by the compiler
 * rather than by review. A proof holds nothing and costs nothing at run time.
 *
 * A proof can be moved, so the issuer's work can be handed to a job that runs later, but not
 * copied, so one issue covers one message. The compiler cannot stop code from moving a proof and
 * then reading the moved-from one: moving out of a proof means that part of the code is done with
 * it.
 *
 * @tparam Duty The duty's tag type (see @ref DutyList).
 * @tparam T The message type.
 * @tparam Issuer The one type that may make the proof.
 */
template <typename Duty, typename T, typename Issuer>
class Proof
{
    friend Issuer;

    constexpr Proof() = default;

public:
    Proof(Proof const&) = delete;
    Proof&
    operator=(Proof const&) = delete;
    constexpr Proof(Proof&&) noexcept = default;
    constexpr Proof&
    operator=(Proof&&) noexcept = default;
    constexpr ~Proof() = default;
};

/**
 * @brief The duties a message type's handler owes, as tag types.
 *
 * A duty is an empty type whose member alias template `ProofFor<T>` names the proof that it was
 * met for a message of type @c T: usually a @ref Proof whose issuer is the code that does the
 * work. The library declares @ref Admitted, which every spec owes, and @ref HoldsQueueSlot; a host
 * declares its own for the work only it can do, such as checking a reply answers a request it
 * made.
 *
 * @code
 * struct Deduplicated
 * {
 *     template <typename T>
 *     using ProofFor = admission::spec::Proof<Deduplicated, T, Router>;
 * };
 * @endcode
 */
template <typename... Duties>
struct DutyList
{
};

/**
 * @brief The proof that the duty @p Duty was met for a message of type @p T.
 */
template <typename Duty, typename T>
using ProofOf = Duty::template ProofFor<T>;

class BodyStage;

/**
 * @brief The duty every spec owes: the message passed the admission stages, and its charge left
 * the sender able to send.
 *
 * @ref admitBody issues the proof (see @ref BodyResult::admitted). A handler that takes it cannot
 * be reached by a message the stages refused, nor by one admitted after its sender ran out.
 */
struct Admitted
{
    template <typename T>
    using ProofFor = Proof<Admitted, T, BodyStage>;
};

namespace detail {

template <typename Duty, typename List>
struct ListsDuty;

template <typename Duty, typename... Duties>
struct ListsDuty<Duty, DutyList<Duties...>>
    : std::bool_constant<(std::same_as<Duty, Duties> or ...)>
{
};

template <typename Duty, typename... Duties>
inline constexpr bool kListsDuty = ListsDuty<Duty, DutyList<Duties...>>::value;

/**
 * @brief Whether no duty appears twice in @p Duties.
 */
template <typename... Duties>
[[nodiscard]] consteval bool
distinctDuties()
{
    if constexpr (sizeof...(Duties) == 0)
    {
        return true;
    }
    else
    {
        return []<typename First, typename... Rest> {
            return not kListsDuty<First, Rest...> and distinctDuties<Rest...>();
        }.template operator()<Duties...>();
    }
}

}  // namespace detail

/**
 * @brief Whether no duty appears twice in @p Duties.
 */
template <typename... Duties>
concept DistinctDuties = detail::distinctDuties<Duties...>();

}  // namespace admission::spec
