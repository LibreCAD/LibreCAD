<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_TW">
<context>
    <name>AsciiFile</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="35"/>
        <location filename="../asciifile/asciifile.cpp" line="41"/>
        <source>Read ascii points</source>
        <translation>讀取ASCII點</translation>
    </message>
</context>
<context>
    <name>CircleToolsPlugin</name>
    <message>
        <location filename="../circletools/circletools.cpp" line="50"/>
        <location filename="../circletools/circletools.cpp" line="56"/>
        <source>CircleTools</source>
        <translation>圓形工具</translation>
    </message>
    <message>
        <source>No circles selected.</source>
        <translation>未選取任何圓。</translation>
    </message>
    <message>
        <source>Diameter must be &gt; 0.</source>
        <translation>直徑必須大於 0。</translation>
    </message>
    <message>
        <source>Selected entity is not a CIRCLE.</source>
        <translation>所選物件不是圓。</translation>
    </message>
    <message>
        <source>Reference diameter (drawing units):</source>
        <translation>參考直徑（圖面單位）：</translation>
    </message>
    <message>
        <source>New diameter (drawing units):</source>
        <translation>新直徑（圖面單位）：</translation>
    </message>
    <message>
        <source>New diameter for FOUND circles (drawing units):</source>
        <translation>找到的圓的新直徑（圖面單位）：</translation>
    </message>

    <message>
        <source>Choose operation (click a button OR type 1..3 and press Enter):</source>
        <translation>選擇操作（按一下按鈕，或輸入 1..3 並按 Enter 鍵）：</translation>
    </message>
    <message>
        <source>1. Find by diameter -&gt; MOVE to layer</source>
        <translation>1. 依直徑尋找 -&gt; 移至圖層</translation>
    </message>
    <message>
        <source>2. Change DIAMETER (select circles)</source>
        <translation>2. 變更直徑（選取圓）</translation>
    </message>
    <message>
        <source>3. Find by diameter -&gt; change DIAMETER</source>
        <translation>3. 依直徑尋找 -&gt; 變更直徑</translation>
    </message>
    <message>
        <source>Type 1..3 and press Enter</source>
        <translation>輸入 1..3 並按 Enter 鍵</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>

    <message>
        <source>Provide reference diameter:</source>
        <translation>指定參考直徑：</translation>
    </message>
    <message>
        <source>Pick from drawing</source>
        <translation>從圖面選取</translation>
    </message>
    <message>
        <source>Enter diameter</source>
        <translation>輸入直徑</translation>
    </message>
    <message>
        <source>Pick a reference CIRCLE (left click).</source>
        <translation>選取參考圓（按一下滑鼠左鍵）。</translation>
    </message>

    <message>
        <source>Window (2 points)</source>
        <translation>視窗（兩點）</translation>
    </message>
    <message>
        <source>Pick one-by-one</source>
        <translation>逐一選取</translation>
    </message>
    <message>
        <source>Window corner 1 (finish by clicking point)</source>
        <translation>視窗第一個角點（按一下以指定點）</translation>
    </message>
    <message>
        <source>Window corner 2 (finish by clicking point)</source>
        <translation>視窗第二個角點（按一下以指定點）</translation>
    </message>

    <message>
        <source>Layer name is empty.</source>
        <translation>圖層名稱為空。</translation>
    </message>
    <message>
        <source>Target layer (choose existing or type a new one):</source>
        <translation>目標圖層（選擇現有圖層或輸入新圖層）：</translation>
    </message>
    <message>
        <source>Layer name:</source>
        <translation>圖層名稱：</translation>
    </message>

    <message>
        <source>Select another circle?</source>
        <translation>要再選取一個圓嗎？</translation>
    </message>

    <message>
        <source>Click a circle to change its diameter.
Press Esc to finish selecting.</source>
        <translation>按一下圓以變更其直徑。
按 Esc 結束選取。</translation>
    </message>
    <message>
        <source>Select circles to change their diameter:

NOTE: In your LibreCAD build, plugin multi-select is unreliable.
Use one of these methods:</source>
        <translation>選取要變更直徑的圓：

注意：在此 LibreCAD 版本中，在外掛程式中進行多重選取並不可靠。
請使用下列其中一種方法：</translation>
    </message>

    <message>
        <source>Filter by layer?
