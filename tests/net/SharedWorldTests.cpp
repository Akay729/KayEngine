// SPDX-License-Identifier: MIT
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "NetFixture.h"
#include "ScopedLogLevel.h"
#include "kay/math/Reflection.h"
#include "kay/net/Session.h"
#include "kay/net/SharedTypes.h"
#include "kay/net/SharedWorld.h"
#include "kay/net/ValueCodec.h"
#include "kay/scene/Scene.h"
#include "kay/scene/World.h"

namespace kay::tests
{

enum class Mood : u8
{
    Calm,
    Alert = 5,
    Angry,
};

struct Health
{
    u32 points = 100;
    f32 shield = 0.0f;
    Mood mood = Mood::Calm;
    i32 lastSeen = 0; // of this computer alone
};

struct Place
{
    math::Vec3 position{0.0f};
    math::Quat rotation = glm::identity<math::Quat>();
};

struct Bag
{
    std::string label;
    std::vector<u32> items;
    std::optional<f32> weight;
};

KAY_DESCRIBED(Mood);
KAY_DESCRIBED(Health);
KAY_DESCRIBED(Place);
KAY_DESCRIBED(Bag);

KAY_REFLECT_ENUM(Mood, "tests.Mood", KAY_ENUM_VALUE(Calm, "calm"), KAY_ENUM_VALUE(Alert, "alert"),
                 KAY_ENUM_VALUE(Angry, "angry"))
KAY_REFLECT(Health, "tests.Health", 1, KAY_FIELD(points, .min = 0, .max = 100),
            KAY_FIELD(shield, .min = 0, .max = 1, .step = 0.01), KAY_FIELD(mood),
            KAY_FIELD(lastSeen, .flags = FieldFlags::Local))
KAY_REFLECT(Place, "tests.Place", 1, KAY_FIELD(position, .step = 0.001), KAY_FIELD(rotation))
KAY_REFLECT(Bag, "tests.Bag", 1, KAY_FIELD(label), KAY_FIELD(items), KAY_FIELD(weight))

} // namespace kay::tests

using namespace kay;
using namespace kay::net;
using namespace kay::tests;
using kay::scene::Entity;
using kay::scene::World;

namespace
{

template <typename T>
usize bitsOf(const T& value)
{
    std::vector<std::byte> bytes;
    BitWriter writer(bytes);
    writeValue(writer, value);
    return writer.bitCount();
}

template <typename T>
T throughTheWire(const T& value)
{
    std::vector<std::byte> bytes;
    BitWriter writer(bytes);
    writeValue(writer, value);
    BitReader reader(writer.finish());
    T read{};
    readValue(reader, read);
    CHECK(reader.isDone());
    return read;
}

math::Quat randomRotation(std::mt19937& random)
{
    std::normal_distribution<f32> part;
    const math::Quat rotation(part(random), part(random), part(random), part(random));
    return glm::normalize(rotation);
}

// A computer with its world.
struct Computer
{
    std::unique_ptr<Session> session;
    std::unique_ptr<scene::Scene> scene = std::make_unique<scene::Scene>();
    World* world = &scene->world();
    SharedTypes types = {};
    std::unique_ptr<WorldHost> host = {};
    std::unique_ptr<WorldGuest> guest = {};
    std::vector<Entity> level = {};

    Computer()
    {
        world->registerComponent<Health>("Health");
        world->registerComponent<Place>("Place");
        world->registerComponent<Bag>("Bag");
        types.add<Health>();
        types.add<Place>();
        types.add<Bag>();
        for (u32 i = 0; i < 20; ++i)
        {
            const Entity entity = world->create();
            level.push_back(entity);
            world->add(entity, Place{.position = math::Vec3(static_cast<f32>(i), 0.0f, 0.0f)});
            if (i % 2 == 0)
            {
                world->add(entity, Health{.points = i});
            }
            if (i % 5 == 4)
            {
                world->setParent(entity, level[i - 1]);
            }
        }
    }
};

class SharedParty
{
public:
    explicit SharedParty(u32 guests = 1, WorldHost::Desc desc = {})
    {
        for (u32 i = 0; i <= guests; ++i)
        {
            computers.push_back(std::make_unique<Computer>());
        }
        Computer& host = *computers[0];
        host.session = std::make_unique<Session>(network.createTransport(), sessionDesc(host));
        host.session->host();
        REQUIRE(host.session->open(Address::thisComputer(0)));
        host.host = std::make_unique<WorldHost>(*host.session, *host.world, host.types, desc);
        host.host->shareFromStart(host.level);
    }

