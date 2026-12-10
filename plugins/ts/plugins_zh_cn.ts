<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_CN">
<context>
    <name>AsciiFile</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="35"/>
        <location filename="../asciifile/asciifile.cpp" line="41"/>
        <source>Read ascii points</source>
        <translation>读取ASCII点坐标</translation>
    </message>
</context>
<context>
    <name>CircleToolsPlugin</name>
    <message>
        <location filename="../circletools/circletools.cpp" line="50"/>
        <location filename="../circletools/circletools.cpp" line="56"/>
        <source>CircleTools</source>
        <translation>圆工具</translation>
    </message>
    <message>
        <source>No circles selected.</source>
        <translation>未选择任何圆。</translation>
    </message>
    <message>
        <source>Diameter must be &gt; 0.</source>
        <translation>直径必须大于 0。</translation>
    </message>
    <message>
        <source>Selected entity is not a CIRCLE.</source>
        <translation>所选对象不是圆。</translation>
    </message>
    <message>
        <source>Reference diameter (drawing units):</source>
        <translation>参考直径（图形单位）：</translation>
    </message>
    <message>
        <source>New diameter (drawing units):</source>
        <translation>新直径（图形单位）：</translation>
    </message>
    <message>
        <source>New diameter for FOUND circles (drawing units):</source>
        <translation>找到的圆的新直径（图形单位）：</translation>
    </message>

    <message>
        <source>Choose operation (click a button OR type 1..3 and press Enter):</source>
        <translation>选择操作（点击按钮，或输入 1..3 并按回车键）：</translation>
    </message>
    <message>
        <source>1. Find by diameter -&gt; MOVE to layer</source>
        <translation>1. 按直径查找 -&gt; 移动到图层</translation>
    </message>
    <message>
        <source>2. Change DIAMETER (select circles)</source>
        <translation>2. 更改直径（选择圆）</translation>
    </message>
    <message>
        <source>3. Find by diameter -&gt; change DIAMETER</source>
        <translation>3. 按直径查找 -&gt; 更改直径</translation>
    </message>
    <message>
        <source>Type 1..3 and press Enter</source>
        <translation>输入 1..3 并按回车键</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>

    <message>
        <source>Provide reference diameter:</source>
        <translation>指定参考直径：</translation>
    </message>
    <message>
        <source>Pick from drawing</source>
        <translation>从图形中选择</translation>
    </message>
    <message>
        <source>Enter diameter</source>
        <translation>输入直径</translation>
    </message>
    <message>
        <source>Pick a reference CIRCLE (left click).</source>
        <translation>选择参考圆（单击鼠标左键）。</translation>
    </message>

    <message>
        <source>Window (2 points)</source>
        <translation>窗口（两点）</translation>
    </message>
    <message>
        <source>Pick one-by-one</source>
        <translation>逐个选择</translation>
    </message>
    <message>
        <source>Window corner 1 (finish by clicking point)</source>
        <translation>窗口第一个角点（单击指定点）</translation>
    </message>
    <message>
        <source>Window corner 2 (finish by clicking point)</source>
        <translation>窗口第二个角点（单击指定点）</translation>
    </message>

    <message>
        <source>Layer name is empty.</source>
        <translation>图层名称为空。</translation>
    </message>
    <message>
        <source>Target layer (choose existing or type a new one):</source>
        <translation>目标图层（选择现有图层或输入新图层）：</translation>
    </message>
    <message>
        <source>Layer name:</source>
        <translation>图层名称：</translation>
    </message>

    <message>
        <source>Select another circle?</source>
        <translation>再选择一个圆吗？</translation>
    </message>

    <message>
        <source>Click a circle to change its diameter.
Press Esc to finish selecting.</source>
        <translation>单击圆以更改其直径。
按 Esc 完成选择。</translation>
    </message>
    <message>
        <source>Select circles to change their diameter:

NOTE: In your LibreCAD build, plugin multi-select is unreliable.
Use one of these methods:</source>
        <translation>选择要更改直径的圆：

注意：在此 LibreCAD 版本中，在插件中进行多选不可靠。
请使用以下方法之一：</translation>
    </message>

    <message>
        <source>Filter by layer?
0 = no (all layers)
1 = yes (reference circle layer, or current layer if the diameter was entered)
2 = yes (choose or enter a layer name)</source>
        <translation>按图层筛选？
