// SPDX-License-Identifier: GPL-2.0-or-later
#include "lc_thumbscene.h"

#include <cmath>
#include <iostream>
#include <string>

namespace {
int failures = 0;

void check(bool ok, const char* description) {
    if (!ok) {
        std::cerr << description << '\n';
        ++failures;
    }
}

lc_thumb::Scene read(const std::string& entities, std::size_t limit,
                     const std::string& tablesAndBlocks = {}, std::size_t visits = 100) {
    const auto dxf = tablesAndBlocks + "0\nSECTION\n2\nENTITIES\n" + entities + "0\nENDSEC\n0\nEOF\n";
    lc_thumb::LoadOptions options;
    options.maxPoints = limit;
    options.maxEntityVisits = visits;
    lc_thumb::Scene scene;
    check(lc_thumb::loadScene(reinterpret_cast<const std::uint8_t*>(dxf.data()), dxf.size(), scene, options),
          "Could not load test drawing");
    return scene;
}

// The first point in this minimal binary DXF is (1, 2). R12 uses one-byte
// group codes and later drawings use two-byte little-endian codes.
void checkBinary(bool r12) {
    std::string bytes("AutoCAD Binary DXF\r\n\x1a\0", 22);
    const auto code = [&](char n) {
        bytes += n;
        if (!r12) {
            bytes += '\0';
        }
    };
    const auto group = [&](char n, const char* value) {
        code(n);
        bytes += value;
        bytes += '\0';
    };
    group(0, "SECTION");
    group(2, "ENTITIES");
    group(0, "POINT");
    code(10);
    bytes.append("\0\0\0\0\0\0\xf0\x3f", 8);
    code(20);
    bytes.append("\0\0\0\0\0\0\0\x40", 8);
    group(0, "ENDSEC");
    group(0, "EOF");
    lc_thumb::Scene scene;
    check(lc_thumb::loadScene(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), scene)
              && scene.paths.size() == 1 && scene.bounds.minX == 1 && scene.bounds.minY == 2,
          r12 ? "Binary R12 stream" : "Binary R13+ stream");
}
} // namespace

int main() {
    checkBinary(true);
    checkBinary(false);
    const std::string line = "0\nLINE\n8\n0\n10\n0\n20\n0\n11\n2\n21\n3\n";
    const std::string circle = "0\nCIRCLE\n8\n0\n10\n100\n20\n100\n40\n5\n";
    const std::string text = "0\nTEXT\n8\n0\n10\n1\n20\n2\n40\n1\n1\nABC\n";
    const std::string paper = "0\nLINE\n67\n1\n8\n0\n10\n4\n20\n5\n11\n6\n21\n7\n";
    const auto limited = read(line + circle, 3);
    check(limited.truncated && limited.paths.size() == 1 && limited.bounds.maxX == 2,
          "A path exceeding the budget must not expand the bounds");
    const auto label = read(line + text, 5);
    check(label.truncated && label.texts.empty(), "Text needs four points of budget");
    const auto clipped = read(circle + paper, 2);
    check(clipped.truncated && clipped.empty(), "Clipping model space must not select a different layout");
    const auto layout = read(paper, 2);
    check(!layout.truncated && layout.paths.size() == 1 && layout.bounds.minX == 4,
          "An empty model should still fall back to paper space");

    const std::string block = "0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB\n70\n0\n10\n0\n20\n0\n"
                              + line + text + "0\nENDBLK\n0\nENDSEC\n";
    const std::string insert = "0\nINSERT\n2\nB\n10\n10\n20\n0\n";
    const auto array = read(insert + "70\n2\n44\n5\n", 12, block);
    check(!array.truncated && array.paths.size() == 2 && array.texts.size() == 2
              && array.paths.back().rings.front().front().x == 15,
          "An array fitting the budget exactly must be complete");
    const auto mirror = read(insert + "41\n-1\n", 20, block);
    check(mirror.texts.size() == 1 && mirror.texts[0].mirrorX
              && std::abs(mirror.texts[0].angle) < 1e-9 && mirror.texts[0].at.x == 9
              && mirror.bounds.minX < 7 && mirror.bounds.maxX == 10,
          "Mirrored block text must extend left of its anchor without flipping vertically");
    const auto normal = read(text + "210\n0\n220\n0\n230\n-1\n", 4);
    check(normal.texts.size() == 1 && normal.texts[0].mirrorX
              && std::abs(normal.texts[0].angle) < 1e-9 && normal.bounds.maxX == -1,
          "Negative-Z TEXT must reflect its baseline once");
    const std::string layers = "0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n70\n2\n"
                               "0\nLAYER\n2\nHIDDEN\n70\n1\n62\n1\n6\nCONTINUOUS\n"
                               "0\nLAYER\n2\nRED\n70\n0\n62\n1\n6\nCONTINUOUS\n0\nENDTAB\n0\nENDSEC\n";
    const std::string attribute = "66\n1\n0\nATTRIB\n8\n0\n10\n15\n20\n2\n40\n1\n1\nVALUE\n2\nTAG\n0\nSEQEND\n";
    const auto hidden = read(insert + "8\nHIDDEN\n" + attribute, 20, layers + block);
    check(hidden.empty(), "Attributes must follow the insert's layer visibility");
    const auto red = read(insert + "8\nRED\n" + attribute, 20, layers + block);
    check(red.texts.size() == 2 && red.texts.front().color.g == 0 && red.texts.back().color.g == 0
              && red.bounds.maxX < 20, "Layer-0 attributes must inherit colour without being translated twice");
    const std::string frozenBlock = "0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB\n70\n0\n10\n0\n20\n0\n"
        "0\nLINE\n8\nHIDDEN\n10\n0\n20\n0\n11\n2\n21\n3\n0\nENDBLK\n0\nENDSEC\n";
    const auto invisible = read(insert + "70\n10\n44\n5\n", 20, layers + frozenBlock, 5);
    check(invisible.truncated && invisible.empty(), "Invisible arrays must still count towards traversal limits");
    return failures == 0 ? 0 : 1;
}
