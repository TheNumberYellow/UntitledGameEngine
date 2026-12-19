#pragma once

#include "..\Math\Math.h"

#include <format>
#include <string>

enum class CursorType
{
    Arrow,
    Hand,
    Crosshair,
    IBeam,
    Wait,
    Help,
    No,
    SizeAll,
    SizeNESW,
    SizeNS,
    SizeNWSE,
    SizeWE,
    UpArrow
};

namespace Engine
{
    // These functions are defined in platform-specific engine code
    extern float GetElapsedTime();

    extern Vec2i GetWindowSize();
    extern Vec2i GetClientAreaSize();

    extern Vec2i GetMousePosition();
    extern void SetMousePosition(Vec2i pos);
    
    extern bool GetMouseDown(int button = 0);

    extern void DEBUGPrint(std::string string);
    
    template <typename... Args>
    extern void DEBUGPrintf(std::format_string<Args...> fmt, Args&&... args)
    {
        std::string str = std::format(fmt, std::forward<Args>(args)...);
        DEBUGPrint(str);
    }
    extern void Alert(std::string message);
    extern void Error(std::string errorMessage);
    extern void FatalError(std::string errorMessage);

    extern void LockCursor(bool useWindowCenter = false);
    extern void UnlockCursor();

    extern void HideCursor();
    extern void ShowCursor();

    extern void SetMouseCursor(CursorType cursor);

    extern void StopGame();

    extern bool IsGameStopped();

    extern bool IsWindowFocused();

    extern bool FileOpenDialog(std::string& OutFileString, std::string DialogTitle, std::string FileTypeName, std::string FileTypeExt, std::string InitialDirectory = "");
    extern bool FileSaveDialog(std::string& OutFileString, std::string DialogTitle, std::string FileTypeName, std::string FileTypeExt, std::string InitialDirectory = "");

    extern void SetWindowTitleText(std::string Text);

    extern void CreateNewWindow();

    extern std::string GetClipboardString();

    extern void RunCommand(std::string Command);

}