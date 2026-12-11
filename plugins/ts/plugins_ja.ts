<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="ja">
<context>
    <name>AsciiFile</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="35"/>
        <location filename="../asciifile/asciifile.cpp" line="41"/>
        <source>Read ascii points</source>
        <translation>ASCII 点データ読み込み</translation>
    </message>
</context>
<context>
    <name>CircleToolsPlugin</name>
    <message>
        <location filename="../circletools/circletools.cpp" line="50"/>
        <location filename="../circletools/circletools.cpp" line="56"/>
        <source>CircleTools</source>
        <translation>円ツール</translation>
    </message>
    <message>
        <source>No circles selected.</source>
        <translation>円が選択されていません。</translation>
    </message>
    <message>
        <source>Diameter must be &gt; 0.</source>
        <translation>直径は 0 より大きくなければなりません。</translation>
    </message>
    <message>
        <source>Selected entity is not a CIRCLE.</source>
        <translation>選択された要素は円ではありません。</translation>
    </message>
    <message>
        <source>Reference diameter (drawing units):</source>
        <translation>基準直径（図面単位）：</translation>
    </message>
    <message>
        <source>New diameter (drawing units):</source>
        <translation>新しい直径（図面単位）：</translation>
    </message>
    <message>
        <source>New diameter for FOUND circles (drawing units):</source>
        <translation>検出された円の新しい直径（図面単位）：</translation>
    </message>

    <message>
        <source>Choose operation (click a button OR type 1..3 and press Enter):</source>
        <translation>操作を選択してください（ボタンをクリックするか、1..3 を入力して Enter キーを押します）：</translation>
    </message>
    <message>
        <source>1. Find by diameter -&gt; MOVE to layer</source>
        <translation>1. 直径で検索 -&gt; 画層に移動</translation>
    </message>
    <message>
        <source>2. Change DIAMETER (select circles)</source>
        <translation>2. 直径を変更（円を選択）</translation>
    </message>
    <message>
        <source>3. Find by diameter -&gt; change DIAMETER</source>
        <translation>3. 直径で検索 -&gt; 直径を変更</translation>
    </message>
    <message>
        <source>Type 1..3 and press Enter</source>
        <translation>1..3 を入力して Enter キーを押す</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>キャンセル</translation>
    </message>

    <message>
        <source>Provide reference diameter:</source>
        <translation>基準直径を指定してください：</translation>
    </message>
    <message>
        <source>Pick from drawing</source>
        <translation>図面から選択</translation>
    </message>
    <message>
        <source>Enter diameter</source>
        <translation>直径を入力</translation>
    </message>
    <message>
        <source>Pick a reference CIRCLE (left click).</source>
        <translation>基準円を選択してください（左クリック）。</translation>
    </message>

    <message>
        <source>Window (2 points)</source>
        <translation>窓（2点）</translation>
    </message>
    <message>
        <source>Pick one-by-one</source>
        <translation>1つずつ選択</translation>
    </message>
    <message>
        <source>Window corner 1 (finish by clicking point)</source>
        <translation>窓の1つ目の角（クリックして点を指定）</translation>
    </message>
    <message>
        <source>Window corner 2 (finish by clicking point)</source>
        <translation>窓の2つ目の角（クリックして点を指定）</translation>
    </message>

    <message>
        <source>Layer name is empty.</source>
        <translation>画層名が空です。</translation>
    </message>
    <message>
        <source>Target layer (choose existing or type a new one):</source>
        <translation>移動先の画層（既存の画層を選択するか、新しい名前を入力）：</translation>
    </message>
    <message>
        <source>Layer name:</source>
        <translation>画層名：</translation>
    </message>

    <message>
        <source>Select another circle?</source>
        <translation>別の円を選択しますか？</translation>
    </message>

    <message>
        <source>Click a circle to change its diameter.
Press Esc to finish selecting.</source>
        <translation>直径を変更する円をクリックしてください。
Esc キーで選択を終了します。</translation>
    </message>
    <message>
        <source>Select circles to change their diameter:

NOTE: In your LibreCAD build, plugin multi-select is unreliable.
Use one of these methods:</source>
        <translation>直径を変更する円を選択してください：

注：この LibreCAD 版では、プラグインによる複数選択は不安定です。
次のいずれかの方法を使用してください：</translation>
    </message>

    <message>
        <source>Filter by layer?
