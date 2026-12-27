#!/usr/bin/env python3
"""Z9 HSFC Firmware Patch - Windows prebuilt builder (Tkinter, no compiler)."""
from pathlib import Path
import hashlib
import json
import os
import queue
import subprocess
import sys
import threading
import time
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
from tkinter.scrolledtext import ScrolledText

if sys.platform == 'darwin':
    UI_FONT = 'PingFang SC'
elif os.name == 'nt':
    UI_FONT = 'Microsoft YaHei UI'
else:
    UI_FONT = 'Noto Sans CJK SC'

ROOT = Path(__file__).resolve().parent
TOOLS = ROOT / 'tools'
STOCK_HASHES = {
    '5.31': '9c36cd41e190175b6345b0d03501ede6cfeaa892b99b3536fbf24d383391e868',
    '5.32': '2f13e75d38cd5b65da5b1f21a7828bc8a65ab17dc4c1b435b040ee62d2ed1d81',
}

EXPECTED_OUTPUT = {
    '5.31': {
        'MAIN_SHA256': 'fbcb74a090f119ec0f41c3a904977bddfb8b1d1209c86923d92604f591c43d2c',
        'PACKAGE_SHA256': 'fd57b5a520a418fe41f6d3aa21dca38aa2177667844d76eeac035fac70b25aa1',
    },
    '5.32': {
        'MAIN_SHA256': '9114b6dfe764405db89b68e1c610213faa860b06246c45809d8c058e0e1226a7',
        'PACKAGE_SHA256': 'd33a6a3e5f0b4392f7087bdb4bb1255ec77c03c96032d97fc98b0ace9643360d',
    },
}
EXPECTED_OUTPUT_TEXT = '固定输出校验值（SHA-256）\n5.31 package: %s\n5.31 MAIN:    %s\n5.32 package: %s\n5.32 MAIN:    %s' % (
    EXPECTED_OUTPUT['5.31']['PACKAGE_SHA256'], EXPECTED_OUTPUT['5.31']['MAIN_SHA256'],
    EXPECTED_OUTPUT['5.32']['PACKAGE_SHA256'], EXPECTED_OUTPUT['5.32']['MAIN_SHA256'],
)

FEATURE_TEXT = '''· 双固件版本：支持原厂 5.31 / 5.32
· HSFC 模式：C15 / C30 / C60 / C120
· 图像品质：RAW ONLY / JPEG FINE（精细）
· RAW 格式：高效率*（HE*）、高效率（HE）、无损压缩按 HE* 处理
· 图像区域和尺寸：与原厂 JPEG 品质规格一致
· 双卡备份：RAW+RAW、RAW+JPG、JPG+JPG
· 支持预拍摄：快门释放前时长与原厂规格一致
· 原生菜单设置：图像品质设定 → 图像品质（HSFC） FINE / RAW；HSFC RAW 录制与普通模式下采用相同配置
· fn 按钮：通过 fn 按钮重新调用拍摄功能；释放模式增加 HSFC，可与其他模式切换；
'''

VERSION_TEXT = '''工具版本：0.7.1
输出固件版本号固定为 5.31 或 5.32
从官方 5.31 / 5.32 原厂 BIN 生成；需自行准备原厂 BIN
建议先刷对应版本的原厂 factory BIN，让相机正常启动后，再刷 patch。
刷机前请备份存储卡和重要设置，并核对原厂 BIN 的 SHA-256。
输出文件：Z_9_0531_patch.bin 或 Z_9_0532_patch.bin、build-report.json
实验性固件：仅个人上机刷机、试用通过，未广泛验证
刷机有变砖风险；使用即表示自行承担全部风险
fn 快速切换未经充分测试，机内如何处理未知，可能引起图像错误，需谨慎操作。

''' + '\n\n' + EXPECTED_OUTPUT_TEXT + '''

版权与许可
Copyright (C) 2026 LittleStrong67 and contributors
基础项目：s3lemming/z9-mark3-raw（GPL-3.0-or-later）
部分代码来源：XinmiaoZhao/NikonFirmwarePatch（GPL-3.0-only，含修改后的代码）
合并发布许可证：GPL-3.0-only
本项目与尼康无关；Nikon、Z9 等名称/商标归各自权利人所有。'''

CREDITS = '基础项目：s3lemming/z9-mark3-raw · 部分代码：XinmiaoZhao/NikonFirmwarePatch · 移植参考：novaglow577-arch/nikon-z9-0532 · 测试：WonderLantern/z9-qemu · 作者：LittleStrong67 · GPL-3.0-only'