0 = no (all layers)
1 = yes (reference circle layer, or current layer if the diameter was entered)
2 = yes (choose or enter a layer name)</source>
        <translation>依圖層篩選？
0 = 否（所有圖層）
1 = 是（參考圓所在圖層；若手動輸入直徑則為目前圖層）
2 = 是（選取或輸入圖層名稱）</translation>
    </message>

    <message>
        <source>No visible circles have centers in the window.</source>
        <translation>視窗內沒有可見圓的圓心。</translation>
    </message>

    <message>
        <source>Diameter tolerance (drawing units):</source>
        <translation>直徑公差（圖面單位）：</translation>
    </message>

    <message>
        <source>Finished.
Reference diameter: %1
Tolerance: %2
Circles checked: %3
Updates requested: %4
New diameter: %5

Circle records: before %6, after %7
Repeated circle geometry (rounded): %8
Log: %9</source>
        <translation>已完成。
參考直徑：%1
公差：%2
檢查的圓：%3
要求更新的圓：%4
新直徑：%5

圓記錄：更新前 %6，更新後 %7
重複的圓幾何（經捨入）：%8
日誌：%9</translation>
    </message>

    <message>
        <source>Finished.
Updates requested: %1
Circles unchanged: %2
Ignored (not circles or invalid radius): %3
Invisible circles skipped: %4
Repeated identity or rounded geometry skipped: %5

Circle records: before %6, after %7
Repeated circle geometry (rounded): %8
Log: %9</source>
        <translation>已完成。
要求更新的圓：%1
未變更的圓：%2
忽略（非圓或半徑無效）：%3
略過的不可見圓：%4
略過的重複識別碼或捨入後重複的幾何：%5

圓記錄：更新前 %6，更新後 %7
重複的圓幾何（經捨入）：%8
日誌：%9</translation>
    </message>
</context>
<context>
    <name>ExpTo_Csv</name>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="34"/>
        <source>Export points to csv</source>
        <translation>將點匯出到 CSV 檔案</translation>
    </message>
</context>
<context>
    <name>LC_Align</name>
    <message>
        <location filename="../align/align.cpp" line="24"/>
        <location filename="../align/align.cpp" line="31"/>
        <source>Align</source>
        <translation>對齊</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="32"/>
        <source>Align settings...</source>
        <translation>對齊設定...</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="49"/>
        <source>Keep original objects</source>
        <translation>保留原始物件</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="50"/>
        <source>Specify base points first</source>
        <translation>先指定基準點</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="54"/>
        <source>Align Settings</source>
        <translation>對齊設定</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="57"/>
        <source>Click on options to set/unset,
Ok to accept and start alignment.</source>
        <translation>點擊選項以設定/取消設定，
然後點擊「確定」以接受並開始對齊。</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="60"/>
        <source>If &apos;Keep original objects&apos; is checked,
Align will copy rather than move the selected objects.

If &apos;Specify base points first&apos; is checked,
Align will prompt for the alignment points in the order
first base, second base, first target, second target.</source>
        <translation>如果勾選「保留原始物件」，
對齊將複製而不是移動所選物件。

如果勾選「先指定基準點」，
對齊將按以下順序提示對齊點：
第一個基點，第二個基點，第一個目標，第二個目標。</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="81"/>
        <source>first base point:</source>
        <translation>第一個基點：</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="86"/>
        <source>first target point:</source>
        <translation>第一個目標點：</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="84"/>
        <location filename="../align/align.cpp" line="89"/>
        <source>second base point:</source>
        <translation>第二個基點：</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="91"/>
        <source>second target point:</source>
        <translation>第二個目標點：</translation>
    </message>
</context>
<context>
    <name>LC_Gear</name>
    <message>
        <location filename="../gear/gear.cpp" line="33"/>
        <source>Gear creation plugin</source>
        <translation>齒輪建立外掛程式</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="40"/>
        <source>Gear plugin</source>
        <translation>齒輪外掛程式</translation>
    </message>
    <message>
        <source>Select gear center</source>
        <translation>選取齒輪中心</translation>
    </message>
