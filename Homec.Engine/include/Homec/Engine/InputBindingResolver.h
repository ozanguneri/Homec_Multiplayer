#pragma once

#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace Homec::Engine
{
    class InputBindingResolver
    {
    public:
        static int ToVirtualKey(std::string key)
        {
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) {
                return static_cast<char>(std::toupper(c));
            });

            if (key == "ESC" || key == "ESCAPE") return VK_ESCAPE;
            if (key == "SPACE") return VK_SPACE;
            if (key == "TAB") return VK_TAB;
            if (key == "ENTER" || key == "RETURN") return VK_RETURN;

            if (key.size() == 1 && ((key[0] >= 'A' && key[0] <= 'Z') || (key[0] >= '0' && key[0] <= '9')))
                return key[0];

            if (key.size() >= 2 && key[0] == 'F')
            {
                const int number = std::atoi(key.c_str() + 1);
                if (number >= 1 && number <= 12)
                    return VK_F1 + number - 1;
            }

            return 0;
        }
    };
}
