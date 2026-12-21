// Native reference for exactly the panel and pointer coordinates used by the SB3.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <cmath>
#include "config.h"
#include "panel.hpp"

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

static void check(HRESULT hr) {
    if (FAILED(hr)) {
        char msg[80];
        sprintf_s(msg, "Windows graphics error 0x%08lx", hr);
        throw std::runtime_error(msg);
    }
}

static void loadFont(nk_context &ui, int scale) {
    const auto dir = _wgetenv(L"SCRATE_FONT_DIR");
    auto path = dir ? fs::path(dir) : fs::path(_wgetenv(L"USERPROFILE")) / ".cache/scrate/fonts";
    std::ifstream file(path / "SourceHanSansSC-Regular.otf", std::ios::binary | std::ios::ate);
    if (!file)
        throw std::runtime_error("Missing Source Han Sans. Run python -m scrate_shapes.fetch_fonts");
    std::vector<char> bytes(static_cast<size_t>(file.tellg()));
    if (!file.seekg(0).read(bytes.data(), bytes.size()))
        throw std::runtime_error("Font read failed");
    // Only bake labels used in the panel. The ranges must outlive the atlas.
    static const nk_rune ranges[] = {32,    126,   U'中', U'中', U'位', U'位', U'冕', U'冕', U'到',
                                     U'到', U'心', U'心', U'拟', U'拟', U'日', U'日', U'显', U'显',
                                     U'月', U'月', U'模', U'模', U'球', U'球', U'示', U'示', U'移',
                                     U'移', U'置', U'置', U'食', U'食', 0};
    // stb uses ascent minus descent, Shapes uses em. Source Han Sans SC has
    // hhea (1160, -288) at 1000 units/em. Align to Shapes' 0.38 em baseline.
    const float em = 16.0f * scale, size = em * 1.448f;
    auto cfg = nk_font_config(size);
    cfg.range = ranges;
    struct nk_font_atlas *atlas;
    nk_d3d11_font_stash_begin(&atlas);
    auto font = nk_font_atlas_add_from_memory(atlas, bytes.data(), bytes.size(), size, &cfg);
    if (!font)
        throw std::runtime_error("Failed to add font");
    nk_d3d11_font_stash_end();
    const float shift = em / 2 + std::round(0.38f * em) - (font->info.ascent + 0.5f);
    for (unsigned i = 0; i < font->info.glyph_count; ++i) {
        font->glyphs[i].y0 += shift;
        font->glyphs[i].y1 += shift;
    }
    font->info.height = em;
    font->handle.height = 16;
    nk_style_set_font(&ui, &font->handle);
}

// Layout and input stay in logical pixels. Apply the display scale before
// nk_convert so the upstream backend's antialias fringe is one physical pixel.
static void physicalPixels(nk_context &ui, int scale) {
    auto box = [scale](auto &c) {
        c.x *= scale;
        c.y *= scale;
        c.w *= scale;
        c.h *= scale;
    };
    const nk_command *it;
    nk_foreach(it, &ui) {
        auto cmd = const_cast<nk_command *>(it);
        switch (cmd->type) {
        case NK_COMMAND_NOP:
            break;
        case NK_COMMAND_SCISSOR:
            box(*reinterpret_cast<nk_command_scissor *>(cmd));
            break;
        case NK_COMMAND_CIRCLE_FILLED:
            box(*reinterpret_cast<nk_command_circle_filled *>(cmd));
            break;
        case NK_COMMAND_RECT_FILLED: {
            auto &r = *reinterpret_cast<nk_command_rect_filled *>(cmd);
            box(r);
            r.rounding *= scale;
            break;
        }
        case NK_COMMAND_LINE: {
            auto &l = *reinterpret_cast<nk_command_line *>(cmd);
            l.begin.x *= scale;
            l.begin.y *= scale;
            l.end.x *= scale;
            l.end.y *= scale;
            l.line_thickness *= scale;
            break;
        }
        case NK_COMMAND_TEXT: {
            auto &t = *reinterpret_cast<nk_command_text *>(cmd);
            box(t);
            t.height *= scale;
            break;
        }
        default:
            throw std::runtime_error("Unhandled command in reference renderer");
        }
    }
}

