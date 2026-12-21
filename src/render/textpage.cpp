#include "render/textpage.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace mc::render {
namespace {

enum Style { kBody = 0, kTitle, kHeading, kCaption, kBullet, kGap };

struct Para {
    int style = kBody;
    std::string text;
};

// The markup into columns of paragraphs.
std::vector<std::vector<Para>> parse(const std::string& markup) {
    std::vector<std::vector<Para>> columns(1);
    std::size_t at = 0;
    while (at <= markup.size()) {
        std::size_t end = markup.find('\n', at);
        if (end == std::string::npos) end = markup.size();
        std::string line = markup.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        Para p;
        if (line == "|||") {
            columns.emplace_back();
            continue;
        }
        if (line.empty()) {
            p.style = kGap;
        } else if (line.rfind("### ", 0) == 0) {
            p.style = kCaption;
            p.text = line.substr(4);
        } else if (line.rfind("## ", 0) == 0) {
            p.style = kHeading;
            p.text = line.substr(3);
        } else if (line.rfind("# ", 0) == 0) {
            p.style = kTitle;
            p.text = line.substr(2);
        } else if (line.rfind("* ", 0) == 0) {
            p.style = kBullet;
            p.text = line.substr(2);
        } else {
            p.text = line;
        }
        columns.back().push_back(p);
        if (end == markup.size()) break;
    }
    return columns;
}

}  // namespace

std::vector<std::string> plainLines(const std::string& markup) {
    std::vector<std::string> out;
    for (const auto& column : parse(markup)) {
        for (const Para& p : column) {
            std::string s;
            if (p.style == kBullet) s = "- ";
            for (char ch : p.text) {
                const auto c = static_cast<unsigned char>(ch);
                if (c < 0x80) s += static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
            }
            // A line that was all another script says nothing in this font.
            bool any = false;
            for (char ch : s) any = any || std::isalnum(static_cast<unsigned char>(ch));
            if (p.style == kGap || any) out.push_back(any ? s : std::string());
        }
    }
    return out;
}

#ifdef _WIN32

namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// A face that has the paragraph's script: Japanese where there is kana,
// Chinese where there are only ideographs, Segoe UI for the rest (Latin,
// Cyrillic, Greek).
const wchar_t* faceFor(const std::wstring& t) {
    bool kana = false, han = false;
    for (wchar_t c : t) {
        if (c >= 0x3040 && c <= 0x30FF) kana = true;
        if (c >= 0x4E00 && c <= 0x9FFF) han = true;
    }
    if (kana) return L"Yu Gothic UI";
    if (han) return L"Microsoft YaHei UI";
    return L"Segoe UI";
}

struct Laid {
    int style;
    std::wstring text;
    int px;
    bool bold;
    COLORREF colour;
};

}  // namespace

bool layoutPage(const std::string& markup, int width, int bodyPx, TextPage& out) {
    out = TextPage{};
    const auto columns = parse(markup);
    const int count = static_cast<int>(columns.size());
    const int gap = bodyPx * 2;
    const int colW = std::max(64, (width - gap * (count - 1)) / std::max(1, count));
    const int indent = bodyPx * 3 / 2;

    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    auto font = [&](const Laid& l) {
        return CreateFontW(-l.px, 0, 0, 0, l.bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                           faceFor(l.text));
    };
    auto laid = [&](const Para& p) {
        Laid l{p.style, widen(p.text), bodyPx, false, RGB(255, 0, 0)};
        switch (p.style) {
            case kTitle: l.px = bodyPx * 17 / 10; l.bold = true; l.colour = RGB(0, 255, 0); break;
            case kHeading: l.px = bodyPx * 115 / 100; l.bold = true; l.colour = RGB(0, 255, 0); break;
            case kCaption: l.px = bodyPx * 85 / 100; break;
            default: break;
        }
        return l;
    };
    auto format = [](int style) {
        return static_cast<UINT>(DT_WORDBREAK | DT_NOPREFIX | (style == kTitle ? DT_CENTER : DT_LEFT));
    };
    // How tall a paragraph is, set in its column, and the space after it.
    auto measure = [&](const Laid& l, int w) {
        if (l.style == kGap) return bodyPx / 2;
        HFONT f = font(l);
        HGDIOBJ old = SelectObject(dc, f);
        RECT r{0, 0, w, 0};
        DrawTextW(dc, l.text.c_str(), static_cast<int>(l.text.size()), &r, format(l.style) | DT_CALCRECT);
        SelectObject(dc, old);
        DeleteObject(f);
        return static_cast<int>(r.bottom - r.top) + (l.style == kHeading || l.style == kTitle ? bodyPx / 3 : bodyPx / 6);
    };

    int height = 0;
    for (const auto& column : columns) {
        int h = 0;
        for (const Para& p : column) {
            const Laid l = laid(p);
            h += measure(l, l.style == kBullet ? colW - indent : colW);
        }
        height = std::max(height, h);
    }
    height = std::max(height, 1) + bodyPx;

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = width;
    bi.bmiHeader.biHeight = -height;   // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        DeleteDC(dc);
        return false;
    }
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    std::memset(bits, 0, static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    SetBkMode(dc, TRANSPARENT);

    for (int c = 0; c < count; ++c) {
        const int x0 = c * (colW + gap);
        int y = 0;
        for (const Para& p : columns[static_cast<std::size_t>(c)]) {
            const Laid l = laid(p);
            const bool bullet = l.style == kBullet;
            const int w = bullet ? colW - indent : colW;
            const int h = measure(l, w);
            if (l.style != kGap) {
                HFONT f = font(l);
                HGDIOBJ old = SelectObject(dc, f);
                SetTextColor(dc, l.colour);
                RECT r{x0 + (bullet ? indent : 0), y, x0 + (bullet ? indent : 0) + w, y + h};
                DrawTextW(dc, l.text.c_str(), static_cast<int>(l.text.size()), &r, format(l.style));
                if (bullet) {
                    RECT b{x0 + indent / 3, y, x0 + indent, y + h};
                    DrawTextW(dc, L"\x2022", 1, &b, DT_LEFT | DT_NOPREFIX | DT_SINGLELINE);
                }
                SelectObject(dc, old);
                DeleteObject(f);
            }
            y += h;
        }
    }
    GdiFlush();

    out.width = width;
    out.height = height;
    out.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 2u);
    const auto* src = static_cast<const std::uint32_t*>(bits);
    for (std::size_t i = 0, n = static_cast<std::size_t>(width) * static_cast<std::size_t>(height); i < n; ++i) {
        out.pixels[i * 2] = static_cast<std::uint8_t>((src[i] >> 16) & 0xFFu);     // red: the body
        out.pixels[i * 2 + 1] = static_cast<std::uint8_t>((src[i] >> 8) & 0xFFu);  // green: the accent
    }
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    return true;
}

#else

bool layoutPage(const std::string&, int, int, TextPage& out) {
    out = TextPage{};
    return false;
}

#endif

}  // namespace mc::render