DISCLAIMER_TEXT = '''1. 本项目仅用于个人学习、研究和技术交流，不是 Nikon 官方发布，与 Nikon 及其关联公司无关。
2. 本项目提供的是实验性固件修改工具和补丁，不提供刷机、安装或兼容性服务，不保证可刷入、可启动、可稳定拍摄或适用于任何用途。
3. 刷新或写入修改后的固件存在风险，可能导致相机变砖、无法开机、功能异常、数据或文件丢失、存储卡或相机损坏、保修失效、漏拍及其他损失。
4. 使用本项目即表示你已理解并自愿承担全部风险。请先备份数据，遵守当地法律和 Nikon 条款，不要在不可替代或无权测试的设备上使用。
5. 原厂 BIN 需自行从 Nikon 官方或可信来源获取并核对 SHA-256；本项目不提供原厂 BIN，也不对第三方下载页面负责。
6. 如不同意以上声明，请立即退出。'''


def confirm_disclaimer(root):
    """Startup modal: require an explicit acknowledgement before building."""
    dlg = tk.Toplevel(root)
    dlg.title('免责声明与使用确认')
    # Do not call transient(root) while root is withdrawn: on Windows Tk the
    # dialog then stays unmapped (viewable=0, 1x1) and looks like startup failed.
    dlg.resizable(False, False)
    frame = ttk.Frame(dlg, padding=16)
    frame.pack(fill='both', expand=True)
    ttk.Label(frame, text='使用前请阅读并确认以下免责声明',
              font=(UI_FONT, 12, 'bold')).pack(anchor='w')
    body = ScrolledText(frame, width=76, height=18, wrap='word',
                        font=(UI_FONT, 10))
    body.insert('1.0', DISCLAIMER_TEXT)
    body.configure(state='disabled')
    body.pack(fill='both', expand=True, pady=(10, 8))
    agreed = tk.BooleanVar(value=False)
    result = {'ok': False}

    def toggle():
        ok_btn.config(state='normal' if agreed.get() else 'disabled')

    def accept():
        result['ok'] = True
        dlg.destroy()

    def reject():
        result['ok'] = False
        dlg.destroy()

    cb = ttk.Checkbutton(
        frame,
        text='我已阅读并理解上述声明，仅用于学习、研究和技术交流，自愿承担使用风险',
        variable=agreed, command=toggle)
    cb.pack(anchor='w')
    row = ttk.Frame(frame)
    row.pack(fill='x', pady=(12, 0))
    ttk.Button(row, text='不同意，退出', command=reject).pack(side='right')
    ok_btn = ttk.Button(row, text='确认并继续', command=accept, state='disabled')
    ok_btn.pack(side='right', padx=(0, 8))
    dlg.protocol('WM_DELETE_WINDOW', reject)
    dlg.deiconify()
    dlg.update_idletasks()
    x = max(0, (dlg.winfo_screenwidth() - dlg.winfo_width()) // 2)
    y = max(0, (dlg.winfo_screenheight() - dlg.winfo_height()) // 2)
    dlg.geometry('+%d+%d' % (x, y))
    try:
        dlg.attributes('-topmost', True)
    except tk.TclError:
        pass
    dlg.lift()
    dlg.update()
    try:
        dlg.grab_set()
    except tk.TclError:
        pass
    dlg.focus_force()
    root.wait_window(dlg)
    return result['ok']


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def default_output():
    desktop = Path.home() / 'Desktop'
    base = desktop if desktop.is_dir() else Path.home()
    return base / ('Z9_HSFC_Output_' + time.strftime('%Y%m%d_%H%M%S'))


class App:
    def __init__(self, root):
        self.root = root
        self.proc = None
        self.q = queue.Queue()
        self.running = False
        self._build_ui()

    def _build_ui(self):
        root = self.root
        root.title('Z9 HSFC 固件功能打包工具 v0.7.1')
        sw = root.winfo_screenwidth()
        sh = root.winfo_screenheight()
        root.geometry('%dx%d' % (min(1000, max(840, sw - 120)), min(820, max(620, sh - 140))))
        root.minsize(760, 560)
        root.resizable(True, True)

        shell = tk.Frame(root)
        shell.pack(fill='both', expand=True)
        self.canvas = tk.Canvas(shell, highlightthickness=0)
        vbar = tk.Scrollbar(shell, orient='vertical', command=self.canvas.yview)
        self.canvas.configure(yscrollcommand=vbar.set)
        vbar.pack(side='right', fill='y')
        self.canvas.pack(side='left', fill='both', expand=True)
        body = tk.Frame(self.canvas)
        win = self.canvas.create_window((0, 0), window=body, anchor='nw')

        def _sync_inner(_event=None):
            self.canvas.configure(scrollregion=self.canvas.bbox('all'))

        def _sync_width(event):
            self.canvas.itemconfigure(win, width=event.width)

        body.bind('<Configure>', _sync_inner)
        self.canvas.bind('<Configure>', _sync_width)

        def _wheel(event):
            if self.canvas.bbox('all') and self.canvas.bbox('all')[3] > self.canvas.winfo_height():
                self.canvas.yview_scroll(-1 if event.delta > 0 else 1, 'units')

        for seq in ('<MouseWheel>', '<Button-4>', '<Button-5>'):
            self.canvas.bind_all(seq, _wheel)

        pad = dict(padx=12, pady=3)
        tk.Label(body, text='Z9 HSFC 固件功能打包工具 v0.7.1', font=(UI_FONT, 15, 'bold')).pack(anchor='w', **pad)
        tk.Label(body, text='工具版本 0.7.1 · 输出固件版本号固定 5.31 或 5.32 · 从官方 5.31 / 5.32 原厂 BIN 生成 · 实验固件风险自负',
                 fg='#666').pack(anchor='w', padx=12)

        io = tk.LabelFrame(body, text=' 输入 / 输出')
        io.pack(fill='x', **pad)
        io.columnconfigure(1, weight=1)

        tk.Label(io, text='原厂 BIN:').grid(row=0, column=0, sticky='w', padx=8, pady=3)
        self.stock_var = tk.StringVar()
        tk.Entry(io, textvariable=self.stock_var).grid(row=0, column=1, sticky='ew', pady=3)
        tk.Button(io, text='浏览…', command=self.choose_stock).grid(row=0, column=2, padx=4)

        tk.Label(io, text='固件版本:').grid(row=1, column=0, sticky='w', padx=8, pady=3)
        self.version_var = tk.StringVar(value='')
        self.version_box = ttk.Combobox(io, textvariable=self.version_var, values=('5.32', '5.31'), state='readonly', width=10)
        self.version_box.grid(row=1, column=1, sticky='w', pady=3)
        self.version_box.bind('<<ComboboxSelected>>', lambda e: self.check_stock())
        tk.Label(io, text='请手动选择 5.31 或 5.32（不会根据 BIN 自动识别）', fg='#666').grid(row=1, column=2, columnspan=2, sticky='w', padx=4)

        tk.Label(io, text='输出目录:').grid(row=2, column=0, sticky='w', padx=8, pady=3)
        self.out_var = tk.StringVar(value=str(default_output()))
        tk.Entry(io, textvariable=self.out_var).grid(row=2, column=1, sticky='ew', pady=3)
        tk.Button(io, text='浏览…', command=self.choose_output).grid(row=2, column=2, padx=4)

        self.stock_status = tk.Label(io, text='尚未选择原厂 BIN', fg='#a00', anchor='w')
        self.stock_status.grid(row=3, column=0, columnspan=4, sticky='w', padx=8, pady=(2, 4))

        actions = tk.Frame(body)
        actions.pack(fill='x', **pad)
        self.start_btn = tk.Button(actions, text='开始打包', font=(UI_FONT, 11, 'bold'),
                                   bg='#2d7d46', fg='white', padx=12, pady=3, command=self.start)
        self.start_btn.pack(side='left')
        self.status_var = tk.StringVar(value='就绪')
        tk.Label(actions, textvariable=self.status_var, fg='#333').pack(side='left', padx=8)
        tk.Button(actions, text='退出', command=self.on_close).pack(side='right')

        desc = tk.LabelFrame(body, text=' 功能说明')
        desc.pack(fill='x', **pad)
        self.feature_text = tk.Text(desc, height=8, wrap='word', fg='#333', relief='flat',
                                    bg=root.cget('bg'), font=(UI_FONT, 9))
        self.feature_text.insert('1.0', FEATURE_TEXT)
        self.feature_text.configure(state='disabled')
        self.feature_text.pack(side='left', fill='both', expand=True, padx=(8, 0), pady=4)
        fbar = tk.Scrollbar(desc, orient='vertical', command=self.feature_text.yview)
        self.feature_text.configure(yscrollcommand=fbar.set)
        fbar.pack(side='right', fill='y', pady=4)

        notes = tk.LabelFrame(body, text=' 版本说明 / 版权')
        notes.pack(fill='x', **pad)
        self.notes_text = tk.Text(notes, height=8, wrap='word', fg='#333', relief='flat',
                                  bg=root.cget('bg'), font=(UI_FONT, 9))
        self.notes_text.insert('1.0', VERSION_TEXT)
        self.notes_text.configure(state='disabled')
        self.notes_text.pack(side='left', fill='both', expand=True, padx=(8, 0), pady=4)
        nbar = tk.Scrollbar(notes, orient='vertical', command=self.notes_text.yview)
        self.notes_text.configure(yscrollcommand=nbar.set)
        nbar.pack(side='right', fill='y', pady=4)

        logf = tk.LabelFrame(body, text=' 日志')
        logf.pack(fill='both', expand=True, **pad)
        self.log = tk.Text(logf, height=8, wrap='word', state='disabled', font=('Consolas', 9))
        self.log.pack(fill='both', expand=True, padx=4, pady=4)
        lsb = tk.Scrollbar(self.log, command=self.log.yview)
        self.log.configure(yscrollcommand=lsb.set)
        lsb.pack(side='right', fill='y')

        tk.Label(body, text=CREDITS, fg='#888', font=(UI_FONT, 8),
                 anchor='w', justify='left', wraplength=900).pack(fill='x', padx=12, pady=(4, 6))

    def choose_stock(self):
        start = Path.home() / 'Downloads'
        p = filedialog.askopenfilename(
            title='选择 Z9 原厂 BIN',
            initialdir=str(start if start.is_dir() else Path.home()),
            filetypes=[('固件 BIN', '*.bin'), ('所有文件', '*.*')])
        if p:
            self.stock_var.set(p)
            self.check_stock()

    def check_stock(self):
        p = Path(self.stock_var.get().strip())
        if not p.is_file():
            self.stock_status.config(text='文件不存在', foreground='#a00')
            return None
        ver = self.version_var.get().strip()
        if ver not in STOCK_HASHES:
            self.stock_status.config(text='请先手动选择固件版本 5.31 或 5.32', foreground='#a50')
            return None
        try:
            h = sha256_file(p)
        except Exception as exc:
            self.stock_status.config(text='读取失败: ' + str(exc), foreground='#a00')
            return None
        if h == STOCK_HASHES[ver]:
            self.stock_status.config(text='匹配成功：Z9 %s 原厂 BIN   SHA-256 %s' % (ver, h[:16] + '...'), foreground='#070')
            return ver
        self.stock_status.config(text='BIN 与所选版本 Z9 %s 不匹配（SHA-256 %s）' % (ver, h[:16]), foreground='#a00')
        return None

    def choose_output(self):
        p = filedialog.askdirectory(title='选择输出位置（会在其中创建新目录）')
        if p:
            base = Path(p)
            cand = base / ('Z9_HSFC_Output_' + time.strftime('%Y%m%d_%H%M%S'))
            n = 2
            while cand.exists():
                cand = base / ('Z9_HSFC_Output_' + time.strftime('%Y%m%d_%H%M%S') + '_' + str(n))
                n += 1
            self.out_var.set(str(cand))

    def append(self, text):
        self.log.config(state='normal')
        self.log.insert('end', text)
        self.log.see('end')
        self.log.config(state='disabled')

    def start(self):
        if self.running:
            return
        stock = Path(self.stock_var.get().strip())
        out = Path(self.out_var.get().strip())
        if not stock.is_file():
            messagebox.showerror('输入错误', '请选择存在的原厂 BIN 文件。')
            return
        ver = self.version_var.get().strip()
        if ver not in STOCK_HASHES:
            messagebox.showerror('输入错误', '请先手动选择固件版本 5.31 或 5.32。')
            return
        if self.check_stock() is None:
            messagebox.showerror('输入错误', '原厂 BIN 不存在，或与所选版本 Z9 %s 不匹配。' % ver)
            return
        if not str(out).strip():
            messagebox.showerror('输出错误', '请填写输出目录。')
            return
        if out.exists():
            messagebox.showerror('输出错误', '输出目录已存在，请换一个新的目录。')
            return
        try:
            out.resolve().relative_to(ROOT)
            messagebox.showerror('输出错误', '输出目录不能放在发布目录内部。')
            return
        except ValueError:
            pass
        if not (TOOLS / 'prebuilt.json').is_file():
            messagebox.showerror('缺少资源', 'tools/prebuilt.json 不存在，预编译资源不完整。')
            return
        self.log.config(state='normal')
        self.log.delete('1.0', 'end')
        self.log.config(state='disabled')
        self.start_btn.config(state='disabled')
        self.running = True
        self.run_version = ver
        self.status_var.set('正在打包，请稍候...')
        self.append('开始打包: %s\n' % stock)
        self.append('输出目录: %s\n' % out)
        self.append('所选版本: Z9 %s（已与 BIN 校验匹配）\n' % ver)
        self.append('固定输出 package SHA-256: %s\n\n' % EXPECTED_OUTPUT[ver]['PACKAGE_SHA256'])
        cmd = [sys.executable, '-B', str(TOOLS / 'build.py'), '--prebuilt', '--version', ver, '--stock', str(stock), '--output', str(out)]
        env = os.environ.copy()
        env['PYTHONIOENCODING'] = 'utf-8'
        flags = getattr(subprocess, 'CREATE_NO_WINDOW', 0) if os.name == 'nt' else 0
        try:
            self.proc = subprocess.Popen(cmd, cwd=str(ROOT), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                         text=True, encoding='utf-8', errors='replace', bufsize=1,
                                         env=env, creationflags=flags)
        except Exception as exc:
            self.running = False
            self.start_btn.config(state='normal')
            self.status_var.set('启动失败')
            self.append('启动失败: %s\n' % exc)
            messagebox.showerror('启动失败', str(exc))
            return
        threading.Thread(target=self.reader, args=(self.proc,), daemon=True).start()
        self.root.after(100, self.poll)

    def reader(self, proc):
        try:
            for line in proc.stdout:
                self.q.put(line)
        finally:
            rc = proc.wait()
            self.q.put(('__DONE__', rc))

    def poll(self):
        done = None
        while True:
            try:
                item = self.q.get_nowait()
            except queue.Empty:
                break
            if isinstance(item, tuple) and item and item[0] == '__DONE__':
                done = item[1]
            else:
                self.append(item)
        if done is not None:
            self.running = False
            self.proc = None
            self.start_btn.config(state='normal')
            if done == 0:
                ver = getattr(self, 'run_version', '')
                out = Path(self.out_var.get().strip())
                pkg_name = {'5.31': 'Z_9_0531_patch.bin', '5.32': 'Z_9_0532_patch.bin'}.get(ver, '')
                expected = EXPECTED_OUTPUT.get(ver, {}).get('PACKAGE_SHA256', '')
                pkg_path = (out / pkg_name) if pkg_name else None
                actual = sha256_file(pkg_path) if pkg_path is not None and pkg_path.is_file() else ''
                ok = bool(expected) and actual == expected
                self.append('\n固定输出 SHA-256 校验（%s）：\n  预期: %s\n  实际: %s\n' % (pkg_name or '?', expected or '?', actual or '(文件不存在)'))
                if ok:
                    self.status_var.set('打包完成，SHA-256 校验通过')
                    self.append('\n打包完成，SHA-256 校验通过。\n')
                    messagebox.showinfo('完成', '打包完成，SHA-256 校验通过。\n输出目录: %s\nSHA-256: %s' % (out, actual))
                else:
                    self.status_var.set('SHA-256 校验失败')
                    self.append('\n固定输出 SHA-256 校验失败。\n')
                    messagebox.showerror('SHA-256 校验失败', '输出文件与内置固定 SHA-256 不一致，请停止使用并检查。\n预期: %s\n实际: %s' % (expected or '?', actual or '(文件不存在)'))
            else:
                self.status_var.set('打包失败，退出码 %s' % done)
                self.append('\n打包失败，退出码 %s。\n' % done)
                messagebox.showerror('失败', '打包失败，请查看日志。')
            return
        self.root.after(100, self.poll)

    def on_close(self):
        if self.running and self.proc is not None:
            if not messagebox.askyesno('确认退出', '打包仍在进行，确定退出？'):
                return
            try:
                self.proc.terminate()
            except Exception:
                pass
        self.root.destroy()


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == '--check-stock':
        p = Path(sys.argv[2])
        version = sys.argv[3] if len(sys.argv) > 3 else ''
        h = sha256_file(p) if p.is_file() else ''
        matches = version in STOCK_HASHES and h == STOCK_HASHES[version]
        print(json.dumps({'path': str(p), 'sha256': h, 'version': version, 'matches': matches}, ensure_ascii=False))
        return 0 if matches else 1
    if '--self-test' in sys.argv:
        root = tk.Tk()
        root.withdraw()
        root.update_idletasks()
        root.destroy()
        print('SELF_TEST_OK')
        return 0
    root = tk.Tk()
    root.withdraw()
    try:
        accepted = confirm_disclaimer(root)
    except Exception:
        import traceback
        traceback.print_exc()
        try:
            (ROOT / 'startup_error.log').write_text(traceback.format_exc(), encoding='utf-8')
        except Exception:
            pass
        root.destroy()
        return 1
    if not accepted:
        root.destroy()
        print('DISCLAIMER_DECLINED')
        return 1
    root.deiconify()
    root.lift()
    root.focus_force()
    App(root)
    root.mainloop()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