</context>
<context>
    <name>LC_List</name>
    <message>
        <location filename="../list/list.cpp" line="23"/>
        <location filename="../list/list.cpp" line="30"/>
        <source>List entities</source>
        <translation>列出物件</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="46"/>
        <source>n</source>
        <translation>n</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="60"/>
        <source>Empty Entity</source>
        <translation>空物件</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="67"/>
        <source>X</source>
        <translation>X</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="67"/>
        <source>Y</source>
        <translation>Y</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="77"/>
        <source>Layer</source>
        <translation>圖層</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="79"/>
        <source>Color</source>
        <translation>顏色</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="80"/>
        <source>Line type</source>
        <translation>線型</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="81"/>
        <source>Line thickness</source>
        <translation>線條粗細</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="82"/>
        <source>ID</source>
        <translation>ID</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="88"/>
        <source>POINT</source>
        <translation>點</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="89"/>
        <location filename="../list/list.cpp" line="180"/>
        <location filename="../list/list.cpp" line="222"/>
        <source>in point</source>
        <translation>於點</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="94"/>
        <source>LINE</source>
        <translation>線段</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="99"/>
        <source>from point</source>
        <translation>從點</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="102"/>
        <source>to point</source>
        <translation>至點</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="107"/>
        <location filename="../list/list.cpp" line="131"/>
        <source>length</source>
        <translation>長度</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="112"/>
        <source>Angle in XY plane</source>
        <translation>XY 平面角度</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="113"/>
        <source>Inc.</source>
        <translation>增量</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="118"/>
        <source>ARC</source>
        <translation>弧</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="119"/>
        <location filename="../list/list.cpp" line="135"/>
        <location filename="../list/list.cpp" line="145"/>
        <source>center point</source>
        <translation>中心點</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="125"/>
        <location filename="../list/list.cpp" line="139"/>
        <location filename="../list/list.cpp" line="226"/>
        <source>radius</source>
        <translation>半徑</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="126"/>
        <source>initial angle</source>
        <translation>初始角</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="127"/>
        <source>final angle</source>
        <translation>終止角度</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="134"/>
        <source>CIRCLE</source>
        <translation>圓</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="140"/>
        <source>circumference</source>
        <translation>圓周</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="141"/>
        <source>area</source>
        <translation>面積</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="144"/>
        <source>ELLIPSE</source>
        <translation>橢圓</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="148"/>
        <source>major axis</source>
        <translation>長軸</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="166"/>
        <source>CONSTRUCTIONLINE</source>
        <translation>建構線</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="169"/>
        <source>OVERLAYBOX</source>
        <translation>疊加框</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="172"/>
        <source>SOLID</source>
        <translation>2D 實體</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="176"/>
        <source>MTEXT</source>
        <translation>多行文字</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="179"/>
        <source>TEXT</source>
        <translation>文字</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="183"/>
        <source>TEXTCONTENT</source>
        <translation>文字內容</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="186"/>
        <source>INSERT</source>
        <translation>圖塊插入</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="189"/>
        <source>Name</source>
        <translation>名稱</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="191"/>
        <source>Insertion point</source>
        <translation>插入點</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="194"/>
        <source>Scale</source>
        <translation>縮放</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="197"/>
        <source>Rotation</source>
        <translation>旋轉</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="203"/>
        <source>Columns/Rows</source>
        <translation>欄/列</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="207"/>
        <source>Column/Row Spacing</source>
        <translation>欄/列間距</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="214"/>
        <source>POLYLINE</source>
        <translation>聚合線</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="215"/>
        <source>Closed</source>
        <translation>閉合</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="216"/>
        <source>No</source>
        <translation>否</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="216"/>
        <source>Yes</source>
        <translation>是</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="217"/>
        <source>Vertices</source>
        <translation>節點</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="231"/>
        <source>IMAGE</source>
        <translation>圖片</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="234"/>
        <source>SPLINE</source>
        <translation>雲形線</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="237"/>
        <source>SPLINEPOINTS</source>
        <translation>雲形線點</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="240"/>
        <source>HATCH</source>
        <translation>剖面線</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="243"/>
        <source>DIMLEADER</source>
        <translation>引線標註</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="246"/>
        <source>DIMALIGNED</source>
        <translation>對齊標註</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="249"/>
        <source>DIMLINEAR</source>
        <translation>線性標註</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="252"/>
        <source>DIMRADIAL</source>
        <translation>半徑標註</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="255"/>
        <source>DIMDIAMETRIC</source>
        <translation>直徑標註</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="258"/>
        <source>DIMANGULAR</source>
        <translation>角度標註</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="261"/>
        <source>UNKNOWN</source>
        <translation>未知</translation>
    </message>