0 = 否（所有图层）
1 = 是（参考圆所在图层；若手动输入直径则为当前图层）
2 = 是（选择或输入图层名称）</translation>
    </message>

    <message>
        <source>No visible circles have centers in the window.</source>
        <translation>窗口内没有可见圆的圆心。</translation>
    </message>

    <message>
        <source>Diameter tolerance (drawing units):</source>
        <translation>直径公差（绘图单位）：</translation>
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
参考直径：%1
公差：%2
检查的圆：%3
请求更新的圆：%4
新直径：%5

圆记录：更新前 %6，更新后 %7
重复的圆几何（经舍入）：%8
日志：%9</translation>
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
请求更新的圆：%1
未更改的圆：%2
忽略（非圆或半径无效）：%3
跳过的不可见圆：%4
跳过的重复标识或舍入后重复的几何：%5

圆记录：更新前 %6，更新后 %7
重复的圆几何（经舍入）：%8
日志：%9</translation>
    </message>
</context>
<context>
    <name>ExpTo_Csv</name>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="34"/>
        <source>Export points to csv</source>
        <translation>将点导出到 CSV 文件</translation>
    </message>
</context>
<context>
    <name>LC_Align</name>
    <message>
        <location filename="../align/align.cpp" line="24"/>
        <location filename="../align/align.cpp" line="31"/>
        <source>Align</source>
        <translation>对齐</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="32"/>
        <source>Align settings...</source>
        <translation>对齐设置...</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="49"/>
        <source>Keep original objects</source>
        <translation>保留原始对象</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="50"/>
        <source>Specify base points first</source>
        <translation>首先指定基准点</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="54"/>
        <source>Align Settings</source>
        <translation>对齐设置</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="57"/>
        <source>Click on options to set/unset,
Ok to accept and start alignment.</source>
        <translation>单击选项以设置/取消设置，
然后单击“确定”以接受并开始对齐。</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="60"/>
        <source>If &apos;Keep original objects&apos; is checked,
Align will copy rather than move the selected objects.

If &apos;Specify base points first&apos; is checked,
Align will prompt for the alignment points in the order
first base, second base, first target, second target.</source>
        <translation>如果勾选“保留原始对象”，
对齐将复制而不是移动所选对象。

如果勾选“首先指定基准点”，
对齐将按以下顺序提示对齐点：
第一个基准点、第二个基准点、第一个目标点、第二个目标点。</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="81"/>
        <source>first base point:</source>
        <translation>第一个基准点：</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="86"/>
        <source>first target point:</source>
        <translation>第一个目标点：</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="84"/>
        <location filename="../align/align.cpp" line="89"/>
        <source>second base point:</source>
        <translation>第二个基准点：</translation>
    </message>
    <message>
        <location filename="../align/align.cpp" line="91"/>
        <source>second target point:</source>
        <translation>第二个目标点：</translation>
    </message>
</context>
<context>
    <name>LC_Gear</name>
    <message>
        <location filename="../gear/gear.cpp" line="33"/>
        <source>Gear creation plugin</source>
        <translation>齿轮创建插件</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="40"/>
        <source>Gear plugin</source>
        <translation>齿轮插件</translation>
    </message>
    <message>
        <source>Select gear center</source>
        <translation>选择齿轮中心</translation>
    </message>
