// SPDX-License-Identifier: Apache-2.0
// Lip sync, part 1: English text to phonemes (ADR-0349).
//
// Words found in a small dictionary of irregular common words use its pronunciation; every other
// word goes through the letter-to-sound rules of Elovitz, Johnson, McHugh and Shore, "Automatic
// Translation of English Text to Phonetics by Means of Letter-to-Sound Rules" (NRL Report 7948,
// 1976, US government work). Each rule is LEFT[MATCH]RIGHT=PHONEMES; context symbols:
//   ' ' word boundary    '#' one or more vowels    ':' zero or more consonants
//   '^' one consonant    '.' a voiced consonant (B D V G J L M N R W Z)
//   '+' a front vowel (E I Y)   '%' a suffix (ER E ES ED ING ELY)
//   '&' a sibilant (S C G Z X J CH SH)   '@' a consonant that makes U long (T S R D L Z N J TH CH SH)
// Lip sync only needs visemes, which merge many phonemes, so the rules' known misses rarely show.
#include "victus/animation/lipsync.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <string>
#include <unordered_map>

namespace victus::animation {

namespace {

constexpr std::array<std::string_view, kPhonemeCount> kPhonemeNames{
    "AA", "AE", "AH", "AO", "AW", "AY", "B", "CH", "D", "DH", "EH", "ER", "EY", "F", "G", "HH", "IH", "IY", "JH", "K",
    "L", "M", "N", "NG", "OW", "OY", "P", "R", "S", "SH", "T", "TH", "UH", "UW", "V", "W", "Y", "Z", "ZH", ",", "."};

struct Rule {
    const char* left;
    const char* match;
    const char* right;
    const char* out;
};

// clang-format off
constexpr Rule kRulesA[] = {
    {" ", "A", " ", "AH"}, {"", "ARE", " ", "AA R"}, {" ", "AR", "O", "AH R"}, {"", "AR", "#", "EH R"},
    {"^", "AS", "#", "EY S"}, {"", "A", "WA", "AH"}, {"", "AW", "", "AO"}, {" :", "ANY", "", "EH N IY"},
    {"", "A", "^+#", "EY"}, {"#:", "ALLY", "", "AH L IY"}, {" ", "AL", "#", "AH L"}, {"", "AGAIN", "", "AH G EH N"},
    {"#:", "AG", "E", "IH JH"}, {"", "A", "^+:#", "AE"}, {" :", "A", "^+ ", "EY"}, {"", "A", "^%", "EY"},
    {" ", "ARR", "", "AH R"}, {"", "ARR", "", "AE R"}, {" :", "AR", " ", "AA R"}, {"", "AR", " ", "ER"},
    {"", "AR", "", "AA R"}, {"", "AIR", "", "EH R"}, {"", "AI", "", "EY"}, {"", "AY", "", "EY"}, {"", "AU", "", "AO"},
    {"#:", "AL", " ", "AH L"}, {"#:", "ALS", " ", "AH L Z"}, {"", "ALK", "", "AO K"}, {"", "AL", "^", "AO L"},
    {" :", "ABLE", "", "EY B AH L"}, {"", "ABLE", "", "AH B AH L"}, {"", "ANG", "+", "EY N JH"}, {"", "A", "", "AE"},
};
constexpr Rule kRulesB[] = {
    {" ", "BE", "^#", "B IH"}, {"", "BEING", "", "B IY IH NG"}, {" ", "BOTH", " ", "B OW TH"},
    {" ", "BUS", "#", "B IH Z"}, {"", "BUIL", "", "B IH L"}, {"", "BB", "", "B"}, {"", "B", "", "B"},
};
constexpr Rule kRulesC[] = {
    {" ", "CH", "^", "K"}, {"^E", "CH", "", "K"}, {"", "CH", "", "CH"}, {" S", "CI", "#", "S AY"},
    {"", "CI", "A", "SH"}, {"", "CI", "O", "SH"}, {"", "CI", "EN", "SH"}, {"", "C", "+", "S"}, {"", "CK", "", "K"},
    {"", "COM", "%", "K AH M"}, {"", "CC", "+", "K S"}, {"", "CC", "", "K"}, {"", "C", "", "K"},
};
constexpr Rule kRulesD[] = {
    {"#:", "DED", " ", "D IH D"}, {".E", "D", " ", "D"}, {"#^:E", "D", " ", "T"}, {" ", "DE", "^#", "D IH"},
    {" ", "DO", " ", "D UW"}, {" ", "DOES", "", "D AH Z"}, {" ", "DOING", "", "D UW IH NG"}, {" ", "DOW", "", "D AW"},
    {"", "DU", "A", "JH UW"}, {"", "DD", "", "D"}, {"", "D", "", "D"},
};
constexpr Rule kRulesE[] = {
    {"#:", "E", " ", ""}, {"' ^:", "E", " ", ""}, {" :", "E", " ", "IY"}, {"#", "ED", " ", "D"}, {"#:", "E", "D ", ""},
    {"", "EV", "ER", "EH V"}, {"", "E", "^%", "IY"}, {"", "ERI", "#", "IY R IY"}, {"", "ERI", "", "EH R IH"},
    {"#:", "ER", "#", "ER"}, {"", "ER", "#", "EH R"}, {"", "ER", "", "ER"}, {" ", "EVEN", "", "IY V EH N"},
    {"#:", "E", "W", ""}, {"@", "EW", "", "UW"}, {"", "EW", "", "Y UW"}, {"", "E", "O", "IY"},
    {"#:&", "ES", " ", "IH Z"}, {"#:", "E", "S ", ""}, {"#:", "ELY", " ", "L IY"}, {"#:", "EMENT", "", "M EH N T"},
    {"", "EFUL", "", "F UH L"}, {"", "EE", "", "IY"}, {"", "EARN", "", "ER N"}, {" ", "EAR", "^", "ER"},
    {"", "EAD", "", "EH D"}, {"#:", "EA", " ", "IY AH"}, {"", "EA", "SU", "EH"}, {"", "EA", "", "IY"},
    {"", "EIGH", "", "EY"}, {"", "EI", "", "IY"}, {" ", "EYE", "", "AY"}, {"", "EY", "", "IY"}, {"", "EU", "", "Y UW"},
    {"", "E", "", "EH"},
};
constexpr Rule kRulesF[] = {{"", "FUL", "", "F UH L"}, {"", "FF", "", "F"}, {"", "F", "", "F"}};
constexpr Rule kRulesG[] = {
    {"", "GIV", "", "G IH V"}, {" ", "G", "I^", "G"}, {"", "GE", "T", "G EH"}, {"SU", "GGES", "", "G JH EH S"},
    {"", "GG", "", "G"}, {" B#", "G", "", "G"}, {"", "G", "+", "JH"}, {"", "GREAT", "", "G R EY T"},
    {"#", "GH", "", ""}, {"", "G", "", "G"},
};
constexpr Rule kRulesH[] = {
    {" ", "HAV", "", "HH AE V"}, {" ", "HERE", "", "HH IY R"}, {" ", "HOUR", "", "AW ER"}, {"", "HOW", "", "HH AW"},
    {"", "H", "#", "HH"}, {"", "H", "", ""},
};
constexpr Rule kRulesI[] = {
    {" ", "IN", "", "IH N"}, {" ", "I", " ", "AY"}, {" :", "I", " ", "AY"}, {"", "IN", "D", "AY N"}, {"", "IER", "", "IY ER"},
    {"#:R", "IED", " ", "IY D"}, {"", "IED", " ", "AY D"}, {"", "IEN", "", "IY EH N"}, {"", "IE", "T", "AY EH"},
    {" :", "I", "%", "AY"}, {"", "I", "%", "IY"}, {"", "IE", "", "IY"}, {"", "I", "^+:#", "IH"}, {"", "IR", "#", "AY R"},
    {"", "IZ", "%", "AY Z"}, {"", "IS", "%", "AY Z"}, {"", "I", "D%", "AY"}, {"+^", "I", "^+", "IH"},
    {"", "I", "T%", "AY"}, {"#^:", "I", "^+", "IH"}, {"", "I", "^+", "AY"}, {"", "IR", "", "ER"}, {"", "IGH", "", "AY"},
    {"", "ILD", "", "AY L D"}, {"", "IGN", " ", "AY N"}, {"", "IGN", "^", "AY N"}, {"", "IGN", "%", "AY N"},
    {"", "IQUE", "", "IY K"}, {"", "I", "", "IH"},
};
constexpr Rule kRulesJ[] = {{"", "J", "", "JH"}};
constexpr Rule kRulesK[] = {{" ", "K", "N", ""}, {"", "K", "", "K"}};
constexpr Rule kRulesL[] = {
    {"", "LO", "C#", "L OW"}, {"L", "L", "", ""}, {"#^:", "L", "%", "AH L"}, {"", "LEAD", "", "L IY D"}, {"", "L", "", "L"},
};
constexpr Rule kRulesM[] = {{"", "MOV", "", "M UW V"}, {"", "MM", "", "M"}, {"", "M", "", "M"}};
constexpr Rule kRulesN[] = {
    {"E", "NG", "+", "N JH"}, {"", "NG", "R", "NG G"}, {"", "NG", "#", "NG G"}, {"", "NGL", "%", "NG G AH L"},
    {"", "NG", "", "NG"}, {"", "NK", "", "NG K"}, {" ", "NOW", " ", "N AW"}, {"", "NN", "", "N"}, {"", "N", "", "N"},
};
constexpr Rule kRulesO[] = {
    {"", "OF", " ", "AH V"}, {"", "OROUGH", "", "ER OW"}, {"#:", "OR", " ", "ER"}, {"#:", "ORS", " ", "ER Z"},
    {"", "OR", "", "AO R"}, {" ", "ONE", "", "W AH N"}, {"", "OW", "", "OW"}, {" ", "OVER", "", "OW V ER"},
    {"", "OV", "", "AH V"}, {"", "O", "^%", "OW"}, {"", "O", "^EN", "OW"}, {"", "O", "^I#", "OW"}, {"", "OL", "D", "OW L"},
    {"", "OUGHT", "", "AO T"}, {"", "OUGH", "", "AH F"}, {" ", "OU", "", "AW"}, {"H", "OU", "S#", "AW"},
    {"", "OUS", "", "AH S"}, {"", "OUR", "", "AO R"}, {"", "OULD", "", "UH D"}, {"^", "OU", "^L", "AH"},
    {"", "OUP", "", "UW P"}, {"", "OU", "", "AW"}, {"", "OY", "", "OY"}, {"", "OING", "", "OW IH NG"}, {"", "OI", "", "OY"},
    {"", "OOR", "", "AO R"}, {"", "OOK", "", "UH K"}, {"", "OOD", "", "UH D"}, {"", "OO", "", "UW"}, {"", "O", "E", "OW"},
    {"", "O", " ", "OW"}, {"", "OA", "", "OW"}, {" ", "ONLY", "", "OW N L IY"}, {" ", "ONCE", "", "W AH N S"},
    {"", "ON'T", "", "OW N T"}, {"C", "O", "N", "AA"}, {"", "O", "NG", "AO"}, {" :^", "O", "N", "AH"},
    {"I", "ON", "", "AH N"}, {"#:", "ON", " ", "AH N"}, {"#^", "ON", "", "AH N"}, {"", "O", "ST ", "OW"},
    {"", "OF", "^", "AO F"}, {"", "OTHER", "", "AH DH ER"}, {"", "OSS", " ", "AO S"}, {"#^:", "OM", "", "AH M"},
    {"", "O", "", "AA"},
};
constexpr Rule kRulesP[] = {
    {"", "PH", "", "F"}, {"", "PEOP", "", "P IY P"}, {"", "POW", "", "P AW"}, {"", "PUT", " ", "P UH T"},
    {"", "PP", "", "P"}, {"", "P", "", "P"},
};
constexpr Rule kRulesQ[] = {{"", "QUAR", "", "K W AO R"}, {"", "QU", "", "K W"}, {"", "Q", "", "K"}};
constexpr Rule kRulesR[] = {{" ", "RE", "^#", "R IY"}, {"", "RR", "", "R"}, {"", "R", "", "R"}};
constexpr Rule kRulesS[] = {
    {"", "SH", "", "SH"}, {"#", "SION", "", "ZH AH N"}, {"", "SOME", "", "S AH M"}, {"#", "SUR", "#", "ZH ER"},
    {"", "SUR", "#", "SH ER"}, {"#", "SU", "#", "ZH UW"}, {"#", "SSU", "#", "SH UW"}, {"#", "SED", " ", "Z D"},
    {"#", "S", "#", "Z"}, {"", "SAID", "", "S EH D"}, {"^", "SION", "", "SH AH N"}, {"", "S", "S", ""},
    {".", "S", " ", "Z"}, {"#:.E", "S", " ", "Z"}, {"#^:##", "S", " ", "Z"}, {"#^:#", "S", " ", "S"}, {"U", "S", " ", "S"},
    {" :#", "S", " ", "Z"}, {" ", "SCH", "", "S K"}, {"", "S", "C+", ""}, {"#", "SM", "", "Z M"},
    {"#", "SN", "'", "Z AH N"}, {"", "S", "", "S"},
};
constexpr Rule kRulesT[] = {
    {" ", "THE", " ", "DH AH"}, {"", "TO", " ", "T UW"}, {"", "THAT", " ", "DH AE T"}, {" ", "THIS", " ", "DH IH S"},
    {" ", "THEY", "", "DH EY"}, {" ", "THERE", "", "DH EH R"}, {"", "THER", "", "DH ER"}, {"", "THEIR", "", "DH EH R"},
    {" ", "THAN", " ", "DH AE N"}, {" ", "THEM", " ", "DH EH M"}, {"", "THESE", " ", "DH IY Z"},
    {" ", "THEN", "", "DH EH N"}, {"", "THROUGH", "", "TH R UW"}, {"", "THOSE", "", "DH OW Z"},
    {"", "THOUGH", " ", "DH OW"}, {" ", "THUS", "", "DH AH S"}, {"", "TH", "", "TH"}, {"#:", "TED", " ", "T IH D"},
    {"S", "TI", "#N", "CH"}, {"", "TI", "O", "SH"}, {"", "TI", "A", "SH"}, {"", "TIEN", "", "SH AH N"},
    {"", "TUR", "#", "CH ER"}, {"", "TU", "A", "CH UW"}, {" ", "TWO", "", "T UW"}, {"", "TT", "", "T"}, {"", "T", "", "T"},
};
constexpr Rule kRulesU[] = {
    {" ", "UN", "I", "Y UW N"}, {" ", "UN", "", "AH N"}, {" ", "UPON", "", "AH P AO N"}, {"@", "UR", "#", "UH R"},
    {"", "UR", "#", "Y UH R"}, {"", "UR", "", "ER"}, {"", "U", "^ ", "AH"}, {"", "U", "^^", "AH"}, {"", "UY", "", "AY"},
    {" G", "U", "#", ""}, {"G", "U", "%", ""}, {"G", "U", "#", "W"}, {"#N", "U", "", "Y UW"}, {"@", "U", "", "UW"},
    {"", "U", "", "Y UW"},
};
constexpr Rule kRulesV[] = {{"", "VIEW", "", "V Y UW"}, {"", "V", "", "V"}};
constexpr Rule kRulesW[] = {
    {" ", "WERE", "", "W ER"}, {"", "WA", "S", "W AA"}, {"", "WA", "T", "W AA"}, {"", "WHERE", "", "W EH R"},
    {"", "WHAT", "", "W AA T"}, {"", "WHOL", "", "HH OW L"}, {"", "WHO", "", "HH UW"}, {"", "WH", "", "W"},
    {"", "WAR", "", "W AO R"}, {"", "WOR", "^", "W ER"}, {"", "WR", "", "R"}, {"", "W", "", "W"},
};
constexpr Rule kRulesX[] = {{" ", "X", "", "Z"}, {"", "X", "", "K S"}};
constexpr Rule kRulesY[] = {
    {"", "YOUNG", "", "Y AH NG"}, {" ", "YOU", "", "Y UW"}, {" ", "YES", "", "Y EH S"}, {" ", "Y", "", "Y"},
    {"#^:", "Y", " ", "IY"}, {"#^:", "Y", "I", "IY"}, {" :", "Y", " ", "AY"}, {" :", "Y", "#", "AY"},
    {" :", "Y", "^+:#", "IH"}, {" :", "Y", "^#", "AY"}, {"", "Y", "", "IH"},
};
constexpr Rule kRulesZ[] = {{"", "ZZ", "", "Z"}, {"", "Z", "", "Z"}};
// clang-format on

struct RuleSet {
    const Rule* rules;
    std::size_t count;
};
template <std::size_t N>
constexpr RuleSet rs(const Rule (&r)[N]) {
    return {r, N};
}
constexpr std::array<RuleSet, 26> kRules{rs(kRulesA), rs(kRulesB), rs(kRulesC), rs(kRulesD), rs(kRulesE), rs(kRulesF),
                                         rs(kRulesG), rs(kRulesH), rs(kRulesI), rs(kRulesJ), rs(kRulesK), rs(kRulesL),
                                         rs(kRulesM), rs(kRulesN), rs(kRulesO), rs(kRulesP), rs(kRulesQ), rs(kRulesR),
                                         rs(kRulesS), rs(kRulesT), rs(kRulesU), rs(kRulesV), rs(kRulesW), rs(kRulesX),
                                         rs(kRulesY), rs(kRulesZ)};

// Irregular words the rules get visibly wrong, plus contractions and names.
const std::unordered_map<std::string_view, std::string_view>& dictionary() {
    static const std::unordered_map<std::string_view, std::string_view> d{
        {"a", "AH"}, {"about", "AH B AW T"}, {"again", "AH G EH N"}, {"against", "AH G EH N S T"}, {"any", "EH N IY"},
        {"are", "AA R"}, {"aren't", "AA R AH N T"}, {"been", "B IH N"}, {"because", "B IH K AH Z"},
        {"break", "B R EY K"}, {"busy", "B IH Z IY"}, {"can't", "K AE N T"}, {"child", "CH AY L D"},
        {"come", "K AH M"}, {"could", "K UH D"}, {"couldn't", "K UH D AH N T"}, {"daughter", "D AO T ER"},
        {"didn't", "D IH D AH N T"}, {"do", "D UW"}, {"does", "D AH Z"}, {"doesn't", "D AH Z AH N T"},
        {"done", "D AH N"}, {"don't", "D OW N T"}, {"door", "D AO R"}, {"eight", "EY T"}, {"enough", "IH N AH F"},
        {"every", "EH V R IY"}, {"eye", "AY"}, {"eyes", "AY Z"}, {"father", "F AA DH ER"}, {"four", "F AO R"},
        {"friend", "F R EH N D"}, {"friends", "F R EH N D Z"}, {"from", "F R AH M"}, {"give", "G IH V"},
        {"gone", "G AO N"}, {"great", "G R EY T"}, {"have", "HH AE V"}, {"heart", "HH AA R T"},
        {"hello", "HH AH L OW"}, {"here", "HH IY R"}, {"hey", "HH EY"}, {"hour", "AW ER"}, {"i", "AY"},
        {"i'd", "AY D"}, {"i'll", "AY L"}, {"i'm", "AY M"}, {"i've", "AY V"}, {"is", "IH Z"}, {"isn't", "IH Z AH N T"},
        {"it's", "IH T S"}, {"know", "N OW"}, {"laugh", "L AE F"}, {"let's", "L EH T S"}, {"live", "L IH V"},
        {"love", "L AH V"}, {"many", "M EH N IY"}, {"mother", "M AH DH ER"}, {"move", "M UW V"}, {"no", "N OW"},
        {"none", "N AH N"}, {"of", "AH V"}, {"oh", "OW"}, {"ok", "OW K EY"}, {"okay", "OW K EY"}, {"once", "W AH N S"},
        {"one", "W AH N"}, {"only", "OW N L IY"}, {"other", "AH DH ER"}, {"our", "AW ER"}, {"people", "P IY P AH L"},
        {"please", "P L IY Z"}, {"pretty", "P R IH T IY"}, {"put", "P UH T"}, {"said", "S EH D"}, {"says", "S EH Z"},
        {"should", "SH UH D"}, {"shouldn't", "SH UH D AH N T"}, {"some", "S AH M"}, {"something", "S AH M TH IH NG"},
        {"sure", "SH UH R"}, {"the", "DH AH"}, {"their", "DH EH R"}, {"there", "DH EH R"}, {"they", "DH EY"},
        {"they're", "DH EH R"}, {"though", "DH OW"}, {"thought", "TH AO T"}, {"through", "TH R UW"},
        {"to", "T UW"}, {"today", "T AH D EY"}, {"two", "T UW"}, {"very", "V EH R IY"}, {"victus", "V IH K T AH S"},
        {"vix", "V IH K S"}, {"want", "W AA N T"}, {"was", "W AA Z"}, {"wasn't", "W AA Z AH N T"},
        {"water", "W AO T ER"}, {"we're", "W IY R"}, {"were", "W ER"}, {"what", "W AH T"}, {"what's", "W AH T S"},
        {"where", "W EH R"}, {"who", "HH UW"}, {"whose", "HH UW Z"}, {"woman", "W UH M AH N"},
        {"women", "W IH M AH N"}, {"won't", "W OW N T"}, {"word", "W ER D"}, {"work", "W ER K"},
        {"world", "W ER L D"}, {"would", "W UH D"}, {"wouldn't", "W UH D AH N T"}, {"you", "Y UW"},
        {"you'll", "Y UW L"}, {"you're", "Y UH R"}, {"you've", "Y UW V"}, {"your", "Y AO R"}, {"yes", "Y EH S"},
        {"yeah", "Y AE"}, {"zero", "Z IH R OW"}, {"orion", "AO R AY AH N"}, {"nova", "N OW V AH"},
    };
    return d;
}

bool vowel(char c) noexcept { return c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U'; }
bool letter(char c) noexcept { return c >= 'A' && c <= 'Z'; }
bool consonant(char c) noexcept { return letter(c) && !vowel(c); }
bool voiced(char c) noexcept { return c != 0 && std::strchr("BDVGJLMNRWZ", c) != nullptr; }
bool front(char c) noexcept { return c == 'E' || c == 'I' || c == 'Y'; }

// The padded word: ' ' at both ends, reading out of range as ' '.
struct Word {
    std::string s;
    [[nodiscard]] char at(std::ptrdiff_t i) const noexcept {
        return i >= 0 && static_cast<std::size_t>(i) < s.size() ? s[static_cast<std::size_t>(i)] : ' ';
    }
    [[nodiscard]] bool pair(std::ptrdiff_t i, const char* two) const noexcept { return at(i) == two[0] && at(i + 1) == two[1]; }
};

bool match_left(const Word& w, std::ptrdiff_t i, std::string_view pat) {
    for (std::size_t k = pat.size(); k-- > 0;) {
        const char p = pat[k];
        const char c = w.at(i);
        if (letter(p) || p == '\'') {
            if (c != p) return false;
            --i;
        } else if (p == ' ') {
            if (letter(c)) return false;
            --i;
        } else if (p == '#') {
            if (!vowel(c)) return false;
            while (vowel(w.at(i))) --i;
        } else if (p == ':') {
            while (consonant(w.at(i))) --i;
        } else if (p == '^') {
            if (!consonant(c)) return false;
            --i;
        } else if (p == '.') {
            if (!voiced(c)) return false;
            --i;
        } else if (p == '+') {
            if (!front(c)) return false;
            --i;
        } else if (p == '&' || p == '@') {
            if (w.pair(i - 1, "CH") || w.pair(i - 1, "SH") || (p == '@' && w.pair(i - 1, "TH"))) i -= 2;
            else if (c != 0 && std::strchr(p == '&' ? "SCGZXJ" : "TSRDLZNJ", c) != nullptr) --i;
            else return false;
        } else {
            return false;
        }
    }
    return true;
}

bool match_right(const Word& w, std::ptrdiff_t i, std::string_view pat) {
    for (const char p : pat) {
        const char c = w.at(i);
        if (letter(p) || p == '\'') {
            if (c != p) return false;
            ++i;
        } else if (p == ' ') {
            if (letter(c)) return false;
            ++i;
        } else if (p == '#') {
            if (!vowel(c)) return false;
            while (vowel(w.at(i))) ++i;
        } else if (p == ':') {
            while (consonant(w.at(i))) ++i;
        } else if (p == '^') {
            if (!consonant(c)) return false;
            ++i;
        } else if (p == '.') {
            if (!voiced(c)) return false;
            ++i;
        } else if (p == '+') {
            if (!front(c)) return false;
            ++i;
        } else if (p == '%') {
            if (c != 'E' && !(c == 'I' && w.at(i + 1) == 'N' && w.at(i + 2) == 'G')) return false;
            if (c == 'I') i += 3;
            else if (w.at(i + 1) == 'L' && w.at(i + 2) == 'Y') i += 3;
            else if (w.at(i + 1) == 'R' || w.at(i + 1) == 'S' || w.at(i + 1) == 'D') i += 2;
            else i += 1;
        } else if (p == '&' || p == '@') {
            if (w.pair(i, "CH") || w.pair(i, "SH") || (p == '@' && w.pair(i, "TH"))) i += 2;
            else if (c != 0 && std::strchr(p == '&' ? "SCGZXJ" : "TSRDLZNJ", c) != nullptr) ++i;
            else return false;
        } else {
            return false;
        }
    }
    return true;
}

void append_arpabet(std::string_view s, std::vector<Phoneme>& out) {
    std::size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
        std::size_t j = i;
        while (j < s.size() && s[j] != ' ' && s[j] != '\t') ++j;
        if (j > i) {
            Phoneme p{};
            if (parse_phoneme(s.substr(i, j - i), p) && !is_pause(p)) out.push_back(p);
        }
        i = j;
    }
}

constexpr std::array<std::string_view, 20> kOnes{"zero",    "one",     "two",       "three",    "four",
                                                  "five",    "six",     "seven",     "eight",    "nine",
                                                  "ten",     "eleven",  "twelve",    "thirteen", "fourteen",
                                                  "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
constexpr std::array<std::string_view, 10> kTens{"",      "",      "twenty",  "thirty", "forty",
                                                 "fifty", "sixty", "seventy", "eighty", "ninety"};

void number_words(std::uint64_t n, std::string& out) {
    auto add = [&](std::string_view w) {
        out += ' ';
        out += w;
    };
    if (n < 20) return add(kOnes[n]);
    if (n < 100) {
        add(kTens[n / 10]);
        if (n % 10) add(kOnes[n % 10]);
        return;
    }
    struct Scale {
        std::uint64_t value;
        std::string_view name;
    };
    constexpr Scale scales[] = {{1'000'000'000ULL, "billion"}, {1'000'000ULL, "million"}, {1'000ULL, "thousand"}, {100ULL, "hundred"}};
    for (const Scale& s : scales) {
        if (n >= s.value) {
            number_words(n / s.value, out);
            add(s.name);
            if (n % s.value) number_words(n % s.value, out);
            return;
        }
    }
}

} // namespace

std::string_view phoneme_name(Phoneme p) noexcept {
    const auto i = static_cast<std::size_t>(p);
    return i < kPhonemeNames.size() ? kPhonemeNames[i] : std::string_view{"?"};
}

bool parse_phoneme(std::string_view symbol, Phoneme& out) noexcept {
    std::array<char, 4> up{};
    std::size_t n = 0;
    for (const char c : symbol) {
        if (c >= '0' && c <= '9') continue; // CMUdict stress digits
        if (n == up.size()) return false;
        up[n++] = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    const std::string_view s{up.data(), n};
    for (std::size_t i = 0; i < kPhonemeNames.size(); ++i)
        if (kPhonemeNames[i] == s) {
            out = static_cast<Phoneme>(i);
            return true;
        }
    return false;
}

bool is_vowel(Phoneme p) noexcept {
    switch (p) {
    case Phoneme::AA: case Phoneme::AE: case Phoneme::AH: case Phoneme::AO: case Phoneme::AW: case Phoneme::AY:
    case Phoneme::EH: case Phoneme::ER: case Phoneme::EY: case Phoneme::IH: case Phoneme::IY: case Phoneme::OW:
    case Phoneme::OY: case Phoneme::UH: case Phoneme::UW:
        return true;
    default:
        return false;
    }
}

bool is_pause(Phoneme p) noexcept { return p == Phoneme::ShortPause || p == Phoneme::LongPause; }

std::vector<Phoneme> word_to_phonemes(std::string_view word) {
    std::vector<Phoneme> out;
    std::string lower;
    lower.reserve(word.size());
    for (const char c : word) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (lower.empty()) return out;
    const auto& dict = dictionary();
    if (const auto it = dict.find(lower); it != dict.end()) {
        append_arpabet(it->second, out);
        return out;
    }
    // Possessive or plural of a dictionary word ("people's", "friends'").
    if (lower.size() > 2 && lower.ends_with("'s"))
        if (const auto it = dict.find(std::string_view{lower}.substr(0, lower.size() - 2)); it != dict.end()) {
            append_arpabet(it->second, out);
            const Phoneme last = out.empty() ? Phoneme::AH : out.back();
            const bool voiceless = last == Phoneme::P || last == Phoneme::T || last == Phoneme::K || last == Phoneme::F || last == Phoneme::TH;
            out.push_back(voiceless ? Phoneme::S : Phoneme::Z);
            return out;
        }
    Word w;
    w.s.reserve(lower.size() + 2);
    w.s += ' ';
    for (const char c : lower) w.s += c == '\'' ? '\'' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    w.s += ' ';
    std::ptrdiff_t i = 1;
    const auto end = static_cast<std::ptrdiff_t>(w.s.size()) - 1;
    while (i < end) {
        const char c = w.at(i);
        if (!letter(c)) {
            ++i; // apostrophes outside a rule
            continue;
        }
        const RuleSet& set = kRules[static_cast<std::size_t>(c - 'A')];
        bool matched = false;
        for (std::size_t r = 0; r < set.count; ++r) {
            const Rule& rule = set.rules[r];
            const std::string_view m{rule.match};
            if (w.s.compare(static_cast<std::size_t>(i), m.size(), m) != 0) continue;
            if (!match_left(w, i - 1, rule.left)) continue;
            if (!match_right(w, i + static_cast<std::ptrdiff_t>(m.size()), rule.right)) continue;
            append_arpabet(rule.out, out);
            i += static_cast<std::ptrdiff_t>(m.size());
            matched = true;
            break;
        }
        if (!matched) ++i; // every letter has a catch-all rule; defensive
    }
    return out;
}

std::vector<Phoneme> text_to_phonemes(std::string_view text) {
    std::vector<Phoneme> out;
    auto pause = [&](Phoneme p) {
        if (out.empty()) return; // leading punctuation is silence anyway
        if (is_pause(out.back())) {
            if (p == Phoneme::LongPause) out.back() = p;
            return;
        }
        out.push_back(p);
    };
    std::size_t i = 0;
    const std::size_t n = text.size();
    while (i < n) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (std::isalpha(c)) {
            std::size_t j = i;
            while (j < n && (std::isalpha(static_cast<unsigned char>(text[j])) ||
                             (text[j] == '\'' && j + 1 < n && std::isalpha(static_cast<unsigned char>(text[j + 1])))))
                ++j;
            const auto ph = word_to_phonemes(text.substr(i, j - i));
            out.insert(out.end(), ph.begin(), ph.end());
            i = j;
        } else if (std::isdigit(c)) {
            std::uint64_t v = 0;
            std::size_t j = i;
            bool overflow = false;
            while (j < n && (std::isdigit(static_cast<unsigned char>(text[j])) || (text[j] == ',' && j + 1 < n &&
                                                                                   std::isdigit(static_cast<unsigned char>(text[j + 1]))))) {
                if (text[j] != ',') {
                    if (v > 99'999'999'999ULL) overflow = true;
                    else v = v * 10 + static_cast<std::uint64_t>(text[j] - '0');
                }
                ++j;
            }
            std::string words;
            if (overflow) {
                for (std::size_t k = i; k < j; ++k)
                    if (text[k] != ',') {
                        words += ' ';
                        words += kOnes[static_cast<std::size_t>(text[k] - '0')];
                    }
            } else {
                number_words(v, words);
            }
            if (j + 1 < n && text[j] == '.' && std::isdigit(static_cast<unsigned char>(text[j + 1]))) {
                words += " point";
                ++j;
                while (j < n && std::isdigit(static_cast<unsigned char>(text[j]))) {
                    words += ' ';
                    words += kOnes[static_cast<std::size_t>(text[j] - '0')];
                    ++j;
                }
            }
            for (std::size_t a = 0; a < words.size();) {
                while (a < words.size() && words[a] == ' ') ++a;
                std::size_t b = a;
                while (b < words.size() && words[b] != ' ') ++b;
                if (b > a) {
                    const auto ph = word_to_phonemes(std::string_view{words}.substr(a, b - a));
                    out.insert(out.end(), ph.begin(), ph.end());
                }
                a = b;
            }
            i = j;
        } else if (c == '[') {
            const std::size_t close = text.find(']', i + 1);
            if (close == std::string_view::npos) {
                ++i;
                continue;
            }
            append_arpabet(text.substr(i + 1, close - i - 1), out);
            i = close + 1;
        } else if (c == ',' || c == ';' || c == ':' || c == '(' || c == ')') {
            pause(Phoneme::ShortPause);
            ++i;
        } else if (c == '-') {
            // A dash between spaces (or doubled) is a pause; a hyphen inside a word is not.
            const bool spaced = (i == 0 || text[i - 1] == ' ') || (i + 1 < n && (text[i + 1] == ' ' || text[i + 1] == '-'));
            if (spaced) pause(Phoneme::ShortPause);
            ++i;
        } else if (c == '.' || c == '?' || c == '!' || c == '\n') {
            pause(Phoneme::LongPause);
            ++i;
        } else if (c == 0xE2 && i + 2 < n && static_cast<unsigned char>(text[i + 1]) == 0x80) {
            const auto d = static_cast<unsigned char>(text[i + 2]);
            if (d == 0x94 || d == 0x93) pause(Phoneme::ShortPause); // em/en dash
            else if (d == 0xA6) pause(Phoneme::LongPause);         // ellipsis
            i += 3;
        } else {
            ++i;
        }
    }
    while (!out.empty() && is_pause(out.back())) out.pop_back();
    return out;
}

} // namespace victus::animation
