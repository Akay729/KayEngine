// SPDX-License-Identifier: MIT
#include <string_view>

#include <doctest/doctest.h>

#include "kay/core/Types.h"
#include "kay/net/Address.h"

using kay::net::Address;

TEST_CASE("net::Address: what a player writes is read, and written back")
{
    struct Case
    {
        std::string_view written;
        std::string_view text;
    };
    for (const Case& c :
         {Case{"192.168.1.7", "192.168.1.7:27182"}, Case{"192.168.1.7:5000", "192.168.1.7:5000"},
          Case{"  10.0.0.1\n", "10.0.0.1:27182"}, Case{"fe80::1", "[fe80::1]:27182"},
          Case{"[fe80::1]:5000", "[fe80::1]:5000"}, Case{"[::1]", "[::1]:27182"},
          Case{"::ffff:1.2.3.4", "1.2.3.4:27182"}, Case{"0.0.0.0:65535", "0.0.0.0:65535"}})
    {
        CAPTURE(c.written);
        const auto address = Address::parse(c.written);
        REQUIRE(address.has_value());
        CHECK(address->isValid());
        CHECK((address->text() == c.text));
        CHECK((Address::parse(address->text()) == address));
    }
}

TEST_CASE("net::Address: what is not an address is refused")
{
    for (const std::string_view written : {"",
                                           "  ",
                                           "kay",
                                           "example.com",
                                           "1.2.3",
                                           "1.2.3.4.5",
                                           "256.1.1.1",
                                           "1.2.3.4:",
                                           "1.2.3.4:0",
                                           "1.2.3.4:65536",
                                           "1.2.3.4:80a",
                                           "1.2.3.4:-1",
                                           "[fe80::1",
                                           "[fe80::1]5000",
                                           "[fe80::1]:",
                                           "[]:80",
                                           "fe80:::1",
                                           ":5000",
                                           "1.2.3.4 5",
                                           "1111111111111111111111111111111111111111111111111111111111"})
    {
        CAPTURE(written);
        CHECK_FALSE(Address::parse(written).has_value());
    }
}

TEST_CASE("net::Address: the versions and the values that are told apart")
{
    const Address none;
    CHECK_FALSE(none.isValid());
    CHECK_FALSE(none.isIpv4());
    CHECK((none.text() == "none"));

    const Address four = Address::ipv4(192, 168, 1, 7, 5000);
    CHECK(four.isIpv4());
    CHECK(four.port() == 5000);
    CHECK((four == *Address::parse("192.168.1.7:5000")));
    CHECK((four != Address::ipv4(192, 168, 1, 7, 5001)));
    CHECK((four != Address::ipv4(192, 168, 1, 8, 5000)));

    CHECK((Address::thisComputer(80).text() == "127.0.0.1:80"));
    CHECK_FALSE(Address::everyNetwork(80).isIpv4());
    CHECK((Address::everyNetwork(80).text() == "[::]:80"));
    CHECK((Address::parse("1.2.3.4", 99)->port() == 99));
}