</context>
<context>
    <name>LC_SameProp</name>
    <message>
        <location filename="../sameprop/sameprop.cpp" line="21"/>
        <location filename="../sameprop/sameprop.cpp" line="28"/>
        <source>Same properties</source>
        <translation>相同屬性</translation>
    </message>
    <message>
        <location filename="../sameprop/sameprop.cpp" line="41"/>
        <source>select original entity:</source>
        <translation>選取原始物件：</translation>
    </message>
    <message>
        <location filename="../sameprop/sameprop.cpp" line="43"/>
        <source>select entities to change</source>
        <translation>選取要變更的物件</translation>
    </message>
</context>
<context>
    <name>LC_Sample</name>
    <message>
        <location filename="../sample/sample.cpp" line="26"/>
        <location filename="../sample/sample.cpp" line="33"/>
        <source>Sample plugin</source>
        <translation>範例外掛程式</translation>
    </message>
</context>
<context>
    <name>PicFile</name>
    <message>
        <location filename="../picfile/picfile.cpp" line="36"/>
        <source>Read PIC file</source>
        <translation>讀取 PIC 檔案</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="42"/>
        <source>import PIC file</source>
        <translation>匯入 PIC 檔案</translation>
    </message>
</context>
<context>
    <name>dibPunto</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="220"/>
        <source>Read ascii points</source>
        <translation>讀取ASCII點</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="226"/>
        <source>File...</source>
        <translation>檔案...</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="233"/>
        <source>Format:</source>
        <translation>格式：</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Space Separator</source>
        <translation>空格分隔符號</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Tab Separator</source>
        <translation>Tab 分隔符號</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Comma Separator</source>
        <translation>逗號分隔符號</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Space in Columns</source>
        <translation>以空格對齊欄位</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>*.odb for Psion 2</source>
        <translation> *.odb Psion 2 格式</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="237"/>
        <source>Connect points</source>
        <translation>連接點</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="245"/>
        <source>2D Point</source>
        <translation>2維點</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="245"/>
        <source>Draw 2D Point</source>
        <translation>繪製2維點</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="246"/>
        <source>3D Point</source>
        <translation>3維點</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="246"/>
        <source>Draw 3D Point</source>
        <translation>繪製3維點</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="247"/>
        <source>Point Number</source>
        <translation>點編號</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="247"/>
        <source>Draw point number</source>
        <translation>繪製點編號</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="248"/>
        <source>Point Elevation</source>
        <translation>點高程</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="248"/>
        <source>Draw point elevation</source>
        <translation>繪製點高程</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="249"/>
        <source>Point Code</source>
        <translation>點編碼</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="249"/>
        <source>Draw point code</source>
        <translation>繪製點編碼</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="263"/>
        <source>Accept</source>
        <translation>接受</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="268"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="298"/>
        <source>Select file</source>
        <translation>選取檔案</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="305"/>
        <source>Point 2D layer is empty</source>
        <translation>點2D層為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="308"/>
        <source>Point 3D layer is empty</source>
        <translation>點3D層為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="311"/>
        <source>Point elevation layer is empty</source>
        <translation>點高程圖層為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="312"/>
        <source>Point elevation height is empty</source>
        <translation>點高程高度為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="313"/>
        <source>Point elevation separation is empty</source>
        <translation>點高程間距為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="316"/>
        <source>Point number layer is empty</source>
        <translation>點編號層為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="317"/>
        <source>Point number height is empty</source>
        <translation>點編號高度為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="318"/>
        <source>Point number separation is empty</source>
        <translation>點編號間距為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="321"/>
        <source>Point code layer is empty</source>
        <translation>點代碼層為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="322"/>
        <source>Point code height is empty</source>
        <translation>點代碼高度為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="323"/>
        <source>Point code separation is empty</source>
        <translation>點代碼間距為空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="359"/>
        <source>The file %1 not exist</source>
        <translation>檔案 %1 不存在</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="364"/>
        <source>Can&apos;t open the file %1</source>
        <translation>無法開啟檔案 %1</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>資訊</translation>
    </message>
    <message>
        <source>Preparing to import points.</source>
        <translation>正在準備匯入點。</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>錯誤</translation>
    </message>
