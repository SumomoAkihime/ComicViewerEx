"""仅对本项目构建产物执行 Win32 自动验收，输出截图与性能记录；无外部 Python 依赖。"""
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import shutil
import sqlite3
import struct
import subprocess
import time
import zlib

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'test-output' / ('gui-' + time.strftime('%Y%m%d-%H%M%S'))
FIX = ROOT / 'test-output' / 'fixtures'
user = c.WinDLL('user32', use_last_error=True)
user.SetProcessDpiAwarenessContext(c.c_void_p(-4))
kernel = c.WinDLL('kernel32', use_last_error=True)
gdi = c.WinDLL('gdi32', use_last_error=True)
psapi = c.WinDLL('psapi', use_last_error=True)
callback = c.WINFUNCTYPE(w.BOOL,w.HWND,w.LPARAM)
user.EnumWindows.argtypes = [callback,w.LPARAM]
user.EnumChildWindows.argtypes = [w.HWND,callback,w.LPARAM]
user.GetWindowThreadProcessId.argtypes = [w.HWND,c.POINTER(w.DWORD)]
user.GetClassNameW.argtypes = [w.HWND,w.LPWSTR,c.c_int]
user.GetDlgItem.argtypes = [w.HWND,c.c_int]; user.GetDlgItem.restype = w.HWND
user.IsWindow.argtypes = [w.HWND]
user.SendMessageW.argtypes = [w.HWND,w.UINT,w.WPARAM,w.LPARAM]; user.SendMessageW.restype = c.c_ssize_t
user.PostMessageW.argtypes = [w.HWND,w.UINT,w.WPARAM,w.LPARAM]
user.GetWindowTextW.argtypes = [w.HWND,w.LPWSTR,c.c_int]
user.SetWindowTextW.argtypes = [w.HWND,w.LPCWSTR]
user.GetWindowRect.argtypes = [w.HWND,c.POINTER(w.RECT)]
user.GetClientRect.argtypes = [w.HWND,c.POINTER(w.RECT)]
user.ClientToScreen.argtypes = [w.HWND,c.POINTER(w.POINT)]
user.GetCursorPos.argtypes = [c.POINTER(w.POINT)]
user.SetCursorPos.argtypes = [c.c_int,c.c_int]
user.GetDlgCtrlID.argtypes = [w.HWND]
user.PrintWindow.argtypes = [w.HWND,w.HDC,w.UINT]
user.GetDC.argtypes = [w.HWND]; user.GetDC.restype = w.HDC
user.ReleaseDC.argtypes = [w.HWND,w.HDC]
gdi.CreateCompatibleDC.argtypes = [w.HDC]; gdi.CreateCompatibleDC.restype = w.HDC
gdi.CreateDIBSection.argtypes = [w.HDC,c.c_void_p,w.UINT,c.POINTER(c.c_void_p),w.HANDLE,w.DWORD]; gdi.CreateDIBSection.restype = w.HBITMAP
gdi.SelectObject.argtypes = [w.HDC,w.HANDLE]; gdi.SelectObject.restype = w.HANDLE
gdi.DeleteObject.argtypes = [w.HANDLE]; gdi.DeleteDC.argtypes = [w.HDC]
kernel.OpenProcess.argtypes = [w.DWORD,w.BOOL,w.DWORD]; kernel.OpenProcess.restype = w.HANDLE
kernel.CloseHandle.argtypes = [w.HANDLE]
user.WaitForInputIdle.argtypes = [w.HANDLE,w.DWORD]
user.GetGuiResources.argtypes = [w.HANDLE,w.DWORD]; user.GetGuiResources.restype=w.DWORD

class Memory(c.Structure):
    _fields_ = [('cb',w.DWORD),('PageFaultCount',w.DWORD)] + [(name,c.c_size_t) for name in ['PeakWorkingSetSize','WorkingSetSize','QuotaPeakPagedPoolUsage','QuotaPagedPoolUsage','QuotaPeakNonPagedPoolUsage','QuotaNonPagedPoolUsage','PagefileUsage','PeakPagefileUsage','PrivateUsage']]
