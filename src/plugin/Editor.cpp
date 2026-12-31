// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "Editor.h"
#include "gui/Banks.hpp"
#include <cmath>

namespace sublime
{
using namespace juce;
using namespace concert7;

namespace
{
const char* idOf (int k)
{
    switch (k)
    {
        case 0: return ParamID::mix;           case 2: return ParamID::decay;       case 3: return ParamID::lowFreq;
        case 4: return ParamID::lowMult;       case 5: return ParamID::highFreq;    case 6: return ParamID::highMult;
        case 10: return ParamID::predelay;     case 23: return ParamID::erPattern;  case 24: return ParamID::erRolloff;
        case 25: return ParamID::lateRolloff;  case 26: return ParamID::delayTime;  case 27: return ParamID::delayLevel;
        case 28: return ParamID::delaySync;    case 29: return ParamID::delayNote;
        case 31: return SkyID::duckOn;         case 32: return SkyID::duckTrim;      case 33: return SkyID::duckAttack;
        case 34: return ParamID::duckSidechain; case 35: return ParamID::predelaySync; case 36: return ParamID::predelayNote;
        case 39: return ParamID::gain;        case 40: return ParamID::early;
        case 41: return ParamID::late;         case 42: return SkyID::vlfLevel;
        case 44: return SkyID::duckRatio;      case 45: return ParamID::duckThreshold; case 46: return ParamID::duckRelease;
        case 47: return SkyID::eqOn;           case 48: return SkyID::eqLoCutOn;     case 49: return SkyID::eqLoCutFreq;
        case 50: return SkyID::eqLowOn;        case 51: return SkyID::eqLowShelf;    case 52: return SkyID::eqLowFreq;
        case 53: return SkyID::eqLowGain;      case 54: return SkyID::eqLowQ;        case 55: return SkyID::eqMidOn;
        case 56: return SkyID::eqMidFreq;      case 57: return SkyID::eqMidGain;     case 58: return SkyID::eqMidQ;
        case 59: return SkyID::eqHighOn;       case 60: return SkyID::eqHighShelf;   case 61: return SkyID::eqHighFreq;
        case 62: return SkyID::eqHighGain;     case 63: return SkyID::eqHighQ;       case 64: return SkyID::eqHiCutOn;
        case 65: return SkyID::eqHiCutFreq;    case 81: return SkyID::duckMode;
        case ambience::GuiSurround::kMode: return SurID::mode;
        case ambience::GuiSurround::kXfeed: return SurID::xfeed;
        case ambience::GuiSurround::kXdelay: return SurID::xdelay;
        case ambience::GuiSurround::kToCentre: return SurID::toCentre;
        case ambience::GuiSurround::kHardCentre: return SurID::hardCentre;
        case ambience::GuiSurround::kFlip: return SurID::flip;
        default:
            if (k >= ambience::GuiSurround::kTrim0 && k < ambience::GuiSurround::kTrim0 + 6) return SurID::trim[k - ambience::GuiSurround::kTrim0];
            if (k >= ambience::GuiSurround::kDelay0 && k < ambience::GuiSurround::kDelay0 + 6) return SurID::delay[k - ambience::GuiSurround::kDelay0];
            if (k >= ambience::GuiSurround::kWidth0 && k < ambience::GuiSurround::kWidth0 + 6) return SurID::width[k - ambience::GuiSurround::kWidth0];
            return nullptr;
    }
}

constexpr int kEarlyLate = ambience::GuiParams::kEarlyLate;
constexpr int kEarly = 40, kLate = 41;
// linear in dB down to -20 dB, the very end turns the other side off
constexpr double kBalanceRangeDb = 20.0;
constexpr double kBalanceOffAt = 0.999;

float meterPos (double peak)
{
    static const double bp[9] = { -60, -48, -24, -12, -6, -3, 0, 3, 6 };
    const double db = 20.0 * std::log10 (std::max (peak, 1e-9));
    if (db <= bp[0]) return 0.0f;
    if (db >= bp[8]) return 1.0f;
    for (int i = 0; i < 8; ++i)
        if (db <= bp[i + 1]) return (float) ((i + (db - bp[i]) / (bp[i + 1] - bp[i])) / 8.0);
    return 1.0f;
}

String dbText (double db) { return String (std::abs (db), 1) + " dB"; }
}

SublimeEditor::SublimeEditor (SublimeProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    for (int k = 0; k < ambience::GuiParams::kCount; ++k)
        if (const char* id = idOf (k))
            params[(size_t) k] = proc.getAPVTS().getParameter (id);
    buildBank();
    gui = std::make_unique<ambience::HexGui> (bank, *this);
    gui->setProgram (std::min (bank.numPrograms - 1, proc.getCurrentProgram()));
    gui->setLock (proc.getShared().isKept (ParamGroup::Output));
    lastLock = gui->locked();
    if (! bank.ready) gui->openSetup();
    ambience::loadGuiFonts (gfx);
    gui->restoreView (proc.window.view.load());
    const double scale = proc.window.scale.load() > 0.0 ? jlimit (0.5, 3.0, proc.window.scale.load()) : 1.0;
    applyConstraints();
    corner = std::make_unique<Corner> (*this, [this] { proc.window.scale = getWidth() / (double) gui->designWidth(); });
    setSize (roundToInt (gui->designWidth() * scale), roundToInt (gui->designHeight() * scale));
    setWantsKeyboardFocus (false);
    proc.setMetersShown (true);
    startTimerHz (30);
}

SublimeEditor::~SublimeEditor()
{
    stopTimer();
    proc.setMetersShown (false);
    PopupMenu::dismissAllActiveMenus();
}

void SublimeEditor::buildBank()
{
    names.clear();
    cats.clear();
    catPtrs.clear();
    programs.clear();
    const auto& lib = proc.library();
    shownLibrary = &lib;
    const auto categories = lib.getCategories();
    cats.push_back ("All");
    for (const auto& c : categories) cats.push_back (c.toStdString());
    const auto& progs = lib.getPrograms();
    names.reserve (progs.size() + 1);
    for (const auto& pr : progs)
    {
        names.push_back ((String (pr.number).paddedLeft ('0', 2) + " " + pr.name).toStdString());
    }
    if (names.empty())
    {
        cats.push_back ("Start");
        names.push_back ("No programs");
    }
    for (const auto& c : cats) catPtrs.push_back (c.c_str());
    programs.resize (names.size());
    for (size_t i = 0; i < names.size(); ++i)
    {
        programs[i].name = names[i].c_str();
        programs[i].cat = 1;
        if (i < progs.size())
            programs[i].cat = 1 + std::max (0, categories.indexOf (progs[i].category));
    }
    static const char* const setNames[] = { "Sublime7" };
    bank.programs = programs.data();
    bank.numPrograms = (int) programs.size();
    bank.cats = catPtrs.data();
    bank.numCats = (int) catPtrs.size();
    bank.title = &ambience::sublimeTitle();
    bank.ready = ! progs.empty();
    bank.variant = 2;
    bank.numParams = 0;
    bank.numSets = 1;
    bank.setNames = setNames;
    bank.catSet = nullptr;
}

void SublimeEditor::applyConstraints()
{
    const double w = gui->designWidth(), h = gui->designHeight();
    setResizeLimits ((int) (w * 0.5), (int) (h * 0.5), (int) (w * 3), (int) (h * 3));
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (w / h);
    setResizable (false, false);
}

void SublimeEditor::paint (Graphics& g)
{
    const double ps = std::max (1.0, (double) g.getInternalContext().getPhysicalPixelScaleFactor());
    if (std::abs (ps - pixScale) > 1e-3) pixScale = ps;
    const int w = std::max (1, (int) std::lround (getWidth() * pixScale)), h = std::max (1, (int) std::lround (getHeight() * pixScale));
    gui->draw (gfx, w, h);
    if (image.getWidth() != w || image.getHeight() != h) image = Image (Image::ARGB, w, h, false);
    {
        Image::BitmapData bd (image, Image::BitmapData::writeOnly);
        const uint32_t* src = gfx.pixels();
        for (int y = 0; y < h; ++y)
        {
            auto* row = reinterpret_cast<uint32_t*> (bd.getLinePointer (y));
            for (int x = 0; x < w; ++x) row[x] = src[(size_t) y * (size_t) w + (size_t) x] | 0xff000000u;
        }
    }
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    g.drawImage (image, Rectangle<float> (0, 0, (float) getWidth(), (float) getHeight()));
}

void SublimeEditor::resized()
{
    if (corner != nullptr) corner->place (getWidth() / (double) gui->designWidth());
    repaint();
}

void SublimeEditor::feed (const MouseEvent& e, bool left, double wheel)
{
    in.mouseX = e.position.x * pixScale;
    in.mouseY = e.position.y * pixScale;
    in.left = left;
    in.ctrl = e.mods.isCtrlDown() || e.mods.isCommandDown();
    in.wheel = wheel;
    in.now = Time::getMillisecondCounterHiRes() * 0.001;
    dragSource = &const_cast<MouseInputSource&> (e.source);
    if (gui->update (in)) repaint();
    in.wheel = 0;
}

void SublimeEditor::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        in.right = true;
        feed (e, false, 0);
        in.right = false;
        return;
    }
    if (e.mods.isLeftButtonDown()) feed (e, true, 0);
}
void SublimeEditor::mouseUp (const MouseEvent& e) { feed (e, false, 0); }
void SublimeEditor::mouseDrag (const MouseEvent& e) { feed (e, e.mods.isLeftButtonDown(), 0); }
void SublimeEditor::mouseMove (const MouseEvent& e) { feed (e, false, 0); }
void SublimeEditor::mouseExit (const MouseEvent&)
{
    if (in.left) return;
    in.mouseX = -1000;
    in.mouseY = -1000;
    if (gui->update (in)) repaint();
}
void SublimeEditor::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    feed (e, e.mods.isLeftButtonDown(), w.deltaY > 0 ? 1.0 : (w.deltaY < 0 ? -1.0 : 0.0));
}