</context>
<context>
    <name>divide</name>
    <message>
        <location filename="../divide/divide.cpp" line="35"/>
        <location filename="../divide/divide.cpp" line="42"/>
        <source>Divide</source>
        <translation>分割</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="56"/>
        <source>Select a line, circle or arc and press return</source>
        <translation>選取一條線、圓或弧，然後按下 Enter 鍵</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="67"/>
        <source>Error</source>
        <translation>錯誤</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="104"/>
        <source>n</source>
        <translation>n</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="444"/>
        <source>Empty Entity</source>
        <translation>空物件</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="452"/>
        <source>X</source>
        <translation>X</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="452"/>
        <source>Y</source>
        <translation>Y</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="460"/>
        <source>Layer</source>
        <translation>圖層</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="462"/>
        <source>Color</source>
        <translation>顏色</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="463"/>
        <source>Line type</source>
        <translation>線型</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="465"/>
        <source>Line thickness</source>
        <translation>線條粗細</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="467"/>
        <source>ID</source>
        <translation>ID</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="474"/>
        <source>LINE</source>
        <translation>線條</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="479"/>
        <source>from point</source>
        <translation>從點</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="482"/>
        <source>to point</source>
        <translation>到點</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="487"/>
        <location filename="../divide/divide.cpp" line="514"/>
        <source>length</source>
        <translation>長度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="492"/>
        <source>Angle in XY plane</source>
        <translation>XY 平面的角度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="494"/>
        <source>Inc.</source>
        <translation>增量</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="499"/>
        <source>ARC</source>
        <translation>弧線</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="500"/>
        <location filename="../divide/divide.cpp" line="519"/>
        <source>center point</source>
        <translation>中心點</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="506"/>
        <location filename="../divide/divide.cpp" line="523"/>
        <location filename="../divide/divide.cpp" line="545"/>
        <source>radius</source>
        <translation>半徑</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="507"/>
        <source>initial angle</source>
        <translation>起始角度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="509"/>
        <source>final angle</source>
        <translation>終止角度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="518"/>
        <source>CIRCLE</source>
        <translation>圓形</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="524"/>
        <source>circumference</source>
        <translation>圓周長</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="526"/>
        <source>area</source>
        <translation>面積</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="530"/>
        <source>POLYLINE</source>
        <translation>聚合線</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="531"/>
        <source>Closed</source>
        <translation>封閉</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="533"/>
        <source>No</source>
        <translation>否</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="533"/>
        <source>Yes</source>
        <translation>是</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="534"/>
        <source>Vertices</source>
        <translation>頂點</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="539"/>
        <source>in point</source>
        <translation>點</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="555"/>
        <source>MUST be a line, circle or arc</source>
        <translation>必須是線、圓或弧</translation>
    </message>
    <message>
        <source>Select a line, circle or arc, then press Enter.</source>
        <translation>選取一條線、圓或弧，然後按下 Enter 鍵</translation>
    </message>
    <message>
        <source>Select only one entity.</source>
        <translation>請只選取一個實體。</translation>
    </message>
</context>
<context>
    <name>dividedlg</name>
    <message>
        <location filename="../divide/dividedlg.cpp" line="48"/>
        <source>Divide - </source>
        <translation>分割 - </translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="69"/>
        <source>Layers</source>
        <translation>圖層</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="75"/>
        <source>OK</source>
        <translation>確定</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="76"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="85"/>
        <source>Divide at</source>
        <translation>分割於</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="92"/>
        <source>Size</source>
        <translation>大小</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="115"/>
        <source>places</source>
        <translation>個位置</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="126"/>
        <source>Ticks - Off</source>
        <translation>刻度 - 關閉</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="134"/>
        <source>Breaks - Off</source>
        <translation>切斷 - 關閉</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="179"/>
        <source>&lt;i&gt;New&lt;/i&gt;</source>
        <translation>&lt;i&gt;新增&lt;/i&gt;</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="210"/>
        <source>Enter start
angle, in
decimal degrees
0° at 3 o&apos;clock
goes
anti-clockwise.</source>
        <translation>輸入起始角度，
