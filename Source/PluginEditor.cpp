#include "PluginEditor.h"
#include "FLPresetImport.h"
#include "FlangerPreset.h"
#include "FLFactoryPresets.h"
#include <charconv>
#include <algorithm>
#include <cmath>

namespace {
constexpr int baseW=720,baseH=500;
juce::Font type(float height,int style=juce::Font::plain) {
    return juce::Font(juce::FontOptions(height,style).withMetricsKind(juce::TypefaceMetricsKind::legacy));
}
struct FaderTravel {
    float scale,capWidth,capHeight,railTop,railBottom;
    int top,bottom;
};
FaderTravel faderTravel(int width,int height) {
    const float u=std::max(.1f,float(height)/142.f);
    const float capW=juce::jlimit(20.f*u,43.f*u,float(width)*.64f);
    const float capH=juce::jlimit(23.f*u,43.f*u,capW*1.18f);
    const float railTop=20.f*u,railBottom=float(height)-15.f*u;
    const int top=juce::roundToInt(railTop+capH*.5f);
    const int bottom=std::max(top+1,juce::roundToInt(railBottom-capH*.5f));
    return {u,capW,capH,railTop,railBottom,top,bottom};
}

const juce::Colour bone=juce::Colour::fromRGB(226,239,230);
const juce::Colour muted=juce::Colour::fromRGB(143,169,164);
const char* modes[]{"CHORUS","FLANGER","VOWEL (LEGACY)","REVERSE (LEGACY)",
                     "ORBIT","TUNED (LEGACY)","FLANGUS","DIMENSION"};
constexpr std::array<int,5> visibleModes{0,1,6,4,7};
constexpr float characterTitleX=383.f;
// Improve micro typography at the compact 540px minimum, preserving the
// original sizes from 720px upward and never increasing the window size.
float compactTextBoost(float scale) {
    return juce::jmap(juce::jlimit(.75f,1.f,scale),.75f,1.f,1.18f,1.f);
}
juce::String characterTitle(const int mode) {
    return "CHARACTER / "+juce::String(modes[std::clamp(mode,0,7)]);
}
float characterTitleWidth(const int mode,const float scale) {
    // Caption and chevron share the exact same responsive font metrics.
    return juce::GlyphArrangement::getStringWidth(type(10.f*compactTextBoost(scale),juce::Font::bold),characterTitle(mode));
}
float editChevronX(const int mode,const float scale) {
    return juce::jlimit(483.f,562.f,
                        characterTitleX+characterTitleWidth(mode,scale)+8.f);
}
const char* lanes[]{"DEPTH","SPEED","DELAY","SPREAD","CROSS","DRY","WET"};
const char* knobNames[][4]{
    {"DETUNE","WIDTH","WARMTH","ENSEMBLE"},
    {"SWEEP","COLOR","MANUAL","ENV"},
    {"VOWEL","GENDER","SHARP","COMB"},
    {"GRAIN","OVERLAP","SMEAR","SHIMMER"},
    {"RADIUS","TILT","AIR","SPIN"},
    {"TRACK","GLIDE","HARMONIC","RESONANCE"},
    {"TRAVEL","WIDTH","JET","SHADE"},
    {"DETUNE","WIDTH","SOFTNESS","PAN"}
};
const juce::Colour tints[]{
    juce::Colour::fromRGB(75,230,172),  // chorus / seafoam
    juce::Colour::fromRGB(60,203,245),  // flanger / ice cyan
    juce::Colour::fromRGB(154,219,179), // legacy vowel
    juce::Colour::fromRGB(124,207,207), // legacy reverse
    juce::Colour::fromRGB(138,160,255), // orbit / electric periwinkle
    juce::Colour::fromRGB(177,222,156), // legacy tuned
    juce::Colour::fromRGB(154,244,77),  // flangus / skell neon lime
    juce::Colour::fromRGB(246,202,131)  // dimension / warm ivory-gold
};
constexpr std::array<const char*,19> presets{
    "INIT","Velvet Chorus","Wide Vocal Double","Neon Ensemble",
    "Satin Flanger","Jet Sweep","Polarity Comb",
    "Flangus Glow","Flangus Motion","Flangus Jet",
    "Orbit Halo","Orbit Carousel","Orbit Pulse",
    "Dimension Air","Dimension Doubler","Dimension Width",
    skellflang::flfactory::chorusDefaultName,skellflang::flfactory::chorusLowEnhanceName,skellflang::flfactory::flangusDefaultName
};
juce::PopupMenu::Options popupOptions(juce::Component& target,juce::Component& owner) {
    auto options=juce::PopupMenu::Options().withTargetComponent(&target)
        .withMinimumWidth(216).withMaximumNumColumns(1);
    if(owner.getPeer()==nullptr)options=options.withParentComponent(&owner);
    return options;
}
void styleSlider(juce::Slider& slider,bool vertical){
    slider.setSliderStyle(vertical?juce::Slider::LinearVertical:
                             juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
    slider.setMouseDragSensitivity(vertical?180:145);
    slider.setScrollWheelEnabled(true);
    // Each control restores its own parameter default below, never a hardcoded 0.5.
}
void label(juce::Label& text,const juce::String& content){
    text.setText(content,juce::dontSendNotification);
    text.setJustificationType(juce::Justification::centred);
    text.setFont(type(12.5f));
    text.setColour(juce::Label::textColourId,muted);
}
void panelRect(juce::Graphics&g,float x,float y,float w,float h,
               const FlangLookAndFeel& skin){
    g.setColour(skin.surface);
    g.fillRoundedRectangle(x,y,w,h,9.f);
    g.setColour(skin.outline);
    g.drawRoundedRectangle(x,y,w,h,9.f,.9f);
}
}

void FlangLookAndFeel::setTheme(int style) {
    themeIndex=juce::jlimit(0,2,style);
    if(themeIndex==0) { // midnight matte
        background=juce::Colour::fromRGB(7,12,14);
        surface=juce::Colour::fromRGB(17,26,29);
        foreground=juce::Colour::fromRGB(226,239,230);
        secondary=juce::Colour::fromRGB(143,169,164);
        outline=juce::Colour::fromRGB(35,60,56);
        recess=juce::Colour::fromRGB(8,17,19);
    } else if(themeIndex==1) { // graphite metal
        background=juce::Colour::fromRGB(27,33,40);
        surface=juce::Colour::fromRGB(40,48,57);
        foreground=juce::Colour::fromRGB(240,241,236);
        secondary=juce::Colour::fromRGB(175,185,185);
        outline=juce::Colour::fromRGB(76,92,102);
        recess=juce::Colour::fromRGB(22,31,38);
    } else { // warm bone / daylight
        background=juce::Colour::fromRGB(225,221,208);
        surface=juce::Colour::fromRGB(245,242,230);
        foreground=juce::Colour::fromRGB(35,42,42);
        secondary=juce::Colour::fromRGB(88,103,102);
        outline=juce::Colour::fromRGB(152,162,150);
        recess=juce::Colour::fromRGB(205,206,194);
    }
    setColour(juce::PopupMenu::backgroundColourId,surface);
    setColour(juce::PopupMenu::textColourId,foreground);
    setColour(juce::PopupMenu::headerTextColourId,foreground);
    setColour(juce::PopupMenu::highlightedBackgroundColourId,accent.withAlpha(.23f));
    setColour(juce::PopupMenu::highlightedTextColourId,foreground);
}

juce::Slider::SliderLayout FlangLookAndFeel::getSliderLayout(juce::Slider& slider) {
    if(slider.getSliderStyle()!=juce::Slider::LinearVertical||slider.getTextBoxPosition()!=juce::Slider::NoTextBox)
        return juce::LookAndFeel_V4::getSliderLayout(slider);
    const auto m=faderTravel(slider.getWidth(),slider.getHeight());
    juce::Slider::SliderLayout layout;
    layout.sliderBounds={0,m.top,slider.getWidth(),m.bottom-m.top};
    return layout;
}
void FlangLookAndFeel::drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,
                                       float pos,float,float,juce::Slider::SliderStyle style,juce::Slider& control) {
    // LinearHorizontal is used by MORPH. It cannot share a vertical thumb
    // coordinate: JUCE's slider position is an X coordinate in this mode.
    if(style==juce::Slider::LinearHorizontal) {
        const float centreY=float(y)+float(h)*.5f;
        const float start=float(x)+11.f;
        const float finish=float(x+w)-11.f;
        const float thumbX=std::clamp(pos,start,finish);
        g.setColour(recess);
        g.fillRoundedRectangle(start,centreY-3.f,finish-start,6.f,3.f);
        g.setColour(outline);
        g.drawRoundedRectangle(start,centreY-3.f,finish-start,6.f,3.f,.8f);
        for(int i=0;i<=8;++i) {
            const float px=start+(finish-start)*float(i)/8.f;
            g.setColour(secondary.withAlpha(.50f));
            g.drawLine(px,centreY-8.f,px,centreY-6.f,.75f);
        }
        if(thumbX>start) {
            g.setColour(accent.withAlpha(.90f));
            g.fillRoundedRectangle(start,centreY-2.f,thumbX-start,4.f,2.f);
        }
        const auto handle=juce::Rectangle<float>(thumbX-7.f,centreY-9.f,14.f,18.f);
        g.setColour(recess.brighter(.18f));
        g.fillRoundedRectangle(handle,3.6f);
        g.setColour(accent.withAlpha(.93f));
        g.drawRoundedRectangle(handle,3.6f,1.1f);
        g.setColour(foreground);
        g.drawLine(thumbX,centreY-4.f,thumbX,centreY+4.f,1.4f);
        return;
    }
    // Reference-style miniature hardware console fader. All geometry is
    // vector-drawn in local slider coordinates, so every JUCE editor size
    // stays sharp, and the host/APVTS value and gesture remain untouched.
    // JUCE passes the inset *interaction* region; paint the whole well.
    // Use the supplied thumb coordinate, rather than re-mapping its value.
    const auto metrics=faderTravel(control.getWidth(),control.getHeight());
    const float u=metrics.scale;
    const juce::Graphics::ScopedSaveState scaled(g);
    g.addTransform(juce::AffineTransform::scale(u));
    x=y=0;w=juce::roundToInt(float(control.getWidth())/u);h=142;
    const float cx=float(control.getWidth())/(2.f*u);
    const float railTop=metrics.railTop/u;
    const float railBottom=metrics.railBottom/u;
    const float railLength=std::max(1.f,railBottom-railTop);
    const bool daylight=themeIndex==2;
    // In the Bone theme, the raw neon identity colour is too light against
    // ivory fader wells. Darken display-only rails, never the effect ID.
    const auto railAccent=daylight
        ?accent.interpolatedWith(foreground,.40f):accent;
    const juce::Colour wellTop=daylight?juce::Colour::fromRGB(203,207,199)
                                       :juce::Colour::fromRGB(24,34,34);
    const juce::Colour wellBottom=daylight?juce::Colour::fromRGB(187,193,185)
                                          :juce::Colour::fromRGB(10,18,20);
    const auto well=juce::Rectangle<float>(float(x)+1.f,float(y)+1.f,
                                           float(w)-2.f,float(h)-2.f);

    // Recessed individual channel, with a restrained rim and inner shadow.
    g.setGradientFill(juce::ColourGradient(wellTop,well.getX(),well.getY(),
                                           wellBottom,well.getX(),well.getBottom(),false));
    g.fillRoundedRectangle(well,6.f);
    g.setColour(daylight?juce::Colour::fromRGB(149,156,148)
                        :juce::Colour::fromRGB(43,63,59));
    g.drawRoundedRectangle(well,6.f,.85f);
    g.setColour((daylight?juce::Colours::white:juce::Colour::fromRGB(119,150,141))
                    .withAlpha(daylight?.35f:.15f));
    g.drawLine(well.getX()+5.f,well.getY()+1.7f,
               well.getRight()-5.f,well.getY()+1.7f,.75f);

    // Fine calibration ticks to both sides of the sliding metal shuttle.
    // They remain under the cap rather than competing with the position.
    for(int mark=0;mark<=16;++mark) {
        const float yy=railTop+float(mark)*railLength/16.f;
        const float tick=(mark%4==0)?7.f:4.f;
        g.setColour((daylight?juce::Colour::fromRGB(76,93,91)
                              :juce::Colour::fromRGB(124,153,144))
                        .withAlpha(mark%4==0?.34f:.19f));
        g.drawLine(cx-8.f-tick,yy,cx-8.f,yy,.7f);
        g.drawLine(cx+8.f,yy,cx+8.f+tick,yy,.7f);
    }
    // Precision etched rail, with a tiny specular edge.
    g.setColour(daylight?juce::Colour::fromRGB(118,128,121)
                        :juce::Colour::fromRGB(6,12,14));
    g.drawLine(cx,railTop,cx,railBottom,2.15f);
    g.setColour((daylight?juce::Colours::white:juce::Colour::fromRGB(120,145,137))
                    .withAlpha(daylight?.35f:.26f));
    g.drawLine(cx-.7f,railTop,cx-.7f,railBottom,.65f);

    const float capWidth=metrics.capWidth/u,capHeight=metrics.capHeight/u;
    const float thumbY=juce::jlimit(float(metrics.top),float(metrics.bottom),pos)/u;
    // Bipolar native controls have a real zero reference, not a unipolar
    // fill from minimum. The zero mark and slider use the same travel.
    const bool bipolar=control.getMinimum()<0.&&control.getMaximum()>0.;
    const float zeroY=bipolar?juce::jmap(1.f-float(control.valueToProportionOfLength(0.)),
        float(metrics.top)/u,float(metrics.bottom)/u):float(metrics.bottom)/u;
    if(bipolar){
        g.setColour(secondary.withAlpha(.65f));
        g.drawLine(cx-15.f,zeroY,cx-8.f,zeroY,1.15f);
        g.drawLine(cx+8.f,zeroY,cx+15.f,zeroY,1.15f);
    }
    g.setColour(railAccent.withAlpha(daylight?.94f:.96f));
    g.drawLine(cx,thumbY,cx,zeroY,1.55f);

    const float left=cx-capWidth*.5f,top=thumbY-capHeight*.5f;
    juce::Path metal;
    metal.startNewSubPath(left+3.f,top);
    metal.lineTo(left+capWidth-3.f,top);
    metal.lineTo(left+capWidth,top+3.5f);
    metal.lineTo(left+capWidth,top+capHeight-6.f);
    metal.lineTo(left+capWidth-5.f,top+capHeight);
    metal.lineTo(left+5.f,top+capHeight);
    metal.lineTo(left,top+capHeight-6.f);
    metal.lineTo(left,top+3.5f);
    metal.closeSubPath();
    // Real silhouette first: dark cast shadow, bevelled graphite face, and
    // two narrow specular planes rather than a flat rounded rectangle.
    g.setColour(juce::Colours::black.withAlpha(daylight?.18f:.43f));
    g.fillPath(metal,juce::AffineTransform::translation(0.f,2.2f));
    g.setGradientFill(juce::ColourGradient(
        daylight?juce::Colour::fromRGB(116,124,121)
                :juce::Colour::fromRGB(106,119,126),
        left,top,
        daylight?juce::Colour::fromRGB(65,75,74)
                :juce::Colour::fromRGB(27,35,40),
        left,top+capHeight,false));
    g.fillPath(metal);
    g.setColour(daylight?juce::Colour::fromRGB(65,77,74)
                        :juce::Colour::fromRGB(9,16,22));
    g.strokePath(metal,juce::PathStrokeType(1.f));

    // Folded top edge and angled side facets give the cap physical depth.
    juce::Path topFacet;
    topFacet.startNewSubPath(left+3.7f,top+1.7f);
    topFacet.lineTo(left+capWidth-3.7f,top+1.7f);
    topFacet.lineTo(left+capWidth-6.f,top+6.f);
    topFacet.lineTo(left+6.f,top+6.f);
    topFacet.closeSubPath();
    g.setColour((daylight?juce::Colours::white:
                           juce::Colour::fromRGB(201,218,217)).withAlpha(.25f));
    g.fillPath(topFacet);
    g.setColour(juce::Colours::black.withAlpha(.24f));
    g.drawLine(left+3.f,top+capHeight-7.2f,
               left+capWidth-3.f,top+capHeight-7.2f,.8f);
    g.setColour(juce::Colours::white.withAlpha(daylight?.30f:.17f));
    g.drawLine(left+2.4f,top+7.f,left+2.4f,top+capHeight-8.f,.85f);
    g.setColour(juce::Colours::black.withAlpha(.32f));
    g.drawLine(left+capWidth-2.4f,top+7.f,
               left+capWidth-2.4f,top+capHeight-8.f,.8f);

    // Single luminous horizontal engraving, colour-linked to the effect.
    g.setColour(juce::Colours::black.withAlpha(.35f));
    g.drawLine(left+4.f,thumbY+1.7f,left+capWidth-4.f,thumbY+1.7f,1.f);
    g.setColour(accent.withAlpha(daylight?.89f:.98f));
    g.drawLine(left+4.5f,thumbY,left+capWidth-4.5f,thumbY,1.15f);

    // Keep the host parameter's numeric feedback, tucked into the channel
    // header without changing the reference's silhouette.
    const bool orderFader=control.getComponentID()=="fader-order";
    const auto rawReadout=(orderFader||bool(control.getProperties().getWithDefault("rawFlangus",false)))
        ? juce::String(juce::roundToInt(control.getValue()))
        : juce::String(juce::roundToInt(control.getValue()*100.))+"%";
    g.setColour((daylight?juce::Colour::fromRGB(63,76,75)
                          :juce::Colour::fromRGB(165,187,179)).withAlpha(.82f));
    g.setFont(type(juce::jlimit(8.f,10.3f,float(w)*.215f)*compactTextBoost(u),
                         juce::Font::bold));
    const auto readout=control.getProperties().getWithDefault("displayValue",rawReadout).toString();
    g.drawFittedText(readout,x+1,y+2,w-2,13,juce::Justification::centred,1,.72f);

}

