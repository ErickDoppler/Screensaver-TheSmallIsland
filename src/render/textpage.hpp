// A page of text in any script - the seizure warning in eight languages, the
// disclaimer - set by the system's own fonts into an image the HUD shows
// (Hud::page). The HUD's own font is 5x7 and ASCII; these pages are not.
//
// The text is a small markup, a paragraph a line:
//   # A TITLE          large, centred, in the accent colour
//   ## A HEADING       bold, in the accent colour
//   ### a caption      small
//   * a bullet         indented, with its bullet
//   |||                the next column
//   (an empty line)    a gap
//   anything else      a paragraph of body text, wrapped
//
// The image has two channels: the body text's coverage in red, the
// headings' and the title's in green, so the HUD colours each its own way.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mc::render {

struct TextPage {
    int width = 0, height = 0;          // pixels; 0 when it could not be set
    std::vector<std::uint8_t> pixels;   // two bytes a pixel (body, accent), top row first
};

// Sets `markup` `width` pixels wide, the body at `bodyPx` pixels, the
// columns side by side. False where there is no system font to set it with
// (not on Windows): the caller falls back on the HUD's own font.
bool layoutPage(const std::string& markup, int width, int bodyPx, TextPage& out);

// The markup's lines in plain ASCII capitals, for the HUD's own font where a
// page cannot be set: what is not ASCII is left out.
std::vector<std::string> plainLines(const std::string& markup);

}  // namespace mc::render
