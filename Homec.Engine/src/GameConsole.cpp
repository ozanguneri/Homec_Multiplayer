#include "Homec/Engine/GameConsole.h"
#include "Homec/Engine/Input.h"

using namespace Homec::Engine;

void GameConsole::Open()
{
    m_Open = true;
    m_InputText.clear();
    Input::ConsoleOpen = true;
    Input::CharBufferCount = 0;
}

void GameConsole::Close()
{
    m_Open = false;
    m_InputText.clear();
    Input::ConsoleOpen = false;
}

void GameConsole::OnChar(wchar_t ch)
{
    if (!m_Open) return;
    if (m_InputText.size() < 128)
        m_InputText += ch;
}

void GameConsole::OnBackspace()
{
    if (!m_Open) return;
    if (!m_InputText.empty())
        m_InputText.pop_back();
}

bool GameConsole::Submit(std::wstring& outCommand)
{
    if (!m_Open || m_InputText.empty())
        return false;

    outCommand = m_InputText;
    m_InputText.clear();
    return true;
}

void GameConsole::SetResult(const std::wstring& text, bool isError)
{
    m_ResultText    = text;
    m_ResultTimer   = 3.0f;
    m_ResultIsError = isError;
}

void GameConsole::UpdateTimer(float dt)
{
    if (m_ResultTimer > 0.0f)
        m_ResultTimer -= dt;
}
