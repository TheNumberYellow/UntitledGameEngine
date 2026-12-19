#include <Windows.h>
#include <xinput.h>

#include <locale>
#include <codecvt>
#include <string_view>
#include <iostream>
#include <shobjidl.h>

#include "..\GameEngine.h"

using namespace std::literals;

static bool running = true;
static HWND WindowHandle;
static HINSTANCE Instance;
static ModuleManager Modules;

static bool cursorLocked = false;
static bool cursorHidden = false;

static bool inFocus = false;

static int64_t TICKS_PER_SECOND;
static int64_t LAST_FRAME_TICK_COUNT;
static int64_t PROGRAM_START_TICK_COUNT;

static UINT RawInputBufferSize = 64 * sizeof(RAWINPUT);
static void* RawInputBuffer = nullptr;

static Vec2i CursorResetPos = Vec2i(0, 0);

// Convert a wide Unicode string to an UTF8 string
std::string utf8_encode(const std::wstring& wstr)
{
    if (wstr.empty()) return std::string();
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string strTo(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
    return strTo;
}

float Engine::GetElapsedTime()
{
    int64_t tickCount;
    QueryPerformanceCounter((LARGE_INTEGER*)&tickCount);

    float seconds = ((float)(tickCount - PROGRAM_START_TICK_COUNT) / (float)TICKS_PER_SECOND);

    return seconds;
}

Vec2i Engine::GetWindowSize()
{
    RECT screenRect;
    GetWindowRect(WindowHandle, &screenRect);

    return Vec2i(screenRect.right - screenRect.left, screenRect.bottom - screenRect.top);
}

Vec2i Engine::GetClientAreaSize()
{
    RECT clientRect;
    GetClientRect(WindowHandle, &clientRect);

    return Vec2i(clientRect.right, clientRect.bottom);
}

Vec2i Engine::GetMousePosition()
{
    POINT p;
    GetCursorPos(&p);
    ScreenToClient(WindowHandle, &p);

    return Vec2i(p.x, p.y);
}

void Engine::SetMousePosition(Vec2i pos)
{
    POINT cursorPos;
    cursorPos.x = pos.x;
    cursorPos.y = pos.y;

    ClientToScreen(WindowHandle, &cursorPos);

    SetCursorPos(cursorPos.x, cursorPos.y);
}

bool Engine::GetMouseDown(int button)
{
    switch (button)
    {
    case 0:
        return GetAsyncKeyState(VK_LBUTTON);
    case 1:
        return GetAsyncKeyState(VK_RBUTTON);
    default:
        return false;
    }
}

void Engine::DEBUGPrint(std::string string)
{
    OutputDebugStringA((LPCSTR)((string + "\n").c_str()));
}

void Engine::Alert(std::string message)
{
    Engine::UnlockCursor();
    Engine::ShowCursor();

    MessageBoxA(NULL, message.c_str(), "Alert", MB_OK | MB_ICONINFORMATION | MB_TASKMODAL);
}

void Engine::Error(std::string errorMessage)
{
    Engine::UnlockCursor();
    Engine::ShowCursor();

    MessageBoxA(NULL, errorMessage.c_str(), "Error", MB_OK | MB_ICONEXCLAMATION | MB_TASKMODAL);
}

void Engine::FatalError(std::string errorMessage)
{
    Engine::UnlockCursor();
    Engine::ShowCursor();

    MessageBoxA(NULL, errorMessage.c_str(), "FatalError", MB_OK | MB_ICONEXCLAMATION | MB_TASKMODAL);
    exit(EXIT_FAILURE);
}

void Engine::LockCursor(bool useWindowCenter)
{
    cursorLocked = true;
    if (useWindowCenter)
    {
        Vec2i windowSize = GetClientAreaSize();
        CursorResetPos = Vec2i(windowSize.x / 2, windowSize.y / 2);
    }
    else
    {
        CursorResetPos = GetMousePosition();
    }
}

void Engine::UnlockCursor()
{
    cursorLocked = false;
}

void Engine::HideCursor()
{
    if (!cursorHidden)
    {
        ::ShowCursor(false);
        cursorHidden = true;
    }
}

void Engine::ShowCursor()
{
    if (cursorHidden)
    {
        ::ShowCursor(true);
        cursorHidden = false;
    }
}

void Engine::SetMouseCursor(CursorType cursor)
{
    LPCTSTR cursorID;
    switch (cursor)
    {
    case CursorType::Arrow:
        cursorID = IDC_ARROW;
        break;
    case CursorType::Hand:
        cursorID = IDC_HAND;
        break;
    case CursorType::Crosshair:
        cursorID = IDC_CROSS;
        break;
    case CursorType::IBeam:
        cursorID = IDC_IBEAM;
        break;
    case CursorType::Wait:
        cursorID = IDC_WAIT;
        break;
    case CursorType::Help:
        cursorID = IDC_HELP;
        break;
    case CursorType::No:
        cursorID = IDC_NO;
        break;
    case CursorType::SizeAll:
        cursorID = IDC_SIZEALL;
        break;
    case CursorType::SizeNESW:
        cursorID = IDC_SIZENESW;
        break;
    case CursorType::SizeNS:
        cursorID = IDC_SIZENS;
        break;
    case CursorType::SizeNWSE:
        cursorID = IDC_SIZENWSE;
        break;
    case CursorType::SizeWE:
        cursorID = IDC_SIZEWE;
        break;
    case CursorType::UpArrow:
        cursorID = IDC_UPARROW;
        break;
    default:
        Engine::FatalError("Invalid mouse cursor type.");
        return;
    }

    HCURSOR hCursor = LoadCursor(NULL, cursorID);
    SetCursor(hCursor);
}

void Engine::StopGame()
{
    running = false;
}

bool Engine::IsGameStopped()
{
    return !running;
}

bool Engine::IsWindowFocused()
{
    return inFocus;
}

bool Engine::FileOpenDialog(std::string& OutFileString, std::string DialogTitle, std::string FileTypeName, std::string FileTypeExt, std::string InitialDirectory)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr))
    {
        Engine::Error("Failed to initialize COM library for file dialog.");
        return false;
    }

    IFileOpenDialog* pFileOpen;

    hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));

    if (FAILED(hr))
    {
        Engine::Error("Failed to create file open dialog instance.");
        CoUninitialize();
        return false;
    }

    // Set the file types to display
    std::wstring wFileTypeName = std::wstring(FileTypeName.begin(), FileTypeName.end());
    std::wstring wFileTypeExt = std::wstring(FileTypeExt.begin(), FileTypeExt.end());
    COMDLG_FILTERSPEC filterSpec;
    filterSpec.pszName = wFileTypeName.c_str();
    filterSpec.pszSpec = wFileTypeExt.c_str();
    pFileOpen->SetFileTypes(1, &filterSpec);

    // Set the dialog title
    std::wstring wDialogTitle = std::wstring(DialogTitle.begin(), DialogTitle.end());
    pFileOpen->SetTitle(wDialogTitle.c_str());

    // Set the initial directory if provided
    if (!InitialDirectory.empty())
    {
        std::wstring wInitialDirectory = std::wstring(InitialDirectory.begin(), InitialDirectory.end());
        std::wstring wInitialDirectoryAbsolute = std::filesystem::absolute(wInitialDirectory).wstring();
        IShellItem* pInitialDir;
        hr = SHCreateItemFromParsingName(wInitialDirectoryAbsolute.c_str(), NULL, IID_PPV_ARGS(&pInitialDir));
        if (SUCCEEDED(hr))
        {
            pFileOpen->SetFolder(pInitialDir);
            pInitialDir->Release();
        }
    }

    // Show the dialog
    hr = pFileOpen->Show(WindowHandle);
    if (FAILED(hr))
    {
        pFileOpen->Release();
        CoUninitialize();
        return false; // User cancelled or an error occurred
    }

    // Get the selected file
    IShellItem* pSelectedItem;
    hr = pFileOpen->GetResult(&pSelectedItem);
    if (FAILED(hr))
    {
        pFileOpen->Release();
        CoUninitialize();
        return false;
    }

    PWSTR pszFilePath;
    hr = pSelectedItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
    if (FAILED(hr))
    {
        pSelectedItem->Release();
        pFileOpen->Release();
        CoUninitialize();
        return false;
    }

    std::wstring wFilePath(pszFilePath);
    OutFileString = utf8_encode(wFilePath);

    CoTaskMemFree(pszFilePath);
    pSelectedItem->Release();
    pFileOpen->Release();
    CoUninitialize();
    return true;
}