// The reference is an opaque window. Save the displayed BGR channels, not
// the backend's destination alpha, which is not used for presentation.
static void savePNG(const fs::path &name, UINT w, UINT h, D3D11_MAPPED_SUBRESOURCE map) {
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&factory)));
    ComPtr<IWICStream> file;
    check(factory->CreateStream(&file));
    check(file->InitializeFromFilename(name.c_str(), GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;
    check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
    check(encoder->Initialize(file.Get(), WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(&frame, nullptr));
    check(frame->Initialize(nullptr));
    check(frame->SetSize(w, h));
    auto format = GUID_WICPixelFormat24bppBGR;
    check(frame->SetPixelFormat(&format));
    ComPtr<IWICBitmap> source;
    check(factory->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppBGR, map.RowPitch,
                                          h * map.RowPitch, static_cast<BYTE *>(map.pData), &source));
    check(frame->WriteSource(source.Get(), nullptr));
    check(frame->Commit());
    check(encoder->Commit());
}

class Reference {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> gpu;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11Texture2D> target, staging;
    ComPtr<ID3D11RenderTargetView> view;
    nk_context *ui;
    int scale;

  public:
    Reference(HWND window, int scale) : scale(scale) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = 480 * scale;
        desc.BufferDesc.Height = 360 * scale;
        desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 1;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        check(D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
            window ? &desc : nullptr, window ? swap.GetAddressOf() : nullptr, &device, nullptr, &gpu));
        if (window) {
            check(swap->GetBuffer(0, IID_PPV_ARGS(&target)));
        } else {
            D3D11_TEXTURE2D_DESC tex{};
            tex.Width = desc.BufferDesc.Width;
            tex.Height = desc.BufferDesc.Height;
            tex.Format = desc.BufferDesc.Format;
            tex.SampleDesc.Count = tex.MipLevels = tex.ArraySize = 1;
            tex.BindFlags = D3D11_BIND_RENDER_TARGET;
            check(device->CreateTexture2D(&tex, nullptr, &target));
            tex.BindFlags = 0;
            tex.Usage = D3D11_USAGE_STAGING;
            tex.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            check(device->CreateTexture2D(&tex, nullptr, &staging));
        }
        check(device->CreateRenderTargetView(target.Get(), nullptr, &view));
        ui = nk_d3d11_init(device.Get(), 480 * scale, 360 * scale, 512 * 1024, 128 * 1024);
        loadFont(*ui, scale);
        theme(ui->style);
    }
    ~Reference() {
        gpu->ClearState();
        nk_d3d11_shutdown();
    }
    void draw(int x, int y, bool down) {
        nk_input_begin(ui);
        nk_input_motion(ui, x, y);
        nk_input_button(ui, NK_BUTTON_LEFT, x, y, down);
        nk_input_end(ui);
        panel(*ui);
        physicalPixels(*ui, scale);
        const float clear[4] = {1, 1, 1, 1};
        gpu->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
        gpu->ClearRenderTargetView(view.Get(), clear);
        nk_d3d11_render(gpu.Get(), NK_ANTI_ALIASING_ON);
        if (swap)
            check(swap->Present(1, 0));
    }
    void capture(const fs::path &dir) {
        offset = -30;
        halo = nk_true;
        auto save = [&](const char *name, bool expectedHalo, int expectedOffset) {
            if (bool(halo) != expectedHalo || offset != expectedOffset)
                throw std::runtime_error(std::string(name) + " unexpected offset " +
                                         std::to_string(offset));
            gpu->CopyResource(staging.Get(), target.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            check(gpu->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map));
            savePNG(dir / (std::to_string(scale) + "x-" + std::to_string(circleSegments) + "-" + name +
                           ".png"),
                    480 * scale, 360 * scale, map);
            gpu->Unmap(staging.Get(), 0);
        };
        draw(12, 12, false);
        save("initial", true, -30);
        draw(32, 313, true);
        draw(32, 313, false);
        save("unchecked", false, -30);
        draw(246, 256, true);
        draw(405, 256, true);
        draw(405, 256, false);
        save("dragged", false, 89);
        draw(390, 313, true);
        draw(390, 313, false);
        save("centered", false, 0);
        draw(32, 313, true);
        draw(32, 313, false);
        draw(286, 256, true);
        for (int i = 0; i < 63; i++)
            draw(i % 2 ? 206 : 366, 256, true);
        draw(366, 256, false);
        for (int i = 0; i < 41; i++)
            draw(366, 256, false);
        save("final", true, 60);
    }
};

