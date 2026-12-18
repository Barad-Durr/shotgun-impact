#pragma once
#include <string>
#include <vector>
#include "Engine.h"

// All knobs run 0..1. The editor shows them as 0..100.
enum ParamIndex
{
    pPunch = 0, pKick, pKickTune,
    pCrack, pCrackBright, pCrackWidth, pCrackLen,
    pBody, pBodyWidth,
    pTail, pTailSize, pTailWidth, pTailLen,
    pDistance, pGlue, pMix,
    pFxBase  // the extra controls of the five layers follow: see fxIndex()
};

// the extra controls every one of the five layers has
enum FxField { fLow = 0, fHigh, fFreq, fGain, fDrive, fSolo, fMute, fEqOn, fDriveOn, fOffset, NumFx };
constexpr int NumParams = pFxBase + 5 * NumFx; // always follows the real number of fields
constexpr int fxIndex(int layer, int field) { return pFxBase + layer * NumFx + field; }

struct ParamDef
{
    const char* id;
    const char* name;
    float def;
};

inline const ParamDef* paramDefs()
{
    static std::vector<std::string> keep; // owns the texts used by the table below
    static std::vector<ParamDef> defs;
    if (defs.empty())
    {
        const ParamDef first[pFxBase] = {
            { "punch", "Punch", 0.50f },
            { "kick", "Kick", 0.50f },
            { "kickTune", "Kick Tune", 0.40f },
            { "crack", "Mechanism", 0.50f },
            { "crackBright", "Mechanism Bright", 0.50f },
            { "crackWidth", "Mechanism Width", 0.50f },
            { "crackLen", "Mechanism Length", 0.50f },
            { "body", "Body", 0.50f },
            { "bodyWidth", "Body Width", 0.50f },
            { "tail", "Tail", 0.40f },
            { "tailSize", "Tail Size", 0.50f },
            { "tailWidth", "Tail Width", 0.50f },
            { "tailLen", "Tail Length", 0.25f },
            { "distance", "Distance", 0.00f },
            { "glue", "Glue", 0.30f },
            { "mix", "Mix", 1.00f },
        };
        const char* lay[5] = { "punch", "kick", "crack", "body", "tail" };
        const char* layNice[5] = { "Punch", "Kick", "Mechanism", "Body", "Tail" };
        const char* field[NumFx] = { "LowCut", "HighCut", "EqFreq", "EqGain", "Drive", "Solo", "Mute", "EqOn", "DriveOn", "Offset" };
        const char* fieldNice[NumFx] = { "Low Cut", "High Cut", "EQ Freq", "EQ Gain", "Drive", "Solo", "Mute", "EQ On", "Drive On", "Time" };
        const float fdef[NumFx] = { 0.0f, 1.0f, 0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.5f };
        keep.reserve((size_t) NumParams * 2);
        for (int i = 0; i < pFxBase; ++i) defs.push_back(first[i]);
        for (int l = 0; l < 5; ++l)
            for (int f = 0; f < NumFx; ++f)
            {
                keep.push_back(std::string(lay[l]) + field[f]);
                keep.push_back(std::string(layNice[l]) + " " + fieldNice[f]);
                defs.push_back({ keep[keep.size() - 2].c_str(), keep[keep.size() - 1].c_str(), fdef[f] });
            }
    }
    return defs.data();
}

// The five layers that can use the user's own sounds.
inline const char* layerName(int layer)
{
    static const char* n[5] = { "PUNCH", "KICK", "MECHANISM", "BODY", "TAIL" };
    return n[layer];
}