    void join(u32 computer)
    {
        Computer& guest = *computers[computer];
        guest.session = std::make_unique<Session>(network.createTransport(), sessionDesc(guest));
        guest.guest = std::make_unique<WorldGuest>(*guest.session, *guest.world, guest.types);
        guest.guest->shareFromStart(guest.level);
        REQUIRE(guest.session->join(computers[0]->session->address()));
    }

    void step(f64 seconds = 1.0 / 60.0)
    {
        network.memory().advance(static_cast<u64>(seconds * 1e9));
        for (const std::unique_ptr<Computer>& computer : computers)
        {
            if (computer->session == nullptr)
            {
                continue;
            }
            computer->session->update(seconds);
            while (const SessionEvent* const event = computer->session->next())
            {
                if (computer->host != nullptr)
                {
                    computer->host->take(*event);
                }
                else
                {
                    computer->guest->take(*event);
                }
            }
            if (computer->host != nullptr)
            {
                computer->host->update(seconds);
            }
            else
            {
                computer->guest->update(seconds);
            }
            computer->session->flush();
        }
    }
    void steps(u32 count)
    {
        for (u32 i = 0; i < count; ++i)
        {
            step();
        }
    }

    TestNetwork network{TestNetwork::Kind::Memory};
    std::vector<std::unique_ptr<Computer>> computers;

private:
    static SessionDesc sessionDesc(const Computer& computer)
    {
        SessionDesc desc;
        desc.contentHash = computer.types.hash();
        return desc;
    }
};

std::unordered_map<u32, Entity> sharedOf(World& world)
{
    std::unordered_map<u32, Entity> shared;
    world.each<const Shared>([&shared](Entity entity, const Shared& id) { shared[id.id.number] = entity; });
    return shared;
}

// Every shared entity of the host is on the guest, with the same components and the same parent, and no
// other.
void checkSame(Computer& host, Computer& guest)
{
    std::unordered_map<u32, Entity> ours = sharedOf(*host.world);
    std::unordered_map<u32, Entity> theirs = sharedOf(*guest.world);
    CHECK(ours.size() == theirs.size());
    const auto same = [&](Entity a, Entity b)
    {
        const Health* const health = host.world->get<Health>(a);
        const Health* const otherHealth = guest.world->get<Health>(b);
        const Place* const place = host.world->get<Place>(a);
        const Place* const otherPlace = guest.world->get<Place>(b);
        const Bag* const bag = host.world->get<Bag>(a);
        const Bag* const otherBag = guest.world->get<Bag>(b);
        if ((health == nullptr) != (otherHealth == nullptr) ||
            (place == nullptr) != (otherPlace == nullptr) || (bag == nullptr) != (otherBag == nullptr))
        {
            return false;
        }
        const Shared* const parent = host.world->get<Shared>(host.world->parent(a));
        const Shared* const otherParent = guest.world->get<Shared>(guest.world->parent(b));
        return (parent == nullptr ? 0 : parent->id.number) ==
                   (otherParent == nullptr ? 0 : otherParent->id.number) &&
               (health == nullptr ||
                (health->points == otherHealth->points && health->mood == otherHealth->mood &&
                 std::abs(health->shield - otherHealth->shield) <= 0.0051f)) &&
               (place == nullptr || (glm::length(place->position - otherPlace->position) <= 0.001f &&
                                     std::abs(glm::dot(place->rotation, otherPlace->rotation)) > 0.99999f)) &&
               (bag == nullptr || (bag->label == otherBag->label && bag->items == otherBag->items &&
                                   bag->weight == otherBag->weight));
    };
    u32 different = 0;
    for (const auto& [id, entity] : ours)
    {
        const auto found = theirs.find(id);
        different += found == theirs.end() || !same(entity, found->second) ? 1u : 0u;
    }
    CHECK(different == 0);
}

} // namespace

