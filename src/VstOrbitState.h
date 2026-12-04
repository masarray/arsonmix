// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "VstOrbitController.h"
#include "../engine/core/OrbitDistanceMapping.h"
namespace armix::vst {
// Both direct and process-owned Orbit use the vendor's real text and mapping.
// Invoke exclusively on the thread owning the actual vendor instance.
inline bool isMetreText(const juce::String& text)
{
    const auto t=text.trim().toLowerCase();
    return t.endsWith(" m") || t.endsWith(" meter") || t.endsWith(" meters")
        || t.endsWith(" metre") || t.endsWith(" metres");
}

inline bool distanceMeterBounds(juce::AudioProcessorParameter* p,double& minimum,double& maximum)
{
    if(!p)return false;
    const auto a=p->getText(0.f,48),b=p->getText(1.f,48);
    const auto mid=p->getText(0.5f,48);
    if(!isMetreText(a)||!isMetreText(b)||!isMetreText(mid))return false;
    minimum=a.getDoubleValue();maximum=b.getDoubleValue();
    const double middle=mid.getDoubleValue();
    return std::isfinite(minimum)&&std::isfinite(maximum)&&
        minimum>=0&&maximum>minimum&&maximum<=10000.0 &&
        middle>minimum&&middle<maximum;
}

// Converts a physical metre setpoint by inverting the plugin's own text display.
// Works with nonlinear vendor mappings; never invents a 0–30m linear scale.
inline bool metresToNormalized(juce::AudioProcessorParameter* p,double metres,float& normalized)
{
    double loMeters=0,hiMeters=0;
    if(!distanceMeterBounds(p,loMeters,hiMeters)||
       !std::isfinite(metres)||metres<loMeters||metres>hiMeters)return false;
    return armix::core::normalizedForDisplayedSetpoint(
        metres,loMeters,hiMeters,
        [p](float value) {return p->getText(value,48).getDoubleValue();},
        normalized);
}


inline juce::var orbitSnapshot(VstOrbitController& orbit,juce::AudioPluginInstance* plugin,
                              int slot,int previewShape,bool activeTarget) {
        auto event=std::make_unique<juce::DynamicObject>();
        event->setProperty("slot",slot);
        const auto& stats = orbit.stats();
        event->setProperty ("controlTicks", static_cast<juce::int64> (stats.ticks));
        event->setProperty ("parameterWrites", static_cast<juce::int64> (stats.writes));
        event->setProperty ("coalesced", static_cast<juce::int64> (stats.coalesced));
        event->setProperty ("lateTicks", static_cast<juce::int64> (stats.lateTicks));
        event->setProperty ("maxGapMs", stats.maxGapMs);
        event->setProperty ("active", activeTarget);
        event->setProperty ("activeSlot", orbit.slot());
        event->setProperty ("activeParameter", orbit.parameterIndex());
        event->setProperty ("periodSeconds", orbit.secondsPerRevolution());
        event->setProperty ("reverse", orbit.reverse());
        event->setProperty ("shape", orbit.shape());
        event->setProperty ("polarMode", orbit.polarStatus());
        event->setProperty ("distanceIndex", orbit.distanceParameterIndex());
        event->setProperty ("elevationIndex", orbit.elevationParameterIndex());
        event->setProperty ("phase", orbit.phase());
        event->setProperty("nearNormalized",orbit.nearDistance());
        event->setProperty("farNormalized",orbit.farDistance());
        event->setProperty("previewShape",previewShape);
        const int pathShape=armix::core::validOrbitShape(previewShape)?previewShape:orbit.shape();
        // Sample the *same C++ pure trajectory* as the engine so the WebView
        // draws matching paths without vendor calls or WebView events at 60Hz.
        juce::Array<juce::var> path;
        for(int i=0;i<=64;++i)
        {
            const auto p=armix::core::orbitMotionPoint(i/64.0,pathShape,
                orbit.nearDistance(),orbit.farDistance());
            auto pt=std::make_unique<juce::DynamicObject>();
            pt->setProperty("x",p.x);
            pt->setProperty("y",p.y);
            pt->setProperty("z",p.z);
            path.add(juce::var(pt.release()));
        }
        event->setProperty("motionPath",juce::var(path));

        juce::Array<juce::var> listed;
        int preferred = -1, preferredDistance = -1, preferredElevation = -1;
        if (plugin != nullptr)
        {
            event->setProperty ("plugin", plugin->getName());
            const auto& params = plugin->getParameters();
            for (int i = 0; i < params.size(); ++i)
            {
                auto* param = params[i];
                if (param == nullptr || !param->isAutomatable() || param->getNumSteps() < 72)
                    continue;
                const auto name = param->getName (100);
                auto item = std::make_unique<juce::DynamicObject>();
                item->setProperty ("index", i);
                item->setProperty ("name", name);
                item->setProperty ("minText", param->getText (0.f, 32));
                item->setProperty ("maxText", param->getText (1.f, 32));
                double minMetres=0,maxMetres=0;
                item->setProperty("unit",distanceMeterBounds(param,minMetres,maxMetres)?"m":"%");
                item->setProperty("minMetres",minMetres);
                item->setProperty("maxMetres",maxMetres);
                listed.add (juce::var (item.release()));
                if (name.equalsIgnoreCase ("Azimuth"))
                    preferred = i;
                else if (preferred < 0 && name.containsIgnoreCase ("azimuth") &&
                         !name.containsIgnoreCase ("scale"))
                    preferred = i;
                if (name.equalsIgnoreCase("Distance"))
                    preferredDistance = i;
                if (name.equalsIgnoreCase("Elevation"))
                    preferredElevation = i;
            }
        }
        event->setProperty ("preferredParameter",
            activeTarget ? orbit.parameterIndex() : preferred);
        // Display near/far setpoints for the plugin parameter's *actual* units.
        int setpointParam=activeTarget?
            orbit.distanceParameterIndex():preferredDistance;
        auto* dist=setpointParam>=0&&plugin!=nullptr&&
            setpointParam<plugin->getParameters().size()?
            plugin->getParameters()[setpointParam]:nullptr;
        double minMetres=0,maxMetres=0;
        const bool metres=distanceMeterBounds(dist,minMetres,maxMetres);
        event->setProperty("distanceUnit",metres?"m":"%");
        event->setProperty("distanceMin",metres?minMetres:0.0);
        event->setProperty("distanceMax",metres?maxMetres:100.0);
        const double nearValue=activeTarget?orbit.nearDistance():0.2;
        const double farValue=activeTarget?orbit.farDistance():0.7;
        if(metres){
            // Defaults are nearby audible positions, *not* the plugin's maximum range.
            event->setProperty("nearSetpoint",activeTarget?
                dist->getText(static_cast<float>(nearValue),48).getDoubleValue():
                std::clamp(1.0,minMetres,maxMetres));
            event->setProperty("farSetpoint",activeTarget?
                dist->getText(static_cast<float>(farValue),48).getDoubleValue():
                std::clamp(3.0,minMetres,maxMetres));
        }else{
            event->setProperty("nearSetpoint",nearValue*100.0);
            event->setProperty("farSetpoint",farValue*100.0);
        }
        event->setProperty ("preferredDistance",preferredDistance);
        event->setProperty ("preferredElevation",preferredElevation);
        event->setProperty ("parameters", juce::var (listed));
        return juce::var(event.release());
}
} // namespace armix::vst