</context>
<context>
    <name>LC_List</name>
    <message>
        <location filename="../list/list.cpp" line="23"/>
        <location filename="../list/list.cpp" line="30"/>
        <source>List entities</source>
        <translation>列出实体</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="46"/>
        <source>n</source>
        <translation>n</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="60"/>
        <source>Empty Entity</source>
        <translation>空实体</translation>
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
        <translation>图层</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="79"/>
        <source>Color</source>
        <translation>颜色</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="80"/>
        <source>Line type</source>
        <translation>线型</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="81"/>
        <source>Line thickness</source>
        <translation>线宽</translation>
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
        <translation>于点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="94"/>
        <source>LINE</source>
        <translation>直线</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="99"/>
        <source>from point</source>
        <translation>从点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="102"/>
        <source>to point</source>
        <translation>到点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="107"/>
        <location filename="../list/list.cpp" line="131"/>
        <source>length</source>
        <translation>长度</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="112"/>
        <source>Angle in XY plane</source>
        <translation>XY 平面中的角度</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="113"/>
        <source>Inc.</source>
        <translation>增量</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="118"/>
        <source>ARC</source>
        <translation>圆弧</translation>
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
        <translation>起始角度</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="127"/>
        <source>final angle</source>
        <translation>终止角度</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="134"/>
        <source>CIRCLE</source>
        <translation>圆</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="140"/>
        <source>circumference</source>
        <translation>周长</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="141"/>
        <source>area</source>
        <translation>面积</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="144"/>
        <source>ELLIPSE</source>
        <translation>椭圆</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="148"/>
        <source>major axis</source>
        <translation>长轴</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="166"/>
        <source>CONSTRUCTIONLINE</source>
        <translation>构造线</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="169"/>
        <source>OVERLAYBOX</source>
        <translation>图形框</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="172"/>
        <source>SOLID</source>
        <translation>二维填充</translation>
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
        <translation>文本内容</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="186"/>
        <source>INSERT</source>
        <translation>块参照</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="189"/>
        <source>Name</source>
        <translation>名称</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="191"/>
        <source>Insertion point</source>
        <translation>插入点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="194"/>
        <source>Scale</source>
        <translation>缩放</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="197"/>
        <source>Rotation</source>
        <translation>旋转</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="203"/>
        <source>Columns/Rows</source>
        <translation>列/行</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="207"/>
        <source>Column/Row Spacing</source>
        <translation>列/行间距</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="214"/>
        <source>POLYLINE</source>
        <translation>多段线</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="215"/>
        <source>Closed</source>
        <translation>闭合</translation>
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
        <translation>顶点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="231"/>
        <source>IMAGE</source>
        <translation>图像</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="234"/>
        <source>SPLINE</source>
        <translation>样条曲线</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="237"/>
        <source>SPLINEPOINTS</source>
        <translation>样条曲线点</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="240"/>
        <source>HATCH</source>
        <translation>图案填充</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="243"/>
        <source>DIMLEADER</source>
        <translation>引线</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="246"/>
        <source>DIMALIGNED</source>
        <translation>对齐标注</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="249"/>
        <source>DIMLINEAR</source>
        <translation>线性标注</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="252"/>
        <source>DIMRADIAL</source>
        <translation>半径标注</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="255"/>
        <source>DIMDIAMETRIC</source>
        <translation>直径标注</translation>
    </message>
    <message>
        <location filename="../list/list.cpp" line="258"/>
        <source>DIMANGULAR</source>
        <translation>角度标注</translation>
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
        <translation>相同属性</translation>
    </message>
    <message>
        <location filename="../sameprop/sameprop.cpp" line="41"/>
        <source>select original entity:</source>
        <translation>选择原始实体</translation>
    </message>
    <message>
        <location filename="../sameprop/sameprop.cpp" line="43"/>
        <source>select entities to change</source>
        <translation>选择需要改变的实体</translation>
    </message>
</context>
<context>
    <name>LC_Sample</name>
    <message>
        <location filename="../sample/sample.cpp" line="26"/>
        <location filename="../sample/sample.cpp" line="33"/>
        <source>Sample plugin</source>
        <translation>插件范例</translation>
    </message>
</context>
<context>
    <name>PicFile</name>
    <message>
        <location filename="../picfile/picfile.cpp" line="36"/>
        <source>Read PIC file</source>
        <translation>读取 PIC 文件</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="42"/>
        <source>import PIC file</source>
        <translation>导入 PIC 文件</translation>
    </message>
