#pragma once

#if defined(_DEBUG) && defined(_DK_DEBUG_) == 0
#define _DK_DEBUG_
#endif
#if defined(_WIN64) && defined(_DK_WINDOW_) == 0
#define _DK_WINDOW_
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#ifdef _DK_DEBUG_
#define DK_DEBUG_NAME(name) (name)
#include <stdio.h>
#include <intrin.h>
#ifdef _DK_WINDOW_
#include <Windows.h>
#endif
#define BLOCK(category)
#define MAX_LOG_BUFFER_LENGTH 32768
// 로그 버퍼를 매크로 안에 두면 확장되는 곳마다 32KB 스택 슬롯이 생겨 디버그 빌드에서 스택을 소진하므로, 실패 경로에서만 호출되는 함수로 뺀다.
#include <stdarg.h>
#ifdef _DK_WINDOW_
__declspec(noinline) inline void DKLogMessage(const char* file, const int line, const char* format, ...)
{
	char buffer[MAX_LOG_BUFFER_LENGTH];
	int length = sprintf_s(buffer, MAX_LOG_BUFFER_LENGTH, "%s(%d): ", file, line);
	va_list arguments;
	va_start(arguments, format);
	vsprintf_s(buffer + length, MAX_LOG_BUFFER_LENGTH - length, format, arguments);
	va_end(arguments);
	strcat_s(buffer, MAX_LOG_BUFFER_LENGTH, "\n");
	OutputDebugStringA(buffer);
}
__declspec(noinline) inline void DKLogMessageW(const wchar_t* format, ...)
{
	wchar_t buffer[MAX_LOG_BUFFER_LENGTH];
	va_list arguments;
	va_start(arguments, format);
	vswprintf_s(buffer, MAX_LOG_BUFFER_LENGTH, format, arguments);
	va_end(arguments);
	wcscat_s(buffer, MAX_LOG_BUFFER_LENGTH, L"\n");
	OutputDebugStringW(buffer);
}
#endif
#define DK_LOG(text, ...) DKLogMessage(__FILE__, __LINE__, text, __VA_ARGS__)
#define DK_WLOG(text, ...) DKLogMessageW(text, __VA_ARGS__)
#define DK_ASSERT_LOG(condition, text, ...)								\
{																		\
	if ((condition) == false)													\
	{																	\
		DK_LOG(text, __VA_ARGS__);										\
		__debugbreak();													\
	}																	\
}
#define DK_ASSERT_WLOG(condition, text, ...)							\
{																		\
	if ((condition) == false)													\
	{																	\
		DK_WLOG(text, __VA_ARGS__);										\
		__debugbreak();													\
	}																	\
}
#else
#define DK_DEBUG_NAME(name) nullptr
#define BLOCK(category)
#define DK_LOG(...) ((void)0)
#define DK_WLOG(...) ((void)0)
#define DK_ASSERT_LOG(...) ((void)0)
#define DK_ASSERT_WLOG(...) ((void)0)
#endif
