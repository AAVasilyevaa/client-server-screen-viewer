#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <vector>
using namespace std;
using namespace Gdiplus;

const int width = 960;
const int height = 540;
const int maxImageSize = 32 * 1024 * 1024;
SOCKET serverSocket;
SOCKET clientSocket = INVALID_SOCKET;
DWORD networkSize;
DWORD imageSize = 0;
int bytesReceived = 0;
vector<BYTE> imageBytes;
IStream* currentImage = nullptr;

void closeClient(HWND window)
{
    closesocket(clientSocket);
    clientSocket = INVALID_SOCKET;
    bytesReceived = 0;
    imageSize = 0;
    if (currentImage != nullptr)
    {
        currentImage->Release();
        currentImage = nullptr;
    }
    InvalidateRect(window, nullptr, TRUE);
}

bool receiveBytes(HWND window, char* buffer, int size)
{
    while (bytesReceived < size)
    {
        int bytesLeft;
        int bytesRead;
        bytesLeft = size - bytesReceived;
        bytesRead = recv(clientSocket, buffer + bytesReceived, bytesLeft, 0);
        if (bytesRead == SOCKET_ERROR)
        {
            int error;
            error = WSAGetLastError();
            if (error == WSAEWOULDBLOCK)
            {
                return false;
            }
        }
        if (bytesRead <= 0)
        {
            closeClient(window);
            return false;
        }
        bytesReceived = bytesReceived + bytesRead;
    }
    bytesReceived = 0;
    return true;
}

void receiveFrame(HWND window)
{
    if (clientSocket == INVALID_SOCKET)
    {
        clientSocket = accept(serverSocket, nullptr, nullptr);
        return;
    }

    if (imageSize == 0)
    {
        bool sizeReceived;
        sizeReceived = receiveBytes(window, (char*)&networkSize, 4);
        if (sizeReceived == false)
        {
            return;
        }
        imageSize = ntohl(networkSize);
        if (imageSize == 0)
        {
            closeClient(window);
            return;
        }
        if (imageSize > maxImageSize)
        {
            closeClient(window);
            return;
        }
        imageBytes.resize(imageSize);
    }

    bool imageReceived;
    imageReceived = receiveBytes(window, (char*)imageBytes.data(), imageSize);
    if (imageReceived == false)
    {
        return;
    }
    if (currentImage != nullptr)
    {
        currentImage->Release();
    }
    currentImage = SHCreateMemStream(imageBytes.data(), imageSize);
    imageSize = 0;
    if (currentImage == nullptr)
    {
        closeClient(window);
        return;
    }
    InvalidateRect(window, nullptr, FALSE);
}

void drawFrame(HWND window)
{
    PAINTSTRUCT paint;
    HDC canvas;
    canvas = BeginPaint(window, &paint);
    Status result = Ok;
    if (currentImage != nullptr)
    {
        LARGE_INTEGER start = {};
        currentImage->Seek(start, STREAM_SEEK_SET, nullptr);
        Bitmap screenshot(currentImage);
        Graphics graphics(canvas);
        result = graphics.DrawImage(&screenshot, 0, 0, width, height);
    }
    EndPaint(window, &paint);
    if (result != Ok)
    {
        closeClient(window);
    }
}

LRESULT CALLBACK handleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
        case WM_TIMER:
            receiveFrame(window);
            return 0;
        case WM_PAINT:
            drawFrame(window);
            return 0;
        case WM_DESTROY:
            if (clientSocket != INVALID_SOCKET)
            {
                closeClient(window);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(window, message, wParam, lParam);
}

int runServer()
{
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(5050);
    int result;
    result = bind(serverSocket, (sockaddr*)&address, sizeof(address));
    if (result != 0)
    {
        return 1;
    }
    result = listen(serverSocket, 1);
    if (result != 0)
    {
        return 1;
    }
    u_long nonBlocking = 1;
    result = ioctlsocket(serverSocket, FIONBIO, &nonBlocking);
    if (result != 0)
    {
        return 1;
    }
    WNDCLASSA windowClass = {};
    windowClass.lpfnWndProc = handleMessage;
    windowClass.hInstance = GetModuleHandle(nullptr);
    windowClass.lpszClassName = "Viewer";
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassA(&windowClass);
    DWORD style;
    style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT area = {0, 0, width, height};
    AdjustWindowRect(&area, style, FALSE);
    HWND window;
    window = CreateWindowA("Viewer", "Screen viewer", style, CW_USEDEFAULT, CW_USEDEFAULT,
        area.right - area.left, area.bottom - area.top, nullptr, nullptr, windowClass.hInstance, nullptr);
    if (window == nullptr)
    {
        return 1;
    }
    UINT_PTR timer;
    timer = SetTimer(window, 1, 10, nullptr);
    if (timer == 0)
    {
        DestroyWindow(window);
        return 1;
    }
    ShowWindow(window, SW_SHOW);
    MSG message;
    result = GetMessage(&message, nullptr, 0, 0);
    while (result > 0)
    {
        DispatchMessage(&message);
        result = GetMessage(&message, nullptr, 0, 0);
    }
    return result;
}

int main()
{
    SetProcessDPIAware();
    WSADATA winsock;
    int result;
    result = WSAStartup(MAKEWORD(2, 2), &winsock);
    if (result != 0)
    {
        return 1;
    }
    ULONG_PTR token;
    GdiplusStartupInput settings;
    Status status;
    status = GdiplusStartup(&token, &settings, nullptr);
    if (status != Ok)
    {
        WSACleanup();
        return 1;
    }
    serverSocket = socket(AF_INET, SOCK_STREAM, 0);
    result = runServer();
    closesocket(serverSocket);
    GdiplusShutdown(token);
    WSACleanup();
    return result;
}