RangedAudioParameter* SublimeEditor::at (int k) const
{
    return k >= 0 && k < ambience::GuiParams::kCount ? params[(size_t) k] : nullptr;
}

double SublimeEditor::balance() const
{
    const double early = at (kEarly)->convertFrom0to1 (at (kEarly)->getValue());
    const double late = at (kLate)->convertFrom0to1 (at (kLate)->getValue());
    return jlimit (-1.0, 1.0, (std::min (0.0, late) - std::min (0.0, early)) / kBalanceRangeDb);
}

float SublimeEditor::param (int k) const
{
    if (k >= ambience::GuiMeters::kBase) return k - ambience::GuiMeters::kBase < ambience::GuiMeters::kNum ? meters[(size_t) (k - ambience::GuiMeters::kBase)] : 0.0f;
    if (k == kEarlyLate) return (float) (0.5 * (1.0 + balance()));
    if (auto* p = at (k)) return p->getValue();
    return 0.0f;
}

void SublimeEditor::beginEdit (int k)
{
    if (k == kEarlyLate) { at (kEarly)->beginChangeGesture(); at (kLate)->beginChangeGesture(); return; }
    if (auto* p = at (k)) p->beginChangeGesture();
    switchOnEqFor (k);
}

/** Moving a Master EQ control switches its band and the Master EQ on, so the change is heard
    at once; automation and preset recall leave the switches alone. */
