#pragma once

class QWindow;

void applyMacAppAppearance(bool dark);
void installMacLifecycle(QWindow *mainWindow);
bool isMacAppQuitting();
