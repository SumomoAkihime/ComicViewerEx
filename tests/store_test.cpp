#include "../src/store.hpp"

#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>

namespace {

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct TempDirectory {
    cv::fs::path path;

    TempDirectory()
    {
        std::error_code error;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = cv::fs::temp_directory_path(error) / (L"ComicViewerEx-store-" + std::to_wstring(stamp));
        require(!error, "无法取得临时目录");
        cv::fs::create_directories(path, error);
        require(!error, "无法创建临时目录");
    }

    ~TempDirectory()
    {
        std::error_code error;
        cv::fs::remove_all(path, error);
    }
};

void writeFile(const cv::fs::path& path, const char* text)
{
    std::ofstream output(path, std::ios::binary);
    require(output.good(), "无法创建测试文件");
    output << text;
    require(output.good(), "无法写入测试文件");
}

} // namespace

int main()
{
    try {
        TempDirectory temporary;
        const cv::fs::path database = temporary.path / L"state" / L"store.db";
        const cv::fs::path bookPath = temporary.path / L"book.cbz";
        const cv::fs::path directoryPath = temporary.path / L"book-directory";
        writeFile(bookPath, "comic");
        {
            std::error_code error;
            cv::fs::create_directories(directoryPath, error);
            require(!error, "无法创建目录测试书籍");
        }

        std::string book;
        std::string directoryBook;
        int64_t action = 0;
        int64_t comedy = 0;
        {
            cv::Store store(database);
            book = store.ensureBook(bookPath);
            directoryBook = store.ensureBook(directoryPath);
            cv::ReadingState directoryState;
            directoryState.entry = L"001.jpg";
            directoryState.page = 2;
            directoryState.zoom = 0.9;
            store.saveReading(directoryBook, directoryState);
            store.createTag(L"动作");
            store.createTag(L"喜剧");
            const auto allTags = store.tags();
            require(allTags.size() == 2, "标签数量错误");
            for (const auto& tag : allTags) {
                if (tag.name == L"动作") action = tag.id;
                if (tag.name == L"喜剧") comedy = tag.id;
            }
            require(action != 0 && comedy != 0, "标签读取错误");
            store.assignTags({book}, {action, comedy}, true);
            const auto assigned = store.bookTagItems(book);
            require(assigned.size() == 2 && assigned[0].id != assigned[1].id, "同一文件应返回多个独立标签");
            store.assignTags({book}, {action}, true);
            require(store.bookTagItems(book).size() == 2, "重复打标不应重复或覆盖其他标签");
            store.createTag(L"作者, 合集");
            const auto withComma = store.tags();
            const auto commaTag = std::find_if(withComma.begin(), withComma.end(), [](const auto& tag) { return tag.name == L"作者, 合集"; })->id;
            store.assignTags({book, directoryBook}, {commaTag}, true);
            const auto threeTags = store.bookTagItems(book);
            require(threeTags.size() == 3 && std::any_of(threeTags.begin(), threeTags.end(), [&](const auto& tag) { return tag.id == commaTag && tag.name == L"作者, 合集"; }), "标签名称中的逗号不能拆分为多个标签");
            store.assignTags({book}, {commaTag}, false);
            require(store.bookTagItems(book).size() == 2 && store.bookTagItems(directoryBook).size() == 1, "移除指定标签不得覆盖其他文件或标签");
            store.deleteTag(commaTag);
            require(store.matches(book, {action, comedy}, true), "标签 AND 匹配错误");
            require(store.matches(book, {action, 999999}, false), "标签 OR 匹配错误");
            require(!store.matches(book, {action, 999999}, true), "未知标签不应通过 AND");
            require(store.matches(book, {}, true), "无筛选应匹配全部");

            cv::ReadingState state;
            state.entry = L"目录/001.jpg";
            state.page = 3;
            state.half = 1;
            state.mode = 2;
            state.fit = 1;
            state.rtl = true;
            state.zoom = 1.25;
            store.saveReading(book, state);
            store.setSetting("language", L"中文");
            store.addPassword(L"旧密码");
            store.rememberPassword(book, L"成功密码");
            require(store.bookPassword(book) == L"成功密码", "书籍密码保存错误");
            require(store.setting("language") == L"中文", "设置保存错误");
        }

        {
            cv::ReadingState state;
            state.entry = L"005.jpg";
            state.page = 7;
            state.half = 1;
            state.mode = 2;
            state.fit = 3;
            state.rtl = true;
            state.zoom = 1.75;
            const auto entry = state.entry;
            const auto page = state.page;
            const auto zoom = state.zoom;
            cv::ReadingPreferences preferences;
            preferences.mode = 1;
            preferences.fit = 0;
            preferences.rtl = false;
            preferences.apply(state);
            require(state.mode == 1 && state.fit == 0 && !state.rtl && state.half == 0,
                    "阅读偏好应用错误");
            require(state.entry == entry && state.page == page && state.zoom == zoom,
                    "应用阅读偏好不应修改进度");
        }

        const cv::fs::path renamedPath = temporary.path / L"renamed.cbz";
        cv::fs::rename(bookPath, renamedPath);
        {
            cv::Store store(database);
            require(store.ensureBook(renamedPath) == book, "同文件改名后身份不一致");
            require(store.ensureBook(directoryPath) == directoryBook, "目录书籍身份不一致");
            const auto directoryState = store.reading(directoryBook);
            require(directoryState.entry == L"001.jpg" && directoryState.page == 2 && directoryState.zoom == 0.9,
                    "目录阅读状态持久化错误");
            const auto state = store.reading(book);
            require(state.entry == L"目录/001.jpg" && state.page == 3 && state.rtl && state.zoom == 1.25,
                    "阅读状态持久化错误");
            require(store.bookTags(book).find(L"动作") != std::wstring::npos, "标签持久化错误");
            require(store.bookPassword(book) == L"成功密码", "书籍密码持久化错误");

            const auto passwords = store.passwords();
            require(passwords.size() == 2, "密码数量错误");
            for (const auto& password : passwords) {
                if (password.value == L"旧密码") {
                    store.updatePassword(password.id, L"更新密码");
                    store.deletePassword(password.id);
                }
            }
            require(store.passwords().size() == 1, "密码删除错误");
            store.assignTags({book}, {comedy}, false);
            require(!store.matches(book, {comedy}, true), "标签移除错误");
            store.renameTag(action, L"冒险");
            require(store.bookTags(book).find(L"冒险") != std::wstring::npos, "标签重命名错误");
        }

        {
            const cv::fs::path passwordDatabase = temporary.path / L"password-management.db";
            const cv::fs::path thirdBookPath = temporary.path / L"third-book.cbz";
            writeFile(thirdBookPath, "third");
            cv::Store store(passwordDatabase);
            const std::string firstBook = store.ensureBook(renamedPath);
            const std::string secondBook = store.ensureBook(directoryPath);
            const std::string thirdBook = store.ensureBook(thirdBookPath);

            require(store.importPasswords({L"", L" 中文 ", L"中文", L" 中文 ", L"密码B", L"密码B"}) == 3,
                    "批量导入应忽略空值并精确保留空格和中文，同时去重");
            require(store.importPasswords({L"", L" 中文 ", L"中文", L"密码B"}) == 0,
                    "重复导入不应新增密码");
            require(store.bookPassword(firstBook).empty() && store.bookPassword(secondBook).empty() &&
                    store.bookPassword(thirdBook).empty(),
                    "批量导入不得自动关联到书籍");

            const auto imported = store.passwords();
            require(imported.size() == 3 && imported[0].value == L" 中文 " &&
                    imported[1].value == L"中文" && imported[2].value == L"密码B",
                    "批量导入结果顺序或内容错误");
            const int64_t sharedId = imported[0].id;
            const int64_t conflictId = imported[2].id;
            store.rememberPassword(firstBook, L" 中文 ");
            store.rememberPassword(secondBook, L" 中文 ");
            store.rememberPassword(thirdBook, L"中文");

            store.updatePassword(sharedId, L"修改后的密码");
            require(store.bookPassword(firstBook) == L"修改后的密码" &&
                    store.bookPassword(secondBook) == L"修改后的密码",
                    "修改共享密码应保留所有原关联");
            bool duplicateUpdateFailed = false;
            try { store.updatePassword(sharedId, L"密码B"); }
            catch (const std::exception& exception) {
                duplicateUpdateFailed = std::string(exception.what()).find("已存在") != std::string::npos;
            }
            require(duplicateUpdateFailed && store.bookPassword(firstBook) == L"修改后的密码" &&
                    store.bookPassword(secondBook) == L"修改后的密码" &&
                    store.passwords().size() == 3,
                    "冲突修改应明确失败且不得丢失密码或关联");

            store.deletePasswords({sharedId, sharedId});
            require(store.bookPassword(firstBook).empty() && store.bookPassword(secondBook).empty() &&
                    store.bookPassword(thirdBook) == L"中文" && store.passwords().size() == 2,
                    "批量删除应去重并级联删除所选关联，不影响未选密码");
            bool missingDeleteFailed = false;
            try { store.deletePasswords({conflictId, INT64_C(999999999)}); }
            catch (const std::exception&) { missingDeleteFailed = true; }
            require(missingDeleteFailed && store.passwords().size() == 2 &&
                    store.bookPassword(thirdBook) == L"中文",
                    "批量删除遇到不存在 ID 时必须完整回滚");
        }

        const cv::fs::path bookmarkDatabase = temporary.path / L"bookmarks.db";
        const cv::fs::path bookmarkPath = temporary.path / L"bookmark-book.cbz";
        const cv::fs::path movedBookmarkPath = temporary.path / L"bookmark-renamed.cbz";
        writeFile(bookmarkPath, "bookmark");
        std::string bookmarkBook;
        int64_t bookmarkId{};
        {
            cv::Store store(bookmarkDatabase);
            bookmarkBook = store.ensureBook(bookmarkPath);
            const auto folder = store.ensureBook(directoryPath);
            require(store.bookmarks().empty(), "新数据库不应自动产生书签");
            cv::ReadingState position;
            position.entry = L"子目录/第5页.jpg"; position.page = 4; position.half = 1; position.zoom = 1.25;
            store.saveBookmark(bookmarkBook, position);
            auto rows = store.bookmarks(); require(rows.size() == 1, "未保存书签");
            bookmarkId = rows.front().id;
            position.zoom = 1.5; store.saveBookmark(bookmarkBook, position);
            rows = store.bookmarks();
            require(rows.size() == 1 && rows.front().id == bookmarkId && rows.front().state.zoom == 1.5,
                    "相同位置应更新原书签而非新增");
            position.half = 0; store.saveBookmark(bookmarkBook, position);
            position.entry = L"子目录/第8页.jpg"; position.page = 7; store.saveBookmark(bookmarkBook, position);
            store.saveBookmark(folder, position);
            require(store.bookmarks().size() == 4, "一本漫画应允许多个位置及半页书签，其他漫画应独立");
            require(store.reading(bookmarkBook).entry.empty(), "保存书签不应写入旧阅读进度");
            position.entry.clear(); bool rejected = false;
            try { store.saveBookmark(bookmarkBook, position); } catch (const std::exception&) { rejected = true; }
            require(rejected && store.bookmarks().size() == 4, "无效书签不得入库");
        }
        cv::fs::rename(bookmarkPath, movedBookmarkPath);
        {
            cv::Store store(bookmarkDatabase);
            require(store.ensureBook(movedBookmarkPath) == bookmarkBook, "改名后书签文件身份错误");
            const auto rows = store.bookmarks();
            auto found = std::find_if(rows.begin(), rows.end(), [&](const auto& item) { return item.id == bookmarkId; });
            require(rows.size() == 4 && found != rows.end() && found->path == movedBookmarkPath &&
                    found->state.entry == L"子目录/第5页.jpg" && found->state.page == 4 &&
                    found->state.half == 1 && found->state.zoom == 1.5,
                    "书签重启持久化或同卷改名错误");
            store.deleteBookmark(bookmarkId);
            bool rejected = false;
            try { store.deleteBookmark(bookmarkId); } catch (const std::exception&) { rejected = true; }
            require(rejected && store.bookmarks().size() == 3, "删除书签不应影响其他位置，重复删除应报错");
        }
        require(SetFileAttributesW(bookmarkDatabase.c_str(), FILE_ATTRIBUTE_READONLY) != FALSE, "无法设置只读书签数据库");
        bool readonlyBookmarkFailed = false;
        cv::ReadingState readonlyPosition; readonlyPosition.entry = L"只读测试.jpg";
        try { cv::Store readonly(bookmarkDatabase); readonly.saveBookmark(bookmarkBook, readonlyPosition); }
        catch (const std::exception&) { readonlyBookmarkFailed = true; }
        SetFileAttributesW(bookmarkDatabase.c_str(), FILE_ATTRIBUTE_NORMAL);
        require(readonlyBookmarkFailed, "只读书签数据库应明确报错");
        { cv::Store store(bookmarkDatabase); require(store.bookmarks().size() == 3, "只读失败不应增加书签"); }

        const cv::fs::path preferencesDatabase = temporary.path / L"preferences.db";
        const cv::fs::path legacyBookPath = temporary.path / L"legacy.cbz";
        writeFile(legacyBookPath, "legacy");
        {
            cv::Store store(preferencesDatabase);
            const std::string legacyBook = store.ensureBook(legacyBookPath);
            cv::ReadingState legacyState;
            legacyState.mode = 2;
            legacyState.fit = 3;
            legacyState.rtl = true;
            store.saveReading(legacyBook, legacyState);
            store.setSetting("lastBook", legacyBookPath.wstring());
        }
        std::error_code removeError;
        cv::fs::remove(legacyBookPath, removeError);
        require(!removeError, "无法删除迁移测试书籍");
        {
            cv::Store store(preferencesDatabase);
            const auto preferences = store.readingPreferences();
            require(preferences.mode == 2 && preferences.fit == 3 && preferences.rtl,
                    "旧书阅读偏好迁移错误");
            cv::ReadingPreferences updated;
            updated.mode = 1;
            updated.fit = 2;
            updated.rtl = false;
            store.saveReadingPreferences(updated);
        }
        {
            cv::Store store(preferencesDatabase);
            const auto preferences = store.readingPreferences();
            require(preferences.mode == 1 && preferences.fit == 2 && !preferences.rtl,
                    "全局阅读偏好持久化错误");
            store.setSetting("lastBook", L"其他漫画.cbz");
            const auto unchanged = store.readingPreferences();
            require(unchanged.mode == 1 && unchanged.fit == 2 && !unchanged.rtl,
                    "全局阅读偏好不应随上次书籍改变");
        }

        {
            const cv::fs::path defaultDatabase = temporary.path / L"default-preferences.db";
            cv::Store store(defaultDatabase);
            store.setSetting("lastBook", (temporary.path / L"not-found.cbz").wstring());
            const auto preferences = store.readingPreferences();
            require(preferences.mode == 0 && preferences.fit == 0 && !preferences.rtl,
                    "无旧书时默认阅读偏好错误");
        }

        {
            cv::Store store(preferencesDatabase);
            store.setSetting("reading.mode", L"999");
            store.setSetting("reading.fit", L"invalid");
            store.setSetting("reading.rtl", L"-1");
            const auto preferences = store.readingPreferences();
            require(preferences.mode == 0 && preferences.fit == 0 && !preferences.rtl,
                    "异常全局阅读偏好未回退");
        }

        bool invalidFailed = false;
        try {
            cv::Store invalid(temporary.path / L"missing" / L"x.db");
            invalid.ensureBook(temporary.path / L"missing.cbz");
        } catch (const std::exception&) {
            invalidFailed = true;
        }
        require(invalidFailed, "无效书籍路径未报错");
        require(SetFileAttributesW(database.c_str(), FILE_ATTRIBUTE_READONLY) != FALSE, "无法设置只读测试数据");
        bool readonlyFailed = false;
        try { cv::Store readonly(database); readonly.setSetting("test", L"不能保存"); }
        catch (const std::exception&) { readonlyFailed = true; }
        SetFileAttributesW(database.c_str(), FILE_ATTRIBUTE_NORMAL);
        require(readonlyFailed, "只读数据库未明确报错");
        std::cout << "store_test passed\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "store_test failed: " << exception.what() << '\n';
        return 1;
    }
}