psapi.GetProcessMemoryInfo.argtypes = [w.HANDLE,c.POINTER(Memory),w.DWORD]

def windows(pid, parent=None):
    result=[]
    @callback
    def visit(hwnd,_):
        process=w.DWORD(); user.GetWindowThreadProcessId(hwnd,c.byref(process))
        if process.value == pid:
            name=c.create_unicode_buffer(128); user.GetClassNameW(hwnd,name,128)
            result.append((hwnd,name.value))
        return True
    if parent: user.EnumChildWindows(parent,visit,0)
    else: user.EnumWindows(visit,0)
    return result

def wait_for(fn, timeout=20):
    end=time.perf_counter()+timeout
    while time.perf_counter()<end:
        result=fn()
        if result: return result
        time.sleep(.01)
    raise RuntimeError('等待验收状态超时')

def text(hwnd):
    value=c.create_unicode_buffer(8192)
    user.SendMessageW(hwnd,0x000D,8192,c.addressof(value))
    return value.value

def memory(pid):
    handle=kernel.OpenProcess(0x410,False,pid)
    value=Memory(); value.cb=c.sizeof(value)
    if not psapi.GetProcessMemoryInfo(handle,c.byref(value),value.cb): raise c.WinError()
    kernel.CloseHandle(handle)
    return {'private_mib':round(value.PrivateUsage/1048576,2),'working_set_mib':round(value.WorkingSetSize/1048576,2)}

def screenshot(hwnd,path):
    rect=w.RECT(); user.GetWindowRect(hwnd,c.byref(rect)); width=rect.right-rect.left; height=rect.bottom-rect.top
    dc=user.GetDC(hwnd); mem=gdi.CreateCompatibleDC(dc)
    header=struct.pack('<IiiHHIIiiII',40,width,-height,1,32,0,width*height*4,0,0,0,0)
    info=c.create_string_buffer(header); bits=c.c_void_p()
    bitmap=gdi.CreateDIBSection(dc,info,0,c.byref(bits),None,0); old=gdi.SelectObject(mem,bitmap)
    if not user.PrintWindow(hwnd,mem,2): raise RuntimeError('截图失败')
    raw=c.string_at(bits,width*height*4)
    gdi.SelectObject(mem,old); gdi.DeleteObject(bitmap); gdi.DeleteDC(mem); user.ReleaseDC(hwnd,dc)
    data=bytearray()
    for y in range(height):
        row=raw[y*width*4:(y+1)*width*4]; rgb=bytearray(width*3)
        rgb[0::3]=row[2::4]; rgb[1::3]=row[1::4]; rgb[2::3]=row[0::4]
        data.append(0); data.extend(rgb)
    def chunk(name,payload): return struct.pack('>I',len(payload))+name+payload+struct.pack('>I',zlib.crc32(name+payload))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(data))+chunk(b'IEND',b''))

class App:
    def __init__(self, archive=None):
        start=time.perf_counter()
        self.process=subprocess.Popen([str(OUT/'ComicViewerEx.exe')]+([str(archive)] if archive else []),cwd=OUT)
        self.hwnd=wait_for(lambda: next((h for h,name in windows(self.process.pid) if name=='ComicViewerEx.Main'),None))
        user.WaitForInputIdle(int(self.process._handle),10000)
        self.startup_ms=(time.perf_counter()-start)*1000
        self.status=wait_for(lambda: next((h for h,name in windows(self.process.pid,self.hwnd) if name=='msctls_statusbar32'),None))
    def command(self,id): user.PostMessageW(self.hwnd,0x111,id,0)
    def control(self,id):
        return next(h for h,_ in windows(self.process.pid,self.hwnd) if user.GetDlgCtrlID(h)==id)
    def page(self,n):
        return wait_for(lambda: text(self.status) if text(self.status).startswith(f'第 {n} ') or text(self.status).startswith(f'第 {n}–') else None)
    def close(self):
        user.PostMessageW(self.hwnd,0x10,0,0)
        self.process.wait(timeout=20)
        if self.process.returncode: raise RuntimeError(f'程序异常退出 {self.process.returncode}')
    def dialog(self):
        handle=wait_for(lambda: next((h for h,name in windows(self.process.pid) if name=='#32770' and user.GetDlgItem(h,1002)),None))
        wait_for(lambda: text(user.GetDlgItem(handle,1001)))
        time.sleep(.1)
        return handle

