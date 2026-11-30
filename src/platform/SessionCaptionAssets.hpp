#pragma once

#include <Windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <SDL3/SDL_render.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

namespace cg::platform {

// 仅供标题栏使用；所有 SDL 纹理均随所属呈现器释放。
struct SessionCaptionAssets {
    struct DestroyTexture {
        void operator()(SDL_Texture* texture) const noexcept { SDL_DestroyTexture(texture); }
    };
    using Texture = std::unique_ptr<SDL_Texture, DestroyTexture>;
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;

    struct Label {
        std::wstring text;
        int width = 0;
        int height = 0;
        UINT dpi = 0;
        Texture texture;
    };
    std::vector<Label> labels; // 以本页可见位置索引，不按累计会话数增长。
    // 标题栏按钮字符（¯ ↻ 小 大）用真实字体渲染，按“字符+尺寸+DPI”缓存。
    std::vector<Label> glyphs;
    Texture icon;
    int iconSize = 0;

    // 仅在本次标题重画确有文字缓存未命中时初始化；COM 引用在离开本次绘制前释放。
    struct TextRasterizer {
        HRESULT apartment = E_PENDING;
        ComPtr<IWICImagingFactory> images;
        ComPtr<IDWriteFactory> write;
        ComPtr<ID2D1Factory> draw;
        ComPtr<IDWriteTextFormat> format;

        TextRasterizer() = default;
        TextRasterizer(const TextRasterizer&) = delete;
        TextRasterizer& operator=(const TextRasterizer&) = delete;

        ~TextRasterizer()
        {
            format.Reset();
            draw.Reset();
            write.Reset();
            images.Reset();
            if (SUCCEEDED(apartment)) CoUninitialize();
        }

