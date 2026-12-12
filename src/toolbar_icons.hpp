#pragma once
#include "common.hpp"

namespace cv {
enum class ToolbarIcon {
    Open, Library, First, Previous, Next, Last, PreviousBook, NextBook,
    Single, Dual, DualReverse, Split, FitPage, Fullscreen, AddBookmark, Bookmarks, Cancel
};
// 返回的图标由调用者 DestroyIcon；仅在创建工具栏或 DPI 改变时生成。
HICON createToolbarIcon(ToolbarIcon icon, UINT dpi);
}
