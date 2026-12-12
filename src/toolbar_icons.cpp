#include "toolbar_icons.hpp"
#include <commctrl.h>
#include <initializer_list>

namespace cv {
HICON createToolbarIcon(ToolbarIcon icon, UINT dpi)
{
    const int size = std::max(16, MulDiv(20, static_cast<int>(dpi), 96));
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = screen ? CreateCompatibleBitmap(screen, size, size) : nullptr;
    if (screen) ReleaseDC(nullptr, screen);
    if (!dc || !bitmap) { if (dc) DeleteDC(dc); if (bitmap) DeleteObject(bitmap); return nullptr; }
    auto previous = SelectObject(dc, bitmap);
    const COLORREF mask = RGB(255, 0, 255), blue = RGB(38, 105, 170), green = RGB(44, 139, 74);
    const COLORREF gold = RGB(225, 160, 33), ink = RGB(55, 70, 85), paper = RGB(250, 252, 255);
    auto s = [&](int value) { return MulDiv(value, size, 20); };
    auto box = [&](int left, int top, int right, int bottom, COLORREF color) {
        RECT area{s(left), s(top), s(right), s(bottom)};
        HBRUSH brush = CreateSolidBrush(color); FillRect(dc, &area, brush); DeleteObject(brush);
    };
    auto line = [&](int x1, int y1, int x2, int y2, COLORREF color, int width = 1) {
        HPEN pen = CreatePen(PS_SOLID, std::max(1, s(width)), color);
        auto old = SelectObject(dc, pen); MoveToEx(dc, s(x1), s(y1), nullptr); LineTo(dc, s(x2), s(y2));
        SelectObject(dc, old); DeleteObject(pen);
    };
    auto polygon = [&](std::initializer_list<POINT> points, COLORREF color) {
        std::vector<POINT> scaled; for (auto point : points) scaled.push_back({s(point.x), s(point.y)});
        HBRUSH brush = CreateSolidBrush(color); auto oldBrush = SelectObject(dc, brush);
        auto oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Polygon(dc, scaled.data(), static_cast<int>(scaled.size()));
        SelectObject(dc, oldPen); SelectObject(dc, oldBrush); DeleteObject(brush);
    };
    auto page = [&](int left, int right, COLORREF border) {
        box(left, 2, right, 18, border); box(left + 1, 3, right - 1, 17, paper);
        line(left + 2, 7, right - 2, 7, RGB(150, 170, 187));
        line(left + 2, 10, right - 2, 10, RGB(150, 170, 187));
    };
    box(0, 0, 20, 20, mask);
    switch (icon) {
    case ToolbarIcon::Open:
    case ToolbarIcon::Library:
        box(2, 5, 9, 8, gold); box(2, 7, 18, 17, gold); box(3, 8, 17, 16, RGB(252, 207, 80));
        if (icon == ToolbarIcon::Open) {
            polygon({{3,9},{19,9},{16,17},{1,17}}, RGB(255, 221, 118));
            line(11, 2, 17, 2, green, 2); line(17, 2, 17, 7, green, 2);
            polygon({{13,6},{17,9},{20,5}}, green);
        } else { box(5, 10, 7, 14, ink); box(10, 10, 12, 14, ink); }
        break;
    case ToolbarIcon::First:
    case ToolbarIcon::Previous:
    case ToolbarIcon::PreviousBook:
    case ToolbarIcon::Next:
    case ToolbarIcon::Last:
    case ToolbarIcon::NextBook: {
        bool left = icon == ToolbarIcon::First || icon == ToolbarIcon::Previous || icon == ToolbarIcon::PreviousBook;
        bool book = icon == ToolbarIcon::PreviousBook || icon == ToolbarIcon::NextBook;
        if (book) page(3, 17, blue);
        COLORREF color = book ? green : blue;
        if (left) polygon({{4,10},{14,3},{14,17}}, color);
        else polygon({{16,10},{6,3},{6,17}}, color);
        if (icon == ToolbarIcon::First) box(2, 3, 4, 17, blue);
        if (icon == ToolbarIcon::Last) box(16, 3, 18, 17, blue);
        break;
    }
    case ToolbarIcon::Single: page(4, 16, blue); break;
    case ToolbarIcon::Dual:
    case ToolbarIcon::DualReverse:
        page(1, 9, blue); page(11, 19, blue);
        if (icon == ToolbarIcon::Dual) { line(6, 15, 15, 15, green, 2); polygon({{16,15},{12,12},{12,18}}, green); }
        else { line(5, 15, 14, 15, green, 2); polygon({{4,15},{8,12},{8,18}}, green); }
        break;
    case ToolbarIcon::Split:
        box(1, 4, 19, 16, blue); box(2, 5, 18, 15, paper);
        for (int y = 4; y < 16; y += 3) box(9, y, 11, y + 2, green);
        break;
    case ToolbarIcon::FitPage:
        page(6, 14, blue);
        line(1, 5, 1, 1, ink); line(1, 1, 5, 1, ink);
        line(15, 1, 19, 1, ink); line(19, 1, 19, 5, ink);
        line(1, 15, 1, 19, ink); line(1, 19, 5, 19, ink);
        line(15, 19, 19, 19, ink); line(19, 19, 19, 15, ink);
        break;
    case ToolbarIcon::Fullscreen:
        for (int direction : {-1, 1}) {
            int outer = 10 + direction * 8, inner = 10 + direction * 3;
            line(outer, 7, outer, 2, blue, 2); line(outer, 2, inner, 2, blue, 2);
            line(outer, 13, outer, 18, blue, 2); line(outer, 18, inner, 18, blue, 2);
        }
        break;
    case ToolbarIcon::AddBookmark:
    case ToolbarIcon::Bookmarks:
        page(3, 16, blue);
        polygon({{7,2},{12,2},{12,12},{9,9},{7,12}}, RGB(203, 63, 62));
        if (icon == ToolbarIcon::AddBookmark) {
            box(11, 14, 20, 16, green); box(14, 11, 16, 20, green);
        } else { box(6, 14, 13, 15, blue); box(6, 16, 13, 17, blue); }
        break;
    case ToolbarIcon::Cancel:
        line(4, 4, 16, 16, RGB(199, 56, 56), 3); line(16, 4, 4, 16, RGB(199, 56, 56), 3);
        break;
    }
    SelectObject(dc, previous);
    HIMAGELIST images = ImageList_Create(size, size, ILC_COLOR32 | ILC_MASK, 1, 0);
    HICON result{};
    if (images) {
        if (ImageList_AddMasked(images, bitmap, mask) >= 0) result = ImageList_GetIcon(images, 0, ILD_NORMAL);
        ImageList_Destroy(images);
    }
    DeleteObject(bitmap); DeleteDC(dc);
    return result;
}
}
