// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "CapturesInstaller.h"
#include "sublime/Library.h"

using namespace juce;

namespace sublime
{
namespace
{
struct Tool
{
    String path;
    bool sevenZip;
};

Array<Tool> tools()
{
    Array<Tool> t;
   #if JUCE_WINDOWS
    for (const auto* env : { "ProgramFiles", "ProgramW6432", "ProgramFiles(x86)" })
        if (const auto dir = SystemStats::getEnvironmentVariable (env, {}); dir.isNotEmpty())
            if (const auto exe = File (dir).getChildFile ("7-Zip").getChildFile ("7z.exe"); exe.existsAsFile())
                t.add ({ exe.getFullPathName(), true });
    t.add ({ File::getSpecialLocation (File::windowsSystemDirectory).getChildFile ("tar.exe").getFullPathName(), false });
   #elif JUCE_MAC
    for (const auto* p : { "/opt/homebrew/bin/7zz", "/usr/local/bin/7zz", "/opt/homebrew/bin/7z", "/usr/local/bin/7z" })
        if (File (p).existsAsFile()) t.add ({ p, true });
    t.add ({ "/usr/bin/tar", false });
   #else
    for (const auto* p : { "7zz", "7z", "7za" }) t.add ({ p, true });
    t.add ({ "bsdtar", false });
   #endif
    return t;
}

StringArray listCommand (const Tool& t, const File& archive)
{
    if (t.sevenZip) return { t.path, "l", "-ba", archive.getFullPathName() };
    return { t.path, "-tf", archive.getFullPathName() };
}

StringArray unpackCommand (const Tool& t, const File& archive, const File& into)
{
    if (t.sevenZip) return { t.path, "x", "-y", "-bb1", "-bsp0", "-o" + into.getFullPathName(), archive.getFullPathName() };
    return { t.path, "-xvf", archive.getFullPathName(), "-C", into.getFullPathName() };
}

String sizeText (int64 bytes)
{
    return String ((double) bytes / 1.0e9, 1) + " GB";
}

const char* const kNoTool = "No program that opens 7z archives was found. Install 7-Zip, or unpack the archive yourself and choose the folder.";
}

CapturesInstaller::CapturesInstaller() : Thread ("Sublime7 captures") {}

CapturesInstaller::~CapturesInstaller()
{
    stopThread (10000);
}

File CapturesInstaller::installFolder()
{
   #if JUCE_WINDOWS
    const auto local = SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    const auto base = local.isNotEmpty() ? File (local) : File::getSpecialLocation (File::userApplicationDataDirectory);
   #elif JUCE_MAC
    const auto base = File ("~/Library/Application Support");
   #else
    const auto xdg = SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    const auto base = xdg.isNotEmpty() ? File (xdg) : File ("~/.local/share");
   #endif
    return base.getChildFile ("Sublime7");
}

File CapturesInstaller::findArchive()
{
    const auto home = File::getSpecialLocation (File::userHomeDirectory);
    File best;
    for (const auto& dir : { home.getChildFile ("Downloads"), File::getSpecialLocation (File::userDesktopDirectory),
                             File::getSpecialLocation (File::userDocumentsDirectory) })
    {
        if (! dir.isDirectory()) continue;
        for (const auto& e : RangedDirectoryIterator (dir, false, "*Bricasti*Fusion-IR*.7z;*Bricasti*Fusion-IR*.zip", File::findFiles))
        {
            const auto f = e.getFile();
            if (f.getSize() < 1000000000) continue;
            if (best == File() || f.getLastModificationTime() > best.getLastModificationTime()) best = f;
        }
    }
    return best;
}

File CapturesInstaller::findCapturesIn (const File& folder)
{
    if (Library::looksLikeCaptures (folder)) return folder;
    if (! folder.isDirectory()) return {};
    for (const auto& a : RangedDirectoryIterator (folder, false, "*", File::findDirectories))
    {
        if (Library::looksLikeCaptures (a.getFile())) return a.getFile();
        for (const auto& b : RangedDirectoryIterator (a.getFile(), false, "*", File::findDirectories))
            if (Library::looksLikeCaptures (b.getFile())) return b.getFile();
    }
    return {};
}

bool CapturesInstaller::listArchive (const File& file, StringArray& names, String& tool)
{
    names.clear();
    for (const auto& t : tools())
    {
        ChildProcess p;
        if (! p.start (listCommand (t, file), ChildProcess::wantStdOut)) continue;
        const auto out = p.readAllProcessOutput();
        p.waitForProcessToFinish (5000);
        if (p.getExitCode() != 0) continue;
        names = StringArray::fromLines (out);
        names.removeEmptyStrings();
        if (names.isEmpty()) continue;
        tool = t.path;
        return true;
    }
    return false;
}

int CapturesInstaller::countPrograms (const StringArray& names)
{
    int n = 0;
    for (const auto& s : names)
    {
        const auto line = s.trimEnd().replaceCharacter ('\\', '/');
        if (line.endsWithIgnoreCase ("/head-1.flac")) ++n;
    }
    return n;
}

void CapturesInstaller::start (const File& file, const File& dest)
{
    if (isThreadRunning()) return;
    {
        const ScopedLock sl (lock);
        archive = file;
        destination = dest;
        result = File();
        message.clear();
    }
    done = 0;
    total = 0;
    phase = Phase::Checking;
    startThread();
}

void CapturesInstaller::cancel()
{
    signalThreadShouldExit();
}

String CapturesInstaller::getMessage() const
{
    const ScopedLock sl (lock);
    return message;
}

File CapturesInstaller::getResult() const
{
    const ScopedLock sl (lock);
    return result;
}

File CapturesInstaller::getArchive() const
{
    const ScopedLock sl (lock);
    return archive;
}

void CapturesInstaller::fail (const String& m)
{
    {
        const ScopedLock sl (lock);
        message = m;
    }
    phase = Phase::Failed;
}

void CapturesInstaller::run()
{
    File file, dest;
    {
        const ScopedLock sl (lock);
        file = archive;
        dest = destination;
    }
    if (! file.existsAsFile()) { fail ("The archive was not found."); return; }

    StringArray names;
    String tool;
    if (! listArchive (file, names, tool))
    {
        fail (file.hasFileExtension ("7z") ? kNoTool : "The archive could not be opened.");
        return;
    }
    const int programs = countPrograms (names);
    if (programs < 100) { fail ("This archive does not hold the LiquidSonics Bricasti M7 captures."); return; }
    int files = 0;
    for (const auto& s : names)
        if (s.trimEnd().endsWithIgnoreCase (".flac")) ++files;
    total = files;

    if (! dest.createDirectory()) { fail ("Could not create " + dest.getFullPathName() + "."); return; }
    const int64 needed = file.getSize() + file.getSize() / 7;
    if (dest.getBytesFreeOnVolume() < needed)
    {
        fail ("Not enough free space: about " + sizeText (needed) + " is needed in " + dest.getFullPathName() + ".");
        return;
    }

    const auto temp = dest.getChildFile (".ls-unpacking");
    temp.deleteRecursively();
    temp.createDirectory();
    phase = Phase::Unpacking;
    if (! unpack (temp, tool))
    {
        temp.deleteRecursively();
        return;
    }

    const auto found = findCapturesIn (temp);
    if (found == File()) { temp.deleteRecursively(); fail ("The unpacked files do not hold the LiquidSonics captures."); return; }
    auto top = found;
    while (top.getParentDirectory() != temp && top != temp) top = top.getParentDirectory();
    File target;
    if (top == temp)
    {
        target = dest.getNonexistentChildFile ("LiquidSonics Bricasti M7 Fusion-IR Sources", {}, false);
        temp.moveFileTo (target);
    }
    else
    {
        target = dest.getChildFile (top.getFileName());
        if (target.exists()) target = dest.getNonexistentChildFile (top.getFileName(), {}, false);
        if (! top.moveFileTo (target)) { temp.deleteRecursively(); fail ("Could not move the captures into " + dest.getFullPathName() + "."); return; }
        temp.deleteRecursively();
    }
    const auto captures = findCapturesIn (target);
    if (captures == File()) { fail ("The unpacked files do not hold the LiquidSonics captures."); return; }
    {
        const ScopedLock sl (lock);
        result = captures;
        message = String (programs) + " programs added.";
    }
    phase = Phase::Done;
}

bool CapturesInstaller::unpack (const File& into, const String& tool)
{
    File file;
    {
        const ScopedLock sl (lock);
        file = archive;
    }
    for (const auto& t : tools())
    {
        if (t.path != tool) continue;
        ChildProcess p;
        if (! p.start (unpackCommand (t, file, into), ChildProcess::wantStdOut | ChildProcess::wantStdErr)) continue;
        String pending;
        char buffer[4096];
        int count = 0;
        for (;;)
        {
            if (threadShouldExit())
            {
                p.kill();
                p.waitForProcessToFinish (5000);
                fail ("Cancelled.");
                return false;
            }
            const int n = p.readProcessOutput (buffer, (int) sizeof (buffer));
            if (n <= 0)
            {
                if (! p.isRunning()) break;
                Thread::sleep (20);
                continue;
            }
            pending += String::fromUTF8 (buffer, n);
            const int cut = pending.lastIndexOfChar ('\n');
            if (cut < 0) continue;
            for (const auto& line : StringArray::fromLines (pending.substring (0, cut)))
                if (line.trimEnd().endsWithIgnoreCase (".flac")) ++count;
            pending = pending.substring (cut + 1);
            done = std::min (count, total.load());
        }
        p.waitForProcessToFinish (10000);
        if (p.getExitCode() != 0)
        {
            fail ("Unpacking failed: " + File (t.path).getFileName() + " stopped with code " + String ((int) p.getExitCode()) + ".");
            return false;
        }
        done = total.load();
        return true;
    }
    fail (kNoTool);
    return false;
}
}