bool Engine::FileSaveDialog(std::string& OutFileString, std::string DialogTitle, std::string FileTypeName, std::string FileTypeExt, std::string InitialDirectory)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr))
    {
        Engine::Error("Failed to initialize COM library for file dialog.");
        return false;
    }

    IFileSaveDialog* pFileSave;

    hr = CoCreateInstance(CLSID_FileSaveDialog, NULL, CLSCTX_ALL, IID_IFileSaveDialog, reinterpret_cast<void**>(&pFileSave));

    if (FAILED(hr))
    {
        Engine::Error("Failed to create file save dialog instance.");
        CoUninitialize();
        return false;
    }
    // Set the file type extension to save
    std::wstring wDefaultExtension = std::wstring(FileTypeExt.begin(), FileTypeExt.end());
    // Remove the leading '*' and '.' characters if present
    if (!wDefaultExtension.empty() && wDefaultExtension[0] == L'*')
    {
        wDefaultExtension.erase(0, 1);
    }
    if (!wDefaultExtension.empty() && wDefaultExtension[0] == L'.')
    {
        wDefaultExtension.erase(0, 1);
    }
    pFileSave->SetDefaultExtension(wDefaultExtension.c_str());

    // Set the file types to display
    std::wstring wFileTypeName = std::wstring(FileTypeName.begin(), FileTypeName.end());
    std::wstring wFileTypeExt = std::wstring(FileTypeExt.begin(), FileTypeExt.end());
    COMDLG_FILTERSPEC filterSpec;
    filterSpec.pszName = wFileTypeName.c_str();
    filterSpec.pszSpec = wFileTypeExt.c_str();
    pFileSave->SetFileTypes(1, &filterSpec);

    // Set the dialog title
    std::wstring wDialogTitle = std::wstring(DialogTitle.begin(), DialogTitle.end());
    pFileSave->SetTitle(wDialogTitle.c_str());

    // Set the initial directory if provided
    if (!InitialDirectory.empty())
    {
        std::wstring wInitialDirectory = std::wstring(InitialDirectory.begin(), InitialDirectory.end());
        std::wstring wInitialDirectoryAbsolute = std::filesystem::absolute(wInitialDirectory).wstring();
        IShellItem* pInitialDir;
        hr = SHCreateItemFromParsingName(wInitialDirectoryAbsolute.c_str(), NULL, IID_PPV_ARGS(&pInitialDir));
        if (SUCCEEDED(hr))
        {
            pFileSave->SetFolder(pInitialDir);
            pInitialDir->Release();
        }
    }

    // Show the dialog
    hr = pFileSave->Show(WindowHandle);
    if (FAILED(hr))
    {
        pFileSave->Release();
        CoUninitialize();
        return false; // User cancelled or an error occurred
    }
    // Get the selected file
    IShellItem* pSelectedItem;
    hr = pFileSave->GetResult(&pSelectedItem);
    if (FAILED(hr))
    {
        pFileSave->Release();
        CoUninitialize();
        return false;
    }

    PWSTR pszFilePath;
    hr = pSelectedItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
    if (FAILED(hr))
    {
        pSelectedItem->Release();
        pFileSave->Release();
        CoUninitialize();
        return false;
    }

    std::wstring wFilePath(pszFilePath);
    OutFileString = utf8_encode(wFilePath);

    CoTaskMemFree(pszFilePath);
    pSelectedItem->Release();
    pFileSave->Release();
    CoUninitialize();
    return true;
}

