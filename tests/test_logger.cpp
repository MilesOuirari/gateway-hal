#define CATCH_CONFIG_MAIN
#include <catch2/catch.hpp>

#include "../hal/log/logger.hpp"

#include <sstream>

using namespace hal::log;

TEST_CASE("Logger writes one JSON line per event", "[logger]")
{
    std::ostringstream os;
    Logger::instance().set_output(os);
    Logger::instance().set_level(Level::Trace);

    LOG_INFO("modbus_read")
        .with("slave", 1)
        .with("count", 4)
        .with("ok", true);

    std::string out = os.str();
    REQUIRE(out.find("\"level\":\"info\"")    != std::string::npos);
    REQUIRE(out.find("\"msg\":\"modbus_read\"") != std::string::npos);
    REQUIRE(out.find("\"slave\":1")             != std::string::npos);
    REQUIRE(out.find("\"count\":4")             != std::string::npos);
    REQUIRE(out.find("\"ok\":true")             != std::string::npos);
    REQUIRE(out.find('\n')                       != std::string::npos);
}

TEST_CASE("Level filtering suppresses lower-priority events", "[logger]")
{
    std::ostringstream os;
    Logger::instance().set_output(os);
    Logger::instance().set_level(Level::Warn);

    LOG_DEBUG("hidden").with("x", 1);
    LOG_INFO("hidden").with("y", 2);
    LOG_WARN("kept").with("z", 3);

    std::string out = os.str();
    REQUIRE(out.find("hidden") == std::string::npos);
    REQUIRE(out.find("kept")   != std::string::npos);
}

TEST_CASE("JSON escapes special characters", "[logger]")
{
    std::ostringstream os;
    Logger::instance().set_output(os);
    Logger::instance().set_level(Level::Info);

    LOG_INFO("payload").with("value", std::string("line1\nline2\t\"quoted\""));

    std::string out = os.str();
    REQUIRE(out.find("\\n")  != std::string::npos);
    REQUIRE(out.find("\\t")  != std::string::npos);
    REQUIRE(out.find("\\\"") != std::string::npos);
}
