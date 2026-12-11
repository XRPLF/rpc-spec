#include <admissionspec/AdmissionDecision.hpp>
#include <admissionspec/AdmissionSpec.hpp>
#include <admissionspec/ChargeSink.hpp>
#include <admissionspec/ConnectionView.hpp>
#include <admissionspec/Discharge.hpp>
#include <admissionspec/Obligations.hpp>
#include <admissionspec/PenaltyClass.hpp>
#include <admissionspec/Pipeline.hpp>
#include <admissionspec/QueueSlots.hpp>
#include <admissionspec/RisingCharge.hpp>
#include <admissionspec/SizeCostRamp.hpp>
#include <admissionspec/SpecLookup.hpp>
#include <admissionspec/Standing.hpp>
#include <admissionspec/Tunable.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace admission::spec;

namespace {

// A duty only the host can meet: here, that the message is not a repeat.
class Router;

struct Deduplicated
{
    template <typename T>
    using ProofFor = Proof<Deduplicated, T, Router>;
};

// The host's issuer of Deduplicated: it remembers what it has seen.
class Router
{
    std::vector<std::string> seen_;

public:
    template <typename T>
    std::optional<ProofOf<Deduplicated, T>>
    firstSighting(std::string const& key)
    {
        if (std::ranges::find(seen_, key) != seen_.end())
        {
            return std::nullopt;
        }
        seen_.push_back(key);
        return ProofOf<Deduplicated, T>{};
    }
};

// Owes only Admitted.
struct Plain
{
};

consteval auto
admissionSpec(std::type_identity<Plain>)
{
    return makeSpec<Plain>(
               tunable<"max_payload_bytes">(uint64_t{1024}, "admission.plain.max_payload_bytes"),
               tunable<"size_ramp">(
                   ramp({{.upToBytes = 1024, .cost = 1.0}}), "admission.plain.size_ramp"))
        .withAttributes({.typeId = 1});
}

// Queues its work, and must not be handled twice.
struct Queued
{
};

consteval auto
admissionSpec(std::type_identity<Queued>)
{
    return makeSpec<Queued>(
               tunable<"max_payload_bytes">(uint64_t{1024}, "admission.queued.max_payload_bytes"),
               tunable<"size_ramp">(
                   ramp({{.upToBytes = 1024, .cost = 1.0}}), "admission.queued.size_ramp"))
        .withAttributes({.typeId = 2})
        .withObligations<HoldsQueueSlot, Deduplicated>();
}

struct Connection
{
    [[nodiscard]] static bool
    privileged()
    {
        return false;
    }

    [[nodiscard]] static bool
    hasFeature(FeatureId)
    {
        return false;
    }

    [[nodiscard]] static bool
    compressionNegotiated()
    {
        return false;
    }
};

static_assert(ConnectionView<Connection>);

// Reports a fixed standing.
struct FixedSink
{
    Standing current{Standing::Ok};

    [[nodiscard]] Standing
    standing() const
    {
        return current;
    }

    [[nodiscard]] Standing
    charge(AdmissionDecision const&) const
    {
        return current;
    }
};

static_assert(ChargeSink<FixedSink>);

template <typename T>
BodyResult<T>
admit(AdmissionDecision decision, Standing standing)
{
    auto sink = FixedSink{.current = standing};
    return admitBody<T>([&](auto&) { return decision; }, Connection{}, sink);
}

// What a handler that names its proofs looks like.
int32_t
handleQueued(
    int32_t message,
    ProofOf<Admitted, Queued>,
    ProofOf<HoldsQueueSlot, Queued>,
    ProofOf<Deduplicated, Queued>)
{
    return message;
}

// Whether a cap-less queue for T compiles.
template <typename T>
concept HasQueueSlots = requires { typename QueueSlots<T>; };

}  // namespace

// Only the issuer makes a proof; nobody copies one.
static_assert(not std::is_default_constructible_v<ProofOf<Admitted, Plain>>);
static_assert(not std::is_copy_constructible_v<ProofOf<Admitted, Plain>>);
static_assert(std::is_nothrow_move_constructible_v<ProofOf<Admitted, Plain>>);
static_assert(not std::is_aggregate_v<ProofOf<Admitted, Plain>>);
static_assert(not std::is_copy_constructible_v<ProofOf<HoldsQueueSlot, Queued>>);
static_assert(std::is_nothrow_move_constructible_v<ProofOf<HoldsQueueSlot, Queued>>);

// Admitted is owed by every spec, and is listed first.
static_assert(owes<Plain, Admitted>());
static_assert(not owes<Plain, HoldsQueueSlot>());
static_assert(std::same_as<ObligationsOf<Plain>, DutyList<Admitted>>);
static_assert(
    std::same_as<ObligationsOf<Queued>, DutyList<Admitted, HoldsQueueSlot, Deduplicated>>);

