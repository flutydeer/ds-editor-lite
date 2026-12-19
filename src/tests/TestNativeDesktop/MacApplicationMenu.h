#pragma once

class MainMenuView;

namespace MacApplicationMenu {
    bool isCurrent(const MainMenuView &bar);
    bool triggerCommand(char key);
    void reopen(bool hasVisibleWindows);
}
