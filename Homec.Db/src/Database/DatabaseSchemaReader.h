#pragma once

#include "../Models/DbTableInfo.h"
#include "PostgreSqlConnection.h"

#include <string>
#include <vector>

namespace Homec::Db
{
    class DatabaseSchemaReader
    {
    public:
        explicit DatabaseSchemaReader(PostgreSqlConnection& connection);

        bool ReadPublicSchema(std::vector<DbTableInfo>& tables, std::string& errorMessage);

    private:
        PostgreSqlConnection& connection_;
    };
}
