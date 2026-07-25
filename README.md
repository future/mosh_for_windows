# Mosh for Windows（MinGW GCC 移植版）

本專案試驗利用 [Kimi K3](https://www.kimi.com/blog/kimi-k3) + OpenCode 將 [mosh](https://mosh.org)（mobile shell）的 **mosh-client** 移植到 Windows，
全交由 [Kimi K3](https://www.kimi.com/blog/kimi-k3) 將 [mosh 原始碼](https://github.com/mobile-shell/mosh)  移植/測試, 過程花費大約 $10 。

使用 MinGW-w64 GCC 編譯，**無任何外部函式庫依賴**（不需要 protobuf、zlib、ncurses、OpenSSL）。

- 協定與官方 mosh 完全相容，可連線任何執行 `mosh-server` 的 Linux/Unix 主機（已實測 mosh 1.4.0）
- 支援 UTF-8 中文顯示與輸入、256 色、全螢幕程式（top、vim、tmux 等）、視窗縮放
- 終端顯示使用 Windows 10 1607+ 的 Virtual Terminal 序列，支援 Windows Terminal、conhost
- 僅需將 `release` 目錄即可使用, 將 `release` 複製至目標路徑且將路徑加入 `path` 環境變數即可使用。

---

## 目錄結構

```
mosh-master\
├── Makefile.win32        # MinGW 編譯用 Makefile
├── mosh-client.exe       # 編譯產物：mosh 用戶端主程式
├── mosh.ps1              # PowerShell 啟動腳本（SSH 引導 mosh-server）
├── mosh.cmd              # CMD 啟動器（自動繞過 PowerShell 執行原則）
├── integration_test.cc   # 協議層整合測試工具原始碼
├── conpty_test.cc        # ConPTY 全功能測試工具原始碼
└── src\
    ├── include\          # config.h / version.h（Windows 組態）
    ├── win32\            # Windows 相容層、miniz（zlib 替代）、POSIX shim 標頭
    ├── protobufs\        # minipb.h + 手寫 .pb 訊息類別（protobuf 替代）
    └── crypto\           # aes_builtin.h（內建 AES-128，OpenSSL 替代）
```

---

## 編譯方法

### 環境需求

| 工具 | 說明 |
|---|---|
| MinGW-w64 GCC | 測試版本：GCC 16.1.0（UCRT、posix-seh），安裝於 `C:\mingw64` |
| mingw32-make | 隨 MinGW 附帶 |
| （選用）curl | 如需重新下載原始碼 |

> 不需安裝 MSYS2、Cygwin、protobuf、zlib、ncurses、OpenSSL。

### 編譯步驟

```cmd
cd mosh-master
mingw32-make -f Makefile.win32          :: 編譯（產生 mosh-client.exe）
mingw32-make -f Makefile.win32 -j8      :: 平行編譯
mingw32-make -f Makefile.win32 clean    :: 清除目的檔與執行檔
```

編譯旗標重點（已寫在 Makefile.win32，不需手動設定）：

- `-D__USE_MINGW_ANSI_STDIO=1`：讓 `swprintf` 等寬字元格式化函式遵循 C99 語義（mosh 依賴 `%s` 傳入窄字串）
- `-D_WIN32_WINNT=0x0601`、`MINIZ_NO_ARCHIVE_APIS`、`MINIZ_NO_STDIO`
- 連結 `-static -lws2_32 -lbcrypt`，產生**靜態單一執行檔**

### 產物與相依性

`mosh-client.exe` 只依賴 Windows 系統 DLL（`KERNEL32`、`WS2_32`、`bcrypt`、UCRT），
可複製到任何 Windows 10/11 機器直接執行，不需安裝 MinGW 運行庫。

### 測試工具（開發用，非必要）

```cmd
:: 協議層整合測試：對真實 mosh-server 完成握手/加解密/收發
g++ -std=c++11 -O2 -I. -Isrc\include -Isrc\win32\posix -o integration_test.exe integration_test.cc <所有.o> -lws2_32 -lbcrypt
integration_test.exe <IP> <PORT> <KEY>

:: ConPTY 全功能測試：在偽終端中驅動 mosh-client.exe
g++ -std=c++11 -O2 -D_WIN32_WINNT=0x0A00 -o conpty_test.exe conpty_test.cc
```

---

## 使用說明及參數

### 方式一：mosh.cmd（推薦）

```cmd
mosh.cmd [-p Port] [-PredictMode 模式] [-Server 路徑] user@host [遠端指令 ...]
```

| 參數 | 說明 |
|---|---|
| `-p Port` | 指定 mosh-server 使用的 UDP port（預設由伺服器在 60001–60999 間挑選） |
| `-PredictMode 模式` | 本地預測回顯模式：`adaptive`（預設）、`always`、`never`、`experimental` |
| `-Server 路徑` | 遠端 mosh-server 程式路徑（預設 `mosh-server`） |
| `user@host` | SSH 目的地（`user@` 可省略，支援主機名稱或 IP） |
| `遠端指令 ...` | 連線後直接執行的程式及其參數（省略時開啟登入 shell） |

`mosh.cmd` 內部流程：`ssh user@host mosh-server new` → 解析 `MOSH CONNECT <port> <key>`
→ 設定 `MOSH_KEY` → 啟動 `mosh-client.exe <ip> <port>`。

> 若 PowerShell 執行原則已設為 RemoteSigned，也可以直接執行 `.\mosh.ps1`，參數完全相同。

### 方式二：mosh-client.exe 直接執行（手動引導）

```cmd
:: 1. 在遠端啟動 mosh-server，取得 port 與 key
ssh spark@192.168.0.217 "mosh-server new 2>/dev/null"
::    輸出：MOSH CONNECT 60001 bj2L2LpTkIRQsYknidN0sQ

:: 2. 設定環境變數後啟動用戶端
set MOSH_KEY=bj2L2LpTkIRQsYknidN0sQ
mosh-client.exe 192.168.0.217 60001
```

`mosh-client.exe` 參數：

| 參數 | 說明 |
|---|---|
| `IP PORT` | 伺服器 IP 與 UDP port（必填） |
| `-c` | 顯示支援顏色數（256）後離開 |
| `-v` | 增加除錯訊息詳細度（可重複） |
| `--help` / `--version` | 顯示說明 / 版本 |

### 連線中的按鍵

| 按鍵 | 功能 |
|---|---|
| `Ctrl-^` 然後按 `.` | 中斷連線並離開 mosh |
| `Ctrl-^` 然後按 `^` | 送出字面的 `Ctrl-^` 給遠端 |
| `Ctrl-L` | 強制重繪畫面 |

### 環境變數

| 變數 | 說明 |
|---|---|
| `MOSH_KEY` | 連線 session key（22 字元 Base64，mosh-client 必需） |
| `MOSH_PREDICTION_DISPLAY` | 預測回顯模式（`adaptive`/`always`/`never`/`experimental`） |
| `MOSH_PREDICTION_OVERWRITE` | 設為 `yes` 時預測以覆寫方式顯示 |
| `MOSH_ESCAPE_KEY` | 自訂脫離鍵（預設 `Ctrl-^` = 0x1E） |
| `MOSH_TITLE_NOPREFIX` | 設定後視窗標題不加 `[mosh]` 前綴 |
| `MOSH_NO_TERM_INIT` | 設定後不切換 alternate screen |

---

## 使用範例

### 基本連線

```cmd
cd release
mosh.cmd spark@192.168.0.217
```

### 指定 UDP port

```cmd
mosh.cmd -p 60010 spark@192.168.0.217
```

### 連線後直接執行遠端程式

```cmd
:: 接回既有的 tmux session
mosh.cmd spark@192.168.0.217 tmux attach

:: 直接執行 top（結束 top 即斷線）
mosh.cmd spark@192.168.0.217 top

:: 執行複合指令（參數會正確加上引號送到遠端）
mosh.cmd spark@192.168.0.217 bash -c "echo hello; exec bash"
```

### 調整預測回顯（高延遲網路建議 always；想完全關閉用 never）

```cmd
mosh.cmd -PredictMode always spark@192.168.0.217
mosh.cmd -PredictMode never spark@192.168.0.217
```

### 使用主機名稱（自動解析 IP）

```cmd
mosh.cmd spark@my-server.local
```

---

## 系統需求與限制

### 需求

- **Windows 10 1607 以上**（建議 1809+；Windows Terminal 體驗最佳）
- 內建 OpenSSH 用戶端（`C:\Windows\System32\OpenSSH\ssh.exe`，Windows 10 1809+ 預設提供）
- 遠端主機已安裝 `mosh-server`，且防火牆放行 **UDP 60000–61000**

### 已知限制

- 字元支援以 **BMP（U+0000–U+FFFF）** 為限；emoji 等 U+10000 以上字元會顯示為替代字元
  （因 Windows `wchar_t` 為 16-bit）
- `Ctrl-^` + `Ctrl-Z` 的 suspend 功能在 Windows 為 no-op（無工作控制）
- 不支援滑鼠事件轉發

---

## 移植說明（給維護者）

- 所有 Windows 修改皆以 `#ifdef _WIN32` 包覆，POSIX 原始路徑保持不變
- `src\win32\wincompat.cc`：以 `CONIN$`/`CONOUT$` 實作 termios、TIOCGWINSZ、VT 輸入、
  BCrypt PRNG、`wcwidth`、WSA 錯誤對應
- `src\util\select.h`：`WaitForMultipleObjects` + `WSAEventSelect` 取代 `pselect`；
  輪詢 console 尺寸合成 `SIGWINCH`
- `src\crypto\aes_builtin.h`：內建 AES-128（FIPS-197 向量驗證），供 OCB 使用
- `src\protobufs\`：minipb 手寫 wire-format 編解碼，與官方 protobuf 協定互通
- `src\win32\miniz*`：zlib 格式壓縮，與伺服器端 zlib 互通
