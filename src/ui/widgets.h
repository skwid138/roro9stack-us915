#pragma once

#include <functional>
#include <string>
#include <vector>

#include "canvas.h"
#include "dialog_model.h"
#include "key_help.h"
#include "line_editor.h"
#include "list_model.h"
#include "text_wrap.h"
#include "theme.h"
#include "toast_queue.h"

namespace roro {

struct StatusInfo {
    std::string title;
    int batteryPercent = -1;  // -1: unknown
    std::string clock = "--:--";
    bool sdPresent = false;
    int sdLevel = 0;  // StorageMonitor level
    char compose = 0;  // pending Compose Key state
    enum class Wifi { None, Searching, Connected, Monitoring } wifi = Wifi::None;
    int wifiBars = 0;  // 0..3 when Connected
    int unread = 0;    // unread messages across Services
    enum class Gnss { None, Searching, TwoD, ThreeD } gnss = Gnss::None;  // None: GNSS off (Q61)
    int gnssSatellites = 0;  // used in the Fix
    bool tracking = false;   // a Track is recording (Q63)
    enum class Radio { None, Listening, Packet, Sweep } radio = Radio::None;  // M3, Q101: Packet flashes
    bool capturing = false;  // a LoRa Capture is recording (Q97)
    enum class Debug { Off, On, Client } debug = Debug::Off;  // the Debug Console listens (ADR 0010, Q190)
    enum class Vpn { Off, Trying, Up } vpn = Vpn::Off;        // the WireGuard tunnel (issue #8, Q252)
    bool ssh = false;                                         // an SSH session is open (issue #2, Q260)
    enum class Ble { Off, On, Connected } ble = Ble::Off;     // Bluetooth (M6, Q328): bright with the app connected
    bool meshUnread = false;  // a mesh channel has messages not read yet (M4, Q301): a dot by the radio mark

    bool operator==(const StatusInfo& o) const {
        return title == o.title && batteryPercent == o.batteryPercent && clock == o.clock &&
               sdPresent == o.sdPresent && sdLevel == o.sdLevel && compose == o.compose && wifi == o.wifi &&
               wifiBars == o.wifiBars && unread == o.unread && gnss == o.gnss && gnssSatellites == o.gnssSatellites &&
               tracking == o.tracking && radio == o.radio && capturing == o.capturing && debug == o.debug && vpn == o.vpn && ssh == o.ssh && meshUnread == o.meshUnread && ble == o.ble;
    }
    bool operator!=(const StatusInfo& o) const { return !(*this == o); }
};

namespace widgets {

// Width in pixels of text in the body font.
MeasureText bodyMeasure(Canvas& canvas);

// `text` as it is if it fits in `width` pixels in the current font, else cut and ended with "..".
std::string fitText(Canvas& c, const std::string& text, int width);

// An icon of ui/icons.h at its top-left corner, each of its pixels a square of `scale` (2: icons::kSize).
void icon(Canvas& c, int x, int y, const uint8_t* bits, int scale, uint16_t color);
void statusBar(Canvas& c, const StatusInfo& info);

// A selectable list; `label(i)` gives row i's text and `value(i)`, if given, a right-aligned value.
void list(Canvas& c, const ListModel& model, theme::Rect area, const std::function<std::string(int)>& label,
          const std::function<std::string(int)>& value = nullptr);

// Pre-wrapped lines starting at `firstLine`, with a scroll indicator when they don't all fit.
void textLines(Canvas& c, const std::vector<std::string>& lines, int firstLine, theme::Rect area);

// One line of editable text with a cursor; scrolls horizontally to keep the cursor visible.
void lineEditor(Canvas& c, const LineEditor& editor, theme::Rect area);

// `big`, if any, goes under a one-line message in a large font: what has to be read from across a desk.
void dialog(Canvas& c, const std::string& title, const std::string& message, const DialogModel& model,
            const std::string& big = {});

// The help panel (Fn+h): the keys of the screen under it, over the whole content area.
void help(Canvas& c, const HelpModel& model);

void toast(Canvas& c, const Toast& t);

}  // namespace widgets
}  // namespace roro
