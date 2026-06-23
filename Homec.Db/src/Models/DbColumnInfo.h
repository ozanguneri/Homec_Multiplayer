#pragma once

#include <string>

namespace Homec::Db
{
    struct DbColumnInfo
    {
        int ordinalPosition = 0;
        std::string name;
        std::string dataType;
        std::string udtName;
        bool isNullable = false;
        std::string defaultValue;
        int characterMaximumLength = -1;
        int numericPrecision = -1;
        int numericScale = -1;
    };
}