void Engine::SetWindowTitleText(std::string Text)
{
    SetWindowTextA(WindowHandle, Text.c_str());
}

void GetKeyboardState(InputModule& inputs)
{
    inputs.SetKeyDown(Key::A, GetAsyncKeyState('A'));
    inputs.SetKeyDown(Key::B, GetAsyncKeyState('B'));
    inputs.SetKeyDown(Key::C, GetAsyncKeyState('C'));
    inputs.SetKeyDown(Key::D, GetAsyncKeyState('D'));
    inputs.SetKeyDown(Key::E, GetAsyncKeyState('E'));
    inputs.SetKeyDown(Key::F, GetAsyncKeyState('F'));
    inputs.SetKeyDown(Key::G, GetAsyncKeyState('G'));
    inputs.SetKeyDown(Key::H, GetAsyncKeyState('H'));
    inputs.SetKeyDown(Key::I, GetAsyncKeyState('I'));
    inputs.SetKeyDown(Key::J, GetAsyncKeyState('J'));
    inputs.SetKeyDown(Key::K, GetAsyncKeyState('K'));
    inputs.SetKeyDown(Key::L, GetAsyncKeyState('L'));
    inputs.SetKeyDown(Key::M, GetAsyncKeyState('M'));
    inputs.SetKeyDown(Key::N, GetAsyncKeyState('N'));
    inputs.SetKeyDown(Key::O, GetAsyncKeyState('O'));
    inputs.SetKeyDown(Key::P, GetAsyncKeyState('P'));
    inputs.SetKeyDown(Key::Q, GetAsyncKeyState('Q'));
    inputs.SetKeyDown(Key::R, GetAsyncKeyState('R'));
    inputs.SetKeyDown(Key::S, GetAsyncKeyState('S'));
    inputs.SetKeyDown(Key::T, GetAsyncKeyState('T'));
    inputs.SetKeyDown(Key::U, GetAsyncKeyState('U'));
    inputs.SetKeyDown(Key::V, GetAsyncKeyState('V'));
    inputs.SetKeyDown(Key::W, GetAsyncKeyState('W'));
    inputs.SetKeyDown(Key::X, GetAsyncKeyState('X'));
    inputs.SetKeyDown(Key::Y, GetAsyncKeyState('Y'));
    inputs.SetKeyDown(Key::Z, GetAsyncKeyState('Z'));

    inputs.SetKeyDown(Key::Zero, GetAsyncKeyState(0x30));
    inputs.SetKeyDown(Key::One, GetAsyncKeyState(0x31));
    inputs.SetKeyDown(Key::Two, GetAsyncKeyState(0x32));
    inputs.SetKeyDown(Key::Three, GetAsyncKeyState(0x33));
    inputs.SetKeyDown(Key::Four, GetAsyncKeyState(0x34));
    inputs.SetKeyDown(Key::Five, GetAsyncKeyState(0x35));
    inputs.SetKeyDown(Key::Six, GetAsyncKeyState(0x36));
    inputs.SetKeyDown(Key::Seven, GetAsyncKeyState(0x37));
    inputs.SetKeyDown(Key::Eight, GetAsyncKeyState(0x38));
    inputs.SetKeyDown(Key::Nine, GetAsyncKeyState(0x39));

    inputs.SetKeyDown(Key::Space, GetAsyncKeyState(VK_SPACE));
    inputs.SetKeyDown(Key::Alt, GetAsyncKeyState(VK_MENU));
    inputs.SetKeyDown(Key::Tab, GetAsyncKeyState(VK_TAB));
    inputs.SetKeyDown(Key::Shift, GetAsyncKeyState(VK_SHIFT));
    inputs.SetKeyDown(Key::Ctrl, GetAsyncKeyState(VK_CONTROL));

    inputs.SetKeyDown(Key::Up, GetAsyncKeyState(VK_UP));
    inputs.SetKeyDown(Key::Down, GetAsyncKeyState(VK_DOWN));
    inputs.SetKeyDown(Key::Left, GetAsyncKeyState(VK_LEFT));
    inputs.SetKeyDown(Key::Right, GetAsyncKeyState(VK_RIGHT));

    inputs.SetKeyDown(Key::Delete, GetAsyncKeyState(VK_DELETE));
    inputs.SetKeyDown(Key::Enter, GetAsyncKeyState(VK_RETURN));

    inputs.SetKeyDown(Key::Plus, GetAsyncKeyState(VK_OEM_PLUS));
    inputs.SetKeyDown(Key::Minus, GetAsyncKeyState(VK_OEM_MINUS));

    inputs.SetKeyDown(Key::Escape, GetAsyncKeyState(VK_ESCAPE));

    inputs.GetMouseState().SetMouseButtonDown(MouseButton::LMB, GetAsyncKeyState(VK_LBUTTON));
    inputs.GetMouseState().SetMouseButtonDown(MouseButton::RMB, GetAsyncKeyState(VK_RBUTTON));
    inputs.GetMouseState().SetMouseButtonDown(MouseButton::MIDDLE, GetAsyncKeyState(VK_MBUTTON));
    inputs.GetMouseState().SetMouseButtonDown(MouseButton::BACK, GetAsyncKeyState(VK_XBUTTON1));
    inputs.GetMouseState().SetMouseButtonDown(MouseButton::FORWARD, GetAsyncKeyState(VK_XBUTTON2));
}

