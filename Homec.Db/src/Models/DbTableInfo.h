#pragma once

#include "DbColumnInfo.h"

#include <string>
#include <vector>

namespace Homec::Db
{
    struct DbTableInfo
    {
        std::string schemaName;
        std::string tableName;
        std::vector<DbColumnInfo> columns;

        std::string DisplayName() const
        {
            return schemaName.empty() ? tableName : schemaName + "." + tableName;
        }
    };
}
