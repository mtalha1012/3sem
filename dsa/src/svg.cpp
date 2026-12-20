#include "src/svg.h"

#include "src/text.h"

// Distance between holes in pixels
static const int PITCH = 14;
static const int MARGIN = 40;
// Height of the lowest row on the board
static const int MAX_ROW_Y = 14;
// Colours for signal wires, picked in turn
static const char* PALETTE[10] = {"#1f77b4", "#2ca02c", "#9467bd", "#8c564b", "#e377c2",
                                  "#17becf", "#bcbd22", "#ff7f0e", "#7f7f7f", "#393b79"};

// Pixel position of a hole
static double hole_x(const Hole& h) {
    return MARGIN + (h.col - 1) * PITCH;
}
static double hole_y(const Hole& h) {
    return MARGIN + row_y(h.row) * PITCH;
}

// Pixel position of a point of the routing grid
static double point_x(int point) {
    return MARGIN + (grid().col2[point] - 2) * PITCH / 2.0;
}
static double point_y(int point) {
    return MARGIN + grid().y2[point] * PITCH / 2.0;
}

// A number for SVG, whole numbers without decimals
static std::string num(double x) {
    long long whole = static_cast<long long>(x);
    if (static_cast<double>(whole) == x) {
        return std::to_string(whole);
    }
    return fixed(x, 1);
}

// Replace the characters that have a meaning in XML
static std::string escape(const std::string& s) {
    std::string out;
    for (char ch : s) {
        if (ch == '&') {
            out += "&amp;";
        } else if (ch == '<') {
            out += "&lt;";
        } else if (ch == '>') {
            out += "&gt;";
        } else {
            out += ch;
        }
    }
    return out;
}

void write_svg(const Build& b, const std::string& path) {
    write_file_text(path, svg_text(b));
}