0 = no (all layers)
1 = yes (reference circle layer, or current layer if the diameter was entered)
2 = yes (choose or enter a layer name)</source>
        <translation>画層で絞り込みますか？
0 = いいえ（すべての画層）
1 = はい（基準円の画層。直径を入力した場合は現在の画層）
2 = はい（画層名を選択または入力）</translation>
    </message>

    <message>
        <source>No visible circles have centers in the window.</source>
        <translation>表示されている円の中心は窓内にありません。</translation>
    </message>

    <message>
        <source>Diameter tolerance (drawing units):</source>
        <translation>直径の許容差（図面単位）：</translation>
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
        <translation>完了しました。
基準直径：%1
許容差：%2
確認した円：%3
更新を要求した数：%4
新しい直径：%5

円のレコード：変更前 %6、変更後 %7
重複する円の形状（丸め後）：%8
ログ：%9</translation>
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
        <translation>完了しました。
更新を要求した数：%1
変更なしの円：%2
無視（円ではない、または半径が無効）：%3
非表示のため省略した円：%4
同一識別子または丸め後の形状の重複により省略：%5

円のレコード：変更前 %6、変更後 %7
重複する円の形状（丸め後）：%8
ログ：%9</translation>
    </message>
</context>
<context>
    <name>ExpTo_Csv</name>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="34"/>
        <source>Export points to csv</source>
        <translation>CSV に点をエクスポート</translation>
    </message>
</context>
<context>
    <name>LC_Align</name>
    <message>
        <location filename="../align/align.cpp" line="24"/>
        <location filename="../align/align.cpp" line="31"/>
        <source>Align</source>
        <translation>位置合わせ</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="32"/>
        <source>Align settings...</source>
        <translation>位置合わせ設定...</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="49"/>
        <source>Keep original objects</source>
        <translation>元のオブジェクトを保持</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="50"/>
        <source>Specify base points first</source>
        <translation>最初に基準点を指定</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="54"/>
        <source>Align Settings</source>
        <translation>位置合わせ設定</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="57"/>
        <source>Click on options to set/unset,
Ok to accept and start alignment.</source>
        <translation>オプションをクリックして設定/解除、
OKをクリックして確定し、位置合わせを開始します。</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="60"/>
        <source>If &apos;Keep original objects&apos; is checked,
Align will copy rather than move the selected objects.

If &apos;Specify base points first&apos; is checked,
Align will prompt for the alignment points in the order
first base, second base, first target, second target.</source>
        <translation>&apos;元のオブジェクトを保持&apos; がオンの場合、
位置合わせでは選択したオブジェクトを移動せずにコピーします。

&apos;最初に基準点を指定&apos; がオンの場合、
位置合わせでは、最初の基準点、2番目の基準点、
最初のターゲット点、2番目のターゲット点の順に
位置合わせポイントの入力を促します。</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="81"/>
        <source>first base point:</source>
        <translation>最初の基準点:</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="86"/>
        <source>first target point:</source>
        <translation>最初のターゲット点:</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="84"/>
        <location filename="../align/align.cpp" line="89"/>
        <source>second base point:</source>
        <translation>2番目の基準点:</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="91"/>
        <source>second target point:</source>
        <translation>2番目のターゲット点:</translation>
    </message>
</context>
<context>
    <name>LC_Gear</name>
    <message>
        <location filename="../gear/gear.cpp" line="33"/>
        <source>Gear creation plugin</source>
        <translation>歯車作成プラグイン</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="40"/>
        <source>Gear plugin</source>
        <translation>歯車プラグイン</translation>
    </message>
    <message>
        <source>Select gear center</source>
        <translation>歯車の中心を選択</translation>
    </message>
