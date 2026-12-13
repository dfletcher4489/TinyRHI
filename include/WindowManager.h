#pragma once
#if defined(_WIN64)
#include "WinOSWindow.h"
#elif defined(__linux__)
#include "LinuxOSWindow.h"
#endif
#include "OSWindow.h"
#include "StringUtils.h"

struct WindowManager
{
	bool ShouldCloseWindow();

	void GetWindowSize(int* width, int* height);

	int CreateMainWindow(int width, int height, const char* title);

	int PollEvents();

	void GetInternalData(OSWindowInternalData* data);

	void SetWindowTitle(StringView title);

	OSWindow windowData;

	GenericWindowInfo windowKeyData;
};

