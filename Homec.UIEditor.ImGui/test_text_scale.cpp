// Standalone unit test that mirrors the parent-resize logic from main.cpp
// (TransformElementChildrenRecursive) to verify text fontSize stays independent
// of parent scale unless scaleWithParent is true.
//
// Build: cl /std:c++20 /EHsc test_text_scale.cpp
// Run:   .\test_text_scale.exe

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

struct Element {
    std::string id, parentId;
    float x = 0, y = 0, w = 100, h = 32, fontSize = 18;
    bool scaleWithParent = false;
};

struct Screen { std::vector<Element> elements; };

static bool IsChildOfElement(const Element& e, const std::string& parentId) {
    return !parentId.empty() && e.parentId == parentId && e.id != parentId;
}

// Mirrors the production logic exactly.
static void TransformElementChildren(Screen& s, const std::string& parentId,
    float oldX, float oldY, float oldW, float oldH,
    float newX, float newY, float newW, float newH)
{
    if (parentId.empty()) return;
    if (oldX == newX && oldY == newY && oldW == newW && oldH == newH) return;

    const float dx = newX - oldX;
    const float dy = newY - oldY;
    const bool canScale = oldW > 0.0f && oldH > 0.0f;
    const float sx = canScale ? (newW / oldW) : 1.0f;
    const float sy = canScale ? (newH / oldH) : 1.0f;
    const float visualScale = std::max(0.01f, std::min(sx, sy));

    for (auto& child : s.elements) {
        if (!IsChildOfElement(child, parentId)) continue;
        if (canScale) {
            child.x = newX + (child.x - oldX) * sx;
            child.y = newY + (child.y - oldY) * sy;
            child.w = std::max(1.0f, child.w * sx);
            child.h = std::max(1.0f, child.h * sy);
            if (child.scaleWithParent) {
                child.fontSize = std::max(1.0f, child.fontSize * visualScale);
            }
        } else {
            child.x += dx;
            child.y += dy;
        }
    }
}

static int failures = 0;
#define EXPECT_NEAR(actual, expected, tol, msg) do { \
    double a=(double)(actual), e=(double)(expected); \
    if (std::abs(a-e) > (tol)) { ++failures; std::printf("FAIL %s: got %.4f, expected %.4f\n", msg, a, e); } \
    else { std::printf("ok   %s: %.4f\n", msg, a); } \
} while(0)

int main() {
    // Scenario 1: button parent (200x50) with text-bearing child label, resized to 300x80.
    // Text should keep fontSize=18 (default scaleWithParent=false).
    {
        Screen s;
        s.elements.push_back({"btn",      "",     100, 100, 200, 50, 0});
        s.elements.push_back({"btn_text", "btn",  100, 100, 200, 50, 18}); // child inherits parent rect
        TransformElementChildren(s, "btn", 100, 100, 200, 50, 100, 100, 300, 80);
        EXPECT_NEAR(s.elements[1].fontSize, 18.0f, 0.001f, "[default] resize 200x50 -> 300x80, fontSize stays 18");
        EXPECT_NEAR(s.elements[1].w, 300.0f, 0.001f, "[default] child width follows parent (300)");
        EXPECT_NEAR(s.elements[1].h, 80.0f,  0.001f, "[default] child height follows parent (80)");
    }

    // Scenario 2: shrink to 120x30 -- still keep fontSize 18 (default).
    {
        Screen s;
        s.elements.push_back({"btn",      "",     0, 0, 200, 50, 0});
        s.elements.push_back({"btn_text", "btn",  0, 0, 200, 50, 18});
        TransformElementChildren(s, "btn", 0, 0, 200, 50, 0, 0, 120, 30);
        EXPECT_NEAR(s.elements[1].fontSize, 18.0f, 0.001f, "[default] shrink 200x50 -> 120x30, fontSize stays 18");
    }

    // Scenario 3: scaleWithParent=true -> fontSize follows min(sx,sy).
    // 200x50 -> 400x100 means visualScale = min(2, 2) = 2, so fontSize 18 -> 36.
    {
        Screen s;
        s.elements.push_back({"btn",      "",     0, 0, 200, 50, 0});
        Element child{"btn_text", "btn", 0, 0, 200, 50, 18}; child.scaleWithParent = true;
        s.elements.push_back(child);
        TransformElementChildren(s, "btn", 0, 0, 200, 50, 0, 0, 400, 100);
        EXPECT_NEAR(s.elements[1].fontSize, 36.0f, 0.001f, "[opt-in] scaleWithParent=true doubles fontSize");
    }

    // Scenario 4: multiple successive resizes must not drift fontSize when scaleWithParent=false.
    {
        Screen s;
        s.elements.push_back({"btn",      "",     0, 0, 200, 50, 0});
        s.elements.push_back({"btn_text", "btn",  0, 0, 200, 50, 18});
        for (int i = 0; i < 25; ++i) {
            TransformElementChildren(s, "btn", 0, 0, s.elements[0].w, s.elements[0].h, 0, 0, 100 + i*7, 30 + i*3);
            s.elements[0].w = 100 + i*7;
            s.elements[0].h = 30 + i*3;
        }
        EXPECT_NEAR(s.elements[1].fontSize, 18.0f, 0.001f, "[default] no drift after 25 successive resizes");
    }

    if (failures == 0) {
        std::puts("\nAll tests PASSED");
        return 0;
    }
    std::printf("\n%d test(s) FAILED\n", failures);
    return 1;
}
