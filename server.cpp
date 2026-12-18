#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <cstring>
#include <vector>
using namespace std;
using namespace Gdiplus;

const int width = 960;
const int height = 540;
const int maxImageSize = 32 * 1024 * 1024;
SOCKET serverSocket;
SOCKET clientSocket = INVALID_SOCKET;
vector<BYTE> buffer(4);
bool readingSize = true;
int received = 0;
IStream* currentImage = nullptr;

void closeClient(HWND window)
{
    closesocket(clientSocket);
    clientSocket = INVALID_SOCKET;
    received = 0;
    readingSize = true;
    buffer.resize(4);
    if (currentImage != nullptr)
    {
        currentImage->Release();
        currentImage = nullptr;
    }
    InvalidateRect(window, nullptr, TRUE);
}

void CALLBACK receiveFrame(HWND window, UINT, UINT_PTR, DWORD)
{
    if (clientSocket == INVALID_SOCKET)
    {
        clientSocket = accept(serverSocket, nullptr, nullptr);
        return;
    }
    int size;
    size = buffer.size();
    while (received < size)
    {
        int bytesLeft = size - received;
        int bytesRead;
        bytesRead = recv(clientSocket, (char*)buffer.data() + received, bytesLeft, 0);
        if (bytesRead == SOCKET_ERROR)
        {
            int error;
            error = WSAGetLastError();
            if (error == WSAEWOULDBLOCK)
            {
                return;
            }
        }
        if (bytesRead <= 0)
        {
            closeClient(window);
            return;
        }
        received = received + bytesRead;
    }
    received = 0;
    if (readingSize == true)
    {
        DWORD networkSize;
        DWORD imageSize;
        memcpy(&networkSize, buffer.data(), 4);
        imageSize = ntohl(networkSize);
        if (imageSize > maxImageSize)
        {
            imageSize = 0;
        }
        if (imageSize == 0)
        {
            closeClient(window);
            return;
        }
        buffer.resize(imageSize);
        readingSize = false;
        return;
    }
    if (currentImage != nullptr)
    {
        currentImage->Release();
    }
    currentImage = SHCreateMemStream(buffer.data(), size);
    buffer.resize(4);
    readingSize = true;
    if (currentImage == nullptr)
    {
        closeClient(window);
        return;
    }
    InvalidateRect(window, nullptr, FALSE);
}

LRESULT CALLBACK handleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_PAINT)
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
        return 0;
    }
    if (message == WM_DESTROY)
    {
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
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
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
    timer = SetTimer(window, 1, 10, receiveFrame);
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
