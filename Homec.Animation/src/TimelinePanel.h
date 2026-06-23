#pragma once
#include "EditorLayer.h"
#include <functional>
namespace Homec::Animation::Editor { void DrawTimelinePanel(EditorState& state, const std::function<void()>& addKey, const std::function<void()>& deleteKey); }