以十進位度數
表示。
0° 位於 3 點鐘
方向，沿逆時針
方向遞增。</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="246"/>
        <source>&lt;i&gt;&quot;New&quot;&lt;/i&gt;&lt;br&gt;Enter name&lt;br&gt;for a new layer&lt;br&gt;(if required?) to&lt;br&gt;draw ticks on.</source>
        <translation>&lt;i&gt;「新增」&lt;/i&gt;&lt;br&gt;輸入新圖層&lt;br&gt;的名稱&lt;br&gt;（如有需要），&lt;br&gt;用於繪製刻度。</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="252"/>
        <source>Ticks</source>
        <translation>刻度</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="258"/>
        <source>Above</source>
        <translation>上方</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="259"/>
        <source>Below</source>
        <translation>下方</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="263"/>
        <source>Outside</source>
        <translation>外部</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="264"/>
        <source>Inside</source>
        <translation>內部</translation>
    </message>
    <message>
        <source>Ticks - On</source>
        <translation>刻度 - 開啟</translation>
    </message>
    <message>
        <source>Breaks - On</source>
        <translation>切斷 - 開啟</translation>
    </message>
</context>
<context>
    <name>lc_Exptocsvdlg</name>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="122"/>
        <source>Export to file</source>
        <translation>匯出到檔案</translation>
    </message>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="122"/>
        <source>CSV (*.csv)</source>
        <translation>CSV (*.csv)</translation>
    </message>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="130"/>
        <source>Unable to open file</source>
        <translation>無法開啟檔案</translation>
    </message>
    <message>
        <source>Entity type:</source>
        <translation>圖元類型：</translation>
    </message>
    <message>
        <source>Select objects</source>
        <translation>選擇物件</translation>
    </message>
    <message>
        <source>Export</source>
        <translation>匯出</translation>
    </message>
    <message>
        <source>Selected: %1</source>
        <translation>已選取：%1</translation>
    </message>
    <message>
        <source>Point</source>
        <translation>點</translation>
    </message>
    <message>
        <source>Line</source>
        <translation>直線</translation>
    </message>
    <message>
        <source>Polyline</source>
        <translation>聚合線</translation>
    </message>
</context>
<context>
    <name>lc_Geardlg</name>
    <message>
        <location filename="../gear/gear.cpp" line="114"/>
        <source>Number of teeth</source>
        <translation>齒數</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="116"/>
        <source>Pressure angle (deg)</source>
        <translation>壓力角（度）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="113"/>
        <source>Rotation angle</source>
        <translation>旋轉角度</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="115"/>
        <source>Modulus</source>
        <translation>模數</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="117"/>
        <source>Addendum (rel. to modulus)</source>
        <translation>齒冠（相對於模數）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="118"/>
        <source>Dedendum (rel. to modulus)</source>
        <translation>齒根（相對於模數）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="119"/>
        <source>Number of segments to draw (dedendum)</source>
        <translation>要繪製的區段數（齒根）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="120"/>
        <source>Number of segments to draw (addendum)</source>
        <translation>要繪製的區段數（齒冠）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="121"/>
        <source>Draw all teeth?</source>
        <translation>繪製所有齒？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="122"/>
        <source>Draw symmetric face?</source>
        <translation>繪製對稱面？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="124"/>
        <source>Use layers?</source>
        <translation>使用圖層？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="125"/>
        <source>Draw addendum circle?</source>
        <translation>繪製齒頂圓？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="126"/>
        <source>Draw pitch circle?</source>
        <translation>繪製節圓？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="127"/>
        <source>Draw base circle?</source>
        <translation>繪製基圓？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="128"/>
        <source>Draw root circle?</source>
        <translation>繪製根圓？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="129"/>
        <source>Draw pressure line?</source>
        <translation>繪製壓力線？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="130"/>
        <source>Draw pressure limits?</source>
        <translation>繪製壓力限制？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="132"/>
        <source>Calculate interference?</source>
        <translation>計算干涉？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="133"/>
        <source>Number of segments to draw (interference)</source>
        <translation>要繪製的區段數（干涉）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="135"/>
        <source>Accept</source>
        <translation>接受</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="136"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <source>Draw a gear</source>
        <translation>繪製齒輪</translation>
    </message>
</context>
<context>
    <name>lc_Listdlg</name>
    <message>
        <location filename="../list/list.cpp" line="278"/>
        <source>List entities</source>
        <translation>列出物件</translation>
    </message>