</context>
<context>
    <name>LC_List</name>
    <message>
        <location filename="../list/list.cpp" line="23"/>
        <location filename="../list/list.cpp" line="30"/>
        <source>List entities</source>
        <translation>エンティティ一覧</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="46"/>
        <source>n</source>
        <translation>n</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="60"/>
        <source>Empty Entity</source>
        <translation>空のエンティティ</translation>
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
        <translation>レイヤー</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="79"/>
        <source>Color</source>
        <translation>色</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="80"/>
        <source>Line type</source>
        <translation>線種</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="81"/>
        <source>Line thickness</source>
        <translation>線幅</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="82"/>
        <source>ID</source>
        <translation>ID</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="88"/>
        <source>POINT</source>
        <translation>点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="89"/>
        <location filename="../list/list.cpp" line="180"/>
        <location filename="../list/list.cpp" line="222"/>
        <source>in point</source>
        <translation>点位置</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="94"/>
        <source>LINE</source>
        <translation>線分</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="99"/>
        <source>from point</source>
        <translation>始点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="102"/>
        <source>to point</source>
        <translation>終点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="107"/>
        <location filename="../list/list.cpp" line="131"/>
        <source>length</source>
        <translation>長さ</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="112"/>
        <source>Angle in XY plane</source>
        <translation>XY 平面での角度</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="113"/>
        <source>Inc.</source>
        <translation>増分.</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="118"/>
        <source>ARC</source>
        <translation>円弧</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="119"/>
        <location filename="../list/list.cpp" line="135"/>
        <location filename="../list/list.cpp" line="145"/>
        <source>center point</source>
        <translation>中心点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="125"/>
        <location filename="../list/list.cpp" line="139"/>
        <location filename="../list/list.cpp" line="226"/>
        <source>radius</source>
        <translation>半径</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="126"/>
        <source>initial angle</source>
        <translation>始角</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="127"/>
        <source>final angle</source>
        <translation>終角</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="134"/>
        <source>CIRCLE</source>
        <translation>円</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="140"/>
        <source>circumference</source>
        <translation>円周</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="141"/>
        <source>area</source>
        <translation>面積</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="144"/>
        <source>ELLIPSE</source>
        <translation>楕円</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="148"/>
        <source>major axis</source>
        <translation>長軸</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="166"/>
        <source>CONSTRUCTIONLINE</source>
        <translation>構築線</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="169"/>
        <source>OVERLAYBOX</source>
        <translation>オーバーレイボックス</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="172"/>
        <source>SOLID</source>
        <translation>ソリッド</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="176"/>
        <source>MTEXT</source>
        <translation>複数行テキスト</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="179"/>
        <source>TEXT</source>
        <translation>テキスト</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="183"/>
        <source>TEXTCONTENT</source>
        <translation>テキスト内容</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="186"/>
        <source>INSERT</source>
        <translation>挿入</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="189"/>
        <source>Name</source>
        <translation>名前</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="191"/>
        <source>Insertion point</source>
        <translation>挿入点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="194"/>
        <source>Scale</source>
        <translation>倍率</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="197"/>
        <source>Rotation</source>
        <translation>回転</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="203"/>
        <source>Columns/Rows</source>
        <translation>列/行</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="207"/>
        <source>Column/Row Spacing</source>
        <translation>列間隔/行間隔</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="214"/>
        <source>POLYLINE</source>
        <translation>ポリライン</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="215"/>
        <source>Closed</source>
        <translation>閉じている</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="216"/>
        <source>No</source>
        <translation>いいえ</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="216"/>
        <source>Yes</source>
        <translation>はい</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="217"/>
        <source>Vertices</source>
        <translation>頂点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="231"/>
        <source>IMAGE</source>
        <translation>画像</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="234"/>
        <source>SPLINE</source>
        <translation>スプライン</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="237"/>
        <source>SPLINEPOINTS</source>
        <translation>スプライン (通過点)</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="240"/>
        <source>HATCH</source>
        <translation>ハッチング</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="243"/>
        <source>DIMLEADER</source>
        <translation>寸法引出線</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="246"/>
        <source>DIMALIGNED</source>
        <translation>平行寸法</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="249"/>
        <source>DIMLINEAR</source>
        <translation>長さ寸法</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="252"/>
        <source>DIMRADIAL</source>
        <translation>半径寸法</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="255"/>
        <source>DIMDIAMETRIC</source>
        <translation>直径寸法</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="258"/>
        <source>DIMANGULAR</source>
        <translation>角度寸法</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="261"/>
        <source>UNKNOWN</source>
        <translation>不明</translation>
    </message>
