# 維護與整合說明

## 來源程式與移植範圍

| 原始流程 | 桌面版 |
| --- | --- |
| oa_login.py 使用 requests.Session 讀取 loginSetting，按需讀取驗證碼、公鑰和動態碼，再提交登入 | src/oa.cpp 的 OaClient 以同一 QNetworkAccessManager 完成登入與業務查詢。圖形驗證在對話框進行，不寫圖片檔。 |
| getTrainData_V1.5 另建 Session，從環境變數讀 Cookie，預設 HTTP 主機與登入腳本不同 | 使用者設定單一站台根網址，所有請求以此為準，不貼入 Cookie，不在網路查詢中切換主機。 |
| getSessionkey、datas 及 loadForm | 按 workcode 取得查詢鍵，從第一頁找精確單號及唯一流程 ID，再讀取 ismonitor=1 的表單。純數字輸入直接讀表單。匿名單列回傳會複核 field8752。 |
| maindata、tableInfo.main.fieldinfomap 及陣列式 tableInfo | src/review.cpp 的 Fields 處理主表欄位、瀏覽按鈕顯示名、HTML、檔名和選項。字典、排除清單及空值由 config/fields.json 管理。 |
| 訓練資料 | 兼容常見舊版「基本信息／需求字段」、歸檔 JSON 及精簡 JSONL。手動空白單與尚未評審的單可保留在庫中，訓練匯出會跳過無有效需求或意見的記錄。未重做原命令列分角色檔案及批次斷點狀態檔。 |

五類意見沿用原定義。8772 電氣、8773 結構、8774 軟體、26658 產品、8775 訂單組長二審。上述欄位與本工作區的專業指南編寫人分開儲存。117 組選項字典直接轉自所附程式，包含公司內部對照名稱，請依內部資料管理。

## Windows 建置

推薦 Windows 10/11 x64、Qt 6.8.2 Desktop、相符的 MinGW 64-bit 或 MSVC 2022、CMake 3.21+，以及 Ninja。打開對應的 Qt 開發命令列，確保 cmake、編譯器、ninja、qtpaths 和 windeployqt 可用。可在 Qt Creator 打開 CMakeLists.txt，也可使用以下 PowerShell 指令，將路徑改成本機 Qt 目錄。

```powershell
$env:QTDIR = "C:\Qt\6.8.2\mingw_64"
$env:Path = "$env:QTDIR\bin;$env:Path"
cmake -S . -B build -G Ninja "-DCMAKE_PREFIX_PATH=$env:QTDIR" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
cmake --install build --prefix release
windeployqt --release --no-translations --compiler-runtime .\release\AIOA.exe
```

config 要放在 EXE 旁，請保留平台外掛 qwindows.dll、影像解碼及 tls/qschannelbackend.dll。部署到空白測試機後先開啟範例並測試企業 HTTPS。程式資源圖示由 src/view.cpp 中 brand() 繪製，tests/icon.cpp 可在開發機匯出多種尺寸。Windows 用 CNG 加密與認證管理員儲存密碼。Linux 建置僅為本機驗證，需 Qt 6.5+ 與 OpenSSL 開發檔，不會在 Linux 持久化密碼。

## 程式分層

- review 負責資料模型與轉換。新增 OA 選項通常只需要更新字典。若變更單號欄位或新表單有新的階層，更新 Fields::parse 及測試範例。
- oa 與 security 負責網路工作階段和系統認證。控制單一請求鏈，避免交錯使用查詢鍵。業務逾時會重建查詢鍵一次，認證失效會重登一次。登入錯誤或無權存取不無限重試。
- store 將單號正規化並雜湊為檔名，用 QLockFile、QSaveFile 加 revision 做逐筆併發控制。每個成功寫入的記錄帶有操作人、UTC 時間及異動摘要。schema 目前為 1。若要改結構，先備份、撰寫向前遷移並測試，現版會略過版本不符的檔案。
- view、dialogs、window、actions 分離呈現、輸入、主視窗及操作。其中 Qt Model/View 負責排序篩選，磁碟 I/O 和表單擷取轉換在工作執行緒串行處理。快取以大小和修改時間判定變更，F5 強制重讀。所有記錄及搜尋索引仍駐留記憶體，大型業務量應實測後再選擇分頁服務。
- 兩組 CTest 分別驗證資料與本機模擬站台，以及離屏 Qt 操作。tests/public.b64 僅有合成測試公鑰，沒有私鑰或真實登入資料。

## 日後接入泛微訊息

1. 先確認公司允許的使用者目錄、待辦或訊息 API 的文件及範例。需要必要欄位、服務權限、返回狀態、限流和重複送達規則。範例請移除密碼、Cookie、動態碼、sessionkey 和客戶個資。
2. 逐步將姓名欄位擴充為固定成員 ID、顯示名及 OA userid 的對應表。不要直接以姓名推斷接收人，同名或停用時應要求確認。
3. 將 Store::save 成功後的分工異動交給指定的一個服務處理，使用單號、revision、專業及收件人 ID 去重。現有 Window::alert 僅對本人的本機程式提示，若每個客戶端都拿它發 OA 訊息會重複發送。
4. 先提供收件人預覽及測試環境。取得授權後才啟用訊息發送、錯誤重試和送達記錄。只送必要單號、專業、期限與授權頁面連結。現版本沒有實作或呼叫未知的發送介面。