def check_canvas_interactions(active,canvas,results):
    """向本程序的画布发送鼠标消息，检查短按、拖动与双击的行为差异。"""
    area=w.RECT(); user.GetClientRect(canvas,c.byref(area))
    left=(area.right//4,area.bottom//2); right=(area.right*3//4,area.bottom//2)
    def mouse(message,point,keys=0):
        if message in (0x0201,0x0203):
            screen=w.POINT(*point); user.ClientToScreen(canvas,c.byref(screen)); user.SetCursorPos(screen.x,screen.y)
        user.SendMessageW(canvas,message,keys,(point[0]&0xFFFF)|((point[1]&0xFFFF)<<16))
    def click(point,down=0x0201):
        mouse(down,point,1); mouse(0x0202,point)
    click(right); active.page(2)
    click(left); active.page(1)
    mouse(0x0201,right,1); mouse(0x0200,(right[0]+1,right[1]),1); mouse(0x0202,right); active.page(2)
    mouse(0x0201,right,1); mouse(0x0200,(right[0]-80,right[1]-40),1); mouse(0x0202,(right[0]-80,right[1]-40))
    if not text(active.status).startswith('第 2 '): raise RuntimeError('拖动松开时误翻页')
    before=w.RECT(); user.GetWindowRect(active.hwnd,c.byref(before))
    click(right); active.page(3); click(right,0x0203); active.page(4)
    after=w.RECT(); user.GetWindowRect(active.hwnd,c.byref(after))
    if bytes(before)!=bytes(after): raise RuntimeError('左键双击仍触发全屏')
    user.SendMessageW(active.hwnd,0x111,208,0)
    click(right); active.page(5)
    user.SendMessageW(active.hwnd,0x111,208,0)
    for _ in range(4): click(left)
    active.page(1)
    mouse(0x0207,right,0x10); mouse(0x0208,right)
    fullscreen=w.RECT(); user.GetWindowRect(active.hwnd,c.byref(fullscreen))
    if bytes(before)==bytes(fullscreen): raise RuntimeError('中键未进入全屏')
    mouse(0x0207,right,0x10); mouse(0x0208,right)
    restored=w.RECT(); user.GetWindowRect(active.hwnd,c.byref(restored))
    if bytes(before)!=bytes(restored): raise RuntimeError('中键未恢复窗口')
    results['tests'].append('画布左右点击、轻微移动、拖动不翻页、双击翻页、固定方向和中键全屏通过')

def main():
    OUT.mkdir(parents=True)
    for name in ['ComicViewerEx.exe','7z.dll']: shutil.copy2(ROOT/'build/Release'/name,OUT/name)
    results={'system':{'windows':str(subprocess.check_output(['cmd','/c','ver']).decode('utf-8',errors='replace').strip())},'startup_ms':[],'tests':[]}
    active=None
    saved_cursor=w.POINT(); user.GetCursorPos(c.byref(saved_cursor))
    try:
        active=App(); results['startup_ms'].append(round(active.startup_ms,2)); time.sleep(3)
        results['idle']=memory(active.process.pid); screenshot(active.hwnd,OUT/'01-empty.png'); active.close(); active=None
        for i in range(3):
            active=App(); results['startup_ms'].append(round(active.startup_ms,2)); active.close(); active=None
        active=App(FIX/'200pages.zip'); active.page(1); time.sleep(.5)
        results['reading']=memory(active.process.pid); screenshot(active.hwnd,OUT/'02-reading.png')
        cached=[]
        canvas=next(h for h,name in windows(active.process.pid,active.hwnd) if name=='ComicViewerEx.Canvas')
        check_canvas_interactions(active,canvas,results)
        for i in range(10):
            start=time.perf_counter(); active.command(204 if i%2==0 else 203); active.page(2 if i%2==0 else 1)
            user.SendMessageW(canvas,0x000F,0,0)
            c.WinDLL('dwmapi').DwmFlush()
            cached.append((time.perf_counter()-start)*1000); time.sleep(.05)
        results['cached_turn_ms']=[round(t,2) for t in cached]
        active.command(206); wait_for(lambda:'第 1–2' in text(active.status)); time.sleep(.2); screenshot(active.hwnd,OUT/'03-dual.png')
        before=w.RECT(); user.GetWindowRect(active.hwnd,c.byref(before))
        active.command(215); time.sleep(.2); screenshot(active.hwnd,OUT/'04-fullscreen.png')
        after=w.RECT(); user.GetWindowRect(active.hwnd,c.byref(after))
        if (after.left,after.top,after.right,after.bottom)==(before.left,before.top,before.right,before.bottom): raise RuntimeError('全屏窗口尺寸未改变')
        active.command(215); time.sleep(.1)
        handle=kernel.OpenProcess(0x400,False,active.process.pid)
        before_resources=user.GetGuiResources(handle,1)
        for _ in range(12):
            active.command(215); time.sleep(.03); active.command(215); time.sleep(.03)
        after_resources=user.GetGuiResources(handle,1); kernel.CloseHandle(handle)
        if after_resources > before_resources+4: raise RuntimeError('全屏切换导致 USER 资源持续增加')
        results['fullscreen_user_resources']=[before_resources,after_resources]
        results['tests'].append('普通阅读、连续回翻、双页与全屏窗口命令通过')
        active.close(); active=None
        active=App(); active.page(1); results['tests'].append('重启从上次书籍第一页开始，保留全局双页模式');
        active.command(205); wait_for(lambda:text(active.status).startswith('第 1 /'))
        canvas=next(h for h,name in windows(active.process.pid,active.hwnd) if name=='ComicViewerEx.Canvas')
        user.PostMessageW(canvas,0x0100,0x23,1); active.page(200)
        user.PostMessageW(canvas,0x0100,0x24,1); active.page(1)
        active.command(204); active.page(2); active.command(242)
        wait_for(lambda:text(active.status).startswith('书签已保存'))
        wait_for(lambda:sqlite_count(OUT/'data/library.db','bookmarks')==1)
        active.command(204); active.page(3); active.command(243)
        bookmark_window=wait_for(lambda:next((h for h,name in windows(active.process.pid)
            if name=='#32770' and user.GetDlgItem(h,1020)),None))
        bookmark_list=user.GetDlgItem(bookmark_window,1020)
        wait_for(lambda:user.SendMessageW(bookmark_list,0x1004,0,0)==1)
        user.SendMessageW(bookmark_list,0x0100,0x24,1)
        user.PostMessageW(bookmark_window,0x0111,1021,0); active.page(2)
        active.command(243)
        bookmark_window=wait_for(lambda:next((h for h,name in windows(active.process.pid)
            if name=='#32770' and user.GetDlgItem(h,1020)),None))
        bookmark_list=user.GetDlgItem(bookmark_window,1020)
        wait_for(lambda:user.SendMessageW(bookmark_list,0x1004,0,0)==1)
        user.SendMessageW(bookmark_list,0x0100,0x24,1)
        for answer in [7,6]:
            user.PostMessageW(bookmark_window,0x0111,1022,0)
            confirm=wait_for(lambda:next((h for h,name in windows(active.process.pid)
                if name=='#32770' and text(h)=='删除书签'),None))
            user.PostMessageW(confirm,0x0111,answer,0)
            wait_for(lambda:not user.IsWindow(confirm))
            wait_for(lambda:sqlite_count(OUT/'data/library.db','bookmarks')==(1 if answer==7 else 0))
        wait_for(lambda:user.SendMessageW(bookmark_list,0x1004,0,0)==0)
        user.PostMessageW(bookmark_window,0x0111,1,0)
        wait_for(lambda:not user.IsWindow(bookmark_window))
        active.command(242); wait_for(lambda:text(active.status).startswith('书签已保存'))
        active.command(204); active.page(3); active.close(); active=None
        active=App(); active.page(1)
        assert sqlite_count(OUT/'data/library.db','reading')==0, '普通阅读不应自动写入旧进度表'
        with sqlite3.connect(OUT/'data/library.db') as db:
            assert db.execute('select page,half from bookmarks').fetchall()==[(1,0)], '翻页或退出不应更新手动书签'
        results['tests'].append('Home/End、手动书签跳转、删除确认与取消、重启首页及书签不随翻页自动更新')
        active.close(); active=None
        active=App(FIX/'漫画.cbz'); active.page(1)
        active.command(207); active.page(1); active.command(204); active.page(2); active.command(204); active.page(3)
        active.command(204); wait_for(lambda:'后半页' in text(active.status)); screenshot(active.hwnd,OUT/'05-split.png')
        active.command(203); wait_for(lambda:'前半页' in text(active.status))
        # 打标与筛选使用两个独立勾选列表；一个文件可以同时添加多个标签。
        active.command(220); dialog=active.dialog(); value=c.create_unicode_buffer('验收标签')
        user.SendMessageW(user.GetDlgItem(dialog,1002),0x000C,0,c.addressof(value)); user.PostMessageW(dialog,0x111,1,0)
        tags=active.control(230); files=active.control(231); tag_tabs=active.control(235); filters=active.control(236)
        wait_for(lambda:user.SendMessageW(tags,0x1004,0,0)==1) # LVM_GETITEMCOUNT
        user.SendMessageW(tag_tabs,0x0100,0x27,0) # 右方向键切到“打标”页签
        wait_for(lambda:user.SendMessageW(tag_tabs,0x130B,0,0)==1) # TCM_GETCURSEL
        count_before=user.SendMessageW(files,0x1004,0,0)
        user.SendMessageW(tags,0x0100,0x24,0); user.SendMessageW(tags,0x0100,0x20,0) # Home、空格勾选
        if user.SendMessageW(files,0x1004,0,0)!=count_before: raise RuntimeError('打标勾选误触发筛选')
        # The first list row can be selected via native keyboard navigation, without remote pointers.
        user.SendMessageW(files,0x0100,0x24,0) # WM_KEYDOWN VK_HOME
        wait_for(lambda:user.SendMessageW(files,0x1032,0,0)>0) # LVM_GETSELECTEDCOUNT
        active.command(223)
        wait_for(lambda: sqlite_count(OUT/'data/library.db','book_tags')==1)
        active.command(220); dialog=active.dialog(); value=c.create_unicode_buffer('验收标签二')
        user.SendMessageW(user.GetDlgItem(dialog,1002),0x000C,0,c.addressof(value)); user.PostMessageW(dialog,0x111,1,0)
        wait_for(lambda:user.SendMessageW(tags,0x1004,0,0)==2)
        user.SendMessageW(tags,0x0100,0x23,0); user.SendMessageW(tags,0x0100,0x20,0) # End、空格勾选第二个
        active.command(223); wait_for(lambda: sqlite_count(OUT/'data/library.db','book_tags')==2)
        user.SendMessageW(tag_tabs,0x0100,0x25,0)
        wait_for(lambda:user.SendMessageW(tag_tabs,0x130B,0,0)==0)
        user.SendMessageW(filters,0x0100,0x24,0); user.SendMessageW(filters,0x0100,0x20,0)
        wait_for(lambda:user.SendMessageW(files,0x1004,0,0)==1)
        screenshot(active.hwnd,OUT/'06-tags.png'); active.command(225)
        wait_for(lambda:user.SendMessageW(files,0x1004,0,0)==count_before)
        if any(user.SendMessageW(tags,0x102C,i,0xF000)!=0x2000 for i in range(2)): raise RuntimeError('清除筛选误清空打标勾选')
        bar=next(h for h,name in windows(active.process.pid,active.hwnd) if name=='ComicViewerEx.TagBar')
        user.SendMessageW(bar,0x0100,0x24,0); user.SendMessageW(bar,0x0100,0x0D,0)
        wait_for(lambda:user.SendMessageW(files,0x1004,0,0)==1)
        user.SendMessageW(bar,0x0100,0x0D,0)
        wait_for(lambda:user.SendMessageW(files,0x1004,0,0)==count_before)
        user.GetDpiForWindow.argtypes=[w.HWND]; user.GetDpiForWindow.restype=w.UINT
        dpi=user.GetDpiForWindow(active.hwnd)
        bar_area=w.RECT(); user.GetClientRect(bar,c.byref(bar_area))
        if bar_area.bottom > round(40*dpi/96): raise RuntimeError('气泡区超过单行高度')
        point=(round(46*dpi/96)+min(round(280*dpi/96),bar_area.right//3))|((bar_area.bottom//2)<<16)
        for expected in [1,count_before]:
            user.SendMessageW(bar,0x0201,1,point); user.SendMessageW(bar,0x0202,0,point)
            wait_for(lambda:user.SendMessageW(files,0x1004,0,0)==expected)
        results['tests'].append('标签气泡鼠标点击、键盘激活和筛选同步通过')
        results['tests'].append('宽图分页、同文件多标签、独立打标、即时筛选和独立清除筛选通过')
        active.close(); active=None
        # Fresh explicit archive verifies a real modal password prompt and persistence.
        active=App(FIX/'encrypted.7z'); dialog=active.dialog()
        value=c.create_unicode_buffer('test')
        if not user.SendMessageW(user.GetDlgItem(dialog,1002),0x000C,0,c.addressof(value)): raise c.WinError()
        user.SendMessageW(user.GetDlgItem(dialog,1003),0xF1,1,0)
        user.PostMessageW(dialog,0x111,1,0); active.page(1); active.close(); active=None
        active=App(FIX/'encrypted.7z'); active.page(1); results['tests'].append('文件名加密 7z 密码输入、保存及再次自动解锁通过'); active.close(); active=None
        with sqlite3.connect(OUT/'data/library.db') as db:
            results['saved_password_count']=db.execute('select count(*) from passwords').fetchone()[0]
        results['binary_bytes']=(OUT/'ComicViewerEx.exe').stat().st_size+(OUT/'7z.dll').stat().st_size
        results['passed']=True
    finally:
        user.SetCursorPos(saved_cursor.x,saved_cursor.y)
        if active and active.process.poll() is None:
            results['last_status']=text(active.status)
            screenshot(active.hwnd,OUT/'failure.png')
        if active and active.process.poll() is None:
            try: active.close()
            except Exception: active.process.terminate(); active.process.wait()
        (OUT/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2),encoding='utf-8')
        print(str(OUT))
        print(json.dumps(results,ensure_ascii=False,indent=2))

def sqlite_count(path,table):
    with sqlite3.connect(path) as db: return db.execute('select count(*) from '+table).fetchone()[0]

if __name__=='__main__': main()