void GetControllerState(InputModule& inputs)
{
    DWORD dwResult;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i)
    {
        XINPUT_STATE state;
        ZeroMemory(&state, sizeof(XINPUT_STATE));

        dwResult = XInputGetState(i, &state);

        GamepadState& GamepadState = inputs.GetGamepadState(i);

        if (dwResult == ERROR_SUCCESS)
        {
            GamepadState.SetEnabled(true);

            XINPUT_GAMEPAD Gamepad = state.Gamepad;

            Vec2f LeftStickAxis;
            Vec2f LeftInputAxis = Vec2f(Gamepad.sThumbLX, Gamepad.sThumbLY);
            float LeftStickMag = LeftInputAxis.Magnitude();

            Vec2f LeftStickDir = Vec2f(LeftInputAxis.x / LeftStickMag, LeftInputAxis.y / LeftStickMag);

            if (Math::magnitude(LeftInputAxis) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE)
            {
                if (LeftStickMag > 32767) LeftStickMag = 32767;

                LeftStickMag -= XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE;

                LeftStickMag = LeftStickMag / (32767 - XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);

                LeftStickAxis.x = LeftStickDir.x * LeftStickMag;
                LeftStickAxis.y = LeftStickDir.y * LeftStickMag;
            }
            else
            {
                LeftStickAxis.x = 0.0f;
                LeftStickAxis.y = 0.0f;
            }

            Vec2f RightStickAxis;
            Vec2f RightInputAxis = Vec2f(Gamepad.sThumbRX, Gamepad.sThumbRY);
            float RightStickMag = RightInputAxis.Magnitude();

            Vec2f RightStickDir = Vec2f(RightInputAxis.x / RightStickMag, RightInputAxis.y / RightStickMag);

            if (Math::magnitude(RightInputAxis) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE)
            {
                if (RightStickMag > 32767) RightStickMag = 32767;

                RightStickMag -= XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE;

                RightStickMag = RightStickMag / (32767 - XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);

                RightStickAxis.x = RightStickDir.x * RightStickMag;
                RightStickAxis.y = RightStickDir.y * RightStickMag;
            }
            else
            {
                RightStickAxis.x = 0.0f;
                RightStickAxis.y = 0.0f;
            }

            float LeftTriggerAnalog = 0.0f;
            float RightTriggerAnalog = 0.0f;

            if (Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD)
            {
                LeftTriggerAnalog = (float)Gamepad.bLeftTrigger / 255;
            }

            if (Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD)
            {
                RightTriggerAnalog = (float)Gamepad.bRightTrigger / 255;
            }

            GamepadState.UpdateLeftStickAxis(LeftStickAxis);
            GamepadState.UpdateRightStickAxis(RightStickAxis);

            GamepadState.UpdateLeftTriggerAnalog(LeftTriggerAnalog);
            GamepadState.UpdateRightTriggerAnalog(RightTriggerAnalog);

            GamepadState.SetButtonDown(Button::Face_North, Gamepad.wButtons & XINPUT_GAMEPAD_Y);
            GamepadState.SetButtonDown(Button::Face_West, Gamepad.wButtons & XINPUT_GAMEPAD_X);
            GamepadState.SetButtonDown(Button::Face_East, Gamepad.wButtons & XINPUT_GAMEPAD_B);
            GamepadState.SetButtonDown(Button::Face_South, Gamepad.wButtons & XINPUT_GAMEPAD_A);

            GamepadState.SetButtonDown(Button::DPad_Up, Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_UP);
            GamepadState.SetButtonDown(Button::DPad_Left, Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT);
            GamepadState.SetButtonDown(Button::DPad_Right, Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT);
            GamepadState.SetButtonDown(Button::DPad_Down, Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN);

            GamepadState.SetButtonDown(Button::Start, Gamepad.wButtons & XINPUT_GAMEPAD_START);
            GamepadState.SetButtonDown(Button::Back, Gamepad.wButtons & XINPUT_GAMEPAD_BACK);

            GamepadState.SetButtonDown(Button::Shoulder_Left, Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER);
            GamepadState.SetButtonDown(Button::Shoulder_Right, Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER);

            GamepadState.SetButtonDown(Button::Thumb_Left, Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB);
            GamepadState.SetButtonDown(Button::Thumb_Right, Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB);
        }
        else
        {

            GamepadState.SetEnabled(false);
        }
    }
}

