#include "app_keys.h"
#include "gemini_app.h"


#include <algorithm>

#include "gemini_url.h"
#include "line_file.h"
#include "ui/fonts.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "platform/clock.h"

namespace roro {

using namespace gemini;

namespace {

constexpr int kUrlBar = 10;  // the small line with the URL at the top
constexpr int kMargin = 3;
constexpr const char* kStartUrl = GeminiService::kStartUrl;
constexpr size_t kMaxHistory = 20;  // Q77

}  // namespace

void GeminiApp::onEnter() {
    if (page_.url.empty() && !loading_) navigate(kStartUrl, false);
    requestRedraw();
}

// The page's first heading, for a bookmark's label.
std::string GeminiApp::titleOf() const {
    for (size_t i = 0; i < page_.text.lineCount() && i < 40; i++)
        if (view_.lineAt(i).type == LineType::Heading1) return view_.lineAt(i).text;
    return "";
}

void GeminiApp::follow(const std::string& link) {
    std::string url = resolve(page_.base(), link);
    navigate(url, true, isSaved());  // inside a Saved Page, its saved links open offline (Q84)
}

void GeminiApp::showMessage(const std::string& url, const std::string& gemtext) {
    GeminiPage p;
    p.outcome = GeminiPage::Outcome::Ok;
    p.url = url;
    p.header.status = 20;
    p.text.append(gemtext.data(), gemtext.size());
    p.text.finish();
    show(std::move(p));
}

void GeminiApp::navigate(const std::string& target, bool remember, bool preferSaved) {
    bool local = target == kStartUrl || target.rfind("file://", 0) == 0;
    if (!isGemini(target) && !local) {
        status_.say("Not Gemini: " + target, nowMs());
        requestRedraw();
        return;
    }
    if (!gemini_.fetch(target, preferSaved)) {
        status_.say("Busy: try again in a moment", nowMs());
        return;
    }
    if (remember && !page_.url.empty()) {
        history_.push_back({page_.url, view_.scroll()});
        if (history_.size() > kMaxHistory) history_.erase(history_.begin());
    }
    loading_ = true;
    loadingUrl_ = target;
    status_.clear();
    requestRedraw();
}

void GeminiApp::show(GeminiPage&& page) {
    page_ = std::move(page);
    windowLoading_ = false;
    view_.reset();
    showWindow();
    if (restoreScroll_ >= 0) {  // going back: where that page was
        view_.setScroll(restoreScroll_);
        restoreScroll_ = -1;
    }
}

// The lines in memory, to the view: a window may start inside a preformatted block (the index says).
void GeminiApp::showWindow() {
    size_t entry = page_.windowStart / GeminiService::kIndexEvery;
    bool pre = page_.windowed && entry < page_.lineIndex.size() && (page_.lineIndex[entry] & gemini::kInPre);
    bool plain = page_.header.mimeType() != "text/gemini";  // other text/*: as it is
    view_.show(page_.text, page_.windowStart, page_.windowed ? page_.totalLines : page_.text.lineCount(), pre, plain,
               page_.windowed);
    requestRedraw();
}

void GeminiApp::requestWindow(size_t firstLine) {
    if (windowLoading_ || !gemini_.loadWindow(page_, firstLine)) {
        view_.windowArrived();  // nothing is coming: the view may ask again
        return;
    }
    windowLoading_ = true;
    status_.say("Reading from the card...", nowMs());
}

// A new window of the same page: same URL, history and position, other lines.
void GeminiApp::applyWindow(GeminiPage&& window) {
    windowLoading_ = false;
    status_.clear();
    page_.text = std::move(window.text);
    page_.windowStart = window.windowStart;
    page_.lineIndex = std::move(window.lineIndex);
    view_.windowArrived();
    showWindow();
}

void GeminiApp::update(uint32_t nowMs) {
    GeminiPage result;
    bool got = gemini_.takeResult(result);
    if (got && !result.windowOf.empty()) {
        windowLoading_ = false;
        if (result.windowOf == page_.backing) applyWindow(std::move(result));  // else: we've moved on
    } else if (got) {
        loading_ = false;
        std::string url = result.url;
        switch (result.outcome) {
            case GeminiPage::Outcome::CertificateChanged:
                pendingCert_ = std::move(result);
                ask_.ask(Ask::Certificate, {"Cancel", "Trust it"});
                break;
            case GeminiPage::Outcome::Failed:
                showMessage(url, "# Can't open this page\n" + result.error + "\n=> " + url + " Try again\n");
                break;
            case GeminiPage::Outcome::Ok:
                switch (result.header.category()) {
                    case Category::Success:
                        if (result.header.mimeType().rfind("text/", 0) == 0) show(std::move(result));
                        else {
                            std::string mime = result.header.mimeType();
                            showMessage(url, "# Not a text page\nThis is " + mime +
                                                 ", which the Cardputer can't show. Saving it puts it on the card, in "
                                                 "/gemini/downloads.\n");
                            page_.header.meta = mime;  // so s knows to download it
                        }
                        break;
                    case Category::Input:
                        // Q72: ask, then request the same URL with the answer as its query.
                        inputOpen_ = true;
                        inputSensitive_ = result.header.sensitiveInput();
                        inputPrompt_ = result.header.meta;
                        inputUrl_ = url;
                        input_.setText("");
                        break;
                    default:
                        showMessage(url, "# " + std::to_string(result.header.status) + " " + result.header.meta +
                                             "\nThe server refused this page.\n=> " + url + " Try again\n");
                        break;
                }
                break;
        }
        requestRedraw();
    }
    std::string message;
    if (gemini_.takeMessage(message)) {
        status_.say(message, roro::nowMs());
        if (!reopen_.empty()) {  // a refreshed Saved Page: show the new copy
            navigate(reopen_, false);
            reopen_.clear();
        } else if (message == "Deleted") navigate(kStartUrl, false);
        requestRedraw();
    }
    if (status_.expired(nowMs)) requestRedraw();
}

void GeminiApp::help(std::vector<KeyHelp>& out) const {
    if (ask_.open()) return keys::add(out, keys::kDialog);
    if (inputOpen_) return keys::add(out, keys::kGeminiAnswer);
    if (addressOpen_) return keys::add(out, keys::kGeminiAddress);
    if (isSaved()) keys::add(out, keys::kGeminiSaved);
    else keys::add(out, keys::kGemini);
}

const char* GeminiApp::helpTitle() const {
    return inputOpen_ ? "Gemini: an answer" : addressOpen_ ? "Gemini: an address" : nullptr;
}

bool GeminiApp::onKey(const KeyEvent& e) {
    requestRedraw();
    if (ask_.onKey(e)) {
        auto a = ask_.answer();
        if (a && a->confirmed() && a->what == Ask::Certificate) {
            gemini_.trust(pendingCert_.host, pendingCert_.port, pendingCert_.presented);
            navigate(pendingCert_.requested, false);
        }
        if (a && a->confirmed() && a->what == Ask::Delete) gemini_.deleteSaved(savedPathOf());
        return true;
    }
    if (inputOpen_) {
        switch (e.key) {
            case Key::Char: input_.insert(e.ch); break;
            case Key::Delete: input_.backspace(); break;
            case Key::Left: input_.left(); break;
            case Key::Right: input_.right(); break;
            case Key::Back: inputOpen_ = false; break;
            case Key::Select:
                inputOpen_ = false;
                navigate(resolve(inputUrl_, "?" + encodeQuery(input_.text())));
                break;
            default: break;
        }
        return true;
    }
    if (addressOpen_) {
        switch (e.key) {
            case Key::Char: address_.insert(e.ch); break;
            case Key::Delete: address_.backspace(); break;
            case Key::Left: address_.left(); break;
            case Key::Right: address_.right(); break;
            case Key::Back: addressOpen_ = false; break;
            case Key::Select: {
                std::string url = address_.text();
                if (url.find("://") == std::string::npos) url = "gemini://" + url;
                addressOpen_ = false;
                navigate(url);
                break;
            }
            default: break;
        }
        return true;
    }
    GemtextView::Result r;
    if (view_.onKey(e, r)) {
        if (r.kind == GemtextView::Result::Kind::Follow) follow(r.url);
        if (r.kind == GemtextView::Result::Kind::Window) requestWindow(r.line);
        return true;
    }
    switch (e.key) {
        case Key::Select: return true;
        case Key::Back:
        case Key::Delete:
            if (loading_) {
                gemini_.cancel();
                return true;
            }
            if (history_.empty()) return e.key == Key::Delete;  // Back leaves the App
            {
                Visit v = history_.back();
                history_.pop_back();
                navigate(v.url, false);
                restoreScroll_ = v.scroll;
            }
            return true;
        case Key::Char:
            switch (e.ch) {
                case 'g':
                    address_.setText(page_.url == kStartUrl || isSaved() ? "" : page_.url);
                    addressOpen_ = true;
                    break;
                case 'b':  // Q77
                    if (isGemini(page_.base())) gemini_.addBookmark(page_.base(), titleOf());
                    break;
                case 's':  // Q82, Q73
                    if (isSaved()) status_.say("Already saved: it can be refreshed", nowMs());
                    else if (!isGemini(page_.url)) status_.say("Only Gemini pages can be saved", nowMs());
                    else if (page_.header.mimeType().rfind("text/", 0) == 0) gemini_.save(page_.url);
                    else gemini_.download(page_.url);
                    break;
                case 'S': {  // Q83: this page and the gemtext it links to on the same capsule
                    Url here;
                    if (isSaved() || !parseUrl(page_.url, here)) break;
                    std::vector<std::string> links;
                    for (uint32_t i : view_.links()) {
                        std::string target = resolve(page_.url, view_.lineAt(i).url);
                        Url u;
                        if (isGemini(target) && parseUrl(target, u) && u.host == here.host && target != page_.url &&
                            std::find(links.begin(), links.end(), target) == links.end())
                            links.push_back(target);
                        if (static_cast<int>(links.size()) >= GeminiService::kMaxLinkedPages - 1) break;
                    }
                    gemini_.saveWithLinks(page_.url, links);
                    break;
                }
                case 'r':  // Q84: a fresh copy of a Saved Page
                    if (isSaved() && gemini_.refresh(savedPathOf())) reopen_ = page_.url;
                    break;
                case 'd':  // Q85
                    if (isSaved()) ask_.ask(Ask::Delete, {"Keep", "Delete"});
                    break;
                default: break;
            }
            return true;
        default: return false;
    }
}

void GeminiApp::draw(Canvas& c) {
    const auto& area = theme::kContent;
    // The URL bar: what's shown, or what's loading, or a passing message.
    c.setFont(&fonts::small);
    c.setTextDatum(top_left);
    std::string bar = loading_ ? "Loading " + loadingUrl_
                      : status_.shown() ? status_.text()
                      : isSaved() ? "saved " + page_.savedOn + ": " + page_.savedFrom
                                  : page_.url;
    c.setTextColor(loading_ || status_.shown() ? theme::kWarning : theme::kMuted);
    c.drawString(displayText(bar).substr(0, 47).c_str(), kMargin, area.y + 1);

    theme::Rect pageArea{area.x, area.y + kUrlBar, area.w, area.h - kUrlBar};
    view_.draw(c, pageArea);
    if (page_.truncated && view_.drawnTo() < pageArea.y + pageArea.h - theme::kLineHeight) {
        c.setFont(&fonts::small);
        c.setTextColor(theme::kWarning);
        c.drawString(("Cut short: " + page_.truncatedWhy).substr(0, 47).c_str(), kMargin, view_.drawnTo() + 2);
    }

    if (addressOpen_) {
        theme::Rect box{2, area.y + area.h / 2 - 12, area.w - 4, theme::kLineHeight + 4};
        c.fillRect(box.x - 2, box.y - 12, box.w + 4, box.h + 14, theme::kBackground);
        c.setFont(&fonts::small);
        c.setTextColor(theme::kMuted);
        c.drawString("Go to", box.x, box.y - 10);
        widgets::lineEditor(c, address_, box);
    }
    if (inputOpen_) {
        theme::Rect box{2, area.y + area.h / 2 - 4, area.w - 4, theme::kLineHeight + 4};
        c.fillRect(0, box.y - 26, area.w, box.h + 28, theme::kBackground);
        c.setFont(&fonts::body);
        c.setTextColor(theme::kText);
        c.drawString(displayText(inputPrompt_).substr(0, 39).c_str(), box.x, box.y - 22);
        c.setFont(&fonts::small);
        c.setTextColor(theme::kMuted);
        if (inputSensitive_) c.drawString("(hidden)", box.x, box.y - 9);
        if (inputSensitive_) {
            LineEditor masked(1024);
            masked.setText(std::string(input_.text().size(), '*'));
            widgets::lineEditor(c, masked, box);
        } else widgets::lineEditor(c, input_, box);
    }
    if (ask_.isAbout(Ask::Delete)) widgets::dialog(c, "Delete this Saved Page?", page_.savedFrom, ask_.dialog());
    if (ask_.isAbout(Ask::Certificate))
        widgets::dialog(c, "Certificate changed",
                        pendingCert_.host + " now shows a different certificate. Was " + pendingCert_.pinned.substr(0, 16) +
                            "..., now " + pendingCert_.presented.substr(0, 16) + "...",
                        ask_.dialog());
}

}  // namespace roro