TEST_CASE("net::ValueCodec: a value takes the bits that its description asks for, and comes back")
{
    std::mt19937 random(4);
    CHECK(bitsOf(Health{}) == 7 + 7 + 2);
    CHECK(bitsOf(Place{}) == 3 * 8 + 38);
    CHECK(bitsOf(true) == 1);

    const Health health =
        throughTheWire(Health{.points = 37, .shield = 0.503f, .mood = Mood::Angry, .lastSeen = 9});
    CHECK(health.points == 37);
    CHECK(health.shield == doctest::Approx(0.5f));
    CHECK((health.mood == Mood::Angry));
    CHECK(health.lastSeen == 0); // it has not travelled

    const Bag bag{.label = "a bag", .items = {1, 500, ~0u}, .weight = 2.5f};
    const Bag same = throughTheWire(bag);
    CHECK((same.label == bag.label));
    CHECK((same.items == bag.items));
    CHECK((same.weight == bag.weight));
    CHECK_FALSE(throughTheWire(Bag{}).weight.has_value());

    f32 worst = 0.0f; // the distance between two rotations, as points of the sphere of the quaternions
    for (int i = 0; i < 2000; ++i)
    {
        const Place place{.position = math::Vec3(static_cast<f32>(i) * -1.37f, 3.0f, 0.0004f),
                          .rotation = randomRotation(random)};
        const Place read = throughTheWire(place);
        CHECK(glm::length(read.position - place.position) < 0.001f);
        const math::Vec4 a(place.rotation.x, place.rotation.y, place.rotation.z, place.rotation.w);
        const math::Vec4 b(read.rotation.x, read.rotation.y, read.rotation.z, read.rotation.w);
        worst = std::max(worst, std::min(glm::length(a - b), glm::length(a + b)));
    }
    // Half a step, 0.000173, for each of three parts, and for the fourth, which follows from them, three
    // times as much at worst: 0.0006, which is an angle of 0.07 degrees.
    CHECK(glm::degrees(2.0f * worst) < 0.07f);

    // What has no place in a value: the nearest that has.
    const Health wrong = throughTheWire(Health{.points = 900, .shield = -3.0f});
    CHECK(wrong.points == 100);
    CHECK(wrong.shield == 0.0f);
}

TEST_CASE("net::ValueCodec: bytes that are no value are refused, and fill no memory")
{
    std::mt19937 random(8);
    u32 accepted = 0;
    for (int i = 0; i < 20000; ++i)
    {
        std::array<std::byte, 48> bytes;
        std::ranges::generate(bytes, [&random] { return static_cast<std::byte>(random()); });
        const std::span<const std::byte> all(bytes);
        BitReader reader(all.first(random() % all.size()));
        Health health;
        Place place;
        Bag bag;
        readValue(reader, health);
        readValue(reader, place);
        readValue(reader, bag);
        CHECK(bag.items.size() <= bytes.size() * 8);
        if (!reader.hasFailed())
        {
            accepted += 1;
            CHECK(findInvalid(typeOf<Health>(), &health).empty());
            CHECK(std::abs(glm::length(place.rotation) - 1.0f) < 1e-3f);
        }
    }
    CHECK(accepted > 0);
    CHECK(accepted < 15000);
    CHECK(wireHash(typeOf<Health>()) != wireHash(typeOf<Place>()));
    CHECK(wireHash(typeOf<Health>()) == wireHash(typeOf<Health>()));
}

TEST_CASE("net::SharedWorld: a guest sees what the host does to its world")
{
    SharedParty party;
    party.join(1);
    party.steps(30);
    Computer& host = *party.computers[0];
    Computer& guest = *party.computers[1];
    REQUIRE((guest.session->state() == Session::State::Joined));
    CHECK(guest.guest->isComplete());
    checkSame(host, guest);
    CHECK(host.host->statistics().entities == 20);

    host.world->get<Health>(host.level[2])->points = 50;
    const Entity ball = host.world->create();
    host.world->add(ball, Place{.position = math::Vec3(1.0f, 2.0f, 3.0f)});
    const SharedId id = host.host->share(ball);
    CHECK((host.host->share(ball) == id));
    host.world->destroy(host.level[4]);
    host.world->remove<Health>(host.level[6]);
    host.world->setParent(host.level[7], ball);
    party.steps(10);
    checkSame(host, guest);
    CHECK(guest.world->get<Health>(guest.level[2])->points == 50);
    CHECK_FALSE(guest.world->isAlive(guest.level[4]));
    const Entity copy = guest.guest->entityOf(id);
    REQUIRE(guest.world->isAlive(copy));
    CHECK((guest.world->get<Place>(copy)->position == math::Vec3(1.0f, 2.0f, 3.0f)));
    CHECK((guest.world->parent(guest.level[7]) == copy));

    host.world->destroy(ball); // with what depends on it
    party.steps(10);
    checkSame(host, guest);
    CHECK_FALSE(guest.guest->entityOf(id).isValid());
    CHECK_FALSE(guest.world->isAlive(guest.level[7]));
}