</context>
<context>
    <name>LC_SameProp</name>
    <message>
        <location filename="../sameprop/sameprop.cpp" line="21"/>
        <location filename="../sameprop/sameprop.cpp" line="28"/>
        <source>Same properties</source>
        <translation>同一プロパティ</translation>
    </message>
    <message>
        <location filename="../sameprop/sameprop.cpp" line="41"/>
        <source>select original entity:</source>
        <translation>元のエンティティを選択:</translation>
    </message>
    <message>
        <location filename="../sameprop/sameprop.cpp" line="43"/>
        <source>select entities to change</source>
        <translation>変更するエンティティを選択</translation>
    </message>
</context>
<context>
    <name>LC_Sample</name>
    <message>
        <location filename="../sample/sample.cpp" line="26"/>
        <location filename="../sample/sample.cpp" line="33"/>
        <source>Sample plugin</source>
        <translation>サンプルプラグイン</translation>
    </message>
</context>
<context>
    <name>PicFile</name>
    <message>
        <location filename="../picfile/picfile.cpp" line="36"/>
        <source>Read PIC file</source>
        <translation>PIC ファイル読み込み</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="42"/>
        <source>import PIC file</source>
        <translation>PIC ファイルをインポート</translation>
    </message>
</context>
<context>
    <name>dibPunto</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="220"/>
        <source>Read ascii points</source>
        <translation>ASCII 点データ読み込み</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="226"/>
        <source>File...</source>
        <translation>ファイル...</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="233"/>
        <source>Format:</source>
        <translation>形式:</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Space Separator</source>
        <translation>スペース区切り</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Tab Separator</source>
        <translation>タブ区切り</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Comma Separator</source>
        <translation>カンマ区切り</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Space in Columns</source>
        <translation>列揃えスペース</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>*.odb for Psion 2</source>
        <translation>Psion 2用 *.odb</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="237"/>
        <source>Connect points</source>
        <translation>点を接続</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="245"/>
        <source>2D Point</source>
        <translation>2D点</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="245"/>
        <source>Draw 2D Point</source>
        <translation>2D点を描画</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="246"/>
        <source>3D Point</source>
        <translation>3D点</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="246"/>
        <source>Draw 3D Point</source>
        <translation>3D点を描画</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="247"/>
        <source>Point Number</source>
        <translation>点番号</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="247"/>
        <source>Draw point number</source>
        <translation>点番号を描画</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="248"/>
        <source>Point Elevation</source>
        <translation>点の標高</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="248"/>
        <source>Draw point elevation</source>
        <translation>点の標高を描画</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="249"/>
        <source>Point Code</source>
        <translation>点コード</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="249"/>
        <source>Draw point code</source>
        <translation>点コードを描画</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="263"/>
        <source>Accept</source>
        <translation>OK</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="268"/>
        <source>Cancel</source>
        <translation>キャンセル</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="298"/>
        <source>Select file</source>
        <translation>ファイルを選択</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="305"/>
        <source>Point 2D layer is empty</source>
        <translation>2D点レイヤーが空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="308"/>
        <source>Point 3D layer is empty</source>
        <translation>3D点レイヤーが空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="311"/>
        <source>Point elevation layer is empty</source>
        <translation>標高レイヤーが空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="312"/>
        <source>Point elevation height is empty</source>
        <translation>標高の高さが空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="313"/>
        <source>Point elevation separation is empty</source>
        <translation>標高の間隔が空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="316"/>
        <source>Point number layer is empty</source>
        <translation>点番号レイヤーが空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="317"/>
        <source>Point number height is empty</source>
        <translation>点番号の高さが空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="318"/>
        <source>Point number separation is empty</source>
        <translation>点番号の間隔が空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="321"/>
        <source>Point code layer is empty</source>
        <translation>点コードレイヤーが空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="322"/>
        <source>Point code height is empty</source>
        <translation>点コードの高さが空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="323"/>
        <source>Point code separation is empty</source>
        <translation>点コードの間隔が空です</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="359"/>
        <source>The file %1 not exist</source>
        <translation>ファイル %1 が存在しません</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="364"/>
        <source>Can&apos;t open the file %1</source>
        <translation>ファイル %1 を開けません</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>情報</translation>
    </message>
    <message>
        <source>Preparing to import points.</source>
        <translation>点の読み込みを準備しています。</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>エラー</translation>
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
        <translation>線、円、または円弧を選択して Enter キーを押してください</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="67"/>
        <source>Error</source>
        <translation>エラー</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="104"/>
        <source>n</source>
        <translation>n</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="444"/>
        <source>Empty Entity</source>
        <translation>空のエンティティ</translation>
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
        <translation>レイヤー</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="462"/>
        <source>Color</source>
        <translation>色</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="463"/>
        <source>Line type</source>
        <translation>線種</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="465"/>
        <source>Line thickness</source>
        <translation>線幅</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="467"/>
        <source>ID</source>
        <translation>ID</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="474"/>
        <source>LINE</source>
        <translation>線分</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="479"/>
        <source>from point</source>
        <translation>始点</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="482"/>
        <source>to point</source>
        <translation>終点</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="487"/>
        <location filename="../divide/divide.cpp" line="514"/>
        <source>length</source>
        <translation>長さ</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="492"/>
        <source>Angle in XY plane</source>
        <translation>XY 平面での角度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="494"/>
        <source>Inc.</source>
        <translation>増分.</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="499"/>
        <source>ARC</source>
        <translation>円弧</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="500"/>
        <location filename="../divide/divide.cpp" line="519"/>
        <source>center point</source>
        <translation>中心点</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="506"/>
        <location filename="../divide/divide.cpp" line="523"/>
        <location filename="../divide/divide.cpp" line="545"/>
        <source>radius</source>
        <translation>半径</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="507"/>
        <source>initial angle</source>
        <translation>始角</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="509"/>
        <source>final angle</source>
        <translation>終角</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="518"/>
        <source>CIRCLE</source>
        <translation>円</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="524"/>
        <source>circumference</source>
        <translation>円周</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="526"/>
        <source>area</source>
        <translation>面積</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="530"/>
        <source>POLYLINE</source>
        <translation>ポリライン</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="531"/>
        <source>Closed</source>
        <translation>閉じている</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="533"/>
        <source>No</source>
        <translation>いいえ</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="533"/>
        <source>Yes</source>
        <translation>はい</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="534"/>
        <source>Vertices</source>
        <translation>頂点</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="539"/>
        <source>in point</source>
        <translation>点位置</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="555"/>
        <source>MUST be a line, circle or arc</source>
        <translation>線、円、または円弧である必要があります</translation>
    </message>
    <message>
        <source>Select a line, circle or arc, then press Enter.</source>
        <translation>線、円、または円弧を選択して Enter キーを押してください</translation>
    </message>
    <message>
        <source>Select only one entity.</source>
        <translation>要素を 1 つだけ選択してください。</translation>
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
        <translation>レイヤー</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="75"/>
        <source>OK</source>
        <translation>OK</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="76"/>
        <source>Cancel</source>
        <translation>キャンセル</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="85"/>
        <source>Divide at</source>
        <translation>分割位置</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="92"/>
        <source>Size</source>
        <translation>サイズ</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="115"/>
        <source>places</source>
        <translation>箇所</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="126"/>
        <source>Ticks - Off</source>
        <translation>目盛 - オフ</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="134"/>
        <source>Breaks - Off</source>
        <translation>分割 - オフ</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="179"/>
        <source>&lt;i&gt;New&lt;/i&gt;</source>
        <translation>&lt;i&gt;新規&lt;/i&gt;</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="210"/>
        <source>Enter start
