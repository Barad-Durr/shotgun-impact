#pragma once
#include "Engine.h"

// All knobs run 0..1. The editor shows them as 0..100.
enum ParamIndex
{
    pPunch = 0, pKick, pKickTune,
    pCrack, pCrackBright, pCrackWidth,
    pBody, pBodyWidth,
    pTail, pTailSize, pTailWidth,
    pDistance, pGlue, pMix,
    NumParams
};

struct ParamDef
{
    const char* id;
    const char* name;
    float def;
};

inline const ParamDef* paramDefs()
{
    static const ParamDef defs[NumParams] = {
        { "punch", "Punch", 0.50f },
        { "kick", "Kick", 0.50f },
        { "kickTune", "Kick Tune", 0.40f },
        { "crack", "Crack", 0.40f },
        { "crackBright", "Crack Bright", 0.50f },
        { "crackWidth", "Crack Width", 0.50f },
        { "body", "Body", 0.40f },
        { "bodyWidth", "Body Width", 0.50f },
        { "tail", "Tail", 0.30f },
        { "tailSize", "Tail Size", 0.50f },
        { "tailWidth", "Tail Width", 0.50f },
        { "distance", "Distance", 0.00f },
        { "glue", "Glue", 0.30f },
        { "mix", "Mix", 1.00f },
    };
    return defs;
}

// The five layers that can use the user's own sounds.
inline const char* layerName(int layer)
{
    static const char* n[5] = { "PUNCH", "KICK", "CRACK", "BODY", "TAIL" };
    return n[layer];
}