TEST_CASE("net::SharedWorld: after many changes, on a bad network, the worlds are the same")
{
    for (const u32 seed : {1u, 2u, 3u, 4u})
    {
        CAPTURE(seed);
        SharedParty party(3);
        party.network.setConditions(
            {.delayMilliseconds = 40.0f, .jitterMilliseconds = 15.0f, .loss = 0.15f, .reordered = 0.15f});
        Computer& host = *party.computers[0];
        std::mt19937 random(seed);
        std::vector<Entity> entities = host.level;
        const auto any = [&]() -> Entity
        {
            return entities[random() % entities.size()];
        };
        party.join(1);
        for (u32 change = 0; change < 1500; ++change)
        {
            std::erase_if(entities, [&](Entity entity) { return !host.world->isAlive(entity); });
            const auto what = static_cast<u32>(random() % 100);
            if (what < 12 || entities.size() < 5)
            {
                const Entity entity = host.world->create();
                host.world->add(entity, Place{});
                host.host->share(entity);
                entities.push_back(entity);
            }
            else if (what < 20)
            {
                host.world->destroy(any());
            }
            else if (what < 30)
            {
                host.world->add(any(),
                                Health{.points = static_cast<u32>(random() % 101), .mood = Mood::Alert});
            }
            else if (what < 35)
            {
                host.world->remove<Health>(any());
            }
            else if (what < 45)
            {
                const Entity child = any();
                const Entity parent = random() % 3 == 0 ? Entity{} : any();
                bool isCircle = false;
                for (Entity above = parent; above.isValid(); above = host.world->parent(above))
                {
                    isCircle = isCircle || above == child;
                }
                if (!isCircle)
                {
                    host.world->setParent(child, parent);
                }
            }
            else if (what < 50)
            {
                host.world->add(
                    any(), Bag{.label = std::string(random() % 40, 'x'), .items = {change}, .weight = {}});
            }
            else if (Place* const place = host.world->get<Place>(any()))
            {
                place->position.x += 0.25f;
                place->rotation = randomRotation(random);
            }
            party.step();
            if (change == 400)
            {
                party.join(2); // in the middle of it all
            }
            if (change == 900)
            {
                party.computers[1]->session->leave();
                party.join(3);
            }
        }
        party.steps(120);
        for (const u32 computer : {2u, 3u})
        {
            CAPTURE(computer);
            CHECK(party.computers[computer]->guest->isComplete());
            checkSame(host, *party.computers[computer]);
        }
    }
}

TEST_CASE(
    "net::SharedWorld: who enters late, or after a game that was of one alone, sees all that has happened")
{
    SharedParty party(2);
    Computer& host = *party.computers[0];
    const auto play = [&host](u32 round)
    {
        host.world->get<Place>(host.level[3])->position.y += 1.0f;
        host.world->get<Health>(host.level[6])->points = 50 + round;
        host.world->destroy(host.level[10 + round]);
        const Entity ball = host.world->create();
        host.world->add(ball, Place{.position = math::Vec3(0.0f, static_cast<f32>(round), 0.0f)});
        host.host->share(ball);
        const Entity gone = host.world->create();
        host.host->share(gone);
        host.world->destroy(gone); // nobody will ever hear of it
    };
    SUBCASE("the host was sharing already") {}
    SUBCASE("the host begins to share a game that has gone on")
    {
        // As after a session that has ended: the numbers begin again, and nothing is as it was loaded.
        play(4);
        party.step();
        host.host = std::make_unique<WorldHost>(*host.session, *host.world, host.types);
        host.host->shareFromStart(host.level, WorldHost::Start::Changed);
        host.world->each<const Shared>([](const Shared&) {});
    }
    play(0);
    party.steps(30);
    play(1);
    party.join(1);
    party.steps(60);
    CHECK(party.computers[1]->guest->isComplete());
    checkSame(host, *party.computers[1]);
    play(2);
    party.join(2);
    party.steps(60);
    CHECK(party.computers[2]->guest->isComplete());
    checkSame(host, *party.computers[1]);
    checkSame(host, *party.computers[2]);
}