angle, in
decimal degrees
0° at 3 o&apos;clock
goes
anti-clockwise.</source>
        <translation>開始角度を
10進法の度で入力
3時の位置が0°
反時計回りに
進みます。</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="246"/>
        <source>&lt;i&gt;&quot;New&quot;&lt;/i&gt;&lt;br&gt;Enter name&lt;br&gt;for a new layer&lt;br&gt;(if required?) to&lt;br&gt;draw ticks on.</source>
        <translation>&lt;i&gt;&quot;新規&quot;&lt;/i&gt;&lt;br&gt;目盛を描画する&lt;br&gt;新しいレイヤーの&lt;br&gt;名前を入力してください&lt;br&gt;(必要な場合)。</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="252"/>
        <source>Ticks</source>
        <translation>目盛</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="258"/>
        <source>Above</source>
        <translation>上</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="259"/>
        <source>Below</source>
        <translation>下</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="263"/>
        <source>Outside</source>
        <translation>外側</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="264"/>
        <source>Inside</source>
        <translation>内側</translation>
    </message>
    <message>
        <source>Ticks - On</source>
        <translation>目盛 - オン</translation>
    </message>
    <message>
        <source>Breaks - On</source>
        <translation>分割 - オン</translation>
    </message>
</context>
<context>
    <name>lc_Exptocsvdlg</name>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="122"/>
        <source>Export to file</source>
        <translation>ファイルへエクスポート</translation>
    </message>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="122"/>
        <source>CSV (*.csv)</source>
        <translation>CSV (*.csv)</translation>
    </message>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="130"/>
        <source>Unable to open file</source>
        <translation>ファイルを開くことができない場合</translation>
    </message>
    <message>
        <source>Entity type:</source>
        <translation>エンティティタイプ：</translation>
    </message>
    <message>
        <source>Select objects</source>
        <translation>オブジェクトを選択</translation>
    </message>
    <message>
        <source>Export</source>
        <translation>エクスポート</translation>
    </message>
    <message>
        <source>Selected: %1</source>
        <translation>選択数: %1</translation>
    </message>
    <message>
        <source>Point</source>
        <translation>点</translation>
    </message>
    <message>
        <source>Line</source>
        <translation>線</translation>
    </message>
    <message>
        <source>Polyline</source>
        <translation>ポリライン</translation>
    </message>