static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

static void interactive(int scale, bool smokeTest) {
    SetProcessDPIAware();
    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = L"NuklearD3D11";
    if (!RegisterClassW(&wc))
        throw std::runtime_error("Window registration failed");
    const DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, 480 * scale, 360 * scale};
    AdjustWindowRect(&r, style, FALSE);
    auto window = CreateWindowW(wc.lpszClassName, L"Nuklear | Direct3D 11 | 22 segments (F2)", style,
                                CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                                nullptr, nullptr, wc.hInstance, nullptr);
    if (!window)
        throw std::runtime_error("Window creation failed");
    Reference app(window, scale);
    if (smokeTest) {
        PostMessageW(window, WM_PAINT, 0, 0);
        PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(390 * scale, 313 * scale));
        PostMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(390 * scale, 313 * scale));
        PostMessageW(window, WM_KEYDOWN, VK_F2, 0);
        PostMessageW(window, WM_CLOSE, 0, 0);
    } else
        ShowWindow(window, SW_SHOW);
    int x = 12, y = 12;
    bool down = false;
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F2 && !(msg.lParam & (1 << 30))) {
            circleSegments = circleSegments == 22 ? 96 : 22;
            SetWindowTextW(window, circleSegments == 22 ? L"Nuklear | Direct3D 11 | 22 segments (F2)"
                                                        : L"Nuklear | Direct3D 11 | 96 segments (F2)");
            app.draw(x, y, down);
        }
        if (msg.message == WM_LBUTTONDOWN || msg.message == WM_MOUSEMOVE ||
            msg.message == WM_LBUTTONUP) {
            if (msg.message == WM_LBUTTONDOWN)
                SetCapture(window);
            if (msg.message == WM_LBUTTONUP)
                ReleaseCapture();
            down = (msg.wParam & MK_LBUTTON) != 0;
            x = GET_X_LPARAM(msg.lParam) / scale;
            y = GET_Y_LPARAM(msg.lParam) / scale;
            app.draw(x, y, down);
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (msg.message == WM_PAINT)
            app.draw(x, y, down);
    }
    if (smokeTest && (offset != 0 || circleSegments != 96))
        throw std::runtime_error("Window input failed");
}

int wmain(int argc, wchar_t **argv) {
    const bool capture = argc == 3 && wcscmp(argv[1], L"--capture") == 0;
    try {
        check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        if (capture) {
            fs::create_directories(argv[2]);
            interactive(2, true);
            for (auto segments : {22u, 96u}) {
                circleSegments = segments;
                for (int scale : {1, 2})
                    Reference(nullptr, scale).capture(argv[2]);
            }
        } else
            interactive(argc == 2 && wcscmp(argv[1], L"--1x") == 0 ? 1 : 2, false);
        CoUninitialize();
        return 0;
    } catch (const std::exception &e) {
        if (capture)
            std::ofstream(fs::path(argv[2]) / "error.txt") << e.what();
        else
            MessageBoxA(nullptr, e.what(), "Nuklear D3D11", MB_ICONERROR);
        return 1;
    }
}
