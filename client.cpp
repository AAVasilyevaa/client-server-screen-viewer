#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <iostream>
#include <string>
#include <vector>

using namespace std;
using namespace Gdiplus;

bool takeScreenshot(Bitmap& image, int width, int height)
{
    HDC screen;
    screen = GetDC(nullptr);
    if (screen == nullptr)
    {
        return false;
    }
    Graphics graphics(&image);
    HDC destination;
    destination = graphics.GetHDC();
    bool copied = false;
    if (destination != nullptr)
    {
        copied = BitBlt(destination, 0, 0, width, height, screen, 0, 0, SRCCOPY | CAPTUREBLT);
        graphics.ReleaseHDC(destination);
    }
    ReleaseDC(nullptr, screen);
    return copied;
}

bool saveScreenshot(IStream* stream, CLSID encoder)
{
    int width;
    int height;
    width = GetSystemMetrics(SM_CXSCREEN);
    height = GetSystemMetrics(SM_CYSCREEN);
    Bitmap image(width, height, PixelFormat24bppRGB);
    bool copied;
    copied = takeScreenshot(image, width, height);
    if (copied == false)
    {
        return false;
    }

    ULONG quality = 75;
    EncoderParameters settings;
    settings.Count = 1;
    settings.Parameter[0].Guid = EncoderQuality;
    settings.Parameter[0].Type = EncoderParameterValueTypeLong;
    settings.Parameter[0].NumberOfValues = 1;
    settings.Parameter[0].Value = &quality;
    Status saved;
    saved = image.Save(stream, &encoder, &settings);
    if (saved != Ok)
    {
        return false;
    }
    return true;
}

bool readJpeg(IStream* stream, vector<char>& bytes)
{
    STATSTG info;
    HRESULT result;
    result = stream->Stat(&info, STATFLAG_NONAME);
    if (result != S_OK)
    {
        return false;
    }
    if (info.cbSize.QuadPart > 32 * 1024 * 1024)
    {
        return false;
    }
    LARGE_INTEGER start = {};
    result = stream->Seek(start, STREAM_SEEK_SET, nullptr);
    if (result != S_OK)
    {
        return false;
    }
    bytes.resize(info.cbSize.LowPart);
    result = stream->Read(bytes.data(), bytes.size(), nullptr);
    if (result != S_OK)
    {
        return false;
    }
    return true;
}

bool sendBytes(SOCKET server, const char* data, int size)
{
    int sent = 0;
    while (sent < size)
    {
        int bytesLeft;
        int bytesSent;
        bytesLeft = size - sent;
        bytesSent = send(server, data + sent, bytesLeft, 0);
        if (bytesSent <= 0)
        {
            return false;
        }
        sent = sent + bytesSent;
    }
    return true;
}

int sendScreen(SOCKET server)
{
    CLSID encoder;
    wchar_t jpegId[] = L"{557CF401-1A04-11D3-9A73-0000F81EF32E}";
    HRESULT result;
    result = CLSIDFromString(jpegId, &encoder);
    if (result != S_OK)
    {
        return 1;
    }
    vector<char> image;
    const DWORD frameInterval = 1000 / 5;
    while (true)
    {
        DWORD startTime;
        startTime = GetTickCount();
        IStream* stream;
        stream = SHCreateMemStream(nullptr, 0);
        if (stream == nullptr)
        {
            return 1;
        }
        bool imageReady;
        imageReady = saveScreenshot(stream, encoder);
        if (imageReady == true)
        {
            imageReady = readJpeg(stream, image);
        }
        stream->Release();
        if (imageReady == false)
        {
            cout << "Cannot capture the screen." << endl;
            return 1;
        }

        DWORD imageSize;
        DWORD networkSize;
        imageSize = image.size();
        networkSize = htonl(imageSize);
        bool sent;
        sent = sendBytes(server, (char*)&networkSize, 4);
        if (sent == true)
        {
            sent = sendBytes(server, image.data(), imageSize);
        }
        if (sent == false)
        {
            return 0;
        }

        DWORD finishTime;
        DWORD elapsed;
        finishTime = GetTickCount();
        elapsed = finishTime - startTime;
        if (elapsed < frameInterval)
        {
            DWORD delay;
            delay = frameInterval - elapsed;
            Sleep(delay);
        }
    }
}

int startClient(SOCKET server)
{
    string ip;
    cout << "Server IP (Enter for 127.0.0.1): ";
    getline(cin, ip);
    bool inputFailed;
    inputFailed = cin.fail();
    if (inputFailed == true)
    {
        return 1;
    }
    if (ip == "")
    {
        ip = "127.0.0.1";
    }

    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(5050);
    int result;
    result = InetPtonA(AF_INET, ip.c_str(), &address.sin_addr);
    if (result != 1)
    {
        cout << "Invalid IP address." << endl;
        return 1;
    }
    result = connect(server, (sockaddr*)&address, sizeof(address));
    if (result != 0)
    {
        cout << "Cannot connect to server." << endl;
        return 1;
    }
    result = sendScreen(server);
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
    SOCKET server;
    server = socket(AF_INET, SOCK_STREAM, 0);
    result = startClient(server);
    closesocket(server);
    GdiplusShutdown(token);
    WSACleanup();
    return result;
}
