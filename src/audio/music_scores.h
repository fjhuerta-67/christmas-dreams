#pragma once

#include "core/types.h"

namespace cd {

// Ultra-compact procedural orchestral scores (~3 KB total ROM for ALL 13 soundtracks!):
// Encoding: 0 = rest, 1 = sustain previous note, >= 24 = MIDI pitch (60 = C4).
enum class TrackStyle : u8 {
    BrassFestive   = 0,  // Warm PolyBLEP Holiday Brass + Celesta Arps + Sleigh Bells + Sub-Bass
    BaroqueStrings = 1,  // Crisp Plucked Strings + FM Glockenspiel + Warm Horn Bass
    MoonlitChoir   = 2,  // Soaring 6DoF Aurora Choir Pad + Sparkling Harp + Deep Sub Swells
    CelestaFairy   = 3,  // Iconic Tchaikovsky FM Celesta + Pizzicato Strings + Deep Bassoon
    BellsOstinato  = 4,  // Driving Shchedryk 4-Note Bell Ostinato + Dramatic Strings + Sub
    ClockworkToy   = 5,  // Special L6 Hypnotic Clockwork Calliope/Glockenspiel Carousel Madness!
    HeroicTimpani  = 6,  // Minor-Key Glacier Palace Brass + Thunderous LFE Timpani + Frost Bells
    RetroChiptune  = 7,  // Classic 8-Bit C64/NES Pulse + Fast Arpeggio + Triangle Bass
    Disco8BitHiFi  = 8,  // 124 BPM Funky Hi-Fi Christmas Disco + Punchy 50 Hz LFE Kick!
};

struct TrackScore {
    u32        step_samples;  // 48 kHz samples per step
    u8         num_steps;     // 32 or 64
    TrackStyle style;
    u8         sleigh_mask;   // Bitmask mod 4 controlling sleigh-bell / clockwork / kick groove
    i8         mod_semitones; // Optional key-change modulation every loop (L6 Clockwork Madness!)
    const u8*  lead;
    const u8*  bass;
    const u8   (*chords)[3];  // num_steps / 8 triad entries (also drives Weapon Auto-Harmonizer!)
};

namespace scores {

// L1: "Jingle Bells" (James Lord Pierpont, 1857 — Public Domain) — Joyful Brass & Sleigh Bells!
static constexpr u8 kL1Lead[64] = {
    76,1, 76,1, 76,1,1,0,   76,1, 76,1, 76,1,1,0,
    76,1, 79,1, 72,1,1,74,  76,1, 1,1,  1,1, 0,0,
    77,1, 77,1, 77,1,1,77,  77,1, 76,1, 76,1,76,76,
    79,1, 79,1, 77,1, 74,1, 72,1, 1,1,  1,1, 0,0,
};
static constexpr u8 kL1Bass[64] = {
    48,0, 55,0, 48,0, 55,0, 48,0, 55,0, 48,0, 55,0,
    48,0, 55,0, 48,0, 52,0, 48,0, 55,0, 52,0, 55,0,
    41,0, 48,0, 41,0, 48,0, 48,0, 55,0, 48,0, 52,0,
    43,0, 50,0, 43,0, 47,0, 48,0, 55,0, 48,0, 55,0,
};
static constexpr u8 kL1Chords[8][3] = {
    {60,64,67}, {60,64,67}, {60,64,67}, {60,64,67},
    {65,69,72}, {60,64,67}, {55,59,62}, {60,64,67},
};

// L2: "Deck the Halls" (Traditional Welsh Melody — Public Domain) — Lively Baroque Strings & Glockenspiel!
static constexpr u8 kL2Lead[64] = {
    79,1,1,77, 76,1, 74,1,  72,1, 74,1, 76,1, 72,1,
    74,76,77,74, 76,1,1,74, 72,1, 71,1, 72,1, 0,0,
    74,1,1,76, 77,1, 74,1,  76,1,1,77, 79,1, 74,1,
    76,77,79,76, 81,1,79,77, 76,1, 74,1, 72,1, 0,0,
};
static constexpr u8 kL2Bass[64] = {
    48,0, 55,0, 48,0, 55,0, 48,0, 55,0, 48,0, 55,0,
    50,0, 55,0, 48,0, 55,0, 43,0, 47,0, 48,0, 55,0,
    43,0, 50,0, 43,0, 50,0, 48,0, 55,0, 43,0, 50,0,
    48,0, 55,0, 45,0, 53,0, 43,0, 50,0, 48,0, 55,0,
};
static constexpr u8 kL2Chords[8][3] = {
    {60,64,67}, {60,64,67}, {62,65,69}, {60,64,67},
    {55,59,62}, {60,64,67}, {60,64,67}, {55,59,62},
};

// L3 (6DoF): "Silent Night" (Franz Xaver Gruber, 1818 — Public Domain) — Soaring Moonlit Choir & Harp!
static constexpr u8 kL3Lead[64] = {
    79,1,1,81, 79,1, 76,1,  1,1, 1,1,   79,1,1,81,
    79,1, 76,1, 1,1, 1,1,   86,1,1,1,   86,1, 83,1,
    1,1, 1,1,   84,1,1,1,   84,1, 79,1, 1,1, 1,1,
    81,1,1,1,   81,1, 84,1, 83,1, 81,1, 79,1, 81,79,
};
static constexpr u8 kL3Bass[64] = {
    48,1,0,55, 48,1, 52,1,  48,1,0,55, 48,1, 52,1,
    48,1,0,55, 48,1, 52,1,  43,1,0,50, 43,1, 47,1,
    43,1,0,50, 48,1, 55,1,  48,1,0,52, 48,1, 55,1,
    41,1,0,48, 41,1, 45,1,  43,1,0,50, 48,1, 55,1,
};
static constexpr u8 kL3Chords[8][3] = {
    {60,64,67}, {60,64,67}, {60,64,67}, {55,59,62},
    {55,59,62}, {60,64,67}, {65,69,72}, {60,64,67},
};

// L4: "Dance of the Sugar Plum Fairy" (Tchaikovsky, 1892 — Public Domain) — Iconic Crystalline FM Celesta!
static constexpr u8 kL4Lead[64] = {
    0,0, 79,76, 79,0, 78,0, 75,0, 76,0, 74,74, 74,0,
    73,73, 73,0, 72,72, 72,0, 71,76, 72,76, 71,0, 0,0,
    0,0, 79,76, 79,0, 83,0, 81,0, 79,0, 78,78, 78,0,
    76,0, 79,0, 76,0, 74,0, 76,1, 71,0, 67,0, 0,0,
};
static constexpr u8 kL4Bass[64] = {
    40,0, 0,0, 47,0, 0,0,   40,0, 0,0, 47,0, 0,0,
    45,0, 0,0, 48,0, 0,0,   47,0, 0,0, 35,0, 0,0,
    40,0, 0,0, 47,0, 0,0,   45,0, 0,0, 47,0, 0,0,
    40,0, 43,0, 47,0, 42,0, 40,0, 0,0, 40,0, 0,0,
};
static constexpr u8 kL4Chords[8][3] = {
    {64,67,71}, {64,67,71}, {57,60,64}, {59,63,66},
    {64,67,71}, {57,60,64}, {59,63,66}, {64,67,71},
};

// L5 (6DoF): "Carol of the Bells / Shchedryk" (Mykola Leontovych, 1914 — Public Domain) — Thrilling Ostinato!
static constexpr u8 kL5Lead[64] = {
    79,78,79,76, 79,78,79,76,  79,78,79,76, 79,78,79,76,
    83,81,83,79, 83,81,83,79,  86,84,83,81, 79,78,79,76,
    79,78,79,76, 81,79,78,76,  83,81,79,78, 84,83,81,79,
    88,1, 86,84, 83,1, 81,79,  79,78,79,76, 76,1, 0,0,
};
static constexpr u8 kL5Bass[64] = {
    40,0,0,0, 40,0,0,0,  38,0,0,0, 38,0,0,0,
    36,0,0,0, 36,0,0,0,  35,0,0,0, 35,0,0,0,
    40,0,0,0, 38,0,0,0,  36,0,0,0, 35,0,0,0,
    40,0,47,0, 38,0,45,0, 36,0,43,0, 35,0,40,0,
};
static constexpr u8 kL5Chords[8][3] = {
    {64,67,71}, {62,66,69}, {60,64,67}, {59,63,66},
    {64,67,71}, {62,66,69}, {60,64,67}, {59,63,66},
};

// L6 (SPECIAL MADNESS LEVEL!): "Clockwork Toyland Carousel Madness"
// Original copyright-safe hypnotic toy-ride carousel ostinato with playful key-change modulations (+1 semitone each loop!)
static constexpr u8 kL6Lead[64] = {
    72,76, 79,84, 83,79, 76,74,  72,74, 76,79, 81,79, 76,0,
    77,81, 84,81, 79,76, 72,76,  74,77, 79,83, 84,1,  79,0,
    84,83, 81,79, 81,79, 76,72,  74,76, 77,79, 81,83, 84,0,
    88,86, 84,81, 79,81, 83,86,  84,79, 84,88, 84,1,  0,0,
};
static constexpr u8 kL6Bass[64] = {
    48,55, 48,55, 43,50, 43,50,  48,55, 48,55, 45,52, 45,52,
    41,48, 41,48, 48,55, 48,55,  43,50, 43,50, 48,55, 43,50,
    48,55, 45,52, 41,48, 48,55,  50,57, 43,50, 48,55, 48,55,
    41,48, 45,52, 43,50, 47,55,  48,55, 43,50, 48,55, 48,0,
};
static constexpr u8 kL6Chords[8][3] = {
    {60,64,67}, {60,64,67}, {65,69,72}, {55,59,62},
    {60,64,67}, {62,65,69}, {65,69,72}, {60,64,67},
};

// L7: "God Rest Ye Merry Gentlemen" (Traditional English — Public Domain) — Heroic Minor Brass & Timpani!
static constexpr u8 kL7Lead[64] = {
    64,1, 64,1, 71,1, 71,1,  69,1, 67,1, 66,1, 64,1,
    62,1, 64,1, 66,1, 67,1,  69,1, 71,1, 1,1,  0,0,
    72,1, 69,1, 71,1, 72,1,  74,1, 76,1, 71,1, 69,1,
    67,1, 64,1, 66,1, 67,1,  69,1, 67,1, 64,1, 1,0,
};
static constexpr u8 kL7Bass[64] = {
    40,0, 47,0, 40,0, 47,0,  38,0, 45,0, 40,0, 47,0,
    38,0, 45,0, 36,0, 43,0,  35,0, 42,0, 35,0, 47,0,
    36,0, 43,0, 40,0, 47,0,  38,0, 45,0, 40,0, 47,0,
    36,0, 43,0, 35,0, 42,0,  40,0, 47,0, 40,0, 40,0,
};
static constexpr u8 kL7Chords[8][3] = {
    {64,67,71}, {62,66,69}, {60,64,67}, {59,63,66},
    {60,64,67}, {62,66,69}, {59,63,66}, {64,67,71},
};

// L8 (6DoF): "Angels We Have Heard on High (Gloria)" (Traditional French — Public Domain) — Soaring Cosmic Brass!
static constexpr u8 kL8Lead[64] = {
    76,1, 76,1, 76,1, 79,1,  79,1,1,77, 76,1, 0,0,
    76,1, 74,1, 76,1, 79,1,  76,1,1,74, 72,1, 0,0,
    79,81,79,77, 76,79,77,76, 74,77,76,74, 72,76,74,72,
    74,1, 67,1, 72,1, 74,1,  76,1, 74,1, 72,1, 1,0,
};
static constexpr u8 kL8Bass[64] = {
    48,0, 55,0, 48,0, 55,0,  43,0, 50,0, 48,0, 55,0,
    48,0, 50,0, 48,0, 55,0,  43,0, 47,0, 48,0, 55,0,
    48,0, 45,0, 50,0, 43,0,  48,0, 41,0, 43,0, 48,0,
    43,0, 50,0, 48,0, 41,0,  43,0, 47,0, 48,0, 55,0,
};
static constexpr u8 kL8Chords[8][3] = {
    {60,64,67}, {55,59,62}, {60,64,67}, {60,64,67},
    {57,60,64}, {62,65,69}, {55,59,62}, {60,64,67},
};

// L9: "We Wish You a Merry Christmas" (Traditional English — Public Domain) — Energetic Festive Brass Waltz!
static constexpr u8 kL9Lead[64] = {
    67,1, 72,1, 72,74, 72,71, 69,1, 69,1, 69,1, 74,1,
    74,76, 74,72, 71,1, 67,1, 67,1, 76,1, 76,77, 76,74,
    72,1, 69,1, 67,67, 69,1,  74,1, 71,1, 72,1, 1,0,
    67,1, 72,1, 72,1, 72,1,   71,1, 71,1, 72,1, 71,69,
};
static constexpr u8 kL9Bass[64] = {
    43,0, 48,0, 55,0, 48,0,  45,0, 52,0, 50,0, 57,0,
    50,0, 54,0, 43,0, 50,0,  43,0, 48,0, 52,0, 55,0,
    41,0, 45,0, 43,0, 50,0,  43,0, 47,0, 48,0, 55,0,
    43,0, 48,0, 55,0, 48,0,  43,0, 50,0, 48,0, 45,0,
};
static constexpr u8 kL9Chords[8][3] = {
    {60,64,67}, {57,60,64}, {62,66,69}, {55,59,62},
    {65,69,72}, {55,59,62}, {60,64,67}, {55,59,62},
};

// L10 (FINAL BOSS — SANTA'S GRAND WORKSHOP!): "Joy to the World" (Handel/Mason, 1839 — Public Domain) — Epic Finale!
static constexpr u8 kL10Lead[64] = {
    84,1, 83,1, 81,79, 1,1,  77,1, 76,1, 74,1, 72,1,
    1,1,  79,1, 81,1, 1,1,   81,1, 83,1, 1,1,  83,1,
    84,1, 1,1,  84,84, 83,81, 79,79,77,76, 84,84, 83,81,
    79,79,77,76, 76,76, 76,77, 79,1, 77,76, 74,76, 72,1,
};
static constexpr u8 kL10Bass[64] = {
    48,0, 55,0, 48,0, 55,0,  41,0, 48,0, 43,0, 48,0,
    48,0, 55,0, 41,0, 48,0,  43,0, 50,0, 43,0, 55,0,
    48,0, 55,0, 48,0, 52,0,  48,0, 55,0, 48,0, 52,0,
    48,0, 55,0, 48,0, 52,0,  43,0, 50,0, 48,0, 48,0,
};
static constexpr u8 kL10Chords[8][3] = {
    {60,64,67}, {65,69,72}, {60,64,67}, {55,59,62},
    {60,64,67}, {60,64,67}, {60,64,67}, {55,59,62},
};

// Track 13: 124 BPM Funky Hi-Fi Christmas Disco (Elf DJ Booth + Ultra-Secret Pac-Man Maze!)
static constexpr u8 kDiscoLead[32] = {
    72,0, 75,0, 79,1, 0,77,  75,0, 72,0, 70,1, 0,0,
    72,0, 75,0, 82,1, 79,0,  77,0, 75,0, 74,1, 70,0,
};
static constexpr u8 kDiscoBass[32] = {
    36,48, 36,48, 36,48, 39,51,  41,53, 41,53, 43,55, 43,55,
    36,48, 36,48, 39,51, 39,51,  41,53, 41,53, 43,55, 46,58,
};
static constexpr u8 kDiscoChords[4][3] = {
    {60,63,67}, {65,68,72}, {60,63,67}, {67,70,74},
};

// Track 14: Traditional Mexican Posada Pinata Song — "Dale, Dale, Dale!" (Public Domain — Key of C, 4/4, Alegremente q=92)
// Exact score transcription:
//   m1-2: [C] G G G E [F] A- A- | [G] B B B G [C] C- C-  ("Da-le, da-le, da-le, no pier-das el ti-no.")
//   m3-4: [C] G G G E [F] A- A- | [G] B B B G [C] C- C-  ("Por-que si lo pier-des, pier-des el ca-mi-no.")
//   m5-6: [C] G G G E [F] A- A- | [G] B B B G [C] C- r   ("Ya le dis-te u-no, ya le dis-te dos.")
//   m7-8: [C] G G G E [F] A- A A| [G] B B B G [C] C- r   ("Ya le dis-te tres ¡y tu tiem-po se a-ca-bo!")
static constexpr u8 kPinataLead[64] = {
    79,79, 79,76, 81,1, 81,1,   83,83, 83,79, 84,1, 84,1,
    79,79, 79,76, 81,1, 81,1,   83,83, 83,79, 84,1, 84,1,
    79,79, 79,76, 81,1, 81,1,   83,83, 83,79, 84,1,  0,0,
    79,79, 79,76, 81,1, 81,81,  83,83, 83,79, 84,1,  0,0,
};
static constexpr u8 kPinataBass[64] = {
    48,0, 55,0, 41,0, 48,0,   43,0, 50,0, 48,0, 55,0,
    48,0, 55,0, 41,0, 48,0,   43,0, 50,0, 48,0, 55,0,
    48,0, 55,0, 41,0, 48,0,   43,0, 50,0, 48,0, 48,0,
    48,0, 55,0, 41,0, 48,0,   43,0, 50,0, 48,0, 48,0,
};
static constexpr u8 kPinataChords[8][3] = {
    {60,64,67}, {65,69,72}, {55,59,62}, {60,64,67},
    {60,64,67}, {65,69,72}, {55,59,62}, {60,64,67},
};

inline const TrackScore& get_track_score(u8 track_id) {
    static constexpr TrackScore kScores[14] = {
        { 9800, 64, TrackStyle::BrassFestive,   0x05u, 0, kL1Lead,     kL1Bass,     kL1Chords     }, // 1: L1 Jingle Bells
        {10200, 64, TrackStyle::BaroqueStrings, 0x05u, 0, kL2Lead,     kL2Bass,     kL2Chords     }, // 2: L2 Deck the Halls
        {13500, 64, TrackStyle::MoonlitChoir,   0x01u, 0, kL3Lead,     kL3Bass,     kL3Chords     }, // 3: L3 Silent Night 6DoF
        {10800, 64, TrackStyle::CelestaFairy,   0x0Au, 0, kL4Lead,     kL4Bass,     kL4Chords     }, // 4: L4 Sugar Plum Fairy
        { 8400, 64, TrackStyle::BellsOstinato,  0x05u, 0, kL5Lead,     kL5Bass,     kL5Chords     }, // 5: L5 Carol of the Bells 6DoF
        { 8600, 64, TrackStyle::ClockworkToy,   0x0Fu, 1, kL6Lead,     kL6Bass,     kL6Chords     }, // 6: L6 Clockwork Madness (+1 semi/loop!)
        {10600, 64, TrackStyle::HeroicTimpani,  0x05u, 0, kL7Lead,     kL7Bass,     kL7Chords     }, // 7: L7 God Rest Ye Merry
        { 9600, 64, TrackStyle::MoonlitChoir,   0x05u, 0, kL8Lead,     kL8Bass,     kL8Chords     }, // 8: L8 Angels Gloria 6DoF
        { 9400, 64, TrackStyle::BrassFestive,   0x05u, 0, kL9Lead,     kL9Bass,     kL9Chords     }, // 9: L9 We Wish You Merry
        { 8800, 64, TrackStyle::HeroicTimpani,  0x0Du, 0, kL10Lead,    kL10Bass,    kL10Chords    }, // 10: L10 Joy to the World Boss
        {10400, 64, TrackStyle::RetroChiptune,  0x05u, 0, kL2Lead,     kL2Bass,     kL2Chords     }, // 11: Briefing 8-Bit
        { 9800, 64, TrackStyle::RetroChiptune,  0x05u, 0, kL1Lead,     kL1Bass,     kL1Chords     }, // 12: Ending 8-Bit
        { 5806, 32, TrackStyle::Disco8BitHiFi,  0x0Fu, 0, kDiscoLead,  kDiscoBass,  kDiscoChords  }, // 13: 124 BPM Disco / Pac-Man
        {15200, 64, TrackStyle::BrassFestive,   0x05u, 0, kPinataLead, kPinataBass, kPinataChords }, // 14: "Dale, Dale, Dale!" (Alegremente q=92!)
    };
    u32 idx = (track_id >= 1u && track_id <= 14u) ? (track_id - 1u) : 0u;
    return kScores[idx];
}

}  // namespace scores
}  // namespace cd
