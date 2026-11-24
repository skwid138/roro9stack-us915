#pragma once

#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "question.h"
#include "notice.h"
#include "gemtext.h"
#include "line_editor.h"
#include "services/gemini_service.h"
#include "ui/canvas.h"
#include "ui/gemtext_view.h"

namespace roro {

// Geminispace on the Cardputer (docs/milestones/G1.md). Pages come from the GeminiService as
// lines, drawn by the GemtextView that Notes and Storage use too.
class GeminiApp : public App {
   public:
    explicit GeminiApp(GeminiService& gemini) : gemini_(gemini) {}
    void onEnter() override;
    bool onKey(const KeyEvent& e) override;
    bool textEntryActive() const override { return addressOpen_ || inputOpen_; }
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    const char* helpTitle() const override;

    size_t pageBytes() const { return page_.text.bytes(); }  // what the page shown holds (memory::Gemini)
    // A gemini:// link from another App (a Note, a .gmi in Storage): opened as if followed here.
    void openUrl(const std::string& url) { navigate(url); }
   private:
    struct Visit {
        std::string url;
        int scroll;  // pixels
    };

    void navigate(const std::string& url, bool remember = true, bool preferSaved = false);
    void follow(const std::string& link);
    std::string titleOf() const;
    bool isSaved() const { return !page_.savedFrom.empty(); }
    std::string savedPathOf() const { return page_.url.substr(7); }  // file://…
    void show(GeminiPage&& page);
    void showWindow();  // the lines in memory, to the view
    void applyWindow(GeminiPage&& window);
    void requestWindow(size_t firstLine);
    void showMessage(const std::string& url, const std::string& gemtext);

    GeminiService& gemini_;
    GeminiPage page_;
    int restoreScroll_ = -1;  // going back: where that page was scrolled to, applied when it is shown
    GemtextView view_;
    bool windowLoading_ = false;
    std::vector<Visit> history_;
    bool loading_ = false;
    std::string loadingUrl_;
    Notice status_;  // a passing message, in the URL bar
    bool addressOpen_ = false;
    LineEditor address_{1024};
    // Trusting a changed certificate (pendingCert_'s), or deleting this Saved Page. The certificate's
    // question, coming with a page, takes the place of a Delete still unanswered.
    enum class Ask { Certificate, Delete };
    Question<Ask> ask_;
    GeminiPage pendingCert_;
    bool inputOpen_ = false, inputSensitive_ = false;
    std::string inputPrompt_, inputUrl_;
    LineEditor input_{1024};
    std::string reopen_;  // after a refresh: the Saved Page to show again
};

}  // namespace roro
