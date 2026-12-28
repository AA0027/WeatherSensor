#pragma once

#include <cstdint>
#include <string>

struct WSData
{
    std::string name;
    std::string value;
    std::string unit;
};

struct CSData
{
    std::string datetime;
    int visibility;
    std::string particleCount;
    std::string unit;
    int intensity;
    std::string synopCode;
    double temperature;
};

struct Channel
{
    std::string name;
    std::uint16_t code;
    std::string unit;
};