        bool Prepare(UINT dpi)
        {
            if (format) return true;
            apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE) return false;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                    IID_PPV_ARGS(images.GetAddressOf())))
                || FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                    reinterpret_cast<IUnknown**>(write.GetAddressOf())))
                || FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, draw.GetAddressOf()))) return false;

            NONCLIENTMETRICSW metrics {};
            metrics.cbSize = sizeof(metrics);
            wchar_t locale[LOCALE_NAME_MAX_LENGTH] {};
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)
                || !GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH)) return false;
            const auto& font = metrics.lfMessageFont;
            // 窗口度量已是目标屏幕像素。离屏目标固定 96 DPI，不再二次放大。
            const float size = font.lfHeight < 0 ? -float(font.lfHeight) : float(font.lfHeight);
            ComPtr<IDWriteInlineObject> ellipsis;
            const DWRITE_TRIMMING trim {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            return SUCCEEDED(write->CreateTextFormat(font.lfFaceName, nullptr,
                    static_cast<DWRITE_FONT_WEIGHT>(font.lfWeight),
                    font.lfItalic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL, size, locale, format.GetAddressOf()))
                && SUCCEEDED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP))
                && SUCCEEDED(format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER))
                && SUCCEEDED(write->CreateEllipsisTrimmingSign(format.Get(), ellipsis.GetAddressOf()))
                && SUCCEEDED(format->SetTrimming(&trim, ellipsis.Get()));
        }

        Texture MakeLabel(SDL_Renderer* renderer, const std::wstring& text, int width, int height, UINT dpi,
            const bool centered = false)
        {
            if (!Prepare(dpi) || text.size() > std::numeric_limits<UINT32>::max()) return {};
            // 会话标题左对齐；按钮字符水平居中。
            if (FAILED(format->SetTextAlignment(
                    centered ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING))) return {};
            ComPtr<IDWriteTextLayout> layout;
            ComPtr<IWICBitmap> bitmap;
            ComPtr<ID2D1RenderTarget> target;
            ComPtr<ID2D1SolidColorBrush> brush;
            const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (FAILED(write->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format.Get(),
                    float(width), float(height), layout.GetAddressOf()))
                || FAILED(images->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA,
                    WICBitmapCacheOnLoad, bitmap.GetAddressOf()))
                || FAILED(draw->CreateWicBitmapRenderTarget(bitmap.Get(), properties, target.GetAddressOf()))
                || FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), brush.GetAddressOf()))) return {};
            target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            target->BeginDraw();
            target->Clear(D2D1::ColorF(0, 0, 0, 0));
            target->DrawTextLayout(D2D1::Point2F(), layout.Get(), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            if (FAILED(target->EndDraw())) return {};
            brush.Reset();
            target.Reset();

            Texture texture {SDL_CreateTexture(renderer, SDL_PIXELFORMAT_BGRA32,
                SDL_TEXTUREACCESS_STREAMING, width, height)};
            void* pixels = nullptr;
            int pitch = 0;
            if (!texture || !SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED)
                || !SDL_LockTexture(texture.get(), nullptr, &pixels, &pitch)) return {};
            const auto bytes = static_cast<std::uint64_t>(pitch) * height;
            const bool copied = pitch > 0 && bytes <= std::numeric_limits<UINT>::max()
                && SUCCEEDED(bitmap->CopyPixels(nullptr, pitch, static_cast<UINT>(bytes), static_cast<BYTE*>(pixels)));
            SDL_UnlockTexture(texture.get());
            if (!copied) return {};
            return texture;
        }
    };

    // 用系统消息字体渲染按钮字符（¯ ↻ 小 大），按字符+尺寸+DPI 缓存纹理。
    bool DrawGlyph(SDL_Renderer* renderer, const std::wstring_view text, const RECT& rect, const UINT dpi,
        const COLORREF color)
    {
        const int width = rect.right - rect.left;
        const int height = rect.bottom - rect.top;
        if (width <= 0 || height <= 0) return false;
        Label* found = nullptr;
        for (auto& label : glyphs) {
            if (label.dpi == dpi && label.width == width && label.height == height
                && label.text.size() == text.size()
                && std::equal(text.begin(), text.end(), label.text.begin())) {
                found = &label;
                break;
            }
        }
        if (found == nullptr) {
            TextRasterizer rasterizer;
            Label fresh;
            fresh.text.assign(text);
            fresh.width = width;
            fresh.height = height;
            fresh.dpi = dpi;
            fresh.texture = rasterizer.MakeLabel(renderer, fresh.text, width, height, dpi, true);
            if (!fresh.texture) return false;
            glyphs.push_back(std::move(fresh));
            found = &glyphs.back();
        }
        if (!SDL_SetTextureColorMod(found->texture.get(), GetRValue(color), GetGValue(color),
                GetBValue(color))) return false;
        const SDL_FRect destination {float(rect.left), float(rect.top), float(width), float(height)};
        return SDL_RenderTexture(renderer, found->texture.get(), nullptr, &destination);
    }

    // EXE 的图标组 1 与任务栏同源；当前 app.ico 各尺寸子项都是 PNG，无需 HICON/DC。
    bool DrawIconTexture(SDL_Renderer* renderer, HMODULE module, const RECT& rect)
    {
        const int size = rect.right - rect.left;
        if (!icon || iconSize != size) {
            const HRSRC group = FindResource(module, MAKEINTRESOURCE(1), RT_GROUP_ICON);
            const HGLOBAL loaded = group ? LoadResource(module, group) : nullptr;
            auto* directory = loaded ? static_cast<BYTE*>(LockResource(loaded)) : nullptr;
            if (!directory) return false;
            const int id = LookupIconIdFromDirectoryEx(directory, TRUE, size, size, LR_DEFAULTCOLOR);
            const HRSRC frame = id ? FindResource(module, MAKEINTRESOURCE(id), RT_ICON) : nullptr;
            const HGLOBAL data = frame ? LoadResource(module, frame) : nullptr;
            const void* png = data ? LockResource(data) : nullptr;
            if (!png) return false;
            auto* stream = SDL_IOFromConstMem(png, SizeofResource(module, frame));
            if (!stream) return false;
            std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface {
                SDL_LoadPNG_IO(stream, true), SDL_DestroySurface};
            Texture fresh {surface ? SDL_CreateTextureFromSurface(renderer, surface.get()) : nullptr};
            if (!fresh || !SDL_SetTextureScaleMode(fresh.get(), SDL_SCALEMODE_LINEAR)
                || !SDL_SetTextureBlendMode(fresh.get(), SDL_BLENDMODE_BLEND)) return false;
            icon = std::move(fresh);
            iconSize = size;
        }
        const SDL_FRect destination {float(rect.left), float(rect.top), float(size), float(rect.bottom - rect.top)};
        return SDL_RenderTexture(renderer, icon.get(), nullptr, &destination);
    }
};

} // namespace cg::platform
