// Sublime7 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace sublime
{
class Corner : public juce::ResizableCornerComponent
{
public:
    Corner (juce::AudioProcessorEditor& e, std::function<void()> whenResized)
        : ResizableCornerComponent (&e, e.getConstrainer()), editor (e), resizedByUser (std::move (whenResized))
    {
        setAlwaysOnTop (true);
        editor.addAndMakeVisible (this);
    }

    void place (double scale)
    {
        const int size = juce::jlimit (10, 28, juce::roundToInt (16.0 * scale));
        setBounds (editor.getWidth() - size, editor.getHeight() - size, size, size);
    }

    void paint (juce::Graphics& g) override
    {
        const auto s = (float) getWidth();
        g.setColour (juce::Colour (0xff9a9aa2).withAlpha (isMouseOverOrDragging() ? 1.0f : 0.5f));
        for (const float at : { 0.25f, 0.5f, 0.75f }) g.drawLine (s * at, s * 0.94f, s * 0.94f, s * at, std::max (1.0f, s * 0.07f));
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        ResizableCornerComponent::mouseDrag (e);
        resizedByUser();
    }

private:
    juce::AudioProcessorEditor& editor;
    std::function<void()> resizedByUser;
};
}