// A queue compiles only for a type whose spec owes the duty.
static_assert(HasQueueSlots<Queued>);
static_assert(not HasQueueSlots<Plain>);

// discharge takes exactly the owed proofs, in order.
static_assert(ProvesAll<Plain, ProofOf<Admitted, Plain>>);
static_assert(not ProvesAll<Plain>);
static_assert(not ProvesAll<Plain, ProofOf<Admitted, Queued>>);
static_assert(ProvesAll<
              Queued,
              ProofOf<Admitted, Queued>,
              ProofOf<HoldsQueueSlot, Queued>,
              ProofOf<Deduplicated, Queued>>);
static_assert(not ProvesAll<Queued, ProofOf<Admitted, Queued>, ProofOf<HoldsQueueSlot, Queued>>);
static_assert(not ProvesAll<
              Queued,
              ProofOf<Admitted, Queued>,
              ProofOf<Deduplicated, Queued>,
              ProofOf<HoldsQueueSlot, Queued>>);

// A spec that lists a duty twice, or lists Admitted itself, does not compile.
template <typename... Ds>
concept CanDeclare = requires { admissionSpecFor<Plain>().template withObligations<Ds...>(); };
static_assert(CanDeclare<HoldsQueueSlot>);
static_assert(not CanDeclare<HoldsQueueSlot, HoldsQueueSlot>);
static_assert(not CanDeclare<Admitted>);

// The charge only rises, and cannot be reset by assignment.
static_assert(not std::is_copy_assignable_v<RisingCharge<int32_t>>);
static_assert(not std::is_move_assignable_v<RisingCharge<int32_t>>);

TEST(ObligationsTests, admit_body_proves_admission_only_when_the_sender_can_still_send)
{
    EXPECT_TRUE(admit<Plain>(AdmissionDecision::admit(), Standing::Ok).admitted);
    EXPECT_TRUE(admit<Plain>(AdmissionDecision::admit(1.0), Standing::Warn).admitted);
    EXPECT_FALSE(
        admit<Plain>(AdmissionDecision::drop("no", PenaltyClass::Invalid), Standing::Ok).admitted);

    // Admitted, but its charge left the sender at Drop: a host that looked only at the decision
    // would handle it, and gets no proof to do so.
    auto const overLimit = admit<Plain>(AdmissionDecision::admit(1.0), Standing::Drop);
    EXPECT_TRUE(overLimit.decision.admitted());
    EXPECT_FALSE(overLimit.admitted);
}

TEST(ObligationsTests, discharge_hands_the_proofs_to_the_handler)
{
    auto router = Router{};
    auto slots = QueueSlots<Queued>{};

    auto body = admit<Queued>(AdmissionDecision::admit(), Standing::Ok);
    ASSERT_TRUE(body.admitted);
    auto slot = slots.reserve(1);
    ASSERT_TRUE(slot);
    auto first = router.firstSighting<Queued>("a");
    ASSERT_TRUE(first);
    EXPECT_FALSE(router.firstSighting<Queued>("a"));

    EXPECT_EQ(
        discharge<Queued>(
            handleQueued,
            int32_t{7},
            std::move(*body.admitted),
            std::move(*slot),
            std::move(*first)),
        7);
}

TEST(ObligationsTests, queue_slots_stop_at_the_cap_and_come_back_with_the_lease)
{
    auto slots = QueueSlots<Queued>{};
    auto const first = slots.reserve(2);
    auto second = slots.reserve(2);
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    EXPECT_EQ(slots.taken(), 2);
    EXPECT_FALSE(slots.reserve(2));

    // A moved lease holds the slot once: only its last holder gives it back.
    {
        auto const moved = std::move(*second);
        second.reset();
        EXPECT_EQ(slots.taken(), 2);
    }
    EXPECT_EQ(slots.taken(), 1);
    EXPECT_TRUE(slots.reserve(2));
    EXPECT_EQ(slots.taken(), 1);

    // A larger cap for a requested message does not change what is taken.
    auto const requested = slots.reserve(std::numeric_limits<int32_t>::max());
    EXPECT_TRUE(requested);
    EXPECT_EQ(slots.taken(), 2);
}

TEST(ObligationsTests, rising_charge_keeps_the_worst_fault)
{
    auto charge = RisingCharge<int32_t>{1};
    EXPECT_TRUE(charge.raiseTo(400));
    // A cheaper fault found later does not lower it.
    EXPECT_FALSE(charge.raiseTo(250));
    EXPECT_FALSE(charge.raiseTo(400));
    EXPECT_EQ(charge.charge(), 400);
    EXPECT_TRUE(charge.raiseTo(1000));
    EXPECT_EQ(charge.charge(), 1000);
}