</context>
<context>
    <name>dibPunto</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="220"/>
        <source>Read ascii points</source>
        <translation>读取ASCII点</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="226"/>
        <source>File...</source>
        <translation>文件...</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="233"/>
        <source>Format:</source>
        <translation>格式：</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Space Separator</source>
        <translation>空白分隔符</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Tab Separator</source>
        <translation>制表符分隔符</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Comma Separator</source>
        <translation>逗号分隔符</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>Space in Columns</source>
        <translation>列内含空白符</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="235"/>
        <source>*.odb for Psion 2</source>
        <translation>*.odb Psion 2文件</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="237"/>
        <source>Connect points</source>
        <translation>连接点</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="245"/>
        <source>2D Point</source>
        <translation>二维点</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="245"/>
        <source>Draw 2D Point</source>
        <translation>绘制二维点</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="246"/>
        <source>3D Point</source>
        <translation>三维点</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="246"/>
        <source>Draw 3D Point</source>
        <translation>绘制三维点</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="247"/>
        <source>Point Number</source>
        <translation>点序号</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="247"/>
        <source>Draw point number</source>
        <translation>绘制点序号</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="248"/>
        <source>Point Elevation</source>
        <translation>点高程</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="248"/>
        <source>Draw point elevation</source>
        <translation>绘制点高程</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="249"/>
        <source>Point Code</source>
        <translation>点代码</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="249"/>
        <source>Draw point code</source>
        <translation>绘制点代码</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="263"/>
        <source>Accept</source>
        <translation>确定</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="268"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="298"/>
        <source>Select file</source>
        <translation>选择文件</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="305"/>
        <source>Point 2D layer is empty</source>
        <translation>二维点图层为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="308"/>
        <source>Point 3D layer is empty</source>
        <translation>三维点图层为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="311"/>
        <source>Point elevation layer is empty</source>
        <translation>点高程图层为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="312"/>
        <source>Point elevation height is empty</source>
        <translation>点高程高度为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="313"/>
        <source>Point elevation separation is empty</source>
        <translation>点高程间距为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="316"/>
        <source>Point number layer is empty</source>
        <translation>点序号图层为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="317"/>
        <source>Point number height is empty</source>
        <translation>点序号高度为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="318"/>
        <source>Point number separation is empty</source>
        <translation>点序号间距为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="321"/>
        <source>Point code layer is empty</source>
        <translation>点代码图层为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="322"/>
        <source>Point code height is empty</source>
        <translation>点代码高度为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="323"/>
        <source>Point code separation is empty</source>
        <translation>点代码间距为空</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="359"/>
        <source>The file %1 not exist</source>
        <translation>文件%1不存在</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="364"/>
        <source>Can&apos;t open the file %1</source>
        <translation>无法打开文件 %1</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>信息</translation>
    </message>
    <message>
        <source>Preparing to import points.</source>
        <translation>正在准备导入点。</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>错误</translation>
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
        <translation>选择直线、圆或圆弧，然后按回车键</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="67"/>
        <source>Error</source>
        <translation>错误</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="104"/>
        <source>n</source>
        <translation>n</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="444"/>
        <source>Empty Entity</source>
        <translation>空实体</translation>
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
        <translation>图层</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="462"/>
        <source>Color</source>
        <translation>颜色</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="463"/>
        <source>Line type</source>
        <translation>线型</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="465"/>
        <source>Line thickness</source>
        <translation>线宽</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="467"/>
        <source>ID</source>
        <translation>ID</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="474"/>
        <source>LINE</source>
        <translation>直线</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="479"/>
        <source>from point</source>
        <translation>从点</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="482"/>
        <source>to point</source>
        <translation>到点</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="487"/>
        <location filename="../divide/divide.cpp" line="514"/>
        <source>length</source>
        <translation>长度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="492"/>
        <source>Angle in XY plane</source>
        <translation>XY 平面中的角度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="494"/>
        <source>Inc.</source>
        <translation>增量</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="499"/>
        <source>ARC</source>
        <translation>圆弧</translation>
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
        <translation>起始角度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="509"/>
        <source>final angle</source>
        <translation>终止角度</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="518"/>
        <source>CIRCLE</source>
        <translation>圆</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="524"/>
        <source>circumference</source>
        <translation>周长</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="526"/>
        <source>area</source>
        <translation>面积</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="530"/>
        <source>POLYLINE</source>
        <translation>多段线</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="531"/>
        <source>Closed</source>
        <translation>闭合</translation>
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
        <translation>顶点</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="539"/>
        <source>in point</source>
        <translation>于点</translation>
    </message>
    <message>
        <location filename="../divide/divide.cpp" line="555"/>
        <source>MUST be a line, circle or arc</source>
        <translation>必须是直线、圆或圆弧</translation>
    </message>
    <message>
        <source>Select a line, circle or arc, then press Enter.</source>
        <translation>选择直线、圆或圆弧，然后按回车键</translation>
    </message>
    <message>
        <source>Select only one entity.</source>
        <translation>请仅选择一个实体。</translation>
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
        <translation>图层</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="75"/>
        <source>OK</source>
        <translation>确定</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="76"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="85"/>
        <source>Divide at</source>
        <translation>在以下位置分割</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="92"/>
        <source>Size</source>
        <translation>大小</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="115"/>
        <source>places</source>
        <translation>个位置</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="126"/>
        <source>Ticks - Off</source>
        <translation>刻度线 - 关闭</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="134"/>
        <source>Breaks - Off</source>
        <translation>打断 - 关闭</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="179"/>
        <source>&lt;i&gt;New&lt;/i&gt;</source>
        <translation>&lt;i&gt; 新建 &lt;/i&gt;</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="210"/>
        <source>Enter start
angle, in
decimal degrees
0° at 3 o&apos;clock
goes
anti-clockwise.</source>
        <translation>输入起始