// Window callback function
LRESULT CALLBACK WindowProc(_In_ HWND WindowHandle, _In_ UINT Message, _In_ WPARAM wParam, _In_ LPARAM lParam)
{
    ModuleManager* modules;
    if (Message == WM_NCCREATE)
    {
        LPCREATESTRUCT lpcs = reinterpret_cast<LPCREATESTRUCT>(lParam);
        modules = static_cast<ModuleManager*>(lpcs->lpCreateParams);
        // Store the module manager pointer for later
        SetWindowLongPtr(WindowHandle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(modules));
    }
    else
    {
        modules = reinterpret_cast<ModuleManager*>(GetWindowLongPtr(WindowHandle, GWLP_USERDATA));
    }

    switch (Message)
    {
    case WM_CLOSE:
        Engine::StopGame();
        DestroyWindow(WindowHandle);
        break;
    case WM_DESTROY:
        running = false;
        break;
    case WM_SIZE:
    {
        Vec2i newSize = { LOWORD(lParam), HIWORD(lParam) };

        if (modules->AreAllModulesInitialized())
        {
            UIModule* ui = modules->GetUI();
            ui->Resize(newSize);

            GraphicsModule* graphics = modules->GetGraphics();
            graphics->Resize(newSize);

            InputModule* input = modules->GetInput();
            input->Resize(newSize);

            modules->GetText()->Resize(newSize);

            Resize(newSize);
        
            graphics->OnFrameStart();
            ui->OnFrameStart();
            Update(0.0);
            graphics->OnFrameEnd();
            ui->OnFrameEnd();
        }

        break;
    }
    case WM_CHAR:
        if (modules->AreAllModulesInitialized())
        {
            if (Engine::IsWindowFocused())
            {
                InputModule* input = modules->GetInput();
                input->InputCharacter((char)wParam);
            }
        }
        break;

    case WM_MOUSEWHEEL:
    {
        if (Engine::IsWindowFocused())
        {
            InputModule* input = modules->GetInput();

            int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);

            zDelta /= WHEEL_DELTA;

            input->UpdateMouseWheel(zDelta);
        }
        break;
    }
    case WM_SYSCOMMAND:
        // Catch the behaviour of pressing the ALT button and discard it
        if (wParam == SC_KEYMENU && (lParam >> 16) <= 0) return 0;
        return DefWindowProc(WindowHandle, Message, wParam, lParam);
    case WM_SETFOCUS:
        inFocus = true;
        break;
    case WM_KILLFOCUS:
        inFocus = false;
        break;
    case WM_INPUT:
        if (cursorLocked)
        {
            if (modules->AreAllModulesInitialized())
            {
                for (;;)
                {
                    UINT dwSize = RawInputBufferSize;
                    GetRawInputData((HRAWINPUT)lParam, RID_INPUT, RawInputBuffer, &dwSize, sizeof(RAWINPUTHEADER));
                    RAWINPUT* raw = (RAWINPUT*)RawInputBuffer;
                    if (raw->header.dwType == RIM_TYPEMOUSE)
                    {
                        InputModule* input = modules->GetInput();
                        input->GetMouseState().AddToDeltaPos(Vec2i(raw->data.mouse.lLastX, raw->data.mouse.lLastY));
                    }
                    // Check if there are more raw input messages in the queue
                    if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, NULL, &dwSize, sizeof(RAWINPUTHEADER)) == 0)
                    {
                        break; // No more messages to process
                    }
                }

            }
        }
        break;
    default:
        return DefWindowProc(WindowHandle, Message, wParam, lParam);
    }
    return 0;
}


