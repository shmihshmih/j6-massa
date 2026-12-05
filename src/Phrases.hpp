#pragma once

#include <array>
#include <string_view>

namespace massa {

// A hit, continuation and rest occupy x, - and . respectively.
inline constexpr std::array<std::string_view, 12> beatA {{
    "x...", ".x..", "..x.", "...x", "x-x.", "x.x-",
    "x--x", ".x-x", "xxx.", "xx.x", "x.xx", ".xxx"
}};
inline constexpr std::array<std::string_view, 12> beatB {{
    "xx..", "x.x.", "x..x", ".xx.", ".x.x", "..xx",
    "x..", ".x.", "..x", "xx.", "x.x", ".xx"
}};

inline constexpr std::array<std::string_view, 12> simplePhrases {{
    "x---x---x---x---", "x-------x---x---", "x---..x-x-------",
    "x-x-x---x-x-x---", "x-----x---x-x---", "x-----------x---",
    "x---x-------..x-", "x-x-x-x-x-x-x-x-", "x---x--xx---x--x",
    "x---..x-x---..x-", "x-x---x-x-x---x-", "x------xx------x"
}};
inline constexpr std::array<std::string_view, 12> rhythmicPhrases {{
    "x..xx.x...x.x..x", ".x.x..x.x..xx.x.", "x.x..xx..x...xx.",
    "x...x.xx..x..x.x", "..x.x..x.x.x..x.", "x..x..x...x.xx..",
    ".x..x.x..x..x.xx", "x.x.x..x..x.x..x", ".xx...x.x..x...x",
    "x...xx..x.x.x..x", "x..x.x..xx...x.x", "xx..x.x...xx..x."
}};

} // namespace massa