void SublimeEditor::switchOnEqFor (int k)
{
    int band = -1;
    if (k == 49) band = 48;                       // Lo Cut
    else if (k >= 52 && k <= 54) band = 50;       // Low band
    else if (k >= 56 && k <= 58) band = 55;       // Mid band
    else if (k >= 61 && k <= 63) band = 59;       // High band
    else if (k == 65) band = 64;                  // Hi Cut
    if (band < 0) return;
    for (int s : { band, 47 })
        if (auto* p = at (s); p != nullptr && p->getValue() < 0.5f)
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (1.0f);
            p->endChangeGesture();
        }
}

void SublimeEditor::setParam (int k, float v)
{
    if (k == kEarlyLate)
    {
        const double b = 2.0 * jlimit (0.0f, 1.0f, v) - 1.0;
        const auto side = [] (double x) { return x >= kBalanceOffAt ? (double) kLevelOffDb : -x * kBalanceRangeDb; };
        const double earlyDb = b > 0 ? side (b) : 0.0, lateDb = b < 0 ? side (-b) : 0.0;
        for (auto [pk, db] : { std::pair { kEarly, earlyDb }, std::pair { kLate, lateDb } })
        {
            auto* p = at (pk);
            const float nv = p->convertTo0to1 ((float) db);
            if (p->getValue() != nv) p->setValueNotifyingHost (nv);
        }
        return;
    }
    if (auto* p = at (k)) p->setValueNotifyingHost (v);
}