角度，单位为
十进制度数。
0° 位于 3 点钟方向，
沿逆时针
方向增加。</translation>
    </message>
    <message>
        <location filename="../divide/dividedlg.cpp" line="246"/>
        <source>&lt;i&gt;&quot;New&quot;&lt;/i&gt;&lt;br&gt;Enter name&lt;br&gt;for a new layer&lt;br&gt;(if required?) to&lt;br&gt;draw ticks on.</source>
        <translation>&lt;i&gt;“新建”&lt;/i&gt;&lt;br&gt;输入新图层&lt;br&gt;的名称（如需要），&lt;br&gt;用于绘制&lt;br&gt;刻度。</translation>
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
        <translation>内部</translation>
    </message>
    <message>
        <source>Ticks - On</source>
        <translation>刻度线 - 开启</translation>
    </message>
    <message>
        <source>Breaks - On</source>
        <translation>打断 - 开启</translation>
    </message>
</context>
<context>
    <name>lc_Exptocsvdlg</name>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="122"/>
        <source>Export to file</source>
        <translation>导出到文件</translation>
    </message>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="122"/>
        <source>CSV (*.csv)</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../pointstocsv/pointstocsv.cpp" line="130"/>
        <source>Unable to open file</source>
        <translation>无法打开文件</translation>
    </message>
    <message>
        <source>Entity type:</source>
        <translation>图元类型：</translation>
    </message>
    <message>
        <source>Select objects</source>
        <translation>选择对象</translation>
    </message>
    <message>
        <source>Export</source>
        <translation>导出</translation>
    </message>
    <message>
        <source>Selected: %1</source>
        <translation>已选择：%1</translation>
    </message>
    <message>
        <source>Point</source>
        <translation>点</translation>
    </message>
    <message>
        <source>Line</source>
        <translation>直线</translation>
    </message>
    <message>
        <source>Polyline</source>
        <translation>多段线</translation>
    </message>
</context>
<context>
    <name>lc_Geardlg</name>
    <message>
        <location filename="../gear/gear.cpp" line="114"/>
        <source>Number of teeth</source>
        <translation>齿数</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="116"/>
        <source>Pressure angle (deg)</source>
        <translation>压力角（度）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="113"/>
        <source>Rotation angle</source>
        <translation>旋转角度</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="115"/>
        <source>Modulus</source>
        <translation>模数</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="117"/>
        <source>Addendum (rel. to modulus)</source>
        <translation>齿顶高（相对于模数）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="118"/>
        <source>Dedendum (rel. to modulus)</source>
        <translation>齿根高（相对于模数）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="119"/>
        <source>Number of segments to draw (dedendum)</source>
        <translation>绘制齿根部分的线段数</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="120"/>
        <source>Number of segments to draw (addendum)</source>
        <translation>绘制齿顶部分的线段数</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="121"/>
        <source>Draw all teeth?</source>
        <translation>绘制所有齿？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="122"/>
        <source>Draw symmetric face?</source>
        <translation>绘制对称面？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="124"/>
        <source>Use layers?</source>
        <translation>使用图层？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="125"/>
        <source>Draw addendum circle?</source>
        <translation>绘制齿顶圆？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="126"/>
        <source>Draw pitch circle?</source>
        <translation>绘制节圆？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="127"/>
        <source>Draw base circle?</source>
        <translation>绘制基圆？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="128"/>
        <source>Draw root circle?</source>
        <translation>绘制根圆 ?</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="129"/>
        <source>Draw pressure line?</source>
        <translation>绘制压力线？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="130"/>
        <source>Draw pressure limits?</source>
        <translation>绘制压力极限？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="132"/>
        <source>Calculate interference?</source>
        <translation>计算干涉？</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="133"/>
        <source>Number of segments to draw (interference)</source>
        <translation>要绘制的段数（干涉）</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="135"/>
        <source>Accept</source>
        <translation>确定</translation>
    </message>
    <message>
        <location filename="../gear/gear.cpp" line="136"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <source>Draw a gear</source>
        <translation>绘制齿轮</translation>
    </message>
</context>
<context>
    <name>lc_Listdlg</name>
    <message>
        <location filename="../list/list.cpp" line="278"/>
        <source>List entities</source>
        <translation>列出实体</translation>
    </message>
