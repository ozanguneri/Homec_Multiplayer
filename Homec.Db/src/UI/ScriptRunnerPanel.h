#pragma once

#include "../Models/SqlScriptInfo.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Homec::Db
{
    struct ScriptRunnerDrawResult
    {
        bool runRequested = false;
        int scriptIndex = -1;
    };

    class ScriptRunnerPanel
    {
    public:
        ScriptRunnerDrawResult Draw(
            const std::vector<SqlScriptInfo>& scripts,
            int& selectedScriptIndex,
            const std::filesystem::path& scriptsRoot,
            bool canRunScripts);

    private:
        char filter_[128]{};
    };
}
