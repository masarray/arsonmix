// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <string_view>

namespace armix::appearance {
// IDs are durable UI values. Paths are original 24×24 line artwork, independent
// of fonts, OS emoji support and current mixer zoom.
struct InstrumentIcon { const char* id; const char* label; const char* svgPath; };
inline constexpr std::array instrumentIcons{
    InstrumentIcon{"inst:kick","Kick drum","M19 10 L22 8 L22 19 L19 19 M5 18 L3 22 M17 18 L19 22 M11 4 C6 4 3 8 3 13 C3 18 6 21 11 21 C16 21 19 18 19 13 C19 8 16 4 11 4 Z M11 14 C9 14 8 15 8 17 C8 19 10 19 11 19 C13 19 14 18 14 17 C14 15 13 14 11 14 Z"},
    InstrumentIcon{"inst:snare","Snare drum","M3 9 C3 5 21 5 21 9 C21 13 3 13 3 9 Z M3 9 V15 C3 19 21 19 21 15 V9 M5 13 L8 16 L11 13 L14 16 L17 13 L20 15 M4 4 L14 8 M9 3 L17 7"},
    InstrumentIcon{"inst:tom","Rack tom","M3 8 C3 4 21 4 21 8 C21 12 3 12 3 8 Z M3 8 L5 17 C6 20 18 20 19 17 L21 8 M7 12 L8 17 M17 12 L16 17 M12 19 V22"},
    InstrumentIcon{"inst:floor-tom","Floor tom","M4 6 C4 3 20 3 20 6 C20 10 4 10 4 6 Z M4 6 V16 C4 19 20 19 20 16 V6 M7 10 V14 M17 10 V14 M4 14 L3 22 M20 14 L21 22 M12 18 V22"},
    InstrumentIcon{"inst:cymbals","Cymbals","M2 8 L22 10 M3 8 Q7 8 10 6 Q12 3 15 7 Q17 9 21 10 M12 10 V21 M12 17 L7 22 M12 17 L17 22 M3 12 L8 13 M18 14 L21 15"},
    InstrumentIcon{"inst:hihat","Hi-hat","M3 8 H21 M5 6 Q12 2 19 6 M3 11 H21 M12 3 V21 M12 16 L7 22 M12 16 L17 22 M12 21 H20"},
    InstrumentIcon{"inst:keyboard","Keyboard","M2 6 H22 V18 H2 Z M2 10 H22 M6 10 V18 M10 10 V18 M14 10 V18 M18 10 V18 M6 11 V13 M10 11 V13 M18 11 V13 M4 8 H7 M10 8 H11"},
    InstrumentIcon{"inst:piano","Grand piano","M4 20 V22 M20 19 V22 M3 15 H21 V20 H3 Z M4 15 V10 L20 3 V15 M8 15 L18 6 M7 16 V19 M11 16 V19 M15 16 V19 M19 16 V19"},
    InstrumentIcon{"inst:flute","Flute","M3 19 L19 3 L22 6 L6 22 Z M8 17 L9 18 M11 14 L12 15 M14 11 L15 12 M17 8 L18 9 M2 16 L5 19"},
    InstrumentIcon{"inst:saxophone","Saxophone","M10 3 H5 L4 5 H9 L8 16 C8 22 15 23 18 18 L20 12 M10 3 L12 6 L11 16 Q11 20 14 19 L16 13 M15 11 L22 13 M12 8 L14 9 M11 11 L13 12 M10 14 L12 15"},
    InstrumentIcon{"inst:contrabass","Contrabass","M12 2 V8 M10 3 H14 M12 7 C10 7 8 8 8 11 L9 13 Q5 14 6 18 Q7 21 12 21 Q17 21 18 18 Q19 14 15 13 L16 11 Q16 8 12 7 Z M12 4 V22 M9 16 H15 M14 22 H10"},
    InstrumentIcon{"inst:bass","Bass guitar","M5 12 L7 13 L16 4 L18 3 L21 5 L19 8 L10 16 L11 18 Q8 22 4 20 Q0 17 4 12 Z M6 16 L18 5 M5 18 L8 19 M9 14 L10 15"},
    InstrumentIcon{"inst:acoustic-guitar","Acoustic guitar","M15 8 L19 3 Q21 2 22 4 L17 10 Q18 13 14 14 Q13 17 11 18 Q7 23 3 19 Q0 16 4 13 Q6 11 9 11 Q10 8 15 8 Z M9 13 C7 13 7 16 9 16 C11 16 11 13 9 13 Z M5 17 L7 19"},
    InstrumentIcon{"inst:trumpet","Trumpet","M3 8 H16 L22 5 V19 L16 16 H8 Q5 16 5 13 Q5 10 8 10 H17 M3 6 V10 M9 8 V5 M12 8 V5 M15 8 V5 M15 16 V19 H8"},
    InstrumentIcon{"inst:violin","Violin","M5 12 L8 11 L17 3 L20 4 L12 13 L13 15 Q12 17 9 17 Q9 20 6 21 Q2 21 3 17 Q4 15 5 15 Z M6 18 L17 6 M12 18 L21 9"},
    InstrumentIcon{"inst:percussion","Hand percussion","M6 8 C6 4 18 4 18 8 C18 12 6 12 6 8 Z M6 8 L9 16 L8 21 H16 L15 16 L18 8 M8 12 L11 15 L13 12 L16 13"},
    InstrumentIcon{"inst:mic","Microphone","M12 3 C10 3 9 5 9 7 V12 C9 16 15 16 15 12 V7 C15 5 14 3 12 3 Z M6 11 V12 C6 20 18 20 18 12 V11 M12 18 V21 M9 21 H15"},
    InstrumentIcon{"inst:vocal","Vocal","M3 15 Q7 14 10 11 Q13 13 15 14 L12 16 L8 17 M3 15 Q6 21 11 19 L15 17 M3 15 L10 15 M15 8 Q18 8 19 11 M17 5 Q21 5 22 10"},
    InstrumentIcon{"inst:kendang","Kendang","M6 6 C1 7 1 17 6 18 C11 17 11 7 6 6 Z M6 6 Q13 5 19 8 C22 9 22 15 19 16 Q13 19 6 18 M10 8 L18 15 M10 16 L18 9 M15 7 L15 17"},
};
inline constexpr std::size_t findInstrumentIcon(std::string_view id) noexcept {
    for(std::size_t i=0;i<instrumentIcons.size();++i)
        if(id==instrumentIcons[i].id)return i;
    return instrumentIcons.size();
}
}