</context>
<context>
    <name>lc_Sampledlg</name>
    <message>
        <location filename="../sample/sample.cpp" line="54"/>
        <source>Draw line</source>
        <translation>绘制直线</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="60"/>
        <source>Start X:</source>
        <translation>起始X：</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="66"/>
        <source>Start Y:</source>
        <translation>起始Y：</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="72"/>
        <source>End X:</source>
        <translation>终止X：</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="78"/>
        <source>End Y:</source>
        <translation>终止Y：</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="86"/>
        <source>Accept</source>
        <translation>确定</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="91"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="107"/>
        <source>Start X is empty</source>
        <translation>起始X为空</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="108"/>
        <source>Start Y is empty</source>
        <translation>起始Y为空</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="109"/>
        <source>End X is empty</source>
        <translation>终止X为空</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="110"/>
        <source>End Y is empty</source>
        <translation>终止Y为空</translation>
    </message>
    <message>
        <location filename="../sample/sample.cpp" line="132"/>
        <source>Sample plugin</source>
        <translation>插件范例</translation>
    </message>
</context>
<context>
    <name>picPunto</name>
    <message>
        <location filename="../picfile/picfile.cpp" line="65"/>
        <source>File...</source>
        <translation>文件...</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="75"/>
        <source>Scale:</source>
        <translation>比例：</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="79"/>
        <source>Accept</source>
        <translation>确定</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="83"/>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="111"/>
        <source>Select file</source>
        <translation>选择文件</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="119"/>
        <source>Scale Factor is empty or invalid</source>
        <translation>比例因子为空或无效</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="132"/>
        <source>The file %1 not exist</source>
        <translation>文件 %1 不存在</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="137"/>
        <source>Can&apos;t open the file %1</source>
        <translation>无法打开文件 %1</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="144"/>
        <source>%1 objects imported</source>
        <translation>已导入 %1 个对象</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="166"/>
        <source>picPunto drawLine: first point is empty %1</source>
        <translation>picPunto drawLine：第一个点为空 %1</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="179"/>
        <source>picPunto drawLine: next point is empty %1</source>
        <translation>picPunto drawLine：下一个点为空 %1</translation>
    </message>
    <message>
        <location filename="../picfile/picfile.cpp" line="262"/>
        <location filename="../picfile/picfile.cpp" line="271"/>
        <source>format error in %1</source>
        <translation>%1 中的格式错误</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>信息</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>错误</translation>
    </message>
</context>
<context>
    <name>plot</name>
    <message>
        <location filename="../plotequation/plot.cpp" line="30"/>
        <location filename="../plotequation/plot.cpp" line="37"/>
        <source>Plot plugin</source>
        <translation>函数绘图插件</translation>
    </message>
</context>
<context>
    <name>plotDialog</name>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="15"/>
        <source>Plot equation</source>
        <translation>绘图方程</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="18"/>
        <source>This plugin allows you to plot mathematical equations.
If you don&apos;t want to use the parametric form, just leave out &quot;Equation2&quot;.
You can use pi when you need the value of pi (i.e. (3*pi)).
Use t or x in your equation as a variable/parameter.
</source>
        <translation>此插件允许您绘制数学方程。
如果您不想使用参数形式，只需省略“方程 2”。
在需要使用 pi 值时，可以使用 pi（例如 (3*pi)）。
在方程中使用 t 或 x 作为变量/参数。
</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="22"/>
        <source>Equation 1:</source>
        <translation>方程 1：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="23"/>
        <source>Equation 2:</source>
        <translation>方程 2：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="26"/>
        <source>start value:</source>
        <translation>起始值：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="27"/>
        <source>end value:</source>
        <translation>结束值 :</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="28"/>
        <source>step size:</source>
        <translation>步长：</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="32"/>
        <source>Draw</source>
        <translation>绘制</translation>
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
        <translation>线段</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="60"/>
        <source>Polyline</source>
        <comment>Plot Equation to generate RS_Polyline</comment>
        <translation>多段线</translation>
    </message>
    <message>
        <location filename="../plotequation/plotdialog.cpp" line="61"/>
        <source>SplinePoints</source>
        <comment>Plot Equation to generate 2nd spline by LC_SplinePoints</comment>
        <translation>样条点</translation>
    </message>
</context>
<context>
    <name>pointBox</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="175"/>
        <source>Layer:</source>
        <translation>图层：</translation>
    </message>
</context>
<context>
    <name>textBox</name>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="204"/>
        <source>Style:</source>
        <translation>样式：</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="205"/>
        <source>Height:</source>
        <translation>高度：</translation>
    </message>
    <message>
        <location filename="../asciifile/asciifile.cpp" line="206"/>
        <source>Separation</source>
        <translation>间距：</translation>
    </message>
</context>
</TS>
