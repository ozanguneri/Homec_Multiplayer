#pragma once

#include <string>

namespace Homec::Db
{
    struct DbCellValue
    {
        bool isNull = false;
        std::string value;
    };
}