</context>
<context>
    <name>lc_Sampledlg</name>
    <message>
        <location filename="../sample/sample.cpp" line="54"/>
        <source>Draw line</source>
        <translation>畫線</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="60"/>
        <source>Start X:</source>
        <translation>起始 X:</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="66"/>
        <source>Start Y:</source>
        <translation>起始 Y:</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="72"/>
        <source>End X:</source>
        <translation>終點 X:</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="78"/>
        <source>End Y:</source>
        <translation>終點 Y:</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="86"/>
        <source>Accept</source>
        <translation>接受</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="91"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="107"/>
        <source>Start X is empty</source>
        <translation>起點X為空</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="108"/>
        <source>Start Y is empty</source>
        <translation>起點Y為空</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="109"/>
        <source>End X is empty</source>
        <translation>終點X為空</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="110"/>
        <source>End Y is empty</source>
        <translation>終點Y為空</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="132"/>
        <source>Sample plugin</source>
        <translation>範例外掛程式</translation>
    </message>
</context>
<context>
    <name>picPunto</name>
    <message>
        <location filename="../picfile/picfile.cpp" line="65"/>
        <source>File...</source>
        <translation>檔案...</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="75"/>
        <source>Scale:</source>
        <translation>比例：</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="79"/>
        <source>Accept</source>
        <translation>接受</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="83"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="111"/>
        <source>Select file</source>
        <translation>選擇檔案</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="119"/>
        <source>Scale Factor is empty or invalid</source>
        <translation>比例係數為空或無效</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="132"/>
        <source>The file %1 not exist</source>
        <translation>檔案 %1 不存在</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="137"/>
        <source>Can&apos;t open the file %1</source>
        <translation>無法開啟檔案 %1</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="144"/>
        <source>%1 objects imported</source>
        <translation>已匯入 %1 個物件</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="166"/>
        <source>picPunto drawLine: first point is empty %1</source>
        <translation>picPunto drawLine：第一個點為空 %1</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="179"/>
        <source>picPunto drawLine: next point is empty %1</source>
        <translation>picPunto drawLine：下一個點為空 %1</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="262"/>
        <location filename="../picfile/picfile.cpp" line="271"/>
        <source>format error in %1</source>
        <translation>%1 中的格式錯誤</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>資訊</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>錯誤</translation>
    </message>
</context>
<context>
    <name>plot</name>
    <message>
        <location filename="../plotequation/plot.cpp" line="30"/>
        <location filename="../plotequation/plot.cpp" line="37"/>
        <source>Plot plugin</source>
        <translation>繪圖外掛程式</translation>
    </message>
</context>
<context>
    <name>plotDialog</name>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="15"/>
        <source>Plot equation</source>
        <translation>繪圖方程式</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="18"/>
        <source>This plugin allows you to plot mathematical equations.
If you don&apos;t want to use the parametric form, just leave out &quot;Equation2&quot;.
You can use pi when you need the value of pi (i.e. (3*pi)).
Use t or x in your equation as a variable/parameter.
</source>
        <translation>此外掛程式允許您繪製數學方程式。
如果您不想使用參數形式，只需省略「方程式 2」。
當您需要使用圓周率時，可以使用 pi（例如 (3*pi)）。
在您的方程式中使用 t 或 x 作為變數/參數。</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="22"/>
        <source>Equation 1:</source>
        <translation>方程式 1：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="23"/>
        <source>Equation 2:</source>
        <translation>方程式 2：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="26"/>
        <source>start value:</source>
        <translation>起始值：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="27"/>
        <source>end value:</source>
        <translation>結束值：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="28"/>
        <source>step size:</source>
        <translation>步長：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="32"/>
        <source>Draw</source>
        <translation>繪製</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="33"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="59"/>
        <source>Line Segments</source>
        <comment>Plot Equation to generate RS_Line segments</comment>
        <translation>線段</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="60"/>
        <source>Polyline</source>
        <comment>Plot Equation to generate RS_Polyline</comment>
        <translation>聚合線</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="61"/>
        <source>SplinePoints</source>
        <comment>Plot Equation to generate 2nd spline by LC_SplinePoints</comment>
        <translation>雲形線點</translation>
    </message>
</context>
<context>
    <name>pointBox</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="175"/>
        <source>Layer:</source>
        <translation>圖層：</translation>
    </message>
</context>
<context>
    <name>textBox</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="204"/>
        <source>Style:</source>
        <translation>樣式：</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="205"/>
        <source>Height:</source>
        <translation>高度：</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="206"/>
        <source>Separation</source>
        <translation>間距</translation>
    </message>
</context>
</TS>