void SublimeEditor::endEdit (int k)
{
    if (k == kEarlyLate) { at (kEarly)->endChangeGesture(); at (kLate)->endChangeGesture(); return; }
    if (auto* p = at (k)) p->endChangeGesture();
}

std::string SublimeEditor::valueText (int k, double v) const
{
    if (k == kEarlyLate)
    {
        const double b = 2.0 * v - 1.0;
        if (proc.factoryFor (proc.getPresetId()) != nullptr)
        {
            // shown as early / reverb level, 20 = full, 0 = off
            const double early = b > 0 ? -b * kBalanceRangeDb : 0.0, late = b < 0 ? b * kBalanceRangeDb : 0.0;
            auto twenty = [] (double db) { return jlimit (0, 20, roundToInt (20.0 + db)); };
            return (String (twenty (early)) + "/" + String (twenty (late))).toStdString();
        }
        if (std::abs (b) < 0.002) return "As Recorded";
        if (b <= -0.999) return "Early Only";
        if (b >= 0.999) return "Late Only";
        return ((b < 0 ? "Late -" : "Early -") + dbText (std::abs (b) * kBalanceRangeDb)).toStdString();
    }
    auto* p = at (k);
    if (p == nullptr) return {};
    if (auto* c = dynamic_cast<AudioParameterChoice*> (p))
    {
        const int i = jlimit (0, c->choices.size() - 1, roundToInt (v * (c->choices.size() - 1)));
        return c->choices[i].upToFirstOccurrenceOf (" (", false, false).toStdString();
    }
    return p->getText ((float) v, 0).toStdString();
}

float SublimeEditor::defaultValue (int k) const
{
    // a double-click returns to the program's factory setting where it has one
    if (k == kEarlyLate)
    {
        const float early = proc.factoryValue (ParamID::early), late = proc.factoryValue (ParamID::late);
        if (std::isnan (early) || std::isnan (late)) return 0.5f;
        return (float) (0.5 * (1.0 + jlimit (-1.0, 1.0, (std::min (0.0f, late) - std::min (0.0f, early)) / kBalanceRangeDb)));
    }
    auto* p = at (k);
    if (p == nullptr) return 0.0f;
    if (const float f = proc.factoryValue (p->paramID); ! std::isnan (f))
        return p->convertTo0to1 (f);
    if (k == 2)
    {
        const float native = proc.getStatus().nativeRT;
        if (native > 0.0f) return p->convertTo0to1 (jlimit (0.2f, 30.0f, native));
    }
    return p->getDefaultValue();
}

double SublimeEditor::centre (int k) const
{
    if (k == kEarlyLate) return 0.5;
    switch (k)
    {
        case 32: case 39: case 40: case 41: case 53: case 57: case 62:
        case 82: case 83: case 84: case 85: case 86: case 87:
            if (auto* p = at (k)) return p->convertTo0to1 (0.0f);
            return 0.0;
        case 4: case 6:
            if (auto* p = at (k)) return p->convertTo0to1 (1.0f);
            return 0.0;
        default: return 0.0;
    }
}

std::vector<std::string> SublimeEditor::choiceNames (int k) const
{
    std::vector<std::string> out;
    if (auto* c = dynamic_cast<AudioParameterChoice*> (at (k)))
        for (const auto& s : c->choices) out.push_back (s.toStdString());
    return out;
}

