#pragma once

#include <functional>
#include <string>
#include <vector>

#include "canvas.h"
#include "dialog_model.h"
#include "key_help.h"
#include "line_editor.h"
#include "list_model.h"
#include "notice.h"
#include "status_bar.h"
#include "text_wrap.h"
#include "theme.h"
#include "toast_queue.h"

namespace roro {

// StatusInfo: lib/ui/src/status_bar.h.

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
void lineEditor(Canvas& c, const LineEditor& editor, theme::Rect area, bool focused = true);  // unfocused: a muted frame, no cursor

// `big`, if any, goes under a one-line message in a large font: what has to be read from across a desk.
void dialog(Canvas& c, const std::string& title, const std::string& message, const DialogModel& model,
            const std::string& big = {});

// The help panel (Fn+h): the keys of the screen under it, over the whole content area.
void help(Canvas& c, const HelpModel& model);

void toast(Canvas& c, const Toast& t);
// The Volume just set, for a moment after a Volume key: its level and ten steps, "Muted" at 0.
void volumeBar(Canvas& c, int level);

// A Notice's line at the foot of `area`, over a cleared strip; false (nothing drawn) when there is none.
bool notice(Canvas& c, const Notice& n, theme::Rect area);

}  // namespace widgets
}  // namespace roro
