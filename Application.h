#pragma once

namespace DK
{
	class DuckingEngine;
	class WindowApplication;
	enum class HardwareSpec : uint8;
}

namespace DK
{
	struct ApplicationInitializeData
	{
#if defined(_DK_WINDOW_)
		ApplicationInitializeData(HINSTANCE hInstance, int showWnd, int width, int height, bool fullScreen, const DKString& levelPath, HardwareSpec hardwareSpec)
			: _hInstance(hInstance)
			, _showWnd(showWnd)
			, _width(width)
			, _height(height)
			, _fullScreen(fullScreen)
			, _levelPath(levelPath)
			, _hardwareSpec(hardwareSpec)
		{}

		HINSTANCE _hInstance;
		int _showWnd;
		int _width;
		int _height;
		bool _fullScreen;
		DKString _levelPath;
		HardwareSpec _hardwareSpec;
#endif
	};

	class Application
	{
	public:
		bool initialize(const ApplicationInitializeData& data);
		bool initializeWindow(HINSTANCE hInstance, int showWnd, int width, int height, bool fullScreen);
		void run();

	private:
		HWND _hwnd;
	};
}