void SublimeEditor::setupAction (int action)
{
    namespace A = ambience::SetupAction;
    if (action == A::kOpenWebsite) URL ("https://chmaha.github.io/sublime7/").launchInDefaultBrowser();
    else if (action == A::kOpenSource) URL ("https://github.com/chmaha/sublime7").launchInDefaultBrowser();
    else if (action == A::kOpenReleases) URL (PackDownload::kPage).launchInDefaultBrowser();
    else if (action == A::kGetCaptures) URL (CapturesInstaller::kFile).launchInDefaultBrowser();
    else if (action == A::kCapturesPage) URL (CapturesInstaller::kPage).launchInDefaultBrowser();
    else if (action == A::kUnpack) proc.getShared().unpackCaptures (archive);
    else if (action == A::kStopUnpacking) proc.getShared().getInstaller().cancel();
    else if (action == A::kUseVapor || action == A::kUseCaptures) proc.getShared().setSource (action == A::kUseVapor ? Source::Vapor7 : Source::Captures);
    else if (action == A::kRemoveVapor || action == A::kRemoveCaptures) removeSet (action == A::kRemoveVapor ? Source::Vapor7 : Source::Captures);
    else if (action == A::kDownloadPack) proc.getShared().downloadPack();
    else if (action == A::kStopDownload) proc.getShared().getDownload().stop();
    else if (action == A::kOpenFolder)
    {
        const auto file = proc.getShared().getPlayingFile();
        const auto folder = Shared::userFolder();
        if (file.exists()) file.revealToUser();
        else if (folder.createDirectory()) folder.revealToUser();
        else showProblem ("Cannot open " + folder.getFullPathName() + ".");
    }
    else if (action == A::kChooseVapor || action == A::kChooseCaptures)
    {
        const bool vapor = action == A::kChooseVapor;
        const auto downloads = File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads");
        chooser = std::make_unique<FileChooser> (vapor ? "Choose the Vapor7 IR pack" : "Choose the archive with the LiquidSonics captures", downloads,
                                                 vapor ? "*.irpack;*.irdata" : "*.7z;*.zip");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [safe = Component::SafePointer<SublimeEditor> (this)] (const FileChooser& fc) {
            if (safe != nullptr && fc.getResult() != File()) safe->addFromFile (fc.getResult());
        });
    }
}

void SublimeEditor::removeSet (Source source)
{
    const auto files = proc.getShared().filesOf (source);
    const bool vapor = source == Source::Vapor7;
    String text = String ("Remove ") + (vapor ? "Vapor7" : "the LiquidSonics captures") + " from this computer? This goes to the trash:";
    for (const auto& f : files) text << "\n" << f.getFullPathName();
    if (! proc.getShared().has (vapor ? Source::Captures : Source::Vapor7)) text << "\n\nSublime7 then has no programs, and you hear the dry signal only.";
    AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, kPluginName, text, "Remove", "Keep", this,
                                  ModalCallbackFunction::create ([safe = Component::SafePointer<SublimeEditor> (this), source] (int answer) {
                                      if (safe != nullptr && answer == 1) safe->showProblem (safe->proc.getShared().remove (source));
                                  }));
}

void SublimeEditor::presetAction (bool save)
{
    const auto folder = SublimeProcessor::presetFolder();
    const String ext = SublimeProcessor::kPresetExtension;
    const auto name = File::createLegalFileName (proc.getStatus().presetName) + ext;
    chooser = std::make_unique<FileChooser> (save ? "Save preset" : "Load preset", save ? folder.getChildFile (name) : folder, "*" + ext);
    if (save) folder.createDirectory();
    const int flags = FileBrowserComponent::canSelectFiles
                      | (save ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting : FileBrowserComponent::openMode);
    chooser->launchAsync (flags, [safe = Component::SafePointer<SublimeEditor> (this), save, ext] (const FileChooser& fc) {
        auto file = fc.getResult();
        if (safe == nullptr || file == File()) return;
        if (save && ! file.hasFileExtension (ext)) file = File (file.getFullPathName() + ext).getNonexistentSibling();
        const auto message = save ? safe->proc.savePreset (file) : safe->proc.loadPreset (file);
        if (message.isNotEmpty())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, kPluginName, message, "OK", safe.getComponent());
    });
}

