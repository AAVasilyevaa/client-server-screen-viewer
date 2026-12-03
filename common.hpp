#pragma once
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

constexpr uint32_t maxFrame = 32 * 1024 * 1024;
struct Runtime {
    WSADATA data{};
    ULONG_PTR token{};
    Runtime() {
        if (WSAStartup(MAKEWORD(2,2), &data)) throw std::runtime_error("Winsock startup failed");
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
            WSACleanup();
            throw std::runtime_error("GDI+ startup failed");
        }
    }
    ~Runtime() { Gdiplus::GdiplusShutdown(token); WSACleanup(); }
};
struct Socket {
    SOCKET value;
    explicit Socket(SOCKET s) : value(s) {}
    Socket(const Socket&) = delete;
    ~Socket() { if (value != INVALID_SOCKET) closesocket(value); }
};
inline int number(const char* text, int low, int high) {
    char* end = nullptr;
    long n = std::strtol(text, &end, 10);
    if (end == text || *end || n < low || n > high) throw std::runtime_error("Number outside allowed range");
    return static_cast<int>(n);
}
inline sockaddr_in endpoint(const char* ip, int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<u_short>(port));
    if (InetPtonA(AF_INET, ip, &a.sin_addr) != 1) throw std::runtime_error("Expected a numeric IPv4 address");
    return a;
}
struct ReleaseStream { void operator()(IStream* p) const { p->Release(); } };
using Stream = std::unique_ptr<IStream, ReleaseStream>;
inline Stream memoryStream() {
    IStream* p = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &p))) throw std::runtime_error("Cannot allocate image stream");
    return Stream(p);
}
