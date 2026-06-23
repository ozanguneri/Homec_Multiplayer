#pragma once

#include <string>

namespace Homec::Animation::Utils
{
    std::string OpenFileDialog(const wchar_t* filter);
    std::string SaveFileDialog(const wchar_t* filter, const wchar_t* defaultExtension, const std::string& initialPath = {});
}