ambience::SetState SublimeEditor::setState (int set) const
{
    auto& shared = proc.getShared();
    const auto source = set == 0 ? Source::Vapor7 : Source::Captures;
    ambience::SetState s;
    s.present = shared.has (source);
    s.playing = s.present && shared.getSource() == source;
    if (source == Source::Captures)
    {
        using Phase = CapturesInstaller::Phase;
        auto& installer = shared.getInstaller();
        const auto phase = installer.getPhase();
        s.busy = installer.isBusy() && ! s.present;
        s.canStop = s.busy && phase == Phase::Unpacking;
        s.archive = archive.existsAsFile();
        if (s.present) s.file = shared.filePlayedFrom (source).getFullPathName().toStdString();
        else if (phase == Phase::Failed) s.problem = installer.getMessage().toStdString();
        if (! s.busy) return s;
        const int done = installer.getDone(), total = installer.getTotal();
        s.part = total > 0 ? (double) done / total : 0.0;
        s.progress = phase == Phase::Unpacking ? (String (done) + " of " + String (total) + " files").toStdString() : "Checking the archive ...";
        return s;
    }

    using Phase = PackDownload::Phase;
    auto& download = shared.getDownload();
    const auto phase = download.getPhase();
    const auto vapor = shared.getVaporBank();
    const auto pack = vapor != nullptr ? vapor->getPack() : nullptr;
    s.older = s.present && pack == nullptr;
    s.busy = phase == Phase::Downloading || phase == Phase::Checking;
    s.canStop = phase == Phase::Downloading;
    if (s.present && ! s.older) { s.busy = s.canStop = false; s.file = pack->getFile().getFullPathName().toStdString(); return s; }
    s.started = ! s.busy && PackDownload::unfinished (Shared::packTarget()).existsAsFile();
    if (phase == Phase::Failed) s.problem = download.getMessage().toStdString();
    else if (vapor != nullptr && vapor->packIsOutdated()) s.problem = "Your IR pack was made from other Vapor7 data, so it is not used. Download it again for faster loading.";
    else if (! s.present && ! s.busy)
        if (const auto problem = shared.getVaporError(); problem.isNotEmpty() && ! problem.startsWith ("Sublime7 has no")) s.problem = problem.toStdString();
    const auto done = s.started ? PackDownload::unfinished (Shared::packTarget()).getSize() : download.getDone(), total = download.getTotal();
    s.part = phase == Phase::Checking ? 1.0 : total > 0 ? (double) done / (double) total : 0.0;
    auto progress = String (done / 1000000) + " of " + String (total / 1000000) + " MB";
    if (s.started) progress = "Stopped at " + progress;
    else if (phase == Phase::Checking) progress = "Checking the file ...";
    else if (const int left = download.getSecondsLeft(); left >= 0)
        progress << ", " << (left < 60 ? String ("under a minute left") : left < 90 ? String ("about a minute left")
                             : left < 5400 ? "about " + String ((left + 30) / 60) + " min left" : "about " + String (left / 3600.0, 1) + " hours left");
    s.progress = progress.toStdString();
    return s;
}

void SublimeEditor::showProblem (const String& message)
{
    if (message.isNotEmpty())
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, kPluginName, message, "OK", this);
}

void SublimeEditor::addFromFile (const File& f)
{
    auto& shared = proc.getShared();
    if (CapturesInstaller::isArchive (f)) shared.unpackCaptures (f);
    else showProblem (f.isDirectory() ? shared.addCaptures (f) : shared.addVapor (f));
    if (&proc.library() != shownLibrary) refreshBank();
    repaint();
}

bool SublimeEditor::isInterestedInFileDrag (const StringArray& files)
{
    return files.size() == 1 && (File (files[0]).hasFileExtension ("irdata;irpack;7z;zip") || File (files[0]).isDirectory());
}

void SublimeEditor::filesDropped (const StringArray& files, int, int)
{
    if (isInterestedInFileDrag (files)) addFromFile (File (files[0]));
}

bool SublimeEditor::option (int which) const
{
    using namespace ambience::GuiOptions;
    if (which == kLowCpu) return proc.isLowCpu();
    if (which == kLargeBlocks) return proc.isLargeBlocks();
    if (which == kWeaveSmooth) return ! proc.isWeaveFast();
    if (which == kWeaveFast) return proc.isWeaveFast();
    if (which == kHalfRate) return proc.isUnderSampling();
    if (which == kLight) return proc.getShared().isLightTheme();
    if (which == kFromVapor || which == kFromCaptures) return proc.getShared().hasPrograms() && proc.getShared().getSource() == (which == kFromVapor ? Source::Vapor7 : Source::Captures);
    if (which == kHasVapor || which == kHasCaptures) return proc.getShared().has (which == kHasVapor ? Source::Vapor7 : Source::Captures);
    if (which == kStartCurrent) return proc.getShared().getStartProgramId() == proc.getPresetId();
    if (which == kStartBuiltIn) return proc.getShared().getStartProgramId().isEmpty();
    if (which == kWet) return proc.getShared().isWetByDefault();
    if (which >= kColour0 && which <= kColour0 + ambience::AmbienceGui::kNumAccents) return proc.getShared().getColour() == which - kColour0;
    const int g = which - kKeep0;
    return g >= 0 && g < kNumParamGroups && proc.getShared().isKept ((ParamGroup) g);
}