TEST_CASE("net::SharedWorld: with few bytes what is near goes first, and the rest comes")
{
    SharedParty party(1, {.sendsPerSecond = 30, .bytesPerSecond = 6000});
    Computer& host = *party.computers[0];
    Computer& guest = *party.computers[1];
    std::vector<SharedId> ids;
    for (u32 i = 0; i < 600; ++i)
    {
        const math::Vec3 position(static_cast<f32>(i), 0.0f, 0.0f);
        scene::EntityDesc desc;
        desc.transform = glm::translate(math::Mat4(1.0f), position);
        const Entity entity = host.scene->createEntity(desc);
        host.world->add(entity, Place{.position = position});
        host.world->add(entity, Bag{.label = "something that takes its room", .items = {}, .weight = {}});
        ids.push_back(host.host->share(entity));
    }
    party.join(1);
    // The guest looks from 400 meters along.
    for (u32 i = 0; i < 40; ++i)
    {
        party.step();
        if (!guest.session->players().empty())
        {
            host.host->setViewpoint(guest.session->players().back().id, math::Vec3(400.0f, 0.0f, 0.0f));
        }
    }
    const auto arrived = [&](u32 first, u32 count)
    {
        u32 there = 0;
        for (u32 i = first; i < first + count; ++i)
        {
            there += guest.guest->entityOf(ids[i]).isValid() ? 1u : 0u;
        }
        return there;
    };
    CHECK(arrived(390, 20) == 20);
    CHECK(arrived(100, 20) < 5);
    CHECK_FALSE(guest.guest->isComplete());
    CHECK(host.host->statistics().waiting > 0);
    CHECK(host.host->statistics().bytesPerSecond <= 7500);
    party.steps(900);
    CHECK(guest.guest->isComplete());
    CHECK(host.host->statistics().waiting == 0);
    checkSame(host, guest);
}

TEST_CASE("net::SharedWorld: a world that moves allocates nothing, and one that is still sends nothing")
{
    SharedParty party;
    party.join(1);
    Computer& host = *party.computers[0];
    party.steps(200);
    const auto moveAll = [&]
    {
        for (const Entity entity : host.level)
        {
            if (Place* const place = host.world->get<Place>(entity))
            {
                place->position.y += 0.01f;
            }
        }
        party.step();
    };
    for (int i = 0; i < 400; ++i)
    {
        moveAll();
    }
    {
        const AllocationCounter counter;
        for (int i = 0; i < 300; ++i)
        {
            moveAll();
        }
        CHECK(counter.count() == 0);
    }
    CHECK(host.host->statistics().bytesPerSecond > 1000);
    party.steps(180);
    CHECK(host.host->statistics().bytesPerSecond == 0);
    checkSame(host, *party.computers[1]);
}

TEST_CASE("net::SharedWorld: what a guest invents does not reach the world of the host")
{
    SharedParty party;
    party.join(1);
    party.steps(30);
    Computer& host = *party.computers[0];
    Computer& guest = *party.computers[1];
    const ScopedLogLevel quiet(LogLevel::Error);
    guest.world->get<Health>(guest.level[0])->points = 77; // of its own world
    party.steps(20);
    CHECK(host.world->get<Health>(host.level[0])->points == 0);
    host.world->get<Health>(host.level[0])->points = 5;
    party.steps(20);
    CHECK(guest.world->get<Health>(guest.level[0])->points == 5);

    std::array<std::byte, 9> nonsense;
    nonsense.fill(std::byte{0xff});
    REQUIRE(guest.session->send(PeerId::Host, Channel{kFirstEngineChannel}, Delivery::Reliable, Lane::Urgent,
                                nonsense));
    party.steps(30);
    CHECK((guest.session->state() == Session::State::Idle)); // put out
    CHECK(host.session->peers().empty());
}