void FlangLookAndFeel::drawRotarySlider(juce::Graphics&g,int x,int y,int w,int h,
                                        float position,float start,float end,juce::Slider& slider) {
    // Compact machined hardware dial: real stepped edge, light-catching bevels,
    // satin graphite face and engraved index. Pure vector drawing at all sizes.
    const float u=std::max(.1f,float(std::min(w,h))/59.f);
    const juce::Graphics::ScopedSaveState scaled(g);
    g.addTransform(juce::AffineTransform::scale(u).translated(float(x),float(y)));
    const float cx=float(w)/(2.f*u),cy=float(h)/(2.f*u);
    const float radius=59.f*.294f;
    const float rimRadius=radius+3.0f;
    const bool boneTheme=themeIndex==2;
    const auto arcAccent=boneTheme
        ?accent.interpolatedWith(foreground,.40f):accent;
    const auto graphite=boneTheme?juce::Colour::fromRGB(89,99,95)
                                 :juce::Colour::fromRGB(47,60,63);
    const auto edgeLight=boneTheme?juce::Colour::fromRGB(203,210,195)
                                  :juce::Colour::fromRGB(145,165,166);
    const auto edgeDark=boneTheme?juce::Colour::fromRGB(70,83,79)
                                 :juce::Colour::fromRGB(17,27,31);

    // Fine, recessed calibration arc. A short accent sweep replaces the
    // oversized neon circle; ten fixed etched ticks make setting repeatable.
    juce::Path track;
    track.addCentredArc(cx,cy,rimRadius+3.5f,rimRadius+3.5f,
                        0.f,start,end,true);
    g.setColour(outline.withAlpha(.93f));
    g.strokePath(track,juce::PathStrokeType(1.7f,
                 juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    for(int i=0;i<=10;++i) {
        const float a=start+(end-start)*float(i)/10.f;
        const float inner=rimRadius+4.4f;
        const float outer=inner+(i%5==0?3.0f:1.4f);
        g.setColour(secondary.withAlpha(i%5==0?.54f:.26f));
        g.drawLine(cx+std::sin(a)*inner,cy-std::cos(a)*inner,
                   cx+std::sin(a)*outer,cy-std::cos(a)*outer,.72f);
    }
    const float zero=slider.getMinimum()<0.&&slider.getMaximum()>0.
        ?float(slider.valueToProportionOfLength(0.)):0.f;
    const float a0=start+(end-start)*zero,a1=start+(end-start)*position;
    if(std::abs(a1-a0)>.0001f){
        juce::Path sweep;
        sweep.addCentredArc(cx,cy,rimRadius+3.5f,rimRadius+3.5f,0.f,
                            std::min(a0,a1),std::max(a0,a1),true);
        g.setColour(arcAccent.withAlpha(.94f));
        g.strokePath(sweep,juce::PathStrokeType(2.05f,
                     juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    if(zero>0.f){
        g.setColour(secondary.withAlpha(.9f));
        g.drawLine(cx+std::sin(a0)*(rimRadius+4.5f),cy-std::cos(a0)*(rimRadius+4.5f),
                   cx+std::sin(a0)*(rimRadius+7.f),cy-std::cos(a0)*(rimRadius+7.f),1.1f);
    }

    // The cast shadow is intentionally below the rim; this grounds the dial.
    g.setColour(juce::Colours::black.withAlpha(boneTheme?.19f:.52f));
    g.fillEllipse(cx-rimRadius,cy-rimRadius+2.4f,
                  rimRadius*2.f,rimRadius*2.f);
    g.setGradientFill(juce::ColourGradient(
        edgeLight,cx-rimRadius*.5f,cy-rimRadius*.9f,
        edgeDark,cx+rimRadius*.7f,cy+rimRadius,false));
    g.fillEllipse(cx-rimRadius,cy-rimRadius,rimRadius*2.f,rimRadius*2.f);
    g.setColour(edgeDark);
    g.drawEllipse(cx-rimRadius,cy-rimRadius,rimRadius*2.f,rimRadius*2.f,1.1f);

    // Small regular radial grooves read as a knurled metal grip, not an LED.
    for(int i=0;i<28;++i) {
        const float a=juce::MathConstants<float>::twoPi*float(i)/28.f;
        const float inner=radius+.8f,outer=radius+2.2f;
        g.setColour(i>=16&&i<=23?juce::Colours::black.withAlpha(.34f)
                                :juce::Colours::white.withAlpha(boneTheme?.15f:.20f));
        g.drawLine(cx+std::sin(a)*inner,cy-std::cos(a)*inner,
                   cx+std::sin(a)*outer,cy-std::cos(a)*outer,.8f);
    }

    // Broad sloping shoulder and a smaller brushed-metal central face.
    g.setGradientFill(juce::ColourGradient(
        boneTheme?juce::Colour::fromRGB(190,197,184)
                 :juce::Colour::fromRGB(116,135,135),
        cx-radius*.65f,cy-radius*.85f,
        graphite.darker(.38f),cx+radius*.65f,cy+radius*.85f,false));
    g.fillEllipse(cx-radius,cy-radius,radius*2.f,radius*2.f);
    g.setColour(edgeLight.withAlpha(.50f));
    g.drawEllipse(cx-radius+.5f,cy-radius+.5f,radius*2.f-1.f,radius*2.f-1.f,.85f);
    const float inset=radius*.79f;
    g.setGradientFill(juce::ColourGradient(
        boneTheme?juce::Colour::fromRGB(118,129,121)
                 :juce::Colour::fromRGB(53,72,73),
        cx-inset*.45f,cy-inset*.9f,
        boneTheme?juce::Colour::fromRGB(79,92,86)
                 :juce::Colour::fromRGB(16,27,30),
        cx+inset*.7f,cy+inset,false));
    g.fillEllipse(cx-inset,cy-inset,inset*2.f,inset*2.f);
    g.setColour(juce::Colours::black.withAlpha(.43f));
    g.drawEllipse(cx-inset,cy-inset,inset*2.f,inset*2.f,.8f);

    // Illuminated but narrow, recessed index slot. No central green dot.
    const float a=start+(end-start)*position;
    const float dx=std::sin(a),dy=-std::cos(a);
    g.setColour(juce::Colours::black.withAlpha(.60f));
    g.drawLine(cx+dx*inset*.28f+.5f,cy+dy*inset*.28f+.5f,
               cx+dx*inset*.90f+.5f,cy+dy*inset*.90f+.5f,3.0f);
    g.setColour(boneTheme?juce::Colour::fromRGB(236,242,225)
                        :juce::Colour::fromRGB(220,238,231));
    g.drawLine(cx+dx*inset*.28f,cy+dy*inset*.28f,
               cx+dx*inset*.87f,cy+dy*inset*.87f,1.7f);
    g.setColour(accent.withAlpha(.85f));
    g.drawLine(cx+dx*inset*.52f,cy+dy*inset*.52f,
               cx+dx*inset*.88f,cy+dy*inset*.88f,.9f);

    g.setColour(juce::Colours::white.withAlpha(boneTheme?.24f:.11f));
    g.drawLine(cx-inset*.38f,cy-inset*.66f,
               cx+inset*.30f,cy-inset*.73f,.65f);
}

void FlangLookAndFeel::drawLabel(juce::Graphics& g,juce::Label& label) {
    if(!label.getComponentID().startsWith("knob-label-")){
        juce::LookAndFeel_V4::drawLabel(g,label);return;
    }
    const auto b=label.getLocalBounds();
    const int top=juce::roundToInt(float(b.getHeight())*.52f);
    g.setColour(secondary);
    g.setFont(type(float(top)*.86f,juce::Font::bold));
    g.drawFittedText(label.getText(),b.withHeight(top),juce::Justification::centred,1,.8f);
    const auto ink=themeIndex==2?accent.interpolatedWith(foreground,.55f):accent;
    g.setColour(ink.withAlpha(.94f));
    g.setFont(type(float(b.getHeight()-top)*.91f));
    g.drawFittedText(label.getProperties().getWithDefault("valueText","").toString(),
                     b.withTrimmedTop(top),juce::Justification::centred,1,.8f);
}
void FlangLookAndFeel::drawButtonBackground(juce::Graphics&g,juce::Button&button,
                                             const juce::Colour&,bool hover,bool down) {
    const auto b=button.getLocalBounds().toFloat().reduced(1.f);
    const bool selected=button.getToggleState();
    const auto id=button.getComponentID();
    const bool modeButton=id.startsWith("mode-");
    const bool macroButton=id.startsWith("macro-");
    const bool daylight=themeIndex==2;

    if(id=="preset") {
        // One unobstructed sound-library selector, split into a wide name
        // display and a deliberately narrow dropdown trigger.
        g.setColour(juce::Colours::black.withAlpha(daylight?.10f:.27f));
        g.fillRoundedRectangle(b.translated(0.f,1.4f),5.5f);
        g.setGradientFill(juce::ColourGradient(
            daylight?juce::Colour::fromRGB(251,251,243):surface.brighter(.21f),
            b.getX(),b.getY(),
            daylight?juce::Colour::fromRGB(228,232,219):recess,
            b.getX(),b.getBottom(),false));
        g.fillRoundedRectangle(b,5.5f);
        g.setColour((hover?accent:outline).withAlpha(hover?.68f:.88f));
        g.drawRoundedRectangle(b,5.5f,.9f);
        g.setColour(accent.withAlpha(.92f));
        g.fillRoundedRectangle(b.getX()+1.4f,b.getY()+6.f,
                               2.1f,b.getHeight()-12.f,1.f);
        const float u=float(button.getHeight())/34.f;
        const float divider=b.getRight()-29.f*u;
        g.setColour(outline.withAlpha(.92f));
        g.drawLine(divider,b.getY()+5.f,divider,b.getBottom()-5.f,.85f);
        const float ax=b.getRight()-15.f*u,ay=b.getCentreY()+.6f*u;
        juce::Path arrow;
        arrow.startNewSubPath(ax-3.5f*u,ay-1.7f*u);
        arrow.lineTo(ax,ay+1.8f*u);
        arrow.lineTo(ax+3.5f*u,ay-1.7f*u);
        g.setColour(hover?accent:secondary);
        g.strokePath(arrow,juce::PathStrokeType(1.5f,
                     juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        if(down) {
            g.setColour(accent.withAlpha(.10f));
            g.fillRoundedRectangle(b.reduced(2.f),4.f);
        }
        return;
    }

    if(id=="lfo-sync") {
        const auto glyphAccent=daylight
            ? accent.interpolatedWith(foreground,.55f):accent;
        // The previous heartbeat glyph looked like an audio monitor, not
        // tempo synchronization. Use a clear circular sync-arrow around two
        // musical beat ticks. The real APVTS toggle drives its on/off colour.
        g.setColour(selected?glyphAccent.withAlpha(.16f):surface);
        g.fillRoundedRectangle(b,5.5f);
        g.setColour(selected?glyphAccent.withAlpha(.94f):outline.withAlpha(.90f));
        g.drawRoundedRectangle(b,5.5f,selected?1.25f:.8f);
        const float cx=b.getCentreX(),cy=b.getCentreY();
        const juce::Graphics::ScopedSaveState glyphScale(g);
        const float u=float(button.getHeight())/32.f;
        g.addTransform(juce::AffineTransform::scale(u,u,cx,cy));
        g.setColour(selected?glyphAccent:secondary.withAlpha(.92f));
        constexpr float start=-2.15f,end=2.62f,radius=8.1f;
        juce::Path circle;
        for(int i=0;i<=28;++i) {
            const float theta=start+(end-start)*(float(i)/28.f);
            const float px=cx+radius*std::cos(theta);
            const float py=cy+radius*std::sin(theta);
            if(i==0)circle.startNewSubPath(px,py);
            else circle.lineTo(px,py);
        }
        g.strokePath(circle,juce::PathStrokeType(1.65f,
            juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        const float px=cx+radius*std::cos(end);
        const float py=cy+radius*std::sin(end);
        const float tx=-std::sin(end),ty=std::cos(end);
        const float nx=std::cos(end),ny=std::sin(end);
        juce::Path arrow;
        arrow.startNewSubPath(px-tx*4.f+nx*2.5f,py-ty*4.f+ny*2.5f);
        arrow.lineTo(px,py);
        arrow.lineTo(px-tx*4.f-nx*2.5f,py-ty*4.f-ny*2.5f);
        g.strokePath(arrow,juce::PathStrokeType(1.65f,
            juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        g.drawLine(cx-2.5f,cy-2.1f,cx-2.5f,cy+2.6f,1.15f);
        g.drawLine(cx+2.4f,cy-4.0f,cx+2.4f,cy+2.6f,1.15f);
        return;
    }

    if(id=="edit-next") {
        // A small, discoverable navigation affordance in CHARACTER's header.
        // This is edit focus only; it does not imply audio bypass or layer mute.
        const auto displayAccent=daylight
            ? accent.interpolatedWith(foreground,.50f):accent;
        g.setColour(hover?surface.brighter(.22f):surface);
        g.fillRoundedRectangle(b,4.f);
        // Visible enough at 540px without becoming a full-size action pad.
        g.setColour(displayAccent.withAlpha(hover?.96f:.62f));
        g.drawRoundedRectangle(b,4.f,.95f);
        if(down) {
            g.setColour(displayAccent.withAlpha(.14f));
            g.fillRoundedRectangle(b.reduced(1.5f),3.f);
        }
        const float cx=b.getCentreX(),cy=b.getCentreY();
        const juce::Graphics::ScopedSaveState glyphScale(g);
        const float u=float(button.getHeight())/21.f;
        g.addTransform(juce::AffineTransform::scale(u,u,cx,cy));
        g.setColour(displayAccent.withAlpha(.95f));
        juce::Path chevron;
        chevron.startNewSubPath(cx-2.0f,cy-3.3f);
        chevron.lineTo(cx+1.6f,cy);
        chevron.lineTo(cx-2.0f,cy+3.3f);
        g.strokePath(chevron,juce::PathStrokeType(1.5f,
            juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        return;
    }

    if(id=="skull"||id=="settings") {
        // Compact, precisely bounded utility buttons; no oversized square
        // around the gear. The skull remains a functional three-theme switch.
        g.setGradientFill(juce::ColourGradient(
            hover?surface.brighter(.28f):surface.brighter(.06f),
            b.getX(),b.getY(),recess,b.getRight(),b.getBottom(),false));
        g.fillRoundedRectangle(b,6.f);
        g.setColour((hover?accent:outline).withAlpha(hover?.71f:.82f));
        g.drawRoundedRectangle(b,6.f,.85f);
        if(down) {
            g.setColour(accent.withAlpha(.12f));
            g.fillRoundedRectangle(b.reduced(2.f),4.3f);
        }
        const float cx=b.getCentreX(),cy=b.getCentreY();
        if(id=="skull") {
            // Original Flang skull crest: metallic crown and jaw with short
            // phase-wave ornaments. No skeleton-key geometry is reused.
            const float u=std::min(b.getWidth()/39.f,b.getHeight()/35.f);
            juce::Path skullShape;
            skullShape.startNewSubPath(cx-7.7f*u,cy-4.f*u);
            skullShape.cubicTo(cx-10.3f*u,cy-12.6f*u,cx-3.7f*u,cy-12.f*u,
                               cx,cy-12.f*u);
            skullShape.cubicTo(cx+3.7f*u,cy-12.f*u,cx+10.3f*u,cy-12.6f*u,
                               cx+7.7f*u,cy-4.f*u);
            skullShape.lineTo(cx+8.f*u,cy+2.f*u);
            skullShape.lineTo(cx+5.3f*u,cy+4.2f*u);
            skullShape.lineTo(cx+5.3f*u,cy+9.3f*u);
            skullShape.lineTo(cx-5.3f*u,cy+9.3f*u);
            skullShape.lineTo(cx-5.3f*u,cy+4.2f*u);
            skullShape.lineTo(cx-8.f*u,cy+2.f*u);
            skullShape.closeSubPath();
            g.setGradientFill(juce::ColourGradient(
                daylight?juce::Colour::fromRGB(121,135,126)
                        :juce::Colour::fromRGB(215,233,224),
                cx-7.f*u,cy-10.f*u,
                daylight?juce::Colour::fromRGB(69,81,76)
                        :juce::Colour::fromRGB(105,139,130),
                cx+7.f*u,cy+9.f*u,false));
            g.fillPath(skullShape);
            g.setColour(accent.withAlpha(.72f));
            g.strokePath(skullShape,juce::PathStrokeType(.9f*u));
            g.setColour(recess);
            juce::Path eyes;
            eyes.startNewSubPath(cx-6.7f*u,cy-2.6f*u);
            eyes.lineTo(cx-1.5f*u,cy-1.2f*u);
            eyes.lineTo(cx-2.4f*u,cy+2.7f*u);
            eyes.lineTo(cx-6.0f*u,cy+1.6f*u);
            eyes.closeSubPath();
            eyes.startNewSubPath(cx+6.7f*u,cy-2.6f*u);
            eyes.lineTo(cx+1.5f*u,cy-1.2f*u);
            eyes.lineTo(cx+2.4f*u,cy+2.7f*u);
            eyes.lineTo(cx+6.f*u,cy+1.6f*u);
            eyes.closeSubPath();
            g.fillPath(eyes);
            juce::Path nose;
            nose.addTriangle(cx,cy+1.3f*u,cx-1.9f*u,cy+4.4f*u,
                             cx+1.9f*u,cy+4.4f*u);
            g.fillPath(nose);
            g.setColour(recess.withAlpha(.92f));
            g.drawLine(cx-4.6f*u,cy+5.2f*u,cx+4.6f*u,cy+5.2f*u,1.f*u);
            for(int n=-1;n<=1;++n) {
                const float tx=cx+float(n)*2.25f*u;
                g.drawLine(tx,cy+5.2f*u,tx,cy+8.8f*u,.7f*u);
            }
            g.setColour(accent.withAlpha(.85f));
            for(int side:{-1,1}) {
                juce::Path wave;
                const float sx=float(side);
                wave.startNewSubPath(cx+sx*10.8f*u,cy-3.5f*u);
                wave.quadraticTo(cx+sx*14.1f*u,cy-7.2f*u,
                                 cx+sx*15.4f*u,cy-3.5f*u);
                wave.quadraticTo(cx+sx*17.2f*u,cy+.7f*u,
                                 cx+sx*18.0f*u,cy-3.5f*u);
                g.strokePath(wave,juce::PathStrokeType(1.f*u));
            }
        } else {
            // Eight-tooth machined gear with a real centre aperture.
            const juce::Graphics::ScopedSaveState glyphScale(g);
            const float u=float(button.getHeight())/32.f;
            g.addTransform(juce::AffineTransform::scale(u,u,cx,cy));
            const float r=7.9f;
            juce::Path gear;
            for(int i=0;i<32;++i) {
                const float a=juce::MathConstants<float>::twoPi*float(i)/32.f;
                const bool tooth=(i%4==1||i%4==2);
                const float rr=tooth?r+1.1f:r-1.0f;
                const float px=cx+std::cos(a)*rr,py=cy+std::sin(a)*rr;
                if(i==0)gear.startNewSubPath(px,py);else gear.lineTo(px,py);
            }
            gear.closeSubPath();
            g.setGradientFill(juce::ColourGradient(
                foreground.withAlpha(.98f),cx-6.f,cy-6.f,
                secondary.withAlpha(.91f),cx+7.f,cy+8.f,false));
            g.fillPath(gear);
            g.setColour(recess);
            g.fillEllipse(cx-3.4f,cy-3.4f,6.8f,6.8f);
            g.setColour(accent.withAlpha(.87f));
            g.drawEllipse(cx-3.0f,cy-3.0f,6.0f,6.0f,.85f);
        }
        return;
    }

    const float radius=modeButton?5.3f:(macroButton?4.f:5.f);
    const int modeIndex=modeButton?juce::jlimit(0,7,
         id.fromFirstOccurrenceOf("mode-",false,false).getIntValue()):0;
    const auto buttonAccent=modeButton?tints[modeIndex]:accent;
    // Bone is intentionally light. Darken status accents sufficiently that
    // enabled layers remain legible against the pale front panel.
    const auto stateAccent=daylight
        ? buttonAccent.interpolatedWith(foreground,.45f):buttonAccent;
    const bool focused=modeButton&&bool(button.getProperties().getWithDefault(
         "focused",false));
    g.setColour(juce::Colours::black.withAlpha(daylight?.05f:.25f));
    g.fillRoundedRectangle(b.translated(0.f,1.f),radius);
    const auto top=selected?surface.brighter(.32f):
                   (hover?surface.brighter(.22f):surface.brighter(.10f));
    const auto bottom=selected?stateAccent.withAlpha(daylight?.12f:.16f):
                      (hover?surface:recess);
    g.setGradientFill(juce::ColourGradient(
        top,b.getX(),b.getY(),bottom,b.getX(),b.getBottom(),false));
    g.fillRoundedRectangle(b,radius);
    g.setColour(selected?stateAccent.withAlpha(focused?.96f:.70f):
                hover?stateAccent.withAlpha(.55f):outline.withAlpha(.77f));
    g.drawRoundedRectangle(b,radius,selected?focused?1.50f:1.1f:.82f);
    g.setColour(juce::Colours::white.withAlpha(daylight?.24f:.08f));
    g.drawLine(b.getX()+6.f,b.getY()+1.4f,
               b.getRight()-6.f,b.getY()+1.4f,.65f);
    if(modeButton&&selected) {
        g.setColour(stateAccent.withAlpha(.94f));
        g.fillRoundedRectangle(b.getX()+5.1f,b.getCentreY()-4.5f,
                               1.7f,9.f,.85f);
        if(focused) {
            // The dot distinguishes the layer currently being edited from
            // other active layers, without another label or button.
            g.fillEllipse(b.getRight()-10.f,b.getCentreY()-1.75f,3.5f,3.5f);
        }
    }
    if(down) {
        g.setColour(accent.withAlpha(.12f));
        g.fillRoundedRectangle(b.reduced(2.f),radius-1.f);
    }
}

void FlangLookAndFeel::drawButtonText(juce::Graphics& g,
                                     juce::TextButton& button,bool hover,bool down) {
    const auto id=button.getComponentID();
    if(id=="skull"||id=="settings"||id=="lfo-sync"||id=="edit-next")return;
    const auto bounds=button.getLocalBounds();
    if(id=="preset") {
        const float height=float(bounds.getHeight());
        const float u=height/34.f,boost=compactTextBoost(u);
        const int pad=juce::roundToInt(13.f*u),reserve=juce::roundToInt(37.f*u);
        g.setColour(secondary.withAlpha(.95f));
        g.setFont(type(9.5f*u*boost,juce::Font::bold));
        g.drawFittedText("SOUND LIBRARY",pad,juce::roundToInt(3.f*u),bounds.getWidth()-pad-reserve,
                         juce::jmax(8,juce::roundToInt(height*.32f)),
                         juce::Justification::centredLeft,1);
        g.setColour(foreground.withAlpha(down?.79f:1.f));
        g.setFont(type(13.6f*u*boost,juce::Font::bold));
        g.drawFittedText(button.getButtonText(),pad,juce::roundToInt(height*.39f),
                          bounds.getWidth()-pad-reserve,
                          juce::jmax(12,juce::roundToInt(height*.53f)),
                          juce::Justification::centredLeft,1,.85f);
        return;
    }
    if(id.startsWith("macro-")) {
        g.setColour(button.getToggleState()?foreground:secondary);
        g.setFont(type(11.f*float(bounds.getHeight())/25.f*compactTextBoost(float(bounds.getHeight())/25.f),
                             button.getToggleState()?juce::Font::bold:juce::Font::plain));
        g.drawFittedText(button.getButtonText(),bounds.reduced(3,2),
                         juce::Justification::centred,1);
        return;
    }
    if(id.startsWith("mode-")) {
        g.setColour(button.getToggleState()?foreground:(themeIndex==2?secondary.darker(.18f):secondary.brighter(.26f)));
        g.setFont(type(12.4f*float(bounds.getHeight())/29.f*compactTextBoost(float(bounds.getHeight())/29.f),
                            button.getToggleState()?juce::Font::bold:juce::Font::plain));
        g.drawFittedText(button.getButtonText(),bounds.reduced(8,2),
                         juce::Justification::centred,1);
        return;
    }
    juce::LookAndFeel_V4::drawButtonText(g,button,hover,down);
}

juce::Font FlangLookAndFeel::getPopupMenuFont() {
    return type(12.f);
}
void FlangLookAndFeel::drawPopupMenuBackground(juce::Graphics&g,int w,int h) {
    g.setGradientFill(juce::ColourGradient(
        surface.brighter(.04f),0.f,0.f,
        surface.darker(.12f),float(w),float(h),false));
    g.fillRect(0,0,w,h);
    g.setColour(outline);
    g.drawRect(0,0,w,h,1);
    g.setColour(accent.withAlpha(.75f));
    g.fillRect(1,1,std::max(1,w-2),2);
}
void FlangLookAndFeel::drawPopupMenuSectionHeader(juce::Graphics&g,
        const juce::Rectangle<int>& area,const juce::String& title) {
    g.setColour(recess.withAlpha(.80f));
    g.fillRect(area.reduced(1,2));
    const auto ink=themeIndex==2?accent.interpolatedWith(foreground,.60f):accent;
    g.setColour(ink.withAlpha(.96f));
    g.setFont(type(10.3f,juce::Font::bold));
    g.drawFittedText(title.toUpperCase(),area.reduced(14,1),
                     juce::Justification::centredLeft,1);
}
void FlangLookAndFeel::drawPopupMenuItem(juce::Graphics&g,
       const juce::Rectangle<int>& area,bool separator,bool enabled,bool highlighted,
       bool ticked,bool submenu,const juce::String& caption,const juce::String&,
       const juce::Drawable*,const juce::Colour* overrideColour) {
    if(separator) {
        g.setColour(outline);
        g.drawHorizontalLine(area.getCentreY(),float(area.getX()+12),float(area.getRight()-12));
        return;
    }
    const auto inner=area.reduced(5,1);
    const auto ink=themeIndex==2?accent.interpolatedWith(foreground,.58f):accent;
    if(highlighted&&enabled) {
        g.setColour(ink.withAlpha(.13f));
        g.fillRoundedRectangle(inner.toFloat(),4.f);
        g.setColour(ink.withAlpha(.88f));
        g.fillRoundedRectangle(float(inner.getX()),float(inner.getY()+4),
                               2.f,float(std::max(1,inner.getHeight()-8)),1.f);
    }
    juce::Colour fg=overrideColour?*overrideColour:foreground;
    if(!enabled)fg=fg.withAlpha(.38f);
    g.setColour(fg);
    g.setFont(type(12.f,highlighted?juce::Font::bold:juce::Font::plain));
    g.drawFittedText(caption,area.withTrimmedLeft(28).withTrimmedRight(20),
                     juce::Justification::centredLeft,1);
    if(ticked) {
        g.setColour(ink);
        g.fillEllipse(float(area.getX()+11),float(area.getCentreY()-3),6.f,6.f);
    }
    if(submenu) {
        juce::Path arrow;
        const float ax=float(area.getRight()-13),ay=float(area.getCentreY());
        arrow.startNewSubPath(ax-3,ay-4);arrow.lineTo(ax+1,ay);
        arrow.lineTo(ax-3,ay+4);
        g.setColour(ink.withAlpha(.9f));g.strokePath(arrow,juce::PathStrokeType(1.6f));
    }
}
void FlangLookAndFeel::getIdealPopupMenuItemSize(
        const juce::String& text,bool separator,int,int& width,int& height) {
    width=separator?30:juce::jmax(196,juce::GlyphArrangement::getStringWidthInt(type(12.f,juce::Font::bold),text)+52);
    height=separator?7:27;
}
void FlangLookAndFeel::drawCornerResizer(juce::Graphics& g,int width,int height,
                                          bool hovered,bool dragging) {
    // Replace the stock white/black diagonal handle with a restrained
    // theme-aware grip. Keep the actual JUCE resize interaction intact.
    const auto ink=dragging||hovered ? accent.withAlpha(.90f)
                                    : secondary.withAlpha(.55f);
    g.setColour(themeIndex==2?ink.interpolatedWith(foreground,.30f):ink);
    const float x=float(width)-3.5f;
    const float y=float(height)-3.5f;
    for(int i=0;i<3;++i) {
        const float d=5.f+4.2f*float(i);
        g.drawLine(x-d,y,x,y-d,1.05f);
    }
}
SkellFlangAudioProcessorEditor::SkellFlangAudioProcessorEditor(SkellFlangAudioProcessor& p)
: AudioProcessorEditor(&p),processor(p) {
    setLookAndFeel(&skin);
    for(auto* dropdown:{&shape}) {
        dropdown->setColour(juce::ComboBox::backgroundColourId,juce::Colour::fromRGB(10,27,29));
        dropdown->setColour(juce::ComboBox::textColourId,bone);
        dropdown->setColour(juce::ComboBox::outlineColourId,juce::Colour::fromRGB(47,82,72));
        dropdown->setColour(juce::ComboBox::arrowColourId,juce::Colour::fromRGB(116,212,172));
    }
    skin.setColour(juce::PopupMenu::backgroundColourId,juce::Colour::fromRGB(9,20,23));
    skin.setColour(juce::PopupMenu::textColourId,bone);
    skin.setColour(juce::PopupMenu::highlightedBackgroundColourId,juce::Colour::fromRGB(28,61,55));
    skin.setColour(juce::PopupMenu::highlightedTextColourId,bone);
    theme=juce::jlimit(0,2,int(p.parameters.state.getProperty("uiTheme",0)));
    skin.setTheme(theme);
    for(int i=0;i<7;++i) {
        styleSlider(faders[i],true);
        faders[i].setComponentID("fader-"+juce::String(lanes[i]).toLowerCase());
        addAndMakeVisible(faders[i]);
        const auto id=juce::StringArray{"depth","speed","delay","spread","cross","dry","wet"}[i];
        if(auto* param=p.parameters.getParameter(id))
            faders[i].setDoubleClickReturnValue(true,param->convertFrom0to1(param->getDefaultValue()));
        label(faderLabels[i],lanes[i]);addAndMakeVisible(faderLabels[i]);
        faders[i].onValueChange=[this,i] {
            faders[i].setTooltip(juce::String(lanes[i])+" : "+juce::String(faders[i].getValue(),2));
        };
        faders[i].onDragStart=[this,i] {faderDragStart[size_t(i)]=faders[i].getValue();};
        faders[i].onDragEnd=[this,i] {
            if(std::abs(faderDragStart[size_t(i)]-faders[i].getValue())>1.0e-6)
                markPresetCustom();
        };
        faderLinks[i]=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            p.parameters,id,faders[i]);
    }
    styleSlider(order,true);
    order.setComponentID("fader-order");
    order.setRange(1,8,1);
    order.setDoubleClickReturnValue(true,3);
    order.setTooltip("Number of stacked voices: 1 to 8");
    order.onDragStart=[this] {orderDragStart=order.getValue();};
    order.onDragEnd=[this] {
        if(std::abs(orderDragStart-order.getValue())>1.0e-6)
            markPresetCustom();
    };
    addAndMakeVisible(order);
    orderLink=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        p.parameters,"order",order);

    for(int i=0;i<7;++i) {
        if(i==2)continue; // Output ID remains host-compatible; no visible knob or attachment.
        styleSlider(knobs[i],false);
        knobs[i].setComponentID("tone-"+juce::String(i));
        addAndMakeVisible(knobs[i]);
        label(knobLabels[i],i==0?"FEEDBACK":i==1?"TONE":i==2?"OUTPUT":"COLOR");
        knobLabels[i].setComponentID("knob-label-"+juce::String(i));
        addAndMakeVisible(knobLabels[i]);
        knobs[i].onValueChange=[this,i] {
            const auto value=juce::String(juce::roundToInt(knobs[i].getValue()*100.))+"%";
            knobLabels[i].getProperties().set("valueText",value);knobLabels[i].repaint();
            knobs[i].setTooltip(knobLabels[i].getText()+" : "+juce::String(knobs[i].getValue(),2));
        };
        knobs[i].onDragStart=[this,i] {knobDragStart[size_t(i)]=knobs[i].getValue();};
        knobs[i].onDragEnd=[this,i] {
            if(std::abs(knobDragStart[size_t(i)]-knobs[i].getValue())>1.0e-6)
                markPresetCustom();
        };
        const auto id=i==0?"feedback":i==1?"tone":i==2?"output":
                      i==3?"extra0":i==4?"extra1":i==5?"extra2":"extra3";
        if(auto* param=p.parameters.getParameter(id))
            knobs[i].setDoubleClickReturnValue(true,param->convertFrom0to1(param->getDefaultValue()));
        knobLinks[i]=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            p.parameters,id,knobs[i]);
    }
    editNext.setComponentID("edit-next");
    editNext.setTooltip("Edit next enabled effect; audio layers keep playing");
    editNext.setVisible(false); // solo and legacy sessions have no next effect
    editNext.onClick=[this] {
        const auto* current=processor.parameters.getRawParameterValue("mode");
        const int activeMode=current?int(current->load(std::memory_order_relaxed)):0;
        int currentIndex=-1;
        for(size_t i=0;i<visibleModes.size();++i)
            if(visibleModes[i]==activeMode)currentIndex=int(i);
        for(int step=1;step<=int(visibleModes.size());++step) {
            const int i=(currentIndex+step+int(visibleModes.size()))%
                        int(visibleModes.size());
            const auto* flag=processor.parameters.getRawParameterValue(
                SkellFlangAudioProcessor::layerParameterIDs[size_t(i)]);
            if(!flag||flag->load(std::memory_order_relaxed)<=.5f)continue;
            if(auto* focus=processor.parameters.getParameter("mode")) {
                focus->beginChangeGesture();
                focus->setValueNotifyingHost(
                    focus->convertTo0to1(float(visibleModes[size_t(i)])));
                focus->endChangeGesture();
            }
            updateMode();
            return;
        }
    };
    addAndMakeVisible(editNext);
    for(int i=0;i<4;++i) {
        auto& button=macroTabs[size_t(i)];
        button.setComponentID("macro-"+juce::String(i));
        button.setTooltip("Select a character parameter to edit");
        button.onClick=[this,i]{
            selectedMacro=i;
            updateMacroSelection();
        };
        addAndMakeVisible(button);
    }
    for(int i=0;i<5;++i) {
        const int mode=visibleModes[size_t(i)];
        auto& button=tabs[size_t(i)];
        button.setButtonText(modes[mode]);
        button.setTooltip("Click: solo effect. Double-click: add/remove layer. Shift-click: add or edit.");
        button.setComponentID("mode-"+juce::String(mode));
        button.setClickingTogglesState(false);
        addAndMakeVisible(button);
        button.onClick=[this,i,mode] {
            const auto read=[this](const char* id,float fallback) {
                const auto* v=processor.parameters.getRawParameterValue(id);
                return v?v->load(std::memory_order_relaxed):fallback;
            };
            const auto edit=[this,&read](const char* id,float value) {
                if(read(id,-999.f)==value)return;
                if(auto* q=processor.parameters.getParameter(id)) {
                    q->beginChangeGesture();q->setValueNotifyingHost(q->convertTo0to1(value));q->endChangeGesture();
                }
            };
            std::array<bool,5> old{};
            const int focus=int(read("mode",0.f));
            const bool legacy=read("layerMode",1.f)<.5f
#if defined(SKELLFLANG_RAW_ENGINE)
                ||processor.rawFlangusExclusive()
#endif
                ;
            for(std::size_t j=0;j<old.size();++j)
                old[j]=legacy?visibleModes[j]==focus:
                    read(SkellFlangAudioProcessor::layerParameterIDs[j],0.f)>.5f;
            if(std::none_of(old.begin(),old.end(),[](bool b){return b;})) {
                const auto it=std::find(visibleModes.begin(),visibleModes.end(),focus);
                old[it==visibleModes.end()?0:std::size_t(it-visibleModes.begin())]=true;
            }
            const bool shift=juce::ModifierKeys::currentModifiers.isShiftDown();
            const bool doubleClick=tabs[size_t(i)].gestureClicks()>=2&&!shift;
            auto next=old;
            int nextFocus=mode;
            if(doubleClick) {
                if(haveClickSnapshot&&lastClickedTab==i)next=beforeTabClick;
                const auto index=size_t(i);
                if(next[index]&&std::count(next.begin(),next.end(),true)>1) {
                    next[index]=false;
                    const auto previous=std::find(visibleModes.begin(),visibleModes.end(),focus);
                    nextFocus=(previous!=visibleModes.end()&&next[size_t(previous-visibleModes.begin())])?
                        focus:visibleModes[size_t(std::find(next.begin(),next.end(),true)-next.begin())];
                } else next[index]=true;
                haveClickSnapshot=false;
            } else if(shift) {
                next[size_t(i)]=true;
                haveClickSnapshot=false;
            } else {
                beforeTabClick=old;lastClickedTab=i;haveClickSnapshot=true;
                next.fill(false);next[size_t(i)]=true;
            }
            // Enable new layers before disabling old ones; the audio thread
            // fades the old/new weights. Never generate an intentional all-off state.
            for(std::size_t j=0;j<next.size();++j)
                if(next[j])edit(SkellFlangAudioProcessor::layerParameterIDs[j],1.f);
            for(std::size_t j=0;j<next.size();++j)
                if(!next[j])edit(SkellFlangAudioProcessor::layerParameterIDs[j],0.f);
#if defined(SKELLFLANG_RAW_ENGINE)
            edit("skellyRawExclusiveLegacy",0.f);
#endif
            edit("layerMode",1.f);edit("mode",float(nextFocus));
            if(old!=next||legacy)markPresetCustom();
            updateMode();
        };
    }
    // Old TO/MORPH IDs remain valid for existing FL Studio projects.
    for(int i=0;i<5;++i)
        shape.addItem(juce::StringArray{"Sine","Triangle","Saw+","Saw-","Square"}[i],i+1);
    shape.setComponentID("lfo-wave");
    shape.setTooltip("Select LFO movement waveform");
    sync.setComponentID("lfo-sync");
    sync.setButtonText("");
    sync.setTooltip("Sync movement to FL Studio tempo");
    addAndMakeVisible(shape);
    shapeLink=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        p.parameters,"lfoShape",shape);
    sync.setClickingTogglesState(true);
    sync.setTooltip("Sync LFO motion to your host tempo");
    addAndMakeVisible(sync);
    syncLink=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        p.parameters,"lfoSync",sync);
    // Keep the automatable power parameter and attachment, but no ACTIVE/BYPASS
    // banner. Processing can be enabled in the gear menu or by host automation.
    power.setClickingTogglesState(true);
    power.setVisible(false);
    powerLink=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        p.parameters,"power",power);

    skull.setComponentID("skull");skull.setTooltip("Cycle Skell-Flang skins");
    settings.setComponentID("settings");settings.setTooltip("Plugin settings and window size");
    preset.setComponentID("preset");preset.setTooltip("Open the Skell-Flang sound library");
    addAndMakeVisible(skull);addAndMakeVisible(settings);
    addAndMakeVisible(preset);
    skull.onClick=[this]{
        theme=(theme+1)%3;
        processor.parameters.state.setProperty("uiTheme",theme,nullptr);
        updateMode(); // Theme independent of selected effect and macro.
    };
    const juce::Component::SafePointer<SkellFlangAudioProcessorEditor> safeEditor(this);
    preset.onClick=[this,safeEditor] {
        juce::PopupMenu menu;
        // PopupMenu is its own top-level component in a VST host. Explicit
        // setLookAndFeel prevents the stock OS-style popup in FL Studio.
        menu.setLookAndFeel(&skin);
        menu.addSectionHeader("SKELL SOUND LIBRARY");
        const auto selected=processor.parameters.state.getProperty("presetName","INIT").toString();
        menu.addItem(1,"INIT - Neutral Start",true,selected=="INIT");
        menu.addSeparator();
        const char* groups[]{"CHORUS / ENSEMBLE","FLANGER / COMB","FLANGUS",
                             "ORBIT / SPATIAL","DIMENSION / DOUBLE"};
        const int offsets[]{1,4,7,10,13};
        for(int group=0;group<5;++group) {
            juce::PopupMenu sounds;
            sounds.setLookAndFeel(&skin);
            for(int j=0;j<3;++j) {
                const int index=offsets[group]+j;
                sounds.addItem(index+1,presets[size_t(index)],true,
                               selected==presets[size_t(index)]);
            }
            if(group==0||group==2) {
                sounds.addSeparator();
                const int first=group==0?skellflang::flfactory::chorusDefaultIndex:skellflang::flfactory::flangusDefaultIndex;
                const int last=group==0?skellflang::flfactory::chorusLowEnhanceIndex:first;
                for(int index=first;index<=last;++index)
                    sounds.addItem(index+1,presets[size_t(index)],true,selected==presets[size_t(index)]);
            }
            menu.addSubMenu(groups[group],sounds,true);
        }
        menu.showMenuAsync(popupOptions(preset,*this),
            [safeEditor](int result){
                if(safeEditor&&result>=1&&result<=int(presets.size())) {
                    safeEditor->processor.applyFactoryPreset(result-1);
                    safeEditor->updateMode();
                }
            });
    };
    settings.onClick=[this,safeEditor]{
        juce::PopupMenu menu;
        menu.setLookAndFeel(&skin);
        menu.addSectionHeader("SKELL-FLANG SETTINGS");
        const auto* active=processor.parameters.getRawParameterValue("power");
        const bool powered=active&&active->load(std::memory_order_relaxed)>.5f;
        menu.addItem(1,"Effect enabled",true,powered);
        const auto* enhanced=processor.parameters.getRawParameterValue("enhancedMotion");
        menu.addItem(66,"Enhanced Motion (Dimension)",true,enhanced&&enhanced->load(std::memory_order_relaxed)>.5f);
        menu.addSeparator();
        // Short top-level menu; keep raw import/export and window choices
        // in their own clearly named sections at every screen size.
        juce::PopupMenu chorusMenu;chorusMenu.setLookAndFeel(&skin);
        chorusMenu.addItem(68,"Import FL preset / raw state...");
        chorusMenu.addItem(67,"Reset to Chorus default");
        chorusMenu.addItem(69,"Export Chorus raw state...");
        menu.addSubMenu("Chorus settings",chorusMenu);
        juce::PopupMenu flangerMenu;flangerMenu.setLookAndFeel(&skin);
        flangerMenu.addItem(70,"Import FL preset / raw state...");
        flangerMenu.addItem(71,"Reset to Flanger default");
        flangerMenu.addItem(72,"Export Flanger raw state...");
        menu.addSubMenu("Flanger settings",flangerMenu);
#if defined(SKELLFLANG_RAW_ENGINE)
        juce::PopupMenu flangusMenu;flangusMenu.setLookAndFeel(&skin);
        flangusMenu.addItem(63,"Import FL preset / raw state...");
        flangusMenu.addItem(61,"Reset to Flangus default");
        flangusMenu.addItem(62,"Enter exact raw integers...");
        flangusMenu.addSeparator();
        flangusMenu.addItem(64,"Export original 32-byte record...");
        flangusMenu.addItem(65,"Export SFLG v1...");
        menu.addSubMenu("Flangus settings",flangusMenu);
#endif
        juce::PopupMenu sizes;sizes.setLookAndFeel(&skin);
        const char* names[]{"Compact - 540 px","Comfort - 720 px",
                            "Large - 900 px","Studio - 1080 px"};
        const int widths[]{540,720,900,1080};
        for(int i=0;i<4;++i)
            sizes.addItem(10+i,names[i],true,getWidth()==widths[i]);
        menu.addSubMenu("Window size",sizes);
        juce::PopupMenu world;world.setLookAndFeel(&skin);
        world.addItem(50,processor.worldLink.requested()?"Leave SkellWorld":"Join SkellWorld");
        world.addItem(51,processor.worldLink.online()
            ? ("Connected - "+juce::String(processor.worldLink.peerCount())+" peers")
            : (processor.worldLink.requested()?"Connecting to local hub":"Offline - opt in to connect"),false,false);
        menu.addSubMenu("SkellWorld",world);
        menu.showMenuAsync(popupOptions(settings,*this),
            [safeEditor](int item){
                if(!safeEditor)return;
                if(item==70||item==72){safeEditor->chooseFlangerFile(item==72);return;}
                if(item==71){safeEditor->applyFlangerSettings(skellflang::NativeFlangerPath::defaults);return;}
#if defined(SKELLFLANG_RAW_ENGINE)
                if(item==61){safeEditor->applyRawSettings(skellflang::rawsettings::defaults);return;}
                if(item==62){safeEditor->openRawEntry();return;}
                if(item>=63&&item<=65){safeEditor->chooseRawFile(item!=63,item==65);return;}
#endif
                if(item==67){safeEditor->applyClassicSettings(skellflang::classicchorus::defaults);return;}
                if(item==68||item==69){safeEditor->chooseClassicFile(item==69);return;}
                if(item==66) {
                    if(auto* v=safeEditor->processor.parameters.getParameter("enhancedMotion")) {
                        v->beginChangeGesture();
                        v->setValueNotifyingHost(v->getValue()>.5f?0.f:1.f);
                        v->endChangeGesture();
                        safeEditor->markPresetCustom();
                    }
                } else if(item==50) {
                    // UI thread only; never send networking or thread actions
                    // through processBlock or JUCE parameter automation.
                    if(safeEditor->processor.worldLink.requested())
                        safeEditor->processor.worldLink.leave();
                    else
                        safeEditor->processor.worldLink.join();
                } else if(item==1) {
                    if(auto* v=safeEditor->processor.parameters.getParameter("power")) {
                        v->beginChangeGesture();
                        v->setValueNotifyingHost(v->convertTo0to1(
                            v->getValue()>.5f?0.f:1.f));
                        v->endChangeGesture();
                    }
                } else if(item>=10&&item<14) {
                    const int width[]={540,720,900,1080};
                    const int w=width[item-10];
                    safeEditor->processor.parameters.state.setProperty("uiWidth",w,nullptr);
                    safeEditor->setSize(w,juce::roundToInt(w*double(baseH)/baseW));
                }
            });
    };

    setResizable(true,true);
    if(auto* c=getConstrainer())c->setFixedAspectRatio(double(baseW)/baseH);
    setResizeLimits(540,375,1080,750);
    const int savedWidth=juce::jlimit(540,1080,
        int(p.parameters.state.getProperty("uiWidth",540)));
    setSize(savedWidth,juce::roundToInt(savedWidth*double(baseH)/baseW));
    updateMode();
    startTimerHz(30);
}
SkellFlangAudioProcessorEditor::~SkellFlangAudioProcessorEditor(){
    stopTimer();
    // Cancel owned asynchronous dialogs before tearing down their LookAndFeel.
    classicFileChooser.reset();
#if defined(SKELLFLANG_RAW_ENGINE)
    rawFileChooser.reset();
#endif
    juce::PopupMenu::dismissAllActiveMenus();
    // Detach parameter listeners while all of their controls are still alive.
    for(auto& link:faderLinks)link.reset();
    orderLink.reset();
    for(auto& link:knobLinks)link.reset();
    shapeLink.reset();powerLink.reset();syncLink.reset();
    setLookAndFeel(nullptr);
}

void SkellFlangAudioProcessorEditor::resized() {
    const int currentWidth=getWidth();
    if(currentWidth>=540&&currentWidth<=1080&&
       int(processor.parameters.state.getProperty("uiWidth",540))!=currentWidth)
        processor.parameters.state.setProperty("uiWidth",currentWidth,nullptr);
    const float scale=currentWidth/float(baseW);
    const auto faderFont=11.8f*scale*compactTextBoost(scale);
    const auto knobFont=11.2f*scale*compactTextBoost(scale);
    for(auto& text:faderLabels)text.setFont(type(faderFont));
    for(auto& text:knobLabels)text.setFont(type(knobFont));
    auto place=[scale](juce::Component& c,int x,int y,int w,int h){
        c.setBounds(juce::roundToInt(x*scale),juce::roundToInt(y*scale),
                    juce::roundToInt(w*scale),juce::roundToInt(h*scale));
    };
    // Same overall instrument-rack layout, with three primary tone knobs.
    // Four contextual macro parameters remain available by selection.
    place(skull,17,12,40,35);
    place(preset,350,12,244,34);
    place(settings,658,13,36,32);
    for(int i=0;i<5;++i)
        place(tabs[size_t(i)],20+i*139,77,124,29);
    place(order,25,169,52,142);
    for(int i=0;i<7;++i) {
        place(faders[size_t(i)],93+i*62,169,49,142);
        place(faderLabels[size_t(i)],88+i*62,316,59,21);
    }
    for(int i=0;i<2;++i) {
        const int x=143+i*106;
        place(knobs[size_t(i)],x,363,59,55);
        place(knobLabels[size_t(i)],x-12,420,83,24);
    }
    for(int i=3;i<7;++i) {
        place(knobs[size_t(i)],618,363,64,55);
        place(knobLabels[size_t(i)],604,420,92,24);
    }
    for(int i=0;i<4;++i) {
        const int column=i%2, row=i/2;
        place(macroTabs[size_t(i)],383+column*108,374+row*29,98,25);
    }
    place(shape,553,288,143,25);
    place(sync,610,13,32,32);
    // Keep the action inline with the focused layer title at every UI scale.
    updateEditChevronBounds();
}
void SkellFlangAudioProcessorEditor::updateEditChevronBounds() {
    const auto* focused=processor.parameters.getRawParameterValue("mode");
    const int mode=std::clamp(focused?int(focused->load(std::memory_order_relaxed)):0,0,7);
    const float scale=getWidth()/float(baseW);
    editNext.setBounds(juce::roundToInt(editChevronX(mode,scale)*scale),
                       juce::roundToInt(352.f*scale),
                       juce::roundToInt(29.f*scale),
                       juce::roundToInt(21.f*scale));
}
void SkellFlangAudioProcessorEditor::markPresetCustom() {
    // Keep the sound library honest when a user edits a factory patch.
    // Callback is only used for explicit mouse drags or layer toggles; host
    // automation and factory preset loads never mark the name as CUSTOM.
    if(processor.parameters.state.getProperty("presetName","INIT")=="CUSTOM")return;
    processor.parameters.state.setProperty("presetName","CUSTOM",nullptr);
    preset.setButtonText("CUSTOM");
}
#if defined(SKELLFLANG_RAW_ENGINE)
void SkellFlangAudioProcessorEditor::bindRawControls(bool native) {
    const char* legacyIds[]{"order","depth","speed","delay","spread","cross","dry","wet"};
    for(std::size_t k=0;k<8;++k) {
        auto& slider=k==0?order:faders[k-1];
        auto& link=k==0?orderLink:faderLinks[k-1];
        link.reset();
        const auto fi=size_t(skellflang::NativeFlangerPath::lanes[k]);
        const auto* id=shownFlanger?skellflang::NativeFlangerPath::ids[fi]:shownChorus?skellflang::classicchorus::ids[k]:native?skellflang::RawFlangusPath::ids[k]:legacyIds[k];
        slider.getProperties().set("rawFlangus",native||shownChorus||shownFlanger);
        slider.getProperties().remove("displayValue");
        if(k>0)faderLabels[k-1].setText(shownFlanger?skellflang::NativeFlangerPath::shortNames[fi]:shownChorus?skellflang::classicchorus::shortNames[k]:lanes[k-1],juce::dontSendNotification);
        link=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.parameters,id,slider);
        if(auto* param=processor.parameters.getParameter(id))
            slider.setDoubleClickReturnValue(true,param->convertFrom0to1(param->getDefaultValue()));
        auto* control=&slider;
        slider.onValueChange=[this,control,k,fi] {
            if(shownFlanger) {
                const auto raw=juce::roundToInt(control->getValue());
                const auto value=juce::String(skelly::flangerfx::paramText(int(fi),float(raw)/float(skellflang::NativeFlangerPath::maximum[fi])));
                control->getProperties().set("displayValue",value.replace(" ",""));
                control->setTooltip(juce::String(skelly::flangerfx::paramName(int(fi)))+" : "+value);
                control->repaint();
            } else if(shownChorus) {
                const int raw=juce::roundToInt(control->getValue());
                const auto physical=k==1?juce::String(5.f*raw/5000.f,2)+" ms":juce::String(skelly::fruitychorusfx::paramText(int(k),float(raw)/float(skellflang::classicchorus::maximum[k])));
                juce::String compact=physical;
                if(k>=6) {
                    if(physical=="parabola")compact="PARA";
                    else if(physical=="sharp sine")compact="S-SIN";
                    else compact=physical.toUpperCase();
                } else compact=compact.replace(" ","");
                control->getProperties().set("displayValue",compact);
                control->setTooltip(juce::String(skellflang::classicchorus::names[k])+" : "+juce::String(raw)+" raw / "+physical);
                control->repaint();
            } else if(shownRaw) {
                const auto raw=juce::roundToInt(control->getValue());
                const float lo=float(skellflang::rawsettings::minimum[k]),hi=float(skellflang::rawsettings::maximum[k]);
                const auto physical=skell::flangusfx::paramText(int(k),(float(raw)-lo)/(hi-lo));
                // Keep signed raw values visible on the fader, and the exact
                // physical mapping accessible through its tooltip.
                control->setTooltip(juce::String(skellflang::rawsettings::names[k])+" : "+juce::String(raw)+" raw / "+juce::String(physical));
                control->repaint();
            } else control->setTooltip(juce::String(skellflang::rawsettings::names[k])+" : "+juce::String(control->getValue(),2));
            if(shownChorus||shownRaw||shownFlanger){const float scale=getWidth()/float(baseW);
                repaint(juce::roundToInt(113.f*scale),juce::roundToInt(383.f*scale),juce::roundToInt(581.f*scale),juce::roundToInt(52.f*scale));}
        };
        slider.onValueChange();slider.repaint();
    }
}
void SkellFlangAudioProcessorEditor::applyRawSettings(const skellflang::rawsettings::State& state) {
    if(!skellflang::rawsettings::validate(state))return;
    for(std::size_t k=0;k<state.size();++k)
        if(auto* p=processor.parameters.getParameter(skellflang::RawFlangusPath::ids[k])) {
            p->beginChangeGesture();p->setValueNotifyingHost(p->convertTo0to1(float(state[k])));p->endChangeGesture();
        }
    markPresetCustom();
}
void SkellFlangAudioProcessorEditor::openRawEntry() {
    const auto current=processor.rawFlangusSettings();
    auto* dialog=new juce::AlertWindow("Native Flangus","Enter exact signed integers.",juce::MessageBoxIconType::NoIcon);
    for(std::size_t k=0;k<current.size();++k) {
        const juce::String key=skellflang::rawsettings::names[k];
        dialog->addTextEditor(key,juce::String(current[k]),key+" ("+juce::String(skellflang::rawsettings::minimum[k])+" to "+juce::String(skellflang::rawsettings::maximum[k])+")");
    }
    dialog->addButton("Apply",1);dialog->addButton("Cancel",0);
    juce::Component::SafePointer<SkellFlangAudioProcessorEditor> safe(this);
    dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,dialog](int result) {
        if(result!=1||!safe)return;
        skellflang::rawsettings::State state{};
        for(std::size_t k=0;k<state.size();++k) {
            const auto key=skellflang::rawsettings::names[k];
            const auto value=dialog->getTextEditorContents(key).trim().toStdString();
            const auto parsed=std::from_chars(value.data(),value.data()+value.size(),state[k]);
            if(parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||state[k]<skellflang::rawsettings::minimum[k]||state[k]>skellflang::rawsettings::maximum[k]) {
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Invalid raw value",juce::String(key)+" is not an integer in the allowed range.");return;
            }
        }
        safe->applyRawSettings(state);
    }),true);
}
void SkellFlangAudioProcessorEditor::chooseRawFile(bool save,bool versioned) {
    if(rawFileChooser)return;
    const auto extension=versioned?".sflg":".bin";
    const auto initial=juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(juce::String("Flangus")+extension);
    rawFileChooser=std::make_unique<juce::FileChooser>(save?"Export native settings":"Import native settings",initial,save?juce::String("*")+extension:juce::String("*.fst;*.bin;*.sflg"));
    juce::Component::SafePointer<SkellFlangAudioProcessorEditor> safe(this);
    const int flags=save?(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting):(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles);
    rawFileChooser->launchAsync(flags,[safe,save,versioned,extension](const juce::FileChooser& chooser) {
        if(!safe)return;
        auto file=chooser.getResult();
        juce::MessageManager::callAsync([safe]{if(safe)safe->rawFileChooser.reset();});
        if(file==juce::File{})return;
        auto fail=[](const juce::String& reason){juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Native Flangus settings",reason);};
        if(save) {
            if(!file.hasFileExtension(extension)){fail("Choose the requested file extension.");return;}
            const auto state=safe->processor.rawFlangusSettings();
            if(versioned) {
                skellflang::rawsettings::VersionedRecord record{};
                if(!skellflang::rawsettings::encodeVersioned(state,record)||!file.replaceWithData(record.data(),record.size()))fail("Could not write versioned settings.");
            } else {
                skellflang::rawsettings::Record record{};
                if(!skellflang::rawsettings::encode(state,record)||!file.replaceWithData(record.data(),record.size()))fail("Could not write raw settings.");
            }
            return;
        }
        const bool fst=file.hasFileExtension("fst");
        if((!fst&&!file.hasFileExtension("bin;sflg"))||file.getSize()<=0||
            file.getSize()>(fst?juce::int64(skellflang::flpreset::maximumBytes):40)){
            fail("Unsupported file or size. Choose an FL .fst, 32-byte raw record or SFLG v1.");return;
        }
        juce::MemoryBlock bytes;
        if(!file.loadFileAsData(bytes)){fail("Could not read settings.");return;}
        skellflang::rawsettings::State state{};
        if(fst){
            const auto status=skellflang::flpreset::decodeFlangus(bytes.getData(),bytes.getSize(),state);
            if(status!=skellflang::flpreset::Error::none){fail(skellflang::flpreset::message(status));return;}
            safe->applyRawSettings(state);return;
        }
        const auto result=skellflang::rawsettings::decode(bytes.getData(),bytes.getSize(),state);
        if(!result) {
            juce::String reason(result.error);
            if(result.parameter>=0)reason+=": "+juce::String(skellflang::rawsettings::names[std::size_t(result.parameter)]);
            fail(reason);return;
        }
        safe->applyRawSettings(state);
    });
}
#endif
void SkellFlangAudioProcessorEditor::bindClassicMacros(bool classic) {
    const char* oldIds[]{"extra0","extra1","extra2","extra3"};
    for(std::size_t k=0;k<4;++k) {
        auto& slider=knobs[k+3];auto& link=knobLinks[k+3];link.reset();
        const auto fi=size_t(skellflang::NativeFlangerPath::macros[k]);
        const auto* id=shownFlanger?skellflang::NativeFlangerPath::ids[fi]:classic?skellflang::classicchorus::ids[k+8]:oldIds[k];
        link=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.parameters,id,slider);
        if(auto* q=processor.parameters.getParameter(id))
            slider.setDoubleClickReturnValue(true,q->convertFrom0to1(q->getDefaultValue()));
        slider.onValueChange=[this,k,fi] {
            auto& control=knobs[k+3];
            if(shownFlanger){
                const auto value=juce::String(skelly::flangerfx::paramText(int(fi),float(control.getValue())/float(skellflang::NativeFlangerPath::maximum[fi])));
                knobLabels[k+3].getProperties().set("valueText",value);
                control.setTooltip(juce::String(skelly::flangerfx::paramName(int(fi)))+" : "+value);
            } else if(shownChorus) {
                const int raw=juce::roundToInt(control.getValue());
                const auto physical=juce::String(skelly::fruitychorusfx::paramText(int(k+8),float(raw)/float(skellflang::classicchorus::maximum[k+8])));
                knobLabels[k+3].getProperties().set("valueText",physical);
                control.setTooltip(juce::String(skellflang::classicchorus::names[k+8])+" : "+juce::String(raw)+" raw / "+physical);
            } else {
                knobLabels[k+3].getProperties().set("valueText",juce::String(juce::roundToInt(control.getValue()*100.))+"%");
                control.setTooltip(knobLabels[k+3].getText()+" : "+juce::String(control.getValue(),2));
            }
            knobLabels[k+3].repaint();
            if(shownChorus){const float scale=getWidth()/float(baseW);
                repaint(juce::roundToInt(113.f*scale),juce::roundToInt(383.f*scale),juce::roundToInt(240.f*scale),juce::roundToInt(52.f*scale));}
        };
        slider.onValueChange();
    }
}
void SkellFlangAudioProcessorEditor::applyClassicSettings(const skellflang::classicchorus::State& s) {
    if(!skellflang::classicchorus::valid(s))return;
    for(std::size_t k=0;k<s.size();++k)
        if(auto* q=processor.parameters.getParameter(skellflang::classicchorus::ids[k])){
            q->beginChangeGesture();q->setValueNotifyingHost(q->convertTo0to1(float(s[k])));q->endChangeGesture();
        }
    markPresetCustom();
}
void SkellFlangAudioProcessorEditor::chooseClassicFile(bool save) {
    if(classicFileChooser)return;
    const auto initial=juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Chorus.bin");
    classicFileChooser=std::make_unique<juce::FileChooser>(save?"Export Chorus raw state":"Import Chorus FL preset or raw state",initial,save?"*.bin":"*.fst;*.bin");
    juce::Component::SafePointer<SkellFlangAudioProcessorEditor> safe(this);
    const int flags=save?(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting):(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles);
    classicFileChooser->launchAsync(flags,[safe,save](const juce::FileChooser& chooser) {
        if(!safe)return;
        const auto file=chooser.getResult();
        juce::MessageManager::callAsync([safe]{if(safe)safe->classicFileChooser.reset();});
        if(file==juce::File{})return;
        const auto fail=[](const juce::String& reason){juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Chorus settings",reason);};
        if(save) {
            skellflang::classicchorus::Record record{};
            if(!file.hasFileExtension("bin")||!skellflang::classicchorus::encode(safe->processor.classicChorusSettings(),record)||!file.replaceWithData(record.data(),record.size()))fail("Could not write the 52-byte Chorus raw record.");
            return;
        }
        const bool fst=file.hasFileExtension("fst");
        if((!fst&&!file.hasFileExtension("bin"))||file.getSize()<=0||
            file.getSize()>(fst?juce::int64(skellflang::flpreset::maximumBytes):52)){
            fail("Unsupported file or size. Choose an FL .fst or 52-byte Chorus record.");return;
        }
        juce::MemoryBlock bytes;skellflang::classicchorus::State state{};
        if(!file.loadFileAsData(bytes)){fail("Could not read settings.");return;}
        if(fst){
            const auto status=skellflang::flpreset::decodeChorus(bytes.getData(),bytes.getSize(),state);
            if(status!=skellflang::flpreset::Error::none){fail(skellflang::flpreset::message(status));return;}
        } else if(!skellflang::classicchorus::decode(bytes.getData(),bytes.getSize(),state)){
            fail("Expected a valid 52-byte Chorus raw payload.");return;
        }
        safe->applyClassicSettings(state);
    });
}
void SkellFlangAudioProcessorEditor::applyFlangerSettings(const skellflang::NativeFlangerPath::State& s) {
    if(!skellflang::NativeFlangerPath::valid(s))return;
    for(size_t k=0;k<s.size();++k)if(auto* q=processor.parameters.getParameter(skellflang::NativeFlangerPath::ids[k])){
        q->beginChangeGesture();q->setValueNotifyingHost(q->convertTo0to1(float(s[k])));q->endChangeGesture();
    }
    markPresetCustom();
}
void SkellFlangAudioProcessorEditor::chooseFlangerFile(bool save) {
    if(classicFileChooser)return;
    auto initial=juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Flanger.bin");
    classicFileChooser=std::make_unique<juce::FileChooser>(save?"Export Flanger settings":"Import Flanger settings",initial,save?"*.bin":"*.fst;*.bin");
    juce::Component::SafePointer<SkellFlangAudioProcessorEditor> safe(this);
    const int flags=save?(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting):(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles);
    classicFileChooser->launchAsync(flags,[safe,save](const juce::FileChooser& chooser){
        if(!safe)return;auto file=chooser.getResult();juce::MessageManager::callAsync([safe]{if(safe)safe->classicFileChooser.reset();});
        if(file==juce::File{})return;
        auto fail=[](const juce::String& reason){juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Flanger settings",reason);};
        if(save){
            if(!file.hasFileExtension("bin")){fail("Choose a .bin file.");return;}
            std::array<std::uint8_t,52> record{};record[0]=1;const auto state=safe->processor.flangerSettings();
            for(size_t k=0;k<state.size();++k)for(size_t b=0;b<4;++b)record[4+4*k+b]=std::uint8_t(std::uint32_t(state[k])>>(8*b));
            if(!file.replaceWithData(record.data(),record.size()))fail("Could not write Flanger raw state.");return;
        }
        const bool fst=file.hasFileExtension("fst");
        if((!fst&&!file.hasFileExtension("bin"))||file.getSize()<=0||file.getSize()>(fst?juce::int64(skellflang::flpreset::maximumBytes):52)){fail("Choose an FL .fst or 52-byte Flanger raw record.");return;}
        juce::MemoryBlock bytes;skellflang::NativeFlangerPath::State state{};
        if(!file.loadFileAsData(bytes)){fail("Could not read settings.");return;}
        if(fst){auto status=skellflang::flangerpreset::decodeFST(bytes.getData(),bytes.getSize(),state);if(status!=skellflang::flpreset::Error::none){fail(skellflang::flpreset::message(status));return;}}
        else if(!skellflang::flangerpreset::decodeRaw(bytes.getData(),bytes.getSize(),state)){fail("Invalid Flanger raw record.");return;}
        safe->applyFlangerSettings(state);
    });
}
void SkellFlangAudioProcessorEditor::updateMode() {
    const auto* raw=processor.parameters.getRawParameterValue("mode");
    const int selected=std::clamp(raw?int(raw->load(std::memory_order_relaxed)):0,0,7);
    const auto* layering=processor.parameters.getRawParameterValue("layerMode");
    const bool legacy=layering&&layering->load(std::memory_order_relaxed)<.5f;
    const bool chorus=selected==0;
    const bool chorusUnavailable=chorus&&processor.classicChorusStatus()==0;
    const bool chorusChanged=chorus!=shownChorus||chorusUnavailable!=shownChorusUnavailable;
    const bool flanger=selected==1;
    const bool rebindChorus=chorus!=shownChorus||flanger!=shownFlanger;
    shownFlanger=flanger;
    shownChorus=chorus;shownChorusUnavailable=chorusUnavailable;
    if(rebindChorus)bindClassicMacros(chorus);
#if defined(SKELLFLANG_RAW_ENGINE)
    const bool unavailable=processor.rawFlangusRequested()&&processor.rawEngineStatus()==0;
    const bool native=processor.rawFlangusRequested();
    const bool exclusive=processor.rawFlangusExclusive();
    const bool nativeChanged=native!=shownRaw||unavailable!=shownRawUnavailable;
    if(native!=shownRaw||rebindChorus){shownRaw=native;bindRawControls(native);}
    shownRawUnavailable=unavailable;
#else
    constexpr bool native=false,nativeChanged=false,exclusive=false;
#endif
    std::array<bool,5> layers{};
    for(size_t i=0;i<layers.size();++i) {
        const auto* enabled=processor.parameters.getRawParameterValue(
            SkellFlangAudioProcessor::layerParameterIDs[i]);
        layers[i]=(legacy||exclusive)?(visibleModes[i]==selected):
                       (enabled&&enabled->load(std::memory_order_relaxed)>.5f);
    }
    // Factory presets and host state loads may not change the focused mode:
    // update the visible preset title synchronously, not 33 ms later by timer.
    const juce::String presetName=processor.parameters.state
        .getProperty("presetName","INIT").toString();
    if(preset.getButtonText()!=presetName)preset.setButtonText(presetName);
    const bool modeChanged=selected!=shownMode;
    const bool layersChanged=layers!=shownLayers;
    const auto* powerValue=processor.parameters.getRawParameterValue("power");
    const bool powered=!powerValue||powerValue->load(std::memory_order_relaxed)>.5f;
    const bool powerChanged=shownPower!=powered;
    shownPower=powered;
    int activeCount=0;
    for(bool on:layers)if(on)++activeCount;
    // This is deliberately not enabled in legacy project mode. The button
    // only navigates among genuinely enabled audio engines in Layer Stack.
    const bool canAdvance=!exclusive&&!legacy&&activeCount>1;
    if(editNext.isVisible()!=canAdvance)
        editNext.setVisible(canAdvance);
    if(modeChanged)updateEditChevronBounds();
    if(!modeChanged&&!layersChanged&&!nativeChanged&&!chorusChanged&&!powerChanged&&theme==shownTheme)return;
    shownLayers=layers;
    shownMode=selected;
    shownTheme=theme;
    // Every effect retains a separate identity color regardless of the skull skin.
    skin.setTheme(theme);
    skin.accent=tints[selected]; // unchanged on skull click
    skin.setColour(juce::PopupMenu::highlightedBackgroundColourId,skin.accent.withAlpha(.23f));
    // Components need actual palette updates; changing just the mode tint
    // previously left the entire UI in the original midnight theme.
    for(auto& l:faderLabels)l.setColour(juce::Label::textColourId,skin.secondary);
    for(auto& l:knobLabels)l.setColour(juce::Label::textColourId,skin.secondary);
    for(auto* drop:{&shape}) {
        drop->setColour(juce::ComboBox::backgroundColourId,skin.recess);
        drop->setColour(juce::ComboBox::textColourId,skin.foreground);
        drop->setColour(juce::ComboBox::outlineColourId,skin.outline);
        drop->setColour(juce::ComboBox::arrowColourId,
            skin.themeIndex==2
                ? skin.accent.interpolatedWith(skin.foreground,.55f)
                : skin.accent);
    }
    for(auto& t:tabs){
        t.setColour(juce::TextButton::textColourOffId,skin.foreground);
        t.setColour(juce::TextButton::textColourOnId,skin.foreground);
    }
    for(auto& t:macroTabs) {
        t.setColour(juce::TextButton::textColourOffId,skin.secondary);
        t.setColour(juce::TextButton::textColourOnId,skin.foreground);
        t.repaint();
    }
    for(auto* t:{&preset,&settings,&skull,&sync,&editNext}){
        t->setColour(juce::TextButton::textColourOffId,skin.foreground);
        t->setColour(juce::TextButton::textColourOnId,skin.foreground);
    }
    for(auto& slider:faders)slider.repaint();
    for(auto& slider:knobs)slider.repaint();
    for(auto& tab:tabs)tab.repaint();
    for(auto* button:{&skull,&settings,&preset,&sync,&editNext})button->repaint();
    order.repaint();
    for(int i=0;i<5;++i) {
        tabs[size_t(i)].setToggleState(layers[size_t(i)],
                                       juce::dontSendNotification);
        tabs[size_t(i)].setTooltip(juce::String(modes[visibleModes[size_t(i)]])+
            ": click to solo; double-click to add/remove; Shift-click to add or edit.");
        tabs[size_t(i)].getProperties().set("focused",
            layers[size_t(i)]&&visibleModes[size_t(i)]==selected);
        tabs[size_t(i)].repaint();
    }
    // The user's selected macro remains attached to its original VST3 ID.
    // Host automation still updates all four macros, even if not visible.
    if(modeChanged)selectedMacro=0;
    for(int i=0;i<4;++i) {
        const auto* macroName=flanger?skellflang::NativeFlangerPath::shortNames[size_t(skellflang::NativeFlangerPath::macros[size_t(i)])]:chorus?skellflang::classicchorus::shortNames[size_t(8+i)]:knobNames[selected][i];
        label(knobLabels[size_t(3+i)],macroName);
        knobLabels[size_t(3+i)].setFont(type(
            juce::jlimit(9.f,11.f,11.f*getWidth()/float(baseW))));
        knobLabels[size_t(3+i)].setColour(juce::Label::textColourId,skin.secondary);
        macroTabs[size_t(i)].setButtonText(macroName);
        knobs[size_t(3+i)].onValueChange();
    }
    shape.setVisible(!native&&!chorus&&!flanger);sync.setVisible(!native&&!chorus&&!flanger);
    for(std::size_t k=0;k<2;++k){knobs[k].setVisible(!native&&!chorus&&!flanger);knobLabels[k].setVisible(!native&&!chorus&&!flanger);}
    for(auto& tab:macroTabs)tab.setVisible(!native);
    updateMacroSelection();
    repaint();
}
void SkellFlangAudioProcessorEditor::updateMacroSelection() {
    for(int i=0;i<4;++i) {
        const bool selected=(i==selectedMacro)
#if defined(SKELLFLANG_RAW_ENGINE)
            && !shownRaw
#endif
            ;
        macroTabs[size_t(i)].setToggleState(selected,juce::dontSendNotification);
        macroTabs[size_t(i)].repaint();
        knobs[size_t(3+i)].setVisible(selected);
        knobLabels[size_t(3+i)].setVisible(selected);
        if(selected)knobs[size_t(3+i)].toFront(false);
    }
    repaint();
}
void SkellFlangAudioProcessorEditor::timerCallback() {
    updateMode();
    // Skell Key's segment-strip concept: logarithmic level, fast attack and
    // slow release. This state is UI-only; never touches the audio callback.
    const float rawPeak=std::max(processor.meters.peaks[0].load(std::memory_order_relaxed),
                                 processor.meters.peaks[1].load(std::memory_order_relaxed));
    const float peak=std::isfinite(rawPeak)?juce::jlimit(1.0e-6f,4.f,rawPeak):1.0e-6f;
    const float db=20.f*std::log10(peak);
    const float level=juce::jlimit(0.f,1.f,(db+54.f)/54.f);
    // Preserve the nominal 30 Hz response, independent of message-thread
    // jitter or a temporarily busy host. No meter work on the audio thread.
    const auto now=juce::Time::getMillisecondCounterHiRes();
    const double frames=lastMeterTick>0.?juce::jlimit(0.,6.,(now-lastMeterTick)*.03):1.;
    lastMeterTick=now;
    const int previousSegments=juce::roundToInt(headerLevel*52.f);
    const float alpha=float(1.-std::pow(level>headerLevel?.40:.88,frames));
    headerLevel+=(level-headerLevel)*alpha;
    if(level==0.f&&headerLevel<1.e-5f)headerLevel=0.f;
    const juce::String worldTip=processor.worldLink.requested()
        ? (processor.worldLink.online()
            ? "SkellWorld connected - "+juce::String(processor.worldLink.peerCount())+" peers"
            : "SkellWorld waiting for local hub")
        : "Settings / window size / optional SkellWorld";
    if(settings.getTooltip()!=worldTip)settings.setTooltip(worldTip);
    const float s=getWidth()/float(baseW);
    const auto invalidate=[&](float x,float y,float w,float h){
        repaint(juce::Rectangle<float>(x*s,y*s,w*s,h*s).getSmallestIntegerContainer());
    };
    if(previousSegments!=juce::roundToInt(headerLevel*52.f))invalidate(0,50,baseW,15);
    // Snapshot audio history once per UI frame; unrelated repaints reuse it.
    // Retry next tick when the writer advances during this snapshot.
    std::array<float,64> nextFrame{};
    const auto next=processor.meters.scopeNext.load(std::memory_order_acquire);
    for(unsigned i=0;i<nextFrame.size();++i){
        const float v=processor.meters.scope[(next+i)%64u].load(std::memory_order_relaxed);
        nextFrame[i]=std::isfinite(v)?v:0.f;
    }
    if(next==processor.meters.scopeNext.load(std::memory_order_acquire)&&nextFrame!=scopeFrame){
        scopeFrame=nextFrame;invalidate(551,161,143,104);
    }
    const auto tenth=[](float x){return juce::roundToInt(10.f*(std::isfinite(x)?juce::jlimit(0.f,9999.f,x):0.f));};
    const int cpu=tenth(processor.meters.cpu.load(std::memory_order_relaxed));
    const int bpm=tenth(processor.meters.bpm.load(std::memory_order_relaxed));
    const int pitch=tenth(processor.meters.pitch.load(std::memory_order_relaxed));
    if(cpu!=shownCpuTenths||bpm!=shownBpmTenths){
        shownCpuTenths=cpu;shownBpmTenths=bpm;
        invalidate(0,478,baseW,baseH-478);
    }
    if(pitch!=shownPitchTenths){shownPitchTenths=pitch;if(shownMode==5)invalidate(551,315,145,18);}

}
void SkellFlangAudioProcessorEditor::paint(juce::Graphics& g) {
    const float s=getWidth()/float(baseW);
#if defined(SKELLFLANG_RAW_ENGINE)
    const bool native=shownRaw,unavailable=shownRawUnavailable;
#else
    constexpr bool native=false,unavailable=false;
#endif
    g.fillAll(skin.background);
    g.saveState();
    g.addTransform(juce::AffineTransform::scale(s));

    // Asymmetric "instrument rack" layout: one clean fader deck, one monitor,
    // and context-sensitive controls below. No asset scaling, per-frame blurs,
    // duplicated container frames or continuous full-window gradients.
    g.setColour(skin.surface.withAlpha(skin.themeIndex==2?.98f:.42f));
    g.fillRect(0,0,baseW,48);
    g.setColour(skin.outline);
    g.drawLine(14.f,47.f,706.f,47.f,.75f);
    // Skell Key-inspired discrete feedback strip: 52 restrained segments,
    // illuminated directly by actual stereo peak signal, no decorative L/R.
    constexpr int meterSegments=52;
    const float slot=692.f/float(meterSegments);
    const int active=juce::jlimit(0,meterSegments,
                                  juce::roundToInt(headerLevel*meterSegments));
    for(int i=0;i<meterSegments;++i) {
        const float x=14.f+float(i)*slot;
        const bool lit=i<active;
        const float h=lit?3.8f:1.8f;
        g.setColour(lit?skin.accent.withAlpha(.56f+.39f*i/meterSegments)
                       :skin.secondary.withAlpha(.29f));
        g.fillRoundedRectangle(x,54.f+(4.f-h)*.5f,
                               slot-2.3f,h,.75f);
    }
    // Selected mode is highlighted solely by its illuminated button surface.
    // Removed the redundant two- and three-line underline ornaments.
    // The control deck must be neutral machined charcoal, not a separate
    // blue/purple module. Use the same active theme palette as the rack.
    const juce::Rectangle<float> deck(14.f,124.f,516.f,218.f);
    g.setGradientFill(juce::ColourGradient(
        skin.themeIndex==2?skin.surface.darker(.03f)
                          :skin.surface.brighter(.015f),
        deck.getX(),deck.getY(),
        skin.themeIndex==2?skin.recess.brighter(.04f)
                          :skin.surface.darker(.12f),
        deck.getRight(),deck.getBottom(),false));
    g.fillRoundedRectangle(deck,9.f);
    g.setColour(skin.outline.withAlpha(.94f));
    g.drawRoundedRectangle(deck,9.f,.9f);
    g.setColour(skin.foreground.withAlpha(skin.themeIndex==2?.13f:.055f));
    g.drawLine(26.f,125.6f,519.f,125.6f,.7f);
    panelRect(g,538,124,169,218,skin);
    panelRect(g,14,351,693,132,skin);

    // The clickable vector skull lives in the header; no duplicate ornament.
    const auto glow=skin.themeIndex==2
        ?skin.accent.interpolatedWith(skin.foreground,.40f):skin.accent;
    g.setColour(skin.foreground);g.setFont(type(20.f,juce::Font::bold));
    g.drawText("SKELL-FLANG",74,8,245,29,juce::Justification::centredLeft);
    // Avoid mint-on-ivory low contrast in Bone without changing effect
    // identity colours used by active layer buttons and the signal trace.
    const auto subtitleInk=skin.themeIndex==2
        ? skin.accent.interpolatedWith(skin.foreground,.62f):glow;
    g.setColour(subtitleInk.withAlpha(.96f));g.setFont(type(10.8f));
    g.drawText("BEND THE BONES  /  MODULATION ENGINE",76,34,244,12,
               juce::Justification::centredLeft);

    const float typeBoost=compactTextBoost(s);
    g.setColour(skin.foreground.withAlpha(.91f));
    g.setFont(type(10.5f*typeBoost,juce::Font::bold));
    g.drawText("01  /  CONTROL DECK",27,130,170,16,juce::Justification::left);
    g.setColour(skin.secondary);
    g.setFont(type(10.5f*typeBoost));
    g.drawFittedText((shownChorus||shownFlanger)?"DELAY":native?"ORDER":"VOICES",24,316,54,20,juce::Justification::centred,1);
    g.drawText("02  /  SIGNAL",550,130,143,16,juce::Justification::left);

    // Small technical divider motifs make the layout distinctive, not busy.
    g.setColour(glow.withAlpha(.50f));
    g.fillRoundedRectangle(27.f,154.f,33.f,1.3f,.5f);
    g.fillRoundedRectangle(550.f,154.f,27.f,1.3f,.5f);

    const juce::Rectangle<float> scope(552.f,162.f,141.f,102.f);
    g.setColour(skin.recess);
    g.fillRoundedRectangle(scope,5.f);
    g.setColour(skin.outline);
    g.drawRoundedRectangle(scope,5.f,.8f);
    // The SIGNAL graphic must never escape into the WAVE dropdown. This
    // nested clip applies to ribs and the live line only, not its labels.
    g.saveState();
    g.reduceClipRegion(scope.toNearestInt().reduced(2));
    // Ghost ribs and central spine remain faint under a live waveform.
    // They are static original vectors, not simulated audio or a bitmap.
    const float centreX=scope.getCentreX();
    g.setColour(skin.secondary.withAlpha(.20f));
    g.drawLine(centreX,scope.getY()+11.f,centreX,scope.getBottom()-11.f,1.f);
    for(int i=0;i<4;++i) {
        const float yy=scope.getY()+23.f+float(i)*17.5f;
        const float reach=36.f+5.f*std::sin(float(i)*.55f);
        juce::Path rib;
        rib.startNewSubPath(centreX-3.f,yy);
        rib.quadraticTo(centreX-reach*.52f,yy-7.f,
                        centreX-reach,yy+4.f);
        rib.startNewSubPath(centreX+3.f,yy);
        rib.quadraticTo(centreX+reach*.52f,yy-7.f,
                        centreX+reach,yy+4.f);
        g.strokePath(rib,juce::PathStrokeType(.75f));
    }
    g.setColour(skin.secondary.withAlpha(.28f));
    g.drawLine(scope.getX()+5.f,scope.getCentreY(),
               scope.getRight()-5.f,scope.getCentreY(),.75f);

    juce::Path signal;
    for(int i=0;i<64;++i) {
        const float value=scopeFrame[size_t(i)];
        const float xx=558.f+float(i)*(129.f/63.f);
        const float yy=scope.getCentreY()-std::clamp(value,-1.f,1.f)*40.f;
        if(i==0)signal.startNewSubPath(xx,yy);else signal.lineTo(xx,yy);
    }
    g.setColour(glow.withAlpha(.90f));
    g.strokePath(signal,juce::PathStrokeType(1.35f));
    g.restoreState();

    g.setColour(skin.secondary);g.setFont(type(10.5f*typeBoost));
    const juce::String annotation=shownMode==5
        ? ("PITCH  "+juce::String(processor.meters.pitch.load(std::memory_order_relaxed),1)+" Hz")
        : ("EDIT  /  "+juce::String(modes[std::clamp(shownMode,0,7)]));
    g.drawText(shownPower?annotation:juce::String("BYPASSED"),554,316,142,16,juce::Justification::left);
    g.setColour(skin.secondary.withAlpha(.90f));
    g.setFont(type(10.5f*typeBoost,juce::Font::bold));
    g.drawText((native||shownChorus||shownFlanger)?"ENGINE":"WAVE",556,274,136,13,juce::Justification::left);
    if(native||shownChorus||shownFlanger) {
        // A passive native-engine status strip, deliberately not a dropdown.
        g.setColour(skin.recess);g.fillRoundedRectangle(553.f,289.f,143.f,23.f,4.f);
        g.setColour(skin.outline);g.drawRoundedRectangle(553.f,289.f,143.f,23.f,4.f,.75f);
        g.setColour(glow.withAlpha(.9f));g.fillEllipse(561.f,298.f,4.f,4.f);
        g.setColour(skin.foreground.withAlpha(.9f));g.setFont(type(10.1f*typeBoost));
        g.drawFittedText(shownFlanger?"NATIVE FLANGER":shownChorus?"CLASSIC 3-LFO":"SIGNED STEREO",572,291,119,19,juce::Justification::centredLeft,1,.82f);
    }

    // Every parameter is available without entering a separate MOD page.
    g.setColour(skin.secondary);
    g.setFont(type(10.5f*typeBoost,juce::Font::bold));
    g.drawFittedText((native||shownChorus||shownFlanger)?"03 / ENGINE":"03 / TONE",27,367,84,15,
                     juce::Justification::centredLeft,1);
    g.setFont(type(10.2f*typeBoost));
    g.drawFittedText((native||shownChorus||shownFlanger)?"NATIVE":"ESSENTIALS",27,394,92,13,
                     juce::Justification::centredLeft,1);
    // Separate the three always-visible tone knobs from one focused character
    // macro. Four selector pads keep every existing DSP parameter reachable.
    g.setColour(skin.outline);
    g.drawLine(372.f,365.f,372.f,440.f,.9f);
    g.setColour(skin.secondary);
    g.setFont(type(10.f*typeBoost,juce::Font::bold));
    // The label and edit arrow track each other even when 540px text grows.
    const int drawnMode=std::clamp(shownMode,0,7);
    const auto focusedTitle=juce::String(characterTitle(drawnMode));
    const int titleBounds=juce::roundToInt(characterTitleWidth(drawnMode,s))+3;
    g.drawFittedText(focusedTitle,383,357,titleBounds,15,
                     juce::Justification::centredLeft,1);
    g.setColour(skin.accent.withAlpha(.78f));
    g.fillRoundedRectangle(383.f,373.f,32.f,1.2f,.6f);
    const auto engineReadout=[&](int x,int width,const juce::String& caption,const juce::String& value) {
        g.setColour(skin.recess.withAlpha(.82f));g.fillRoundedRectangle(float(x),384.f,float(width),49.f,5.f);
        g.setColour(skin.outline.withAlpha(.82f));g.drawRoundedRectangle(float(x),384.f,float(width),49.f,5.f,.8f);
        g.setColour(skin.secondary);g.setFont(type(9.3f*typeBoost,juce::Font::bold));
        g.drawFittedText(caption,x+7,389,width-14,13,juce::Justification::centredLeft,1,.82f);
        g.setColour(subtitleInk);g.setFont(type(13.6f*typeBoost,juce::Font::bold));
        g.drawFittedText(value,x+7,405,width-14,22,juce::Justification::centredLeft,1,.76f);
    };
    if(shownFlanger) {
        const auto state=processor.flangerSettings();
        const auto parameter=[&](int k){return juce::String(skelly::flangerfx::paramText(k,float(state[size_t(k)])/float(skellflang::NativeFlangerPath::maximum[size_t(k)])));};
        engineReadout(114,111,"LFO RATE",parameter(2));
        engineReadout(235,117,"FEEDBACK",parameter(6));
    }
    if(shownChorus) {
        const auto state=processor.classicChorusSettings();
        const auto parameter=[&](int k){return juce::String(skelly::fruitychorusfx::paramText(k,float(state[size_t(k)])/float(skellflang::classicchorus::maximum[size_t(k)])));};
        engineReadout(114,111,"CROSSOVER",parameter(9).toUpperCase());
        engineReadout(235,117,"SIGNAL MIX",parameter(11)=="on"?"WET ONLY":"DRY + WET");
    }
#if defined(SKELLFLANG_RAW_ENGINE)
    if(native) {
        const auto state=processor.rawFlangusSettings();
        const auto parameter=[&](int k){const auto i=size_t(k);return juce::String(skell::flangusfx::paramText(k,float(state[i]-skellflang::rawsettings::minimum[i])/float(skellflang::rawsettings::maximum[i]-skellflang::rawsettings::minimum[i])));};
        engineReadout(114,111,"DELAY VOICES",juce::String(2*state[0]));
        engineReadout(235,117,"BASE DELAY",parameter(3));
        engineReadout(383,94,"CROSS",parameter(5));
        engineReadout(485,98,"DRY GAIN",parameter(6));
        engineReadout(591,102,"WET GAIN",parameter(7));
    }
#endif
    g.setColour(skin.outline);
    g.fillRoundedRectangle(27.f,446.f,669.f,1.f,.5f);
    // A selected button is the effect being EDITED, not the entire audible
    // signal. Make the real active layer count and names explicit here, and
    // remove the misleading focused-only effect name from the footer.
    juce::String names;
    int count=0;
    for(size_t i=0;i<visibleModes.size();++i) {
        if(shownLayers[i]) {
            if(count++)names+="  +  ";
            names+=modes[visibleModes[i]];
        }
    }
    const auto* stackParam=processor.parameters.getRawParameterValue("layerMode");
    const bool stackEnabled=stackParam&&stackParam->load(std::memory_order_relaxed)>.5f;
    const juce::String description=shownChorusUnavailable?juce::String("CHORUS BYPASS / 32-192 kHz REQUIRED"):
        unavailable?juce::String("FLANGUS BYPASS / 32-192 kHz REQUIRED"):
        stackEnabled&&count>1?("LAYERS  "+juce::String(count)+"/5  |  "+names):
        native?juce::String("FLANGUS  /  NATIVE ENGINE"):
        shownChorus?juce::String("CHORUS  /  CLASSIC 3-LFO ENGINE"):
        shownFlanger?juce::String("FLANGER  /  NATIVE ENGINE"):
        stackEnabled?names+"  /  SOLO":("LEGACY MODE  /  "+juce::String(modes[std::clamp(shownMode,0,7)]));
    g.setColour((shownPower?glow:skin.secondary).withAlpha(skin.themeIndex==2?.92f:.86f));
    g.fillEllipse(29.f,461.3f,5.f,5.f);
    g.setColour(skin.foreground.withAlpha(.89f));
    g.setFont(type(11.2f*typeBoost,juce::Font::bold));
    g.drawFittedText(shownPower?description:juce::String("BYPASSED  |  ")+names,42,453,652,24,
                     juce::Justification::centredLeft,1);
    // Tempo/PDC/CPU describe the whole plugin, not just the edited effect.
    // Shorter copy also improves readability at the 540-pixel editor minimum.
    g.setColour(skin.secondary.withAlpha(.98f));
    g.setFont(type(11.5f*typeBoost));
    g.drawFittedText("TEMPO  /  "+
                     juce::String(processor.meters.bpm.load(std::memory_order_relaxed),1)+
                     " BPM   /   PDC "+juce::String(processor.getLatencySamples())+
                     "   /   CPU "+juce::String(processor.meters.cpu.load(std::memory_order_relaxed),1)+"%",
                     20,481,685,16,juce::Justification::centredLeft,1);
    g.restoreState();
}

juce::Font FlangLookAndFeel::getTextButtonFont(juce::TextButton&,int height) {
    return type(juce::jlimit(10.f,15.f,float(height)*.45f));
}
juce::Font FlangLookAndFeel::getComboBoxFont(juce::ComboBox& box) {
    return type(juce::jlimit(10.f,14.f,float(box.getHeight())*.46f));
}
