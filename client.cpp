#include "common.hpp"
#include <chrono>
#include <thread>

CLSID jpegEncoder() {
    UINT count = 0, bytes = 0;
    Gdiplus::GetImageEncodersSize(&count, &bytes);
    std::vector<BYTE> buffer(bytes);
    auto codecs = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());
    if (bytes && Gdiplus::GetImageEncoders(count, bytes, codecs) == Gdiplus::Ok)
        for (UINT i = 0; i < count; ++i)
            if (!wcscmp(codecs[i].MimeType, L"image/jpeg")) return codecs[i].Clsid;
    throw std::runtime_error("JPEG encoder unavailable");
}

std::vector<BYTE> capture(const CLSID& codec, ULONG quality) {
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    HDC screen = GetDC(nullptr);
    HDC target = screen ? CreateCompatibleDC(screen) : nullptr;
    HBITMAP bitmap = target ? CreateCompatibleBitmap(screen, w, h) : nullptr;
    auto previous = bitmap ? SelectObject(target, bitmap) : nullptr;
    BOOL copied = previous && BitBlt(target, 0, 0, w, h, screen, 0, 0, SRCCOPY | CAPTUREBLT);
    if (previous) SelectObject(target, previous);
    if (target) DeleteDC(target);
    if (screen) ReleaseDC(nullptr, screen);
    std::unique_ptr<std::remove_pointer<HBITMAP>::type, decltype(&DeleteObject)> owner(bitmap, DeleteObject);
    if (!copied) throw std::runtime_error("Screen capture failed");

    Gdiplus::Bitmap image(bitmap, nullptr);
    Gdiplus::EncoderParameters params{};
    params.Count = 1;
    params.Parameter[0] = {Gdiplus::EncoderQuality, 1, Gdiplus::EncoderParameterValueTypeLong, &quality};
    auto stream = memoryStream();
    if (image.Save(stream.get(), &codec, &params) != Gdiplus::Ok) throw std::runtime_error("JPEG encoding failed");
    STATSTG stat{};
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || !stat.cbSize.QuadPart || stat.cbSize.QuadPart > maxFrame)
        throw std::runtime_error("Unexpected JPEG size");
    std::vector<BYTE> frame(stat.cbSize.LowPart);
    ULONG read = 0;
    if (FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr)) ||
        FAILED(stream->Read(frame.data(), frame.size(), &read)) || read != frame.size())
        throw std::runtime_error("Cannot read encoded frame");
    return frame;
}

void sendAll(SOCKET socket, const void* data, int size) {
    auto p = static_cast<const char*>(data);
    while (size) {
        int sent = send(socket, p, size, 0);
        if (sent <= 0) throw std::runtime_error("Connection lost or send timed out");
        size -= sent;
        p += sent;
    }
}
int main(int argc, char** argv) try {
    if (argc > 5) throw std::runtime_error("Usage: client [server-ip [port [fps [jpeg-quality]]]]");
    int port = argc > 2 ? number(argv[2], 1, 65535) : 5050;
    int fps = argc > 3 ? number(argv[3], 1, 30) : 5;
    ULONG quality = argc > 4 ? number(argv[4], 1, 100) : 75;
    SetProcessDPIAware();
    Runtime runtime;
    auto address = endpoint(argc > 1 ? argv[1] : "127.0.0.1", port);
    Socket peer(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (connect(peer.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR)
        throw std::runtime_error("Cannot connect. Start the server and check its IP and port.");
    DWORD timeout = 5000;
    setsockopt(peer.value, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char*>(&timeout), sizeof(timeout));
    auto codec = jpegEncoder();
    std::cout << "Sharing primary screen. Press Ctrl+C to stop." << std::endl;
    while (true) {
        auto next = std::chrono::steady_clock::now() + std::chrono::microseconds(1000000 / fps);
        auto frame = capture(codec, quality);
        uint32_t length = htonl(static_cast<uint32_t>(frame.size()));
        sendAll(peer.value, &length, sizeof(length));
        sendAll(peer.value, frame.data(), static_cast<int>(frame.size()));
        std::this_thread::sleep_until(next);
    }
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
