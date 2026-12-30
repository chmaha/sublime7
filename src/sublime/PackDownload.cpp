// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#include "PackDownload.h"
#include "VaporPack.h"

using namespace juce;

namespace sublime
{
namespace
{
constexpr int kChunk = 1 << 18, kTries = 4;

String address()
{
    const auto env = SystemStats::getEnvironmentVariable ("SUBLIME7_PACK_URL", {});
    return env.isNotEmpty() ? env : String (PackDownload::kFile);
}
}

void PackDownload::start (const File& to, Finished whenFinished)
{
    if (isThreadRunning()) return;
    target = to;
    finished = std::move (whenFinished);
    done = unfinished (target).getSize();
    total = kUsualBytes;
    secondsLeft = -1;
    finish (Phase::Downloading, {});
    startThread (Priority::low);
}

void PackDownload::stop()
{
    signalThreadShouldExit();
    const ScopedLock sl (streamLock);
    if (active != nullptr) active->cancel();
}

String PackDownload::getMessage() const
{
    const ScopedLock sl (lock);
    return message;
}

void PackDownload::finish (Phase to, const String& text)
{
    {
        const ScopedLock sl (lock);
        message = text;
    }
    phase = to;
}

PackDownload::Result PackDownload::fetch (const File& part)
{
    const auto have = part.getSize();
    WebInputStream web (URL (address()), false);
    web.withConnectionTimeout (15000).withNumRedirectsToFollow (8);
    if (have > 0) web.withExtraHeaders ("Range: bytes=" + String (have) + "-");
    struct Active
    {
        PackDownload& owner;
        Active (PackDownload& o, WebInputStream& w) : owner (o) { const ScopedLock sl (owner.streamLock); owner.active = &w; }
        ~Active() { const ScopedLock sl (owner.streamLock); owner.active = nullptr; }
    } registered { *this, web };
    if (threadShouldExit() || ! web.connect (nullptr)) return Result::Interrupted;

    const int status = web.getStatusCode();
    if (status == 416)
    {
        part.deleteFile();
        return Result::Interrupted;
    }
    if (status != 200 && status != 206) return status >= 500 ? Result::Interrupted : Result::Refused;
    const auto from = status == 206 ? have : (int64) 0;
    const auto length = web.getTotalLength();
    if (length > 0) total = from + length;
    if (part.getParentDirectory().getBytesFreeOnVolume() < total - from) return Result::NoSpace;

    FileOutputStream out (part);
    if (out.failedToOpen() || ! out.setPosition (from) || out.truncate().failed()) return Result::CannotWrite;
    done = from;
    HeapBlock<char> chunk (kChunk);
    const double began = Time::getMillisecondCounterHiRes();
    while (! threadShouldExit())
    {
        const int n = web.read (chunk, kChunk);
        if (n <= 0) break;
        if (! out.write (chunk, (size_t) n)) return Result::CannotWrite;
        done += n;
        const double seconds = (Time::getMillisecondCounterHiRes() - began) * 0.001;
        if (seconds > 2.0) secondsLeft = (int) jmin (1.0e6, seconds * (double) (total - done) / (double) (done - from));
    }
    out.flush();
    if (out.getStatus().failed()) return Result::CannotWrite;
    return length > 0 && done == total ? Result::Complete : Result::Interrupted;
}

void PackDownload::run()
{
    InterProcessLock single ("Sublime7 download");
    if (! single.enter (0)) { finish (Phase::Failed, "Another program is already downloading Vapor7. It appears here when it is ready."); return; }
    const auto folder = target.getParentDirectory();
    if (! folder.createDirectory()) { finish (Phase::Failed, "Cannot write to " + folder.getFullPathName() + "."); return; }

    const auto part = unfinished (target);
    auto result = Result::Interrupted;
    for (int tries = 0; tries < kTries && result == Result::Interrupted; ++tries)
    {
        if (tries > 0) wait (1000 * tries);
        if (threadShouldExit()) break;
        const auto before = part.getSize();
        result = fetch (part);
        secondsLeft = -1;
        if (part.getSize() > before) tries = 0;
    }
    if (threadShouldExit() && result != Result::Complete) { finish (Phase::Stopped, {}); return; }
    switch (result)
    {
        case Result::Complete: break;
        case Result::Interrupted: finish (Phase::Failed, "The connection failed. What has arrived is kept: try again, or use your browser."); return;
        case Result::Refused: finish (Phase::Failed, "The file is not where Sublime7 expects it. Please use your browser."); return;
        case Result::NoSpace: finish (Phase::Failed, "There is not enough free space in " + folder.getFullPathName() + ": Vapor7 needs " + File::descriptionOfSizeInBytes (total) + "."); return;
        case Result::CannotWrite: finish (Phase::Failed, "Cannot write to " + folder.getFullPathName() + ". Is the disk full?"); return;
    }

    phase = Phase::Checking;
    if (const auto problem = VaporPack::check (part); problem.isNotEmpty())
    {
        part.deleteFile();
        finish (Phase::Failed, "The file was damaged on its way. Please download it again.");
        return;
    }
    if (! part.moveFileTo (target)) { finish (Phase::Failed, "Cannot write " + target.getFullPathName() + "."); return; }
    const auto problem = finished (target);
    finish (problem.isEmpty() ? Phase::Done : Phase::Failed, problem);
}
}