std::string svg_text(const Build& b) {
    const Placement& p = b.placement;
    const Wiring& w = b.wiring;
    int width = 2 * MARGIN + (COLUMNS - 1) * PITCH;
    int height = 2 * MARGIN + MAX_ROW_Y * PITCH + 60;
    Vec<std::string> parts;
    parts.push("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" + num(width) + "\" height=\"" + num(height) +
               "\" viewBox=\"0 0 " + num(width) + " " + num(height) + "\" font-family=\"sans-serif\">");
    parts.push("<title>" + escape(b.spec.name) + " breadboard</title>");
    // The board itself, drawn as a polygon so the only rectangles are chips
    int x0 = 10;
    int y0 = 10;
    int x1 = width - 10;
    int y1 = MARGIN + MAX_ROW_Y * PITCH + 30;
    parts.push("<polygon points=\"" + num(x0) + "," + num(y0) + " " + num(x1) + "," + num(y0) + " " + num(x1) + "," +
               num(y1) + " " + num(x0) + "," + num(y1) + "\" fill=\"#f4f1e8\" stroke=\"#bbb\"/>");
    // Rail lines
    int rails[4] = {ROW_TP, ROW_TM, ROW_BP, ROW_BM};
    for (int row : rails) {
        std::string colour = row == ROW_TP || row == ROW_BP ? "#d62728" : "#1f3fbf";
        double y = hole_y(Hole{row, 1});
        parts.push("<line x1=\"" + num(MARGIN - 8) + "\" y1=\"" + num(y) + "\" x2=\"" + num(width - MARGIN + 8) +
                   "\" y2=\"" + num(y) + "\" stroke=\"" + colour + "\" stroke-width=\"1\" opacity=\"0.35\"/>");
    }
    // Every hole
    for (int row = 0; row < ROW_COUNT; row++) {
        for (int col = 1; col <= COLUMNS; col++) {
            Hole h{row, col};
            parts.push("<circle cx=\"" + num(hole_x(h)) + "\" cy=\"" + num(hole_y(h)) + "\" r=\"2\" fill=\"#999\"/>");
        }
    }
    // Column numbers every five columns
    for (int col = 1; col <= COLUMNS; col += 5) {
        parts.push("<text x=\"" + num(hole_x(Hole{ROW_A, col})) + "\" y=\"" + num(MARGIN - 18) +
                   "\" font-size=\"8\" text-anchor=\"middle\" fill=\"#777\">" + std::to_string(col) + "</text>");
    }
    // Chips with their notch and part number
    for (int ci = 0; ci < p.chips.size(); ci++) {
        const PlacedChip& chip = p.chips[ci];
        double xa = hole_x(pin_hole(chip.col, 14));
        double ya = hole_y(pin_hole(chip.col, 14));
        double xb = hole_x(pin_hole(chip.col, 7));
        double yb = hole_y(pin_hole(chip.col, 7));
        double left = xa - 6;
        double top = ya - 4;
        double cw = xb - xa + 12;
        double ch = yb - ya + 8;
        parts.push("<rect class=\"chip\" x=\"" + num(left) + "\" y=\"" + num(top) + "\" width=\"" + num(cw) +
                   "\" height=\"" + num(ch) + "\" rx=\"2\" fill=\"#333\"/>");
        parts.push("<circle cx=\"" + num(left) + "\" cy=\"" + num(top + ch / 2) + "\" r=\"4\" fill=\"#f4f1e8\"/>");
        parts.push("<text x=\"" + num(left + cw / 2) + "\" y=\"" + num(top + ch / 2 + 4) +
                   "\" font-size=\"10\" text-anchor=\"middle\" fill=\"#fff\">" + escape(chip.part) + " #" +
                   std::to_string(ci + 1) + "</text>");
    }
    // Wires coloured by net
    HashMap<std::string, std::string> colours;
    colours.put("VCC", "#d62728");
    colours.put("GND", "#222222");
    for (const Wire& x : w.wires) {
        if (!colours.contains(x.net)) {
            colours.put(x.net, PALETTE[(colours.size() - 2) % 10]);
        }
        std::string points;
        for (int i = 0; i < x.path.size(); i++) {
            points += (i == 0 ? "" : " ") + num(point_x(x.path[i])) + "," + num(point_y(x.path[i]));
        }
        parts.push("<polyline class=\"wire\" points=\"" + points + "\" fill=\"none\" stroke=\"" + colours.get(x.net) +
                   "\" stroke-width=\"2.5\" stroke-linecap=\"round\" stroke-linejoin=\"round\" opacity=\"0.85\"><title>" +
                   escape(x.net) + "</title></polyline>");
    }
    // Switches as triangles and LEDs as filled circles
    for (const std::string& name : b.spec.inputs) {
        double x = hole_x(w.io_hole.get(name));
        double y = hole_y(w.io_hole.get(name));
        parts.push("<polygon points=\"" + num(x) + "," + num(y - 7) + " " + num(x - 6) + "," + num(y + 4) + " " +
                   num(x + 6) + "," + num(y + 4) + "\" fill=\"#f0b400\" stroke=\"#333\"/>");
        parts.push("<text x=\"" + num(x) + "\" y=\"" + num(y - 10) + "\" font-size=\"10\" text-anchor=\"middle\">" +
                   escape(name) + "</text>");
    }
    for (const std::string& name : b.spec.outputs) {
        double x = hole_x(w.io_hole.get(name));
        double y = hole_y(w.io_hole.get(name));
        parts.push("<circle cx=\"" + num(x) + "\" cy=\"" + num(y) + "\" r=\"5\" fill=\"#e8312f\" stroke=\"#333\"/>");
        parts.push("<text x=\"" + num(x) + "\" y=\"" + num(y - 9) + "\" font-size=\"10\" text-anchor=\"middle\">" +
                   escape(name) + "</text>");
    }
    // Legend under the board
    int lx = MARGIN;
    int ly = y1 + 20;
    std::string status = b.verified ? "verified" : "NOT verified";
    parts.push("<text x=\"" + num(lx) + "\" y=\"" + num(ly) + "\" font-size=\"11\">" + escape(b.spec.name) + ", " +
               std::to_string(p.chips.size()) + " chips, " + std::to_string(w.wires.size()) + " wires, " +
               fixed(b.cost.total(), 2) + " PKR, " + status + "</text>");
    lx = MARGIN + 340;
    for (const std::string& net : colours.keys()) {
        parts.push("<line x1=\"" + num(lx) + "\" y1=\"" + num(ly - 4) + "\" x2=\"" + num(lx + 14) + "\" y2=\"" +
                   num(ly - 4) + "\" stroke=\"" + colours.get(net) + "\" stroke-width=\"3\"/>");
        parts.push("<text x=\"" + num(lx + 18) + "\" y=\"" + num(ly) + "\" font-size=\"10\">" + escape(net) +
                   "</text>");
        lx += 30 + 7 * static_cast<int>(net.size());
    }
    parts.push("</svg>");
    std::string text;
    for (const std::string& line : parts) {
        text += line + "\n";
    }
    return text;
}
