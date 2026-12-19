# DXF/DWG thumbnails for File Explorer

`lcthumbnailer.dll` makes Windows File Explorer show a picture of a drawing on
the icon of every `.dxf` and `.dwg` file, the way it does for photos. It is a
standard shell thumbnail handler (`IThumbnailProvider` with
`IInitializeWithStream`), so Explorer runs it in an isolated surrogate process
and caches what it draws.

It reads drawings with LibreCAD's own libdxfrw and draws them with GDI+.
It does not load Qt or the LibreCAD engine, so it stays small (one DLL, only
system dependencies) and starts fast.

## What it draws

Model space, fitted to the thumbnail on LibreCAD's black background:

- lines, circles, arcs, ellipses, polylines with bulges, splines (NURBS),
  polyface and polygon meshes, solids, traces, 3D faces, leaders, image frames
- blocks, nested to 16 levels, with rotation, scale, mirroring and arrays
- dimensions, through the blocks the drawing stores for them
- hatches: solid fills, and patterns as a light wash over their boundary
- TEXT, MTEXT and visible attributes, in Arial
- layer and true colours, ByLayer and ByBlock, layers that are off or frozen

When model space is empty it draws paper space instead. Linetypes, line
weights and text styles are not drawn. Files over 64 MB, and drawings that are
empty or cannot be read, keep the plain file icon. Flattening stops after
2 million points, so a huge drawing may be drawn in part.

## Building

The top-level CMake build makes it on Windows with MSVC (option
`BUILD_THUMBNAILER`, on by default) and puts the DLL beside `LibreCAD.exe`.
It can also be built alone, without Qt or Boost:

```
cmake -S tools/thumbnailer -B build-thumbnailer
cmake --build build-thumbnailer --config Release
```

That also builds `lcthumb.exe`, which renders a drawing to PNG with the same
code:

```
lcthumb drawing.dxf preview.png 256
```

Set `LCTHUMB_DUMP=1` to make it list the paths and texts it found.

## Installing

The Windows installer offers it as the component "Explorer thumbnails for .dxf
and .dwg" and registers it with `regsvr32`. To register a build by hand:

```
regsvr32 lcthumbnailer.dll        # elevated: all users; otherwise the current user
regsvr32 /u lcthumbnailer.dll
```

Registration writes the handler's CLSID
`{B5251AB4-7108-413B-ADD9-F31DA8D9E07C}` under
`.dxf\ShellEx\{E357FCCD-A995-4576-B01F-234630154E96}` and the same for `.dwg`,
in `HKLM\Software\Classes` when elevated or `HKCU\Software\Classes` when not.
Unregistering removes those entries only if they still name this handler.

Explorer keeps thumbnails it has already made. After installing, clear
"Thumbnails" in Disk Cleanup to see previews of files Explorer had already
shown.
