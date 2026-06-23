#pragma once

#include "../Models/DbTableInfo.h"

#include <vector>

namespace Homec::Db
{
    class TableBrowserPanel
    {
    public:
        bool Draw(const std::vector<DbTableInfo>& tables, int& selectedTableIndex);

    private:
        char filter_[128]{};
    };
}
