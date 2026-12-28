#pragma once
#include <cstring>
#include "MirvPovAgentVoiceData.h"

namespace EnemyGrenadeVoice {
// Stock CS2 agent families from the project's T and CT voice catalog.
inline int FamilyTeam(const char * family)
{
    static constexpr const char * terrorists[] = {
        "balkan", "balkan_epic", "jungle_fem", "jungle_fem_epic", "jungle_male",
        "jungle_male_epic", "leet", "leet_epic", "phoenix", "professional",
        "professional_epic", "professional_fem"
    };
    static constexpr const char * defenders[] = {
        "fbihrt", "fbihrt_epic", "gendarmerie_fem", "gendarmerie_fem_epic",
        "gendarmerie_male", "gsg9", "sas", "seal", "seal_diver_01", "seal_diver_02",
        "seal_diver_03", "seal_epic", "seal_fem", "swat", "swat_epic", "swat_fem"
    };
    for(auto name : terrorists) if(!strcmp(name, family)) return 2;
    for(auto name : defenders) if(!strcmp(name, family)) return 3;
    return 0;
}

inline int CueTeam(const char * cue)
{
    const char * dot = strchr(cue, '.');
    if(!dot) return 0;
    for(const auto & voice : MirvPovAgentVoice::kThrows) {
        size_t length = strlen(voice.family);
        if(length != static_cast<size_t>(dot - cue) || _strnicmp(voice.family, cue, length)) continue;
        for(const auto & type : voice.stems)
            for(auto stem : type)
                if(stem && !_stricmp(dot + 1, stem)) return FamilyTeam(voice.family);
        return 0;
    }
    return 0;
}

inline bool OpposingTeam(int team, int povTeam)
{
    return (team == 2 && povTeam == 3) || (team == 3 && povTeam == 2);
}
}