// Program entry point
int WinMain(_In_ HINSTANCE InInstance, _In_opt_ HINSTANCE InPreviousInstance, _In_ LPSTR CommandLine, _In_ int ShowCommand)
{
    // Command line options
    bool waitForDebugger = false;

    LPWSTR* argList;
    int argCount;
    argList = CommandLineToArgvW(GetCommandLine(), &argCount);
    for (int i = 0; i < argCount; i++)
    {
        if (wcscmp(argList[i], L"-waitfordebugger") == 0)
        {
            waitForDebugger = true;
        }
    }

    LocalFree(argList);

    Instance = InInstance;

    // Initialize window class
    WNDCLASSEX wndClass = {};
    wndClass.cbSize = sizeof(WNDCLASSEX);
    wndClass.style = CS_OWNDC;
    wndClass.lpfnWndProc = WindowProc;
    wndClass.hInstance = Instance;
    wndClass.lpszClassName = L"GameEngineWindowClass";
    wndClass.hCursor = LoadCursor(NULL, IDC_ARROW);

    LARGE_INTEGER frequency;

    QueryPerformanceFrequency(&frequency);

    if (!RegisterClassEx(&wndClass))
    {
        return 1;
    }

    CoInitialize(nullptr);

    WindowHandle = CreateWindowEx
    (
        0,
        wndClass.lpszClassName,
        L"Game Engine",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        0,
        0,
        Instance,
        &Modules
    );

    if (!WindowHandle)
    {
        return 1;
    }

    ShowWindow(WindowHandle, SW_SHOW);

    QueryPerformanceFrequency((LARGE_INTEGER*)&TICKS_PER_SECOND);
    QueryPerformanceCounter((LARGE_INTEGER*)&LAST_FRAME_TICK_COUNT);
    PROGRAM_START_TICK_COUNT = LAST_FRAME_TICK_COUNT;

    if (waitForDebugger)
    {
        while (!IsDebuggerPresent())
        {
            Sleep(100);
        }
    }

    // Set up raw input
    // Just register mouse for now
    RAWINPUTDEVICE Rid[1];
    Rid[0].usUsagePage = 0x01; // HID_USAGE_PAGE_GENERIC
    Rid[0].usUsage = 0x02;     // HID_USAGE_GENERIC_MOUSE
    Rid[0].dwFlags = 0;
    Rid[0].hwndTarget = WindowHandle;

    if (!RegisterRawInputDevices(Rid, 1, sizeof(Rid[0])))
    {
        Engine::FatalError("Failed to register raw input device.");
    }

    RawInputBuffer = malloc(RawInputBufferSize);

    // Set up modules
    Renderer renderer;
    NetworkInterface networkInterface;

    
    IFileLoader* fileLoader;
#ifdef USE_EDITOR
    fileLoader = new LooseFileLoader();
#else
    const std::string assetPackageFileName = "res.dat";

    // Check if the assetpackage file exists
    if (!std::filesystem::exists(assetPackageFileName))
    {
        // If not, fall back to the loose file loader
        Engine::Error("No resource file found.");
        fileLoader = new LooseFileLoader();
    }
    else
    {
        fileLoader = new PackageFileLoader(assetPackageFileName);
    }
    
#endif

    ResourceModule Resources(fileLoader);
    
    GraphicsModule Graphics(renderer);
    
    Resources.SetGraphicsModule(&Graphics);

    CollisionModule Collisions(renderer);
    TextModule Text(renderer);
    InputModule Input;
    UIModule UI(Graphics, Text, Input, renderer);
    NetworkModule Network(networkInterface);
    AudioModule Audio;

    // Temp audio test
    Audio.LoadWaveFile("Assets/sound/Jump.wav");
    ResourceModule::Get()->AddToEngineRequiredAssets({ "Assets/sound/Jump.wav", "Assets/sound/Land.wav" });

    Graphics.Initialize();

    Modules.SetGraphics(&Graphics);
    Modules.SetCollision(&Collisions);
    Modules.SetText(&Text);
    Modules.SetInput(&Input);
    Modules.SetUI(&UI);
    Modules.SetNetwork(&Network);

    Vec2i screenSize = Engine::GetClientAreaSize();

    std::string args = CommandLine;

    Initialize(args);
    Resize(screenSize);

    while (running)
    {
        bool isFocused = Engine::IsWindowFocused();

        // Pre-message queue processing
        if (cursorLocked && isFocused)
        {
            Input.GetMouseState().ClearDeltaMousePos();

            // Lock the cursor to the reset position
            Engine::SetMousePosition(CursorResetPos);
        }

        MSG Message = {};
        while (PeekMessage(&Message, WindowHandle, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessage(&Message);
        }

        if (isFocused)
        {
            if (!cursorLocked)
            {
                Input.UpdateMousePos(Engine::GetMousePosition());
            }

            GetKeyboardState(Input);
            GetControllerState(Input);
        }
        else
        {
            Input.ResetAllInputState();
        }

        Graphics.OnFrameStart();
        UI.OnFrameStart();

        int64_t CURRENT_TICK_COUNT;
        QueryPerformanceCounter((LARGE_INTEGER*)&CURRENT_TICK_COUNT);

        int64_t DELTA_TICKS = CURRENT_TICK_COUNT - LAST_FRAME_TICK_COUNT;

        LAST_FRAME_TICK_COUNT = CURRENT_TICK_COUNT;

        double DeltaSeconds = (double)DELTA_TICKS / (double)TICKS_PER_SECOND;

        Update(DeltaSeconds);
        Graphics.OnFrameEnd();
        UI.OnFrameEnd();
        Input.OnFrameEnd();
    }
    return 0;
}

void Engine::CreateNewWindow()
{
    // Initialize window class
    WNDCLASSEX wndClass = {};
    wndClass.cbSize = sizeof(WNDCLASSEX);
    wndClass.style = CS_OWNDC;
    wndClass.lpfnWndProc = WindowProc;
    wndClass.hInstance = Instance;
    wndClass.lpszClassName = L"GameEngineSubWindowClass";
    wndClass.hCursor = LoadCursor(NULL, IDC_ARROW);

    if (!RegisterClassEx(&wndClass))
    {
        return;
    }
    HWND NewWindowHandle = CreateWindowEx
    (
        0,
        wndClass.lpszClassName,
        L"Game Engine Sub Window",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        0,
        0,
        Instance,
        &Modules
    );

    ShowWindow(NewWindowHandle, SW_SHOW);
}

std::string Engine::GetClipboardString()
{
    if (!OpenClipboard(nullptr))
    {
        return "";
    }

    HANDLE hData = GetClipboardData(CF_TEXT);
    if (hData == nullptr)
    {
        return "";
    }

    char* pszText = static_cast<char*>(GlobalLock(hData));
    if (pszText == nullptr)
    {
        return "";
    }

    std::string text(pszText);

    GlobalUnlock(hData);

    CloseClipboard();

    return text;
}

void Engine::RunCommand(std::string Command)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    char* strCommand = new char[Command.size() + 1];
    strncpy_s(strCommand, Command.size() + 1, Command.c_str(), Command.size());
    strCommand[Command.size()] = '\0';
    // Start the child process. 
    bool result = CreateProcessA(NULL, strCommand, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    assert(result != false);
    // Wait until child process exits.
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    // Close process and thread handles. 
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

}
