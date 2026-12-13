#include "WindowManager.h"

bool WindowManager::ShouldCloseWindow()
{
	return windowKeyData.shouldBeClosed;
}

void WindowManager::GetWindowSize(int* width, int* height)
{
    *width = windowKeyData.width;
    *height = windowKeyData.height;
}

int WindowManager::CreateMainWindow(int width, int height, const char* title)
{
    int ret = OSCreateWindow(title, width, height, &windowData);

    return ret;
}

int WindowManager::PollEvents()
{
    return OSWindowPollEvents(&windowData, &windowKeyData);
}

void WindowManager::GetInternalData(OSWindowInternalData* data)
{
   OSWindowGetInternalData(&windowData, data);
}

void WindowManager::SetWindowTitle(StringView title)
{
    OSWindowSetText(&windowData, title.stringData);
}