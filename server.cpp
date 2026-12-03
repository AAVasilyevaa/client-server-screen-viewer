#include "common.hpp"
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

namespace {
struct Frame {
    Stream stream;
    std::unique_ptr<Gdiplus::Bitmap> image;
};
std::unique_ptr<Frame> latest;
std::mutex viewMutex;
std::wstring status = L"Waiting for a client...";
std::atomic<bool> stopping{false};

void publish(HWND window, std::wstring message, std::unique_ptr<Frame> frame = {}) {
    {
        std::lock_guard<std::mutex> lock(viewMutex);
        latest = std::move(frame);
        status = std::move(message);
    }
    InvalidateRect(window, nullptr, FALSE);
}

int readable(SOCKET s) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval wait{0, 200000};
    return select(0, &set, nullptr, nullptr, &wait);
}

bool receiveAll(SOCKET s, void* buffer, int bytes) {
    auto p = static_cast<char*>(buffer);
    auto last = std::chrono::steady_clock::now();
    while (bytes && !stopping) {
        int ready = readable(s);
        if (ready < 0 || std::chrono::steady_clock::now() - last > std::chrono::seconds(10)) return false;
        if (!ready) continue;
        int got = recv(s, p, bytes, 0);
        if (got <= 0) return false;
        p += got;
        bytes -= got;
        last = std::chrono::steady_clock::now();
    }
    return bytes == 0;
}

void receiveFrames(HWND window, SOCKET peer) {
    publish(window, L"Connected. Waiting for a frame...");
    bool firstFrame = true;
    while (!stopping) {
        uint32_t header{};
        if (!receiveAll(peer, &header, sizeof(header))) break;
        uint32_t length = ntohl(header);
        if (!length || length > maxFrame) break;
        std::vector<BYTE> data(length);
        if (!receiveAll(peer, data.data(), length)) break;
        if (length < 2 || data[0] != 0xff || data[1] != 0xd8) break;
        auto frame = std::make_unique<Frame>();
        frame->stream = memoryStream();
        ULONG written = 0;
        if (FAILED(frame->stream->Write(data.data(), length, &written)) || written != length ||
            FAILED(frame->stream->Seek({}, STREAM_SEEK_SET, nullptr))) break;
        frame->image = std::make_unique<Gdiplus::Bitmap>(frame->stream.get());
        if (frame->image->GetLastStatus() != Gdiplus::Ok || !frame->image->GetWidth() || !frame->image->GetHeight()) break;
        if (firstFrame) {
            std::cout << "Receiving " << frame->image->GetWidth() << 'x' << frame->image->GetHeight() << std::endl;
            firstFrame = false;
        }
        publish(window, L"", std::move(frame));
    }
}

void serve(HWND window, SOCKET listener) {
    while (!stopping) {
        int ready = readable(listener);
        if (ready < 0) { publish(window, L"Listener error. Restart the server."); break; }
        if (!ready) continue;
        Socket peer(accept(listener, nullptr, nullptr));
        if (peer.value == INVALID_SOCKET) continue;
        try { receiveFrames(window, peer.value); }
        catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
        publish(window, L"Disconnected. Waiting for a client...");
    }
}

LRESULT CALLBACK windowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) { stopping = true; PostQuitMessage(0); return 0; }
    if (msg != WM_PAINT) return DefWindowProcW(window, msg, wp, lp);
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(window, &ps);
    RECT rect{};
    GetClientRect(window, &rect);
    {
        std::lock_guard<std::mutex> lock(viewMutex);
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        if (latest) {
            int w = latest->image->GetWidth(), h = latest->image->GetHeight();
            double scale = std::min(double(rect.right)/w, double(rect.bottom)/h);
            int dw = int(w * scale), dh = int(h * scale);
            Gdiplus::Graphics g(dc);
            g.DrawImage(latest->image.get(), (rect.right-dw)/2, (rect.bottom-dh)/2, dw, dh);
        } else {
            SetTextColor(dc, RGB(235,235,235));
            SetBkMode(dc, TRANSPARENT);
            DrawTextW(dc, status.c_str(), -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
    }
    EndPaint(window, &ps);
    return 0;
}
}

int main(int argc, char** argv) try {
    if (argc > 3) throw std::runtime_error("Usage: server [bind-ip [port]]");
    SetProcessDPIAware();
    Runtime runtime;
    const char* ip = argc > 1 ? argv[1] : "127.0.0.1";
    int port = argc > 2 ? number(argv[2], 1, 65535) : 5050;
    auto address = endpoint(ip, port);
    Socket listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) ||
        listen(listener.value, 1)) throw std::runtime_error("Cannot listen. Check bind address and port.");
    WNDCLASSW wc{};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = windowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"CourseworkScreenViewer";
    if (!RegisterClassW(&wc)) throw std::runtime_error("Cannot register viewer window");
    HWND window = CreateWindowW(wc.lpszClassName, L"Screen viewer", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 960, 600, nullptr, nullptr, wc.hInstance, nullptr);
    if (!window) throw std::runtime_error("Cannot create viewer window");
    ShowWindow(window, SW_SHOW);
    std::cout << "Listening on " << ip << ':' << port << std::endl;
    std::thread worker(serve, window, listener.value);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    stopping = true;
    worker.join();
    latest.reset();
    DestroyWindow(window);
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
