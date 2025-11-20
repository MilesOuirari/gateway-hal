#define CATCH_CONFIG_MAIN
#include <catch2/catch.hpp>

#include "../hal/metrics/metrics.hpp"

using namespace hal::metrics;

TEST_CASE("Counters increment atomically", "[metrics]")
{
    auto& c = Registry::instance().counter("test_counter_total",
                                            "Test counter",
                                            {{"label","a"}});
    uint64_t before = c.value();
    c.inc();
    c.inc(5);
    REQUIRE(c.value() == before + 6);
}

TEST_CASE("Gauges store last value", "[metrics]")
{
    auto& g = Registry::instance().gauge("test_gauge",
                                         "Test gauge");
    g.set(3.14);
    REQUIRE(g.value() == Approx(3.14));
    g.set(-2.5);
    REQUIRE(g.value() == Approx(-2.5));
}

TEST_CASE("Registry renders Prometheus text format", "[metrics]")
{
    Registry::instance().counter("render_test_total", "render help").inc(7);
    Registry::instance().gauge("render_test_gauge", "gauge help").set(42.0);

    std::string body = Registry::instance().render();
    REQUIRE(body.find("# HELP render_test_total render help") != std::string::npos);
    REQUIRE(body.find("# TYPE render_test_total counter")     != std::string::npos);
    REQUIRE(body.find("render_test_total")                    != std::string::npos);
    REQUIRE(body.find("# TYPE render_test_gauge gauge")       != std::string::npos);
}

TEST_CASE("Labels are rendered in Prometheus format", "[metrics]")
{
    Registry::instance().counter("labeled_total", "labeled",
                                 {{"slave","1"},{"fc","3"}}).inc();
    std::string body = Registry::instance().render();
    REQUIRE(body.find("labeled_total{fc=\"3\",slave=\"1\"}") != std::string::npos);
}