void SublimeEditor::setOption (int which, bool on)
{
    using namespace ambience::GuiOptions;
    if (which == kLowCpu) proc.setLowCpu (on);
    else if (which == kLargeBlocks) proc.setLargeBlock (on ? SublimeProcessor::kLargeBlock : 0);
    else if (which == kWeaveSmooth) proc.setWeaveFast (! on);
    else if (which == kWeaveFast) proc.setWeaveFast (on);
    else if (which == kHalfRate) proc.setUnderSampling (on);
    else if (which == kLight) proc.getShared().setLightTheme (on);
    else if (which == kFromVapor || which == kFromCaptures) proc.getShared().setSource (which == kFromVapor ? Source::Vapor7 : Source::Captures);
    else if (which >= kColour0 && which <= kColour0 + ambience::AmbienceGui::kNumAccents) proc.getShared().setColour (which - kColour0);
    else if (which == kStartCurrent) proc.getShared().setStartProgramId (proc.getPresetId());
    else if (which == kStartBuiltIn) proc.getShared().setStartProgramId ({});
    else if (which == kWet) proc.getShared().setWetByDefault (on);
    else if (const int g = which - kKeep0; g >= 0 && g < kNumParamGroups)
    {
        auto& shared = proc.getShared();
        const auto bit = groupBit ((ParamGroup) g);
        shared.setKeptGroups (on ? (shared.getKeptGroups() | bit) : (shared.getKeptGroups() & ~bit));
    }
    repaint();
}

void SublimeEditor::programChanged (int p)
{
    if (proc.library().getPrograms().empty()) return;
    proc.setCurrentProgram (p);
}

void SublimeEditor::refreshBank()
{
    const bool was = bank.ready;
    buildBank();
    if (bank.ready && ! was) gui->closeSetup();
    if (was && ! bank.ready) gui->openSetup();
    gui->bankChanged();
    gui->setProgram (std::min (bank.numPrograms - 1, proc.getCurrentProgram()));
    repaint();
}

void SublimeEditor::lockChanged (bool on)
{
    setOption (ambience::GuiOptions::kKeep0 + (int) ParamGroup::Output, on);
    lastLock = on;
}

double SublimeEditor::sampleRate() const { return proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0; }

void SublimeEditor::setCursorHidden (bool hidden)
{
    if (dragSource == nullptr) return;
    if (hidden)
    {
        hiddenAt = dragSource->getScreenPosition();
        cursorHidden = true;
        dragSource->enableUnboundedMouseMovement (true, false);
        return;
    }
    dragSource->enableUnboundedMouseMovement (false, false);
    if (cursorHidden) dragSource->setScreenPosition (hiddenAt);
    cursorHidden = false;
}

void SublimeEditor::requestSize (int w, int h)
{
    const double s = getWidth() / (double) gui->designWidth();
    applyConstraints();
    setSize ((int) std::lround (w * s), (int) std::lround (h * s));
}