</context>
<context>
    <name>lc_Geardlg</name>
    <message>
        <location filename="../gear/gear.cpp" line="114"/>
        <source>Number of teeth</source>
        <translation>歯数</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="116"/>
        <source>Pressure angle (deg)</source>
        <translation>圧力角 (度)</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="113"/>
        <source>Rotation angle</source>
        <translation>回転角度</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="115"/>
        <source>Modulus</source>
        <translation>モジュール</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="117"/>
        <source>Addendum (rel. to modulus)</source>
        <translation>歯先 (モジュールに対する比)</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="118"/>
        <source>Dedendum (rel. to modulus)</source>
        <translation>歯元 (モジュールに対する比)</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="119"/>
        <source>Number of segments to draw (dedendum)</source>
        <translation>描画セグメント数 (歯元)</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="120"/>
        <source>Number of segments to draw (addendum)</source>
        <translation>描画セグメント数 (歯先)</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="121"/>
        <source>Draw all teeth?</source>
        <translation>全歯を描画しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="122"/>
        <source>Draw symmetric face?</source>
        <translation>対称面を描画しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="124"/>
        <source>Use layers?</source>
        <translation>レイヤーを使用しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="125"/>
        <source>Draw addendum circle?</source>
        <translation>歯先円を描画しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="126"/>
        <source>Draw pitch circle?</source>
        <translation>ピッチ円を描画しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="127"/>
        <source>Draw base circle?</source>
        <translation>基礎円を描画しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="128"/>
        <source>Draw root circle?</source>
        <translation>歯底円を描画しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="129"/>
        <source>Draw pressure line?</source>
        <translation>圧力線を描画しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="130"/>
        <source>Draw pressure limits?</source>
        <translation>圧力限界を描画しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="132"/>
        <source>Calculate interference?</source>
        <translation>干渉を計算しますか？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="133"/>
        <source>Number of segments to draw (interference)</source>
        <translation>描画セグメント数 (干渉)</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="135"/>
        <source>Accept</source>
        <translation>OK</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="136"/>
        <source>Cancel</source>
        <translation>キャンセル</translation>
    </message>
    <message>
        <source>Draw a gear</source>
        <translation>歯車を描画</translation>
    </message>
</context>
<context>
    <name>lc_Listdlg</name>
    <message>
        <location filename="../list/list.cpp" line="278"/>
        <source>List entities</source>
        <translation>エンティティ一覧</translation>
    </message>
</context>
<context>
    <name>lc_Sampledlg</name>
    <message>
        <location filename="../sample/sample.cpp" line="54"/>
        <source>Draw line</source>
        <translation>線を描画</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="60"/>
        <source>Start X:</source>
        <translation>始点 X:</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="66"/>
        <source>Start Y:</source>
        <translation>始点 Y:</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="72"/>
        <source>End X:</source>
        <translation>終点 X:</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="78"/>
        <source>End Y:</source>
        <translation>終点 Y:</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="86"/>
        <source>Accept</source>
        <translation>OK</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="91"/>
        <source>Cancel</source>
        <translation>キャンセル</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="107"/>
        <source>Start X is empty</source>
        <translation>始点 X が空です</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="108"/>
        <source>Start Y is empty</source>
        <translation>始点 Y が空です</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="109"/>
        <source>End X is empty</source>
        <translation>終点 X が空です</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="110"/>
        <source>End Y is empty</source>
        <translation>終点 Y が空です</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="132"/>
        <source>Sample plugin</source>
        <translation>サンプルプラグイン</translation>
    </message>
