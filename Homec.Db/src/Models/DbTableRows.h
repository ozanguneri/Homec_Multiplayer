#pragma once

#include "DbCellValue.h"

#include <string>
#include <vector>

namespace Homec::Db
{
    struct DbTableRows
    {
        std::vector<std::string> columns;
        std::vector<std::string> rowIds;
        std::vector<std::vector<DbCellValue>> rows;
        int limit = 100;
    };
}