void SublimeEditor::timerCallback()
{
    if (gui->wantsTimer())
    {
        in.now = Time::getMillisecondCounterHiRes() * 0.001;
        in.wheel = 0;
        if (gui->update (in)) repaint();
    }
    proc.window.view = gui->view();
    bool dirty = false;
    {
        const double rel = std::exp (-(1.0 / 30.0) / 0.35);
        namespace M = ambience::GuiMeters;
        double peaks[M::kMask] = {
            std::max (proc.inMeterL.take(), proc.inMeterR.take()), std::max (proc.outMeterL.take(), proc.outMeterR.take()),
            proc.earlyMeter.take(), proc.lateMeter.take(), proc.vlfMeter.take() };
        for (int r = 0; r < 6; ++r)
        {
            peaks[M::kOutRow0 + r] = proc.outRowMeter[(size_t) r].take();
            peaks[M::kInRow0 + r] = proc.inRowMeter[(size_t) r].take();
        }
        const float gr = proc.takeDuckReductionDb() / 30.0f;
        meters[M::kGr] = gr > 1e-3f ? std::min (1.0f, std::max (gr, (float) (meters[M::kGr] * rel))) : meters[M::kGr] * (float) rel;
        if (meters[M::kGr] < 1e-3f) meters[M::kGr] = 0.0f;
        meters[M::kMask] = (float) proc.rowMask.load();
        meters[M::kChannels] = (float) proc.outputChannels.load();
        for (int m = 0; m < M::kMask; ++m)
        {
            const float t = meterPos (peaks[m]), cur = meters[(size_t) m];
            meters[(size_t) m] = t > cur ? t : (float) (cur * rel + t * (1.0 - rel));
            if (meters[(size_t) m] < 1e-4f) meters[(size_t) m] = 0.0f;
        }
    }
    if (&proc.library() != shownLibrary) refreshBank();
    if ((! bank.ready || gui->setupShown()) && Time::getMillisecondCounter() - lookedAt > 2000)
    {
        proc.getShared().lookAgain();
        archive = proc.getShared().findArchive();
        lookedAt = Time::getMillisecondCounter();
    }
    if (bank.numPrograms > 0)
    {
        const int idx = std::min (bank.numPrograms - 1, proc.getCurrentProgram());
        if (idx != gui->program()) { gui->setProgram (idx); dirty = true; }
    }
    if (const bool light = proc.getShared().isLightTheme(); light != lastLight) { lastLight = light; dirty = true; }
    if (const int colour = proc.getShared().getColour(); colour != lastColour) { lastColour = colour; dirty = true; }
    const bool lockNow = proc.getShared().isKept (ParamGroup::Output);
    if (lockNow != lastLock || lockNow != gui->locked())
    {
        lastLock = lockNow;
        gui->setLock (lockNow);
        dirty = true;
    }
    for (int k = 0; k < (int) lastSeen.size(); ++k)
    {
        const float v = param (k);
        if (v != lastSeen[(size_t) k]) { lastSeen[(size_t) k] = v; dirty = true; }
    }
    if (dirty) repaint();
}

bool SublimeEditor::showMenu (const std::vector<ambience::MenuItem>& items, double x, double y, double w, double h,
                              std::function<void (int)> done)
{
    uint32_t bg, fg, hiBg, hiFg, head;
    gui->menuColours (bg, fg, hiBg, hiFg, head);
    menuLook.setColour (PopupMenu::backgroundColourId, Colour (bg));
    menuLook.setColour (PopupMenu::textColourId, Colour (fg));
    menuLook.setColour (PopupMenu::highlightedBackgroundColourId, Colour (hiBg));
    menuLook.setColour (PopupMenu::highlightedTextColourId, Colour (hiFg));
    menuLook.setColour (PopupMenu::headerTextColourId, Colour (head));
    std::function<PopupMenu (const std::vector<ambience::MenuItem>&)> build = [&] (const std::vector<ambience::MenuItem>& list) {
        PopupMenu m;
        m.setLookAndFeel (&menuLook);
        for (const auto& it : list)
        {
            if (it.newColumn) m.addColumnBreak();
            if (it.header) m.addSectionHeader (it.text);
            else if (! it.children.empty()) m.addSubMenu (it.text, build (it.children));
            else m.addItem (it.id, it.text, true, it.checked);
        }
        return m;
    };
    auto m = build (items);
    x /= pixScale; y /= pixScale; w /= pixScale; h /= pixScale;
    const auto area = localAreaToGlobal (Rectangle<int> ((int) x, (int) y, std::max (1, (int) w), std::max (1, (int) h)));
    Component::SafePointer<SublimeEditor> self (this);
    m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (area).withMinimumWidth ((int) w)
                         .withPreferredPopupDirection (PopupMenu::Options::PopupDirection::downwards),
                     [self, done] (int id) {
                         if (self == nullptr) return;
                         if (done) done (id);
                         self->repaint();
                     });
    return true;
}
}