</context>
<context>
    <name>picPunto</name>
    <message>
        <location filename="../picfile/picfile.cpp" line="65"/>
        <source>File...</source>
        <translation>ファイル...</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="75"/>
        <source>Scale:</source>
        <translation>倍率:</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="79"/>
        <source>Accept</source>
        <translation>OK</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="83"/>
        <source>Cancel</source>
        <translation>キャンセル</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="111"/>
        <source>Select file</source>
        <translation>ファイルを選択</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="119"/>
        <source>Scale Factor is empty or invalid</source>
        <translation>倍率係数が空、または無効です</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="132"/>
        <source>The file %1 not exist</source>
        <translation>ファイル %1 が存在しません</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="137"/>
        <source>Can&apos;t open the file %1</source>
        <translation>ファイル %1 を開けません</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="144"/>
        <source>%1 objects imported</source>
        <translation>%1 個のオブジェクトをインポートしました</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="166"/>
        <source>picPunto drawLine: first point is empty %1</source>
        <translation>picPunto drawLine: 最初の点が空です %1</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="179"/>
        <source>picPunto drawLine: next point is empty %1</source>
        <translation>picPunto drawLine: 次の点が空です %1</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="262"/>
        <location filename="../picfile/picfile.cpp" line="271"/>
        <source>format error in %1</source>
        <translation>%1 で形式エラーが発生しました</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>情報</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>エラー</translation>
    </message>
</context>
<context>
    <name>plot</name>
    <message>
        <location filename="../plotequation/plot.cpp" line="30"/>
        <location filename="../plotequation/plot.cpp" line="37"/>
        <source>Plot plugin</source>
        <translation>プロットプラグイン</translation>
    </message>
</context>
<context>
    <name>plotDialog</name>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="15"/>
        <source>Plot equation</source>
        <translation>方程式プロット</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="18"/>
        <source>This plugin allows you to plot mathematical equations.
If you don&apos;t want to use the parametric form, just leave out &quot;Equation2&quot;.
You can use pi when you need the value of pi (i.e. (3*pi)).
Use t or x in your equation as a variable/parameter.
</source>
        <translation>このプラグインは数式をプロットすることができます。
パラメトリック形式を使用しない場合は、&quot;Equation2&quot; を空欄のままにしてください。
円周率の値が必要な場合は pi を使用できます (例: (3*pi))。
変数/パラメータとして、方程式内で t または x を使用してください。
</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="22"/>
        <source>Equation 1:</source>
        <translation>方程式1:</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="23"/>
        <source>Equation 2:</source>
        <translation>方程式2:</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="26"/>
        <source>start value:</source>
        <translation>開始値:</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="27"/>
        <source>end value:</source>
        <translation>終了値:</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="28"/>
        <source>step size:</source>
        <translation>ステップサイズ:</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="32"/>
        <source>Draw</source>
        <translation>描画</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="33"/>
        <source>Cancel</source>
        <translation>キャンセル</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="59"/>
        <source>Line Segments</source>
        <comment>Plot Equation to generate RS_Line segments</comment>
        <translation>線分</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="60"/>
        <source>Polyline</source>
        <comment>Plot Equation to generate RS_Polyline</comment>
        <translation>ポリライン</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="61"/>
        <source>SplinePoints</source>
        <comment>Plot Equation to generate 2nd spline by LC_SplinePoints</comment>
        <translation>スプライン点</translation>
    </message>
</context>
<context>
    <name>pointBox</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="175"/>
        <source>Layer:</source>
        <translation>レイヤー:</translation>
    </message>
</context>
<context>
    <name>textBox</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="204"/>
        <source>Style:</source>
        <translation>スタイル:</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="205"/>
        <source>Height:</source>
        <translation>高さ:</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="206"/>
        <source>Separation</source>
        <translation>間隔</translation>
    </message>
</context>
</TS>
