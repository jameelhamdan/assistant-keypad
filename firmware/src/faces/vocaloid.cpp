// Face: a pixel-art singer with twin tails (dist/pixlated.png, cleaned up to its own 92 x 84 pixel grid).
// Her expression follows the state (after the expression sheet, dist/sheet.webp), she hops, dances and
// slumps, her tails swing, and the music icons around her hop along. A change of state is a jump with
// a burst of sparkles, the new face showing at the top of it.
#include "face.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace {

struct Patch {
    int8_t x, y;
    uint8_t w, h;
    const char *const *rows;
};

// ---- the art ----
const Ink INKS[] = {
    {'h', rgb(115, 205, 195)},   // hair
    {'H', rgb(150, 222, 212)},   // hair, lit
    {'l', rgb(65, 137, 154)},    // hair lines
    {'L', rgb(26, 78, 100)},     // hair lines, dark
    {'m', rgb(105, 172, 182)},
    {'n', rgb(84, 146, 160)},
    {'o', rgb(150, 212, 208)},   // eyes, light
    {'s', rgb(244, 232, 226)},   // skin
    {'S', rgb(214, 160, 158)},   // skin, shade
    {'b', rgb(238, 196, 196)},   // blush
    {'P', rgb(214, 120, 160)},   // pink: tongue, blush lines
    {'r', rgb(120, 70, 72)},     // mouth, hands' shade
    {'g', rgb(155, 174, 181)},   // shirt
    {'G', rgb(95, 113, 125)},
    {'D', rgb(108, 128, 148)},   // gloom
    {'d', rgb(52, 72, 84)},
    {'e', rgb(34, 42, 56)},      // eye lines
    {'q', rgb(96, 62, 72)},      // lashes
    {'w', rgb(250, 250, 250)},
    {'W', rgb(214, 214, 222)},
    {'y', rgb(236, 244, 206)},   // hair shine
    {'v', rgb(156, 150, 190)},   // hair ties
    {'p', rgb(136, 90, 136)},
    {'R', rgb(200, 30, 40)},     // eye glint
    {'k', rgb(8, 10, 14)},       // outline
};

// The body, 92 x 84 art pixels; '.' is clear.
const char *const BODY[] = {
    "............................kkkkkk........................kkkkkk............................",
    "............................kSSpvk........................kgpPPk............................",
    "...........................kpPppvvk......................kvvppPpk...........................",
    "........................kkkuPPpvvvk......................kvvvpPPukkk........................",
    ".....................kkkHHdpPppvvvvk...kkkkkkkkkkkkkk...kvvvvppPpuhHkkk.....................",
    "....................khhhhhdPPpuuuvvlkkkHhhhhhhhhhhhhhkkklvvuuupPPuhhhhhk....................",
    "...................kHhhhhdpPppulllllhhhhhhhhhhhhhhhhhhhHlllnluppPpdhhhhHk...................",
    "..................kHhhhhHuPPpulllhhhhhhhhhhhhhhhhhhhhhhhhhhlllupPPuhhhhhhk..................",
    ".................kHhhhhhdpPppulhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhldppPpuhhhhhhk.................",
    ".................kHhhhhhuPPpunhhyyyhhhhhhhhhhhhhhhhhhhhhhyyyhhlupPPdhhhhhhk.................",
    "................khhhhhhdpPpplhhhHyyyyHhhhhhhhhhhhhhhhhhyyyyHhhhlGpPpuhhhhhhk................",
    "................khhhhhhuSPpnhhhhhhhhyyyhhhhhhhhhhhhhhyyyHhhhhhhhlpPPuhhhhhhk................",
    "...............kHhhhhhupPpDhhhhhhhhhhhhhhyhyyyyyyHyhhhhhhhhhhhhhhnpPpuhhhhhhk...............",
    "...............kHhhhhhuPPlhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhnpPuHhhhhhk...............",
    "...............khhhhhupPDhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhhnPpdhhhhhk...............",
    "..............khhhhhhuPnhhhhhhhhhhhhhhhhhlhhhhhhhhhhhhhhhhhhhhhhhhhhlPuhhhhhhk..............",
    "..............khhhhhdpPHhhhhhhhhhhhhhhhhhlhhhhhhhhhhhhhhhhlhhhhhhhhhhdpdhhhhhk..............",
    "..............khhhhhupHhhhhhhhhhhhhhhhhhlhhhhhhhhhhhhhhhhhlhhhhhhhhhhHpuhhhhhk..............",
    ".............khhhhhhuHhhhhhhhhhhhhhhhhhhlhhhhhhhhhhhhhhhhhlhhhhhhhhhhhluhhhhhhk.............",
    ".............khhhhhhkhhhhhhhhhhhhhhhhhhhlhhhhhhhhhhhhhhhhhhlhhhhhhhhhhhLhhhhhhk.............",
    ".............khhhhhlhhhhhhhhhhhhhhhhhhhlhhhhhhhhhhhhhhhhhhhlhhhhhhhhhhhkHhhhhhk.............",
    "............khhhhhlhhhhhhhhhhhhhhhhhhhhlhhhhhhhhhLhhhhhhhhhhlhhhhhhhhhhhLhhhhhhk............",
    "............kHhhhlhhhhhhhhhlhhhhhhhhhhhlhhhhhhhhhLhhhhhhhhhhlhhhhhhhhhhhLhhhhhhk............",
    "............khhhlhhhhhhhhhlhhhhhhhhhhhhLhhhhhhhhhLhhhhhhhhhhhlhhhhhhhhhhhLhhhhhk............",
    "............khhlhhhhhhhhhhlhhhhhhhhhhhhLhhhhhhhhdSLhhhhhhhhhhlhhhnhhhhhhhLhhhhhk............",
    "...........khhhlhhhhhhhhhlhhhhhhhhhhhhhLhhhhhhhhLSLhhhhhhhhhhhlhhhnhhhhhhhLhhhhhk...........",
    "...........khhlhhhhhhhhhhlhhhhhhHddddhdLhhhhhhhhLSSdHhhddddHhhhlhhnhhhhhhhLhhhhhk...........",
    "...........khhlhhhhhhhhhhlhhhhhddhhhhLSdhhhhhhhhdSsSdhhhhhhddhhhhhhnhhhhhhLhhhhhk...........",
    "...........khlhhhhhhhhhhhlhhhhhhhhhhLSSLhhhhhhhhLwssSnhhhhhhhhhhLHhnhhhhhhhlhhhhk...........",
    "..........khhlhhhhhhhhhhlhhhhhhhhhhnSsSdhhhhhhhhLssssSnhhhhhhhhhhLhLhhhhhhhlhhhhhk..........",
    "..........kHlhhhhhhhhhhhlhhhhhhhhhlssssnhhhhhhhhLsssssSllhhhhhhhhhLLhhhhhhhlhhhhhk..........",
    "..........khlhhhhhhhhhhhlhhhhhhhnSsssssSlhhhhhhhLsssssssSGnhhhhhhhhLhhhhhhhhlhhhhk..........",
    "..........khlhhLhhhhhhhhlhhhhhllsssssssSlhhhhhhhlsssssssssSnLhhhhhhhLhhhhhhhlhhhhk..........",
    ".........khhlhhLhhhhhhhhlhhhLlSsessssssslhhhhhhhlwssssssssseSLLhhhhhhLhhhhhhlhhhhhk.........",
    ".........khLhhhLhhhhhhhhLhLLSwsSeeSSSSSsSlhhhhhhlwsssSSSSSeeSSSLLLLhhHLLhhhhlhhhhhk.........",
    ".........khLhhLLhhhhhhhhLLSsSqqqqeqqqqsssnhhhhhhlwssssqqqqeeqqqSSSSdLLLLLhhhlhhhhhk.........",
    ".........khLhhLLhhhhhhhhLSsqedeeeeeeeeqqsSnhhhhhlsssqueeeeeeeeueqssdhhhhhhhhlhhhhhk.........",
    ".........khLhLhLhhhhhhhhLSqqqqdeeeeeeeeeeslhhhhhlsseeeeeeeeeeqqqqqSLhhhhhhhhlhhhhhk.........",
    "........khhLhLhLhhhhhhhhdqqqdeegeeewwqeeqsslhhhhlwsqeeewweeegeeqqqqLhhhhhhhhlhhhhhhk........",
    "........khhLLhhLHhhhhhhheqqqeWgeeeesseeessssnhhhhlsseeesseeeegWeqqqqhhhhhhhhlhhhhhhk........",
    "........khhLhhhhLhhhhhhheqqeWWLeeedsweegssssslhhhlssgeessdeeeLWWeqqqhhhhhhhlhhhhhhhk........",
    "........khhhhhhhLhhhhhhhlqSeWgeddeLLLeeDssssssnlhlssDeeLLLeddegWeSeLhhhhhhhlhhhhhhhk........",
    ".......khhhhhhhhLhhhhhhhhlSSWDennennnendssssssswllnsdnennnenGenbSSnhhhhhhhhlhhhhhhhhk.......",
    ".......kHhhhhhhhLhhhhhhhhlsSbDLnnnenennnssssssssssssnnlendlnndDbSslhhhhhhhhlhhhhhhhhk.......",
    ".......kHhhhhhhhhlhhhhhhhlwSWgnnnnnnnlnnssssssssssssnnlnnnnnnngbSslhhhhhhhlhhhhhhhhhk.......",
    ".......kHhhhhhhhhlhhhhhhhhdsbWnnnlmoomlmsssssbbsssssglmoomnnnnWbsdhhhhhhhhlhhhhhhhhhk.......",
    "......khhhhhhhhhhlhhhlhhhhLssWgnlmooooDssssssbbssssssmoooomnngWsydhhhhlhhhlhhhhhhhhhhk......",
    "......khhhhhhhhhhhlhhhlhhhhdssbWoooooossssssssssssssswooooooWbssdHhhhlhhhlhhhhhhhhhhhk......",
    "......khhhhhhhhhhhlhhhhLhhhhdssssSqqssssssssssssssssssssqqSssssLhhhhLhhhhlhhhhhhhhhhhk......",
    "......khhhhhhhhhhhhlhhhhLLHhhLbbbbbbbsssssSssSSssSsssssbbbbbbWdhhhLLhhhhlhhhhhhhhhhhhk......",
    ".....kHhhhhhhhhhhhhlhhhhhhLLLLdbbbbbbbsssssSSssSSsssssbbbbbbbdLLLLhhhhhhlhhhhhhhhhhhhHk.....",
    ".....khhhhhhhhhhhhhhlhhhhhLnnkbbbbbbbbssssssssssssssssbbbbbbbbknnLhhhhhlhhhhhhhhhhhhhhk.....",
    "....kHhhhhhhhhhhhhhhhhhhhhLnHkkbbbbbbbbssssssssssssssbbbbbbbbkkhnLhhhhhhhhhhhhhhhhhhhhHk....",
    "....khhhhhhhhhhhhhhhhLhhhhLnhkmkkbbbbbbssssssssssssssbbbbbbkkskhnLhhhhlhhhhhhhhhhhhhhhhk....",
    "...khhhhhhhhhhhhhhhhhhLhhhLhhkmmmkkkbbssssssssssssssssbbkkkssmkhhLhhhLhhhhhhhhhhhhhhhhhhk...",
    "...khhhhhhhhhhhhhhhhhhHLhhLhhHkmmmmmkkksssssssssssssskkkssssskHhhLhhLhhhhhhhhhhhhhhhhhhHk...",
    "..kHhhhhhhhhhhhhhhhhhhhhLhhLhhkmmmmmmmmkrrrrSSSSrrrrksssssssskhhLhhLhhhhhhhhhhhhhhhhhhhhhk..",
    "..khhhhhhhhhhhhhhhhhhhhhhLHLhhkmmmmmmmmmkggrSSSSrggkmmssssssskHhLHLhhhhhhhhhhhhhhhhhhhhhhk..",
    ".kHhhlhhhhhhhhhhhhhhhhhhhhLLLhkmmmmmmmkkkgggGSSqgggkkkssssssskhLLLhhhhhhhhhhhhhhhhhhhhlhhHk.",
    ".khhHLhhhhhhhhhhhhhhhhhhhhhhhhhkssssmkssdggggddggggdsskmmmmmkhhhhhhhhhhhhhhhhhhhhhhhhhLhhhk.",
    "khhhlLhhhhhhhhhhhhhhhhhhhhhhhhhkssssksssGgGGdhhdGGgGssskmmmmkhhhhhhhhhhhhhhhhhhhhhhhhhLlHhHk",
    "khhhlhhhhhhhhhhhhhhhhhhhhhhhhhhkssskdsssdGgggddgggGdmssdkmmmkhhhhhhhhhhhhhhhhhhhhhhhhhhlhhhk",
    "khhhlhhhhhhhhhhhhhhhhhhhhhhhhhhkmkkhndddggggdhhdggggdddnHkkmkhhhhhhhhhhhhhhhhhhhhhhhhhhlhhhk",
    "khhhlhhhhhhhhhhhhhhhhhhhhhhhhhhkkGGdhHhdggggdhhdgyygdhhhdGGkkhhhhhhhhhhhhhhhhhhhhhhhhhhlhhhk",
    ".khhlhHhhhhhhhhhhhhhhhhhhhhhhhkDdGGGdddgggggDhhngggggdddGGGdnkHhhhhhhhhhhhhhhhhhhhhhhhhlhhk.",
    ".khHluhhhhhhhhhmhhhhhhhhhhhhkkdHdGGGGGdggggdddhngggggdGGGGGdHdkkhhhhhhhhhhhhmhhhhhhhhhdlhhk.",
    "..kHhlhhhhhhhhhmhhhhhhhhhhkrsssqhdGGGeggggggnhhnggggggeGGGdHdsssrkhhhhhhhhhhmhhhhhhhhhlhhk..",
    "...khhhhhhhhhhhmhhhhhhhhhhrssssqhdGGGegggggggnDgggggggeGGGdHdssssrhhhhhhhhhhmhhhhhhhhhhHk...",
    "....kkhhhhhhhhhnhhhhhhhhhhrsrrsSdhddeggggggggggggggggggeddhdSsrrsrhhhhhhhhhhnhhhhhhhhhkk....",
    ".....khhhhhhhhhnhhhhhhhhhhhrsssSdhddkkgggggggddgggggggkkddhdSsssrHhhhhhhhhhhnhhhhhhhhhk.....",
    ".....kHhhhhhhhhlhhhhhhhhhhhHrkkkdndkskdgggggdGGdgggggdkwkdDdkkkrHhhhhhhhhhhhlhhhhhhhhhk.....",
    "......khhhhhhhhlhhhhhhhhhhhhhhHkdDkskGGddggdGGGGdggdeHekwkDdkhhhhhhhhhhhhhhhlhhhhhhhhk......",
    "......khhhhhhhhmlhhhhhhhhhhhhhhhkkwkGGdGGdddGGGGddddeneGkwkkhhhhhhhhhhhhhhhlmhhhhhhhHk......",
    ".......kHhhhhhhmLhhhhhhhhhhhhhhhk.knHdGGGGdGGGGGGdGGehneGk.khhhhhhhhhhhhhhhLmhhhhhhhk.......",
    "........khhhhhhmLlhhhhhhhhhhhhhhk..kkGhhhhdGGGGGGdhhneHeek.khhhhhhhhhhhhhhnLmhhhhhhk........",
    ".........khhhhhmLknhhhhhhhhhhhhhk....kkkkdnhhhhhhndkkkkHnk.khhhhhhhhhhhhhnkLmhhhhhk.........",
    "..........knmhhmk.knHhhhhhhhhhhhk.....kSskkkkkkkkkksSk.kk..khhhhhhhhhhhHnk.kmhhmnk..........",
    "...........knDmmk..knHhhhhhhhhhhk.....kGGwssk..ksssGGk.....khhhhhhhhhhHnk..kmmnDk...........",
    "............kknnmk..kLHHhhhhhhhhHk....kDHGGGk..kGGGHDk....kHhhhhhhhhHHLk..kgnnkk............",
    "..............kkDDk..kknnnHhhhhhhk....kGGhhDk..knHhGGk....kHhhhhhHnnnkk..knnkk..............",
    "................kkk....kkknnnnnHHHk...kdGGGGk..kGGGGdk...khHhnnnnnkkk....kkk................",
    "..........................kkkkkkkkk...kDddddk..kddddDk...kkkkkkkkk..........................",
    "......................................kDhhnDk..kDDhHnk......................................",
    ".......................................kkkkk....kkkkk.......................................",
};

// Expressions: drawn over the body from (x, y); ' ' keeps the body's pixel.
const char *const X_BLINK[] = {
    "  ssss ssssssss sL        L  ssssssssssssss ",
    "  s ssssssssss   L        L   ssssssssssssss",
    " s sssssssssssss L        L sssssssssssss  s",
    " ssssssssssssssssL        Lssssssssssssssss ",
    "LssssssssssssssssL        Lssssssssssssssss ",
    "Lssssssssss  sss L        L sss  sssssssssss",
    "Ls ssssssss ssss L        L sss  ssssssss ss",
    "Lseqssssssssssss q        q ssssssssssssqes ",
    "  seeqssssssssqqeL        Leqqssssssssqeess ",
    "   sseeeqqqq ees            see qqqqeeess s ",
    "  sssssseeeessss            sssseeeesssss s ",
    "  sb bbsssssssss            ssssssssbbb  s  ",
    "  sbbbbssssssss              sssssssbbbbss  ",
    "   s  ssssssss               sssssssss  s   ",
};
constexpr Patch P_BLINK = {24, 34, 44, 14, X_BLINK};
const char *const X_SING[] = {
    "  ssss ssssssss sL        L  ssssssssssssss ",
    "  s ssssssssss   L        L   ssssssssssssss",
    " s sssssssssssss L        L sssssssssssss  s",
    " ssssssssssssssssL        Lssssssssssssssss ",
    "LssssssqqqqqqssssL        Lssssqqqqqqssssss ",
    "Lssssqq    eeqqs L        L sqqee    qqsssss",
    "Lsssqeessss s  q L        L q    sssseeqssss",
    "LssqesssssssssseqL        Lqesssssssssseqss ",
    "  qesssssssssssseq        qesssssssssssseqs ",
    "  esssssssssssss e        e ssssssssssssses ",
    "  PsPsPsssssssss            ssssssssPsPsP s ",
    "  sP PbPssssssss            ssssssssbPbP P  ",
    "  sbbbbssssssss              sssssssbbbbss  ",
    "   s  ssssssss               sssssssss  s   ",
    "                  kkkkkkk                   ",
    "                  krrrrrks                  ",
    "                  krrPrrk                   ",
    "                   krPPk                    ",
    "                    kkk                     ",
};
constexpr Patch P_SING = {24, 34, 44, 19, X_SING};
const char *const X_HUM[] = {
    "  ssss ssssssss sL        L  ssssssssssssss ",
    "  s ssssssssss   L        L   ssssssssssssss",
    " s sssssssssssss L        L sssssssssssss  s",
    " ssssssssssssssssL        Lssssssssssssssss ",
    "LssssssssssssssssL        Lssssssssssssssss ",
    "Lssssssssss  sss L        L sss  sssssssssss",
    "Ls ssssssss ssss L        L sss  ssssssss ss",
    "Lseqssssssssssss q        q ssssssssssssqes ",
    "  seeqssssssssqqeL        Leqqssssssssqeess ",
    "   sseeeqqqq ees            see qqqqeeess s ",
    "  sssssseeeessss            sssseeeesssss s ",
    "  sb bbsssssssss            ssssssssbbb  s  ",
    "  sbbbbssssssss              sssssssbbbbss  ",
    "   s  ssssssss               sssssssss  s   ",
    "                                            ",
    "                  q  ss qs                  ",
    "                   qqqqqs                   ",
};
constexpr Patch P_HUM = {24, 34, 44, 17, X_HUM};
const char *const X_SLY[] = {
    " ssss ssssssss s            ssssssssssssss ",
    " s ssssssssss                ssssssssssssss",
    "s sssssssssssss            sssssssssssss  s",
    "ssssssssssssssss          ssssssssssssssss ",
    "ssssssssssssssss          ssssssssssssssss ",
    "    ee    ee   qq        qq   ee    ee     ",
    "  qqee   eee  qq          qq  eee   eeqq   ",
    "   q          q            q          q    ",
    "                                           ",
    "                                           ",
    "                                           ",
    "                                           ",
    "                                           ",
    "                                           ",
    "                                           ",
    "                qs  ss  sq                 ",
    "                 kwwwwwwk                  ",
    "                  kkkkkk                   ",
};
constexpr Patch P_SLY = {25, 34, 43, 18, X_SLY};
const char *const X_SHOCK[] = {
    "            o                               ",
    "           owo                              ",
    "           owo                              ",
    "            o                               ",
    "                                            ",
    "  ssss ssssssss sL        L  ssssssssssssss ",
    "  s ssssssssss   L        L   ssssssssssssss",
    " s ssqqqqqqqqq s L        L sqqqqqqqqqqss  s",
    " sss  e       qqsL        Lsqq       e  sss ",
    "Lss ewwwwww  ww  L        L  ww  wwwwwwe ss ",
    "LssSwwwwlnnlwwww L        L wwwwlnnlwwwwSsss",
    "LssSwwwln enlwww L        L wwwlne nlwwwSsss",
    "LssSwwwln enlwww L        L wwwlne nlwwwSss ",
    "  sswwwl oo lwww L        L wwwl oo lwwwsss ",
    "   swwwwloolwwww            wwwwloolwwwws s ",
    "  ssswwwwwwwwwws            swwwwwwwwwwss s ",
    "  sb sSwwwwwwSss            ssSwwwwwwSs  s  ",
    "  sbbbbSSSSSSss              ssSSSSSSbbbss  ",
    "   s  ssssssss               sssssssss  s   ",
    "                                            ",
    "                  skkskk s                  ",
    "                  krrkrrk                   ",
    "                 krrrrrrrk                  ",
    "                  kkkkkkk                   ",
};
constexpr Patch P_SHOCK = {24, 29, 44, 24, X_SHOCK};
const char *const X_JOY[] = {
    "  ssss ssssssss sL        L  ssssssssssssss ",
    "  s ssssssssss   L        L   ssssssssssssss",
    " s sssssssssssss L        L sssssssssssss  s",
    " ssssssssssssssssL        Lssssssssssssssss ",
    "LssssssqqqqqqssssL        Lssssqqqqqqssssss ",
    "Lssssqq    eeqqs L        L sqqee    qqsssss",
    "Lsssqeessss s  q L        L q    sssseeqssss",
    "LssqesssssssssseqL        Lqesssssssssseqss ",
    "  qesssssssssssseq        qesssssssssssseqs ",
    "  esssssssssssss e        e ssssssssssssses ",
    "  PsPsPsssssssss            ssssssssPsPsP s ",
    "  sP PbPssssssss            ssssssssbPbP P  ",
    "  sbbbbssssssss              sssssssbbbbss  ",
    "   s  ssssssss               sssssssss  s   ",
    "                  q       q                 ",
    "                  sqqqqqqq                  ",
    "                   sskPPk                   ",
    "                     kPPk                   ",
    "                      kk                    ",
};
constexpr Patch P_JOY = {24, 34, 44, 19, X_JOY};
const char *const X_GLOOM[] = {
    "            D             SSD               ",
    "          SSSD            SSSD              ",
    "         SDSSSD           DSSSD             ",
    "       DSSSDSS            SDSSSDS           ",
    "      S DSSSDSS           SSDSSSDS          ",
    " DS SD SSD   DS           SS D   DS  DSSSD  ",
    "  D SSDSSSDSSSDS          DSSSDSSSDSSSD   s ",
    "sSSDSSSDSSSDSSSD          SDSSSDSSSDSSSDSSs ",
    "sSSSDSSSDSSSDSSS          SSDSSSDSSSDSSSD   ",
    "sSSSSSSSSSSSSSSS          SSSSSSSSSSSSSSSS  ",
    "sSSSSSSSSSSSSSSS          SSSSSSSSSSSSSSSSs ",
    "  qeee   eee  eqq        qqe  eee   eeeq    ",
    "  qqe ee eee  qq          qq  eee ee eqq    ",
    "   q          q            q          q     ",
    "                                            ",
    "                                          o ",
    "                                         owo",
    "                                         owo",
    "                                          o ",
    "                                            ",
    "                 s  qqq s                   ",
    "                  sq  sq                    ",
};
constexpr Patch P_GLOOM = {25, 29, 44, 22, X_GLOOM};
const char *const X_TIRED[] = {
    " ssss ssssssss s            ssssssssssssss ",
    " s ssssssssss                ssssssssssssss",
    "s sssssssssssss            sssssssssssss  s",
    "ssssssssssssssss          ssssssssssssssss ",
    "ssssssssssssssss          ssssssssssssssss ",
    "ssssssssss  sss            sss  sssssssssss",
    "ssssssssss ssss            sss  sssssssssss",
    "sssssssssssssss            sssssssssssssss ",
    " qqee ee eee eeqq        qqee eee ee eeqq  ",
    "  qqeeeee e eeqq          qqee eeeeeeeqq   ",
    "   q          q            q          q    ",
    "                                           ",
    "                                           ",
    "                                           ",
    "                   kkk                     ",
    "                 skrrrk s                  ",
    "                  krPrks                   ",
    "                   kkk                     ",
    "                     o                     ",
    "                     w                     ",
    "                     o                     ",
};
constexpr Patch P_TIRED = {25, 34, 43, 21, X_TIRED};
const char *const X_STRAIN[] = {
    "  ssss ssssssss sL        L  ssssssssssssss ",
    "  s ssssssssss   L        L   ssssssssssssss",
    " s sssssssssssss L        L sssssssssssss  s",
    " ssss essssssssssL        Lsssssssssse ssss ",
    "Lsssss eqssssssssL        Lssssssssqe sssss ",
    "Lsssssss   q sss L        L sss q   ssssssss",
    "Lssssssssssee  s L        L s  eesssssssssss",
    "Lssssssse eqssss L        L ssssqe esssssss ",
    "  ssss eqsssssss L        L sssssssqe sssss ",
    "   ssqesssssssss            ssssssssseqss s ",
    "  ssssssssssssss            sssssssssssss s ",
    "  sb bbsssssssss            ssssssssbbb  s  ",
    "  sbbbbssssssss              sssssssbbbbss  ",
    "   s  ssssssss               sssssssss  s   ",
    "                  kkkkkkk                   ",
    "                  krrrrrks                  ",
    "                  krrPrrk                   ",
    "                   krPPk                    ",
    "                    kkk                     ",
};
constexpr Patch P_STRAIN = {24, 34, 44, 19, X_STRAIN};

constexpr int W = 92, H = 84;

// ---- the music icons: 'k' outline, 'a' fill, 'b' light, 'c' shade ----
const char *const NOTE_ROWS[] = {
    "...........kkk.",
    ".......kkkkaaak",
    "....kkkaaaaaaak",
    "...kabbaaaakkak",
    "...kaaabkkk.kak",
    "...kaakk....kak",
    "...kak......kak",
    "...kak......kak",
    "...kak......kak",
    "...kak.....kkak",
    "...kak....kaaak",
    "..kkak...kaaaak",
    ".kaaak...kaabk.",
    "kbaaak....kkk..",
    "kaaak..........",
    ".kkk...........",
};
const char *const LEEK_ROWS[] = {
    "..kkkk..........",
    ".kaaaak.........",
    ".kaaaack........",
    ".kcaacak........",
    ".kccacak....kk..",
    "..kcccak...kcak.",
    "..kcccak..kcaaak",
    "..kcccak.kcaaaak",
    "...kccakkcaaaaak",
    "...kccaccaaaaak.",
    "...kccaaaaaabk..",
    "...kbcaaaaakk...",
    "...kbbaaakk.....",
    "..kbbbbkk.......",
    "..kbbbk.........",
    ".kbbbbk.........",
    ".kbbbk..........",
    "kbbbbk..........",
    "kbbbbk..........",
    "kbbbk...........",
    ".kkk............",
};
const char *const HEART_ROWS[] = {
    ".kkk.kkk.",
    "kabakaaak",
    "kbaaaaaak",
    "kaaaaaack",
    "kaaaaacck",
    ".kaaacck.",
    "..kacck..",
    "...kck...",
    "....k....",
};
const char *const STAR_ROWS[] = {
    ".....k.....",
    "....kak....",
    "....kak....",
    ".kkkabakkk.",
    "kaaaabaaaak",
    ".kaaaaaaak.",
    "..kaaaaak..",
    "..kaakaak..",
    "..kak.kak..",
    "...k...k...",
};
const char *const CLEF_ROWS[] = {
    ".....kkk..",
    "....kaaak.",
    "...kaccak.",
    "...kaccak.",
    "...kacak..",
    "...kaak...",
    "...kaak...",
    "..kacak...",
    ".kaccaak..",
    ".kacaacak.",
    "kacaaaccak",
    "kacacaccak",
    "kacacaccak",
    ".kaccacak.",
    "..kaaaak..",
    "...kcak...",
    ".kkbkak...",
    ".kakaak...",
    ".kaaak....",
    "..kkk.....",
};
const char *const SPARK_ROWS[] = {
    "...c...",
    "...a...",
    "..cac..",
    "caabaac",
    "..cac..",
    "...a...",
    "...c...",
};
const char *const TWINKLE_ROWS[] = {
    ".c.",
    "cbc",
    ".c.",
};
// drifting up the sides (faceDrift): one ink, 'a'
const char *const QUAVER_ROWS[] = {
    "..a...",
    "..aa..",
    "..a.a.",
    "..a..a",
    "..a...",
    ".aa...",
    "aaa...",
    ".a....",
};
const char *const PAIR_ROWS[] = {
    "..aaaaa",
    "..a...a",
    "..a...a",
    "..a...a",
    ".aa..aa",
    "aaa.aaa",
    ".a...a.",
};
const char *const ZED_ROWS[] = {
    "aaaa",
    "..a.",
    ".a..",
    "aaaa",
};
const char *const BIGZED_ROWS[] = {
    "aaaaa",
    "...a.",
    "..a..",
    ".a...",
    "aaaaa",
};
const Sprite NOTE = {NOTE_ROWS, 16}, LEEK = {LEEK_ROWS, 21}, HEART = {HEART_ROWS, 9}, STAR = {STAR_ROWS, 10},
             CLEF = {CLEF_ROWS, 20}, SPARK = {SPARK_ROWS, 7}, TWINKLE = {TWINKLE_ROWS, 3}, QUAVER = {QUAVER_ROWS, 8},
             PAIR = {PAIR_ROWS, 7}, ZED = {ZED_ROWS, 4}, BIGZED = {BIGZED_ROWS, 5};

struct Tint {
    uint16_t a, b, c;
};
constexpr uint16_t OUTLINE = rgb(20, 33, 32);
constexpr Tint YELLOW = {rgb(249, 233, 158), rgb(255, 250, 215), rgb(209, 162, 88)};
constexpr Tint GREEN = {rgb(125, 189, 125), rgb(196, 228, 190), rgb(80, 140, 90)};
constexpr Tint TEAL = {rgb(119, 202, 199), rgb(200, 238, 234), rgb(68, 136, 156)};
constexpr Tint MINT = {rgb(171, 211, 172), rgb(232, 246, 228), rgb(120, 175, 140)};
constexpr Tint PINK = {rgb(223, 154, 177), rgb(250, 218, 228), rgb(180, 100, 130)};
constexpr Tint LEEKS = {rgb(157, 213, 138), rgb(248, 248, 236), rgb(98, 160, 120)};
constexpr Tint GOLD = {rgb(255, 236, 150), rgb(255, 255, 255), rgb(222, 160, 70)};

// Where the icons sit around her (their centers, from hers), as on the source picture.
struct Slot {
    int8_t x, y;
    const Sprite *s;
    const Tint *t;
    bool flip;
};
const Slot SLOTS[] = {
    {-98, -40, &NOTE, &YELLOW, false}, {-70, -14, &STAR, &TEAL, false},  {-106, 4, &LEEK, &LEEKS, true},
    {-72, 22, &HEART, &MINT, false},   {-116, 32, &CLEF, &TEAL, false},  {78, -40, &LEEK, &LEEKS, false},
    {108, -20, &NOTE, &GREEN, false},  {74, -6, &STAR, &YELLOW, false},  {100, 14, &HEART, &PINK, false},
};
constexpr int NSLOT = sizeof(SLOTS) / sizeof(SLOTS[0]);

int spriteW(const Sprite &s) { return (int)strlen(s.rows[0]); }

// The face's box on the screen: below the row of session dots, above the line naming the session.
constexpr int16_t TOP = 15, BOTTOM = 140;
constexpr int16_t CARD_TOP = 30;   // the card: below the strip of sessions

// An icon, its top-left at (x, y), mirrored and / or upside down; `dim` paints it all in one color.
void deco(Arduino_GFX *g, const Sprite &s, int16_t x, int16_t y, const Tint &t, bool flipX = false, bool flipY = false,
          const uint16_t *dim = nullptr) {
    int w = spriteW(s);
    for (int r = 0; r < s.h; r++) {
        const char *row = s.rows[flipY ? s.h - 1 - r : r];
        for (int i = 0; i < w; i++) {
            uint16_t c;
            switch (row[flipX ? w - 1 - i : i]) {
                case 'k': c = OUTLINE; break;
                case 'a': c = dim ? *dim : t.a; break;
                case 'b': c = dim ? *dim : t.b; break;
                case 'c': c = dim ? *dim : t.c; break;
                default: continue;
            }
            g->drawPixel(x + i, y + r, c);
        }
    }
}

void decoAt(Arduino_GFX *g, const Sprite &s, float cx, float cy, const Tint &t, bool flipX = false, bool flipY = false,
            const uint16_t *dim = nullptr) {
    float top = fminf(fmaxf(cy - s.h / 2.0f, TOP), BOTTOM - s.h);
    deco(g, s, (int16_t)lroundf(cx - spriteW(s) / 2.0f), (int16_t)lroundf(top), t, flipX, flipY, dim);
}

// A sparkle at (x, y), 0..1 through its life: small, big, small, gone.
void sparkle(Arduino_GFX *g, float x, float y, float life) {
    if (life < 0 || life >= 0.9f) return;
    decoAt(g, life > 0.25f && life < 0.65f ? SPARK : TWINKLE, x, y, GOLD);
}

// ---- her body ----
uint16_t LUT[128];
bool SOLID[128];

void lut() {
    static bool done = false;
    if (done) return;
    for (const Ink &i : INKS) LUT[(uint8_t)i.ch] = i.c, SOLID[(uint8_t)i.ch] = true;
    done = true;
}

// Parts that move on their own: the art pixels in a box (of `inks`, or any), and what shows where they were.
struct Part {
    int8_t x0, y0, x1, y1;
    const char *inks;
    char fill;
};
enum { HAND_L, HAND_R, FOOT_L, FOOT_R, NPART };
const Part PARTS[NPART] = {
    {26, 65, 31, 70, "rsSqk", 'h'},   // hands, over her hair
    {60, 65, 65, 70, "rsSqk", 'h'},
    {38, 77, 44, 83, nullptr, '.'},   // feet
    {47, 77, 53, 83, nullptr, '.'},
};

int partAt(int x, int y, char ch) {
    for (int i = 0; i < NPART; i++) {
        const Part &q = PARTS[i];
        if (x >= q.x0 && x <= q.x1 && y >= q.y0 && y <= q.y1 && ch != '.' && (!q.inks || strchr(q.inks, ch))) return i;
    }
    return -1;
}

// A forearm raised from the left sleeve (the right one is its mirror), drawn from art pixel (ARM_X, ARM_Y).
const char *const ARM_UP[] = {
    ".kk.....",
    "krsk....",
    "ksssk...",
    "ksssk...",
    ".kssk...",
    ".kHnk...",
    "..kGGk..",
    "..kGGGk.",
    "...kGGGk",
    "...kGGGk",
    "....kGGk",
};
constexpr int ARM_X = 24, ARM_Y = 53, ARM_W = 8, ARM_H = sizeof(ARM_UP) / sizeof(ARM_UP[0]);

// Rows squashing takes out first (stretching doubles them): none of them crosses her face, hands or feet.
const uint8_t GIVE[] = {61, 57, 72, 63, 59, 74};
constexpr int MAX_GIVE = sizeof(GIVE);

struct Pose {
    int16_t x0, y0;             // the art's top-left, standing
    int squash;                 // rows taken out (+) or doubled (-); the feet stay put
    float flare, swing;         // the tails' tips: out to the sides, and both to the right (pixels)
    float wave, wavePhase;      // a wave running down the tails: its size at the tips, and where it is
    int8_t part[NPART][2];      // hands and feet moved by (dx, dy)
    uint8_t arm[2];             // left, right: 0 down, 1 raised, 2 raised and leaning out (waving)
    const Patch *face, *blink;  // the expression and a blink over it (or none)
    int step;                   // 1, or 2 for half size (every other art pixel)
};

char pixelAt(const Pose &p, int x, int y) {
    char ch = BODY[y][x];
    const Patch *over[] = {p.face, p.blink};
    for (const Patch *q : over) {
        if (!q || y < q->y || y >= q->y + q->h || x < q->x || x >= q->x + q->w) continue;
        char o = q->rows[y - q->y][x - q->x];
        if (o != ' ') ch = o;
    }
    return ch;
}

// Pixels along a screen row, joined into runs of one color.
struct Run {
    Arduino_GFX *g;
    int16_t y, x = 0, n = 0;
    uint16_t c = 0;
    void put(int16_t px, uint16_t col) {
        if (n && px == x + n && col == c) {
            n++;
            return;
        }
        flush();
        x = px, n = 1, c = col;
    }
    void flush() {
        if (n) g->drawFastHLine(x, y, n, c);
        n = 0;
    }
};

void body(Arduino_GFX *g, const Pose &p) {
    lut();
    constexpr int PAD = 10;   // room for the tails to swing out
    int give = p.squash < -MAX_GIVE ? -MAX_GIVE : p.squash > MAX_GIVE ? MAX_GIVE : p.squash;
    int n = abs(give);
    uint8_t src[H + MAX_GIVE];
    int8_t outOf[H];   // where each art row lands (a row taken out: where the next one does)
    int rows = 0;
    for (int y = 0; y < H; y++) {
        bool gives = false;
        for (int i = 0; i < n; i++) gives |= GIVE[i] == y;
        outOf[y] = (int8_t)rows;
        if (gives && give > 0) continue;
        src[rows++] = (uint8_t)y;
        if (gives) src[rows++] = (uint8_t)y;
    }
    bool moved[NPART];
    for (int i = 0; i < NPART; i++) moved[i] = p.part[i][0] || p.part[i][1];
    moved[HAND_L] |= p.arm[0] != 0, moved[HAND_R] |= p.arm[1] != 0;   // a raised arm takes its hand along
    int16_t top = p.y0 + (H - rows) / p.step;

    for (int o = 0; o < rows; o += p.step) {
        int y = src[o];
        const char *row = BODY[y];
        char line[W + 2 * PAD];
        memset(line, '.', sizeof line);
        // the tails: from each side in to their first gap (or column 20 / 71); lower down they swing more,
        // and the wave reaches them later. They go under the rest; a tail swinging out leaves hair behind.
        float k = y > 34 ? (y - 34) / float(H - 1 - 34) : 0;
        float w = p.wave * k * sinf(p.wavePhase - k * 2.4f);
        int dl = (int)lroundf((p.swing - p.flare) * k + w), dr = (int)lroundf((p.swing + p.flare) * k + w);
        int le = -1, ms = 0, rs = W, me = W - 1;
        if (k > 0) {
            int x = 0;
            while (x < 20 && row[x] == '.') x++;
            while (x <= 20 && row[x] != '.') x++;
            le = x - 1, ms = x;
            bool joined = x > 20;
            for (int i = 0; i <= le; i++)
                if (row[i] != '.') line[PAD + i + dl] = row[i];
            if (joined)
                for (int i = le + dl + 1; i <= le; i++) line[PAD + i] = 'h';
            x = W - 1;
            while (x > 71 && row[x] == '.') x--;
            while (x >= 71 && row[x] != '.') x--;
            rs = x + 1, me = x;
            joined = x < 71;
            for (int i = rs; i < W; i++)
                if (row[i] != '.') line[PAD + i + dr] = row[i];
            if (joined)
                for (int i = rs; i < rs + dr; i++) line[PAD + i] = 'h';
        }
        for (int x = ms; x <= me; x++) {
            char ch = pixelAt(p, x, y);
            int part = partAt(x, y, ch);
            if (part >= 0 && moved[part]) ch = PARTS[part].fill;
            if (ch != '.') line[PAD + x] = ch;
        }
        Run run{g, (int16_t)(top + o / p.step)};
        for (int i = 0; i < W + 2 * PAD; i++) {
            if (p.step == 2 && ((i - PAD) & 1)) continue;
            char ch = line[i];
            if (!SOLID[(uint8_t)ch]) {
                run.flush();
                continue;
            }
            run.put(p.x0 + (i - PAD) / p.step, LUT[(uint8_t)ch]);
        }
        run.flush();
    }

    // hands and feet that moved, and raised arms, over the rest
    for (int side = 0; side < 2; side++) {
        if (!p.arm[side]) continue;
        int lean = p.arm[side] == 2 ? (side ? 1 : -1) : 0;
        for (int j = 0; j < ARM_H; j++)
            for (int i = 0; i < ARM_W; i++) {
                char ch = ARM_UP[j][i];
                int x = side ? W - 1 - ARM_X - i : ARM_X + i, y = ARM_Y + j;
                if (ch == '.' || (p.step == 2 && ((x | outOf[y]) & 1))) continue;
                int dx = j < 6 ? lean : 0;   // the hand end leans
                g->drawPixel(p.x0 + (x + dx) / p.step, top + outOf[y] / p.step, LUT[(uint8_t)ch]);
            }
    }
    for (int i = 0; i < NPART; i++) {
        if (!moved[i] || (i == HAND_L && p.arm[0]) || (i == HAND_R && p.arm[1])) continue;
        const Part &q = PARTS[i];
        for (int y = q.y0; y <= q.y1; y++)
            for (int x = q.x0; x <= q.x1; x++) {
                char ch = BODY[y][x];
                if (partAt(x, y, ch) != i || (p.step == 2 && ((x | outOf[y]) & 1))) continue;
                g->drawPixel(p.x0 + (x + p.part[i][0]) / p.step, top + (outOf[y] + p.part[i][1]) / p.step, LUT[(uint8_t)ch]);
            }
    }
}

// ---- motion ----
float arc(float p) { return 4 * p * (1 - p); }   // a hop: 0 .. 1 at the top .. 0

float frac(float v) { return v - floorf(v); }

// Jumping `a` pixels high every `period` s, `air` of it off the ground: how high, and the squash
// (stretched in the air near the ground, squashed landing, crouched before the next one).
void jump(float t, float period, float air, float a, float &rise, int &squash) {
    float u = frac(t / period);
    if (u < air) {
        float p = u / air;
        rise = a * arc(p);
        squash = p < 0.2f || p > 0.85f ? -(int)(a / 5 + 1) : 0;
    } else {
        float q = (u - air) / (1 - air);
        rise = 0;
        squash = q < 0.35f ? (int)(a / 4 + 1) : q > 0.75f ? (int)(a / 7 + 1) : 0;
    }
}

float bounce(float k) {   // ease out with two little bounces
    if (k < 0.55f) return k * k / (0.55f * 0.55f);
    if (k < 0.85f) return 1 - 0.18f * arc((k - 0.55f) / 0.3f);
    return 1 - 0.05f * arc((k - 0.85f) / 0.15f);
}

uint32_t mix(uint32_t n) {
    n ^= n >> 16, n *= 0x7feb352du, n ^= n >> 15, n *= 0x846ca68bu, n ^= n >> 16;
    return n;
}

// Her expression for a state (nullptr: her usual face).
const Patch *faceFor(Phase ph, bool tired) {
    switch (ph) {
        case Phase::Thinking: return &P_SLY;
        case Phase::Tool: return &P_STRAIN;
        case Phase::Agent:
        case Phase::Swarm: return &P_SING;
        case Phase::Background: return &P_HUM;
        case Phase::Attention: return &P_SHOCK;
        case Phase::Done: return &P_JOY;
        case Phase::Error: return tired ? &P_TIRED : &P_GLOOM;
        default: return nullptr;
    }
}

const Ink NOTE_INK[] = {{'a', rgb(119, 202, 199)}};
const Ink ZED_INK[] = {{'a', rgb(200, 205, 230)}};
const Sprite *const NOTES[] = {&QUAVER, &PAIR};
const Sprite *const ZEDS[] = {&ZED, &BIGZED};

void draw(const FaceFrame &f) {
    Arduino_GFX *g = f.g;
    float t = f.t;
    Phase ph = f.phase;
    bool small = f.r < 40;   // the card's icon: full size in the left panel, no icons around
    int16_t cx = (int16_t)f.cx, cy = (int16_t)f.cy;

    // a new state: she jumps, the new face showing from the top of the jump
    static int state = -1;
    static float since = -10;
    static const Patch *was = nullptr, *is = nullptr;
    int nowState = (int)ph * 2 + f.tired;
    const Patch *target = faceFor(ph, f.tired);
    if (nowState != state) {
        if (state >= 0) since = t, was = is;
        state = nowState, is = target;
    }
    float tr = t - since;
    if (tr < 0) since = -10, tr = 10;   // the clock went back
    bool turning = tr < 0.62f;
    const Patch *face = tr < 0.3f ? was : target;

    float rise = 0, xo = 0, swing = 0, flare = 0, wave = 1.5f, wp = t * 2.2f;
    int squash = 0;
    int8_t part[NPART][2] = {};
    uint8_t arm[2] = {};
    auto move = [&](int i, float dx, float dy) { part[i][0] = (int8_t)lroundf(dx), part[i][1] = (int8_t)lroundf(dy); };
    switch (ph) {
        case Phase::Idle: {
            squash = sinf(t * 1.7f) > 0.4f;   // breathing
            swing = sinf(t * 1.2f) * 1.3f;
            float u = fmodf(t, 6.5f);   // now and then a little wave of the hand, and a toe tap
            if (u < 1.3f) arm[1] = sinf(u * 14) > 0 ? 2 : 1;
            if (u > 3.2f && u < 4.2f) move(FOOT_L, 0, -(fmodf(u, 0.5f) < 0.25f));
            break;
        }
        case Phase::Thinking:   // hand up, swaying, a foot tapping
            xo = sinf(t * 1.4f) * 1.6f;
            swing = sinf(t * 1.4f - 0.9f) * 2.6f;
            squash = sinf(t * 2.8f) > 0.5f;
            wave = 2, wp = t * 2.6f;
            arm[1] = 1;
            move(FOOT_R, 0, -(fmodf(t, 0.6f) < 0.3f));
            break;
        case Phase::Tool: {   // hard at work: hopping, squinting on the ground, singing in the air, fists pumping
            jump(t, 0.56f, 0.6f, 7, rise, squash);
            flare = squash * 0.8f + rise * 0.3f;
            swing = sinf(t * 5) * 0.8f;
            wave = 2.5f, wp = t * 9;
            bool up = sinf(t * 11) > 0;
            move(HAND_L, 0, up ? -3 : 0);
            move(HAND_R, 0, up ? 0 : -3);
            if (rise > 1) move(FOOT_L, 0, -1), move(FOOT_R, 0, -2);
            if (!turning) face = rise > 2 ? &P_SING : &P_STRAIN;
            break;
        }
        case Phase::Agent:
        case Phase::Swarm: {   // dancing, faster with a crowd: hands up in turn, stepping
            float sp = ph == Phase::Swarm ? 4.2f : 3.2f, s = sinf(t * sp);
            xo = s * 3;
            rise = fabsf(s) * (ph == Phase::Swarm ? 5 : 3);
            swing = -sinf(t * sp - 0.7f) * 3;
            squash = rise < 0.6f;
            wave = 2.5f, wp = t * sp * 2;
            arm[0] = s > 0.35f ? 1 + (ph == Phase::Swarm) : 0;
            arm[1] = s < -0.35f ? 1 + (ph == Phase::Swarm) : 0;
            if (!arm[0]) move(HAND_L, -1, -1);
            if (!arm[1]) move(HAND_R, 1, -1);
            move(FOOT_L, 0, s > 0.3f ? -2 : 0);
            move(FOOT_R, 0, s < -0.3f ? -2 : 0);
            break;
        }
        case Phase::Background: {   // humming along, tapping a foot
            float s = sinf(t * 0.9f);
            xo = s * 1.2f;
            swing = sinf(t * 0.9f - 0.6f) * 1.8f;
            squash = sinf(t * 1.8f) > 0.6f;
            wave = 2, wp = t * 1.8f;
            move(HAND_L, 0, s > 0 ? -1 : 0);
            move(HAND_R, 0, s > 0 ? 0 : -1);
            move(FOOT_R, 0, -(fmodf(t, 0.7f) < 0.25f));
            break;
        }
        case Phase::Attention: {   // a start, hands up, then a hop: again and again
            float u = fmodf(t, 1.35f);
            float shake = ((int)(t * 28) & 1) ? 1 : -1;
            if (u < 0.45f) {
                xo = shake * 1.3f;
                flare = 1;
                wave = 1.2f, wp = t * 30;
            } else {
                float p = (u - 0.45f) / 0.45f;
                if (p < 1) {
                    rise = 6 * arc(p);
                    squash = p < 0.2f || p > 0.85f ? -2 : 0;
                    move(FOOT_L, 0, -1), move(FOOT_R, 0, -1);
                } else squash = p < 1.35f ? 2 : 0;
                wave = 2.5f, wp = t * 8;
            }
            arm[0] = arm[1] = u < 0.45f && shake > 0 ? 2 : 1;   // hands up, trembling
            break;
        }
        case Phase::Done:   // jumping for joy: arms up and feet apart in the air
            jump(t, 1.3f, 0.5f, 14, rise, squash);
            flare = squash * 0.9f + rise * 0.25f;
            swing = sinf(t * 4) * 1;
            wave = 3, wp = t * 7;
            if (rise > 1) {
                arm[0] = arm[1] = 2;
                move(FOOT_L, -1, -1), move(FOOT_R, 1, -1);
            } else move(HAND_L, 0, -1), move(HAND_R, 0, -1);
            break;
        case Phase::Error:
            flare = -1.5f;   // tails hanging in, hands down, toes in
            wave = 0.6f, wp = t * 1.2f;
            move(HAND_L, 0, 1), move(HAND_R, 0, 1);
            move(FOOT_L, 1, 0), move(FOOT_R, -1, 0);
            if (f.tired) squash = 2 + (sinf(t * 1.1f) > 0);   // slow, heavy breaths
            else {
                squash = 2;   // slumped, with a shiver now and then
                if (fmodf(t, 3.7f) < 0.35f) xo = ((int)(t * 24) & 1) ? 1 : -1;
            }
            break;
    }
    if (turning) {   // the jump of a new state: arms up, feet tucked, tails flying
        float p = tr / 0.62f;
        rise += 11 * arc(p);
        squash = p < 0.25f || p > 0.8f ? -2 : 0;
        flare += arc(p) * 3;
        wave = 3, wp = t * 10;
        arm[0] = arm[1] = 1;
        move(FOOT_L, 0, -2), move(FOOT_R, 0, -2);
    } else if (tr < 0.8f) squash = 3;   // landing from it
    rise = fminf(rise, cy - H / 2 - (small ? CARD_TOP : TOP));   // her head stays in the box

    bool blinks = face == nullptr || face == &P_SLY || face == &P_GLOOM || face == &P_TIRED;
    float bt = fmodf(t + 0.7f, 4.3f);
    const Patch *blink = blinks && (bt < 0.13f || (fmodf(t, 12.9f) > 12.6f && bt > 0.26f && bt < 0.38f)) ? &P_BLINK : nullptr;

    // the icons around her (not in the card: no room)
    float burst = turning ? sinf(tr / 0.62f * 3.1416f) * 9 : 0;
    int runners = ph == Phase::Agent ? 1 : f.sub < 2 ? 2 : f.sub > 6 ? 6 : f.sub;
    int left = 0, right = 0;   // icons fallen on each side so far
    for (int i = 0; i < NSLOT && !small; i++) {
        const Slot &s = SLOTS[i];
        float d = sqrtf((float)(s.x * s.x + s.y * s.y));
        float x = cx + s.x + s.x / d * burst, y = cy + s.y + s.y / d * burst, hop = 0;
        bool flip = s.flip;
        switch (ph) {
            case Phase::Idle: hop = sinf(t * 1.3f + i * 1.7f) * 1.5f; break;
            case Phase::Background: hop = sinf(t * 0.8f + i * 1.7f) * 1.2f; break;
            case Phase::Thinking: {   // a ripple around the ring
                float u = frac(t * 0.8f - i * 0.09f);
                hop = u < 0.22f ? 5 * arc(u / 0.22f) : 0;
                break;
            }
            case Phase::Tool: {   // all hopping, each to its own beat, turning round on each landing
                float c = t / (0.48f + 0.06f * (i % 3)) + i * 0.37f, u = frac(c);
                hop = u < 0.65f ? 8 * arc(u / 0.65f) : 0;
                flip ^= (int)floorf(c) & 1;
                break;
            }
            case Phase::Agent:
            case Phase::Swarm: {   // one big hop running round the ring per subagent
                hop = 1.5f * sinf(t * 3 + i);
                for (int j = 0; j < runners; j++) {
                    float pos = frac(t * 0.45f + j / (float)runners) * NSLOT, dist = i - pos;
                    if (dist < 0) dist += NSLOT;
                    if (dist < 1.6f) hop = fmaxf(hop, 13 * arc(dist / 1.6f));
                }
                break;
            }
            case Phase::Attention: {   // jumping with her
                float u = fmodf(t, 1.35f);
                if (u < 0.45f) x += ((int)(t * 28) + i) & 1 ? 1 : -1;
                else if (u < 0.9f) hop = 7 * arc((u - 0.45f) / 0.45f);
                break;
            }
            case Phase::Done: {   // high hops, two groups in turn
                float c = t / 0.65f + (i & 1) * 0.5f, u = frac(c);
                hop = u < 0.7f ? 12 * arc(u / 0.7f) : 0;
                flip ^= (int)floorf(c) & 1;
                break;
            }
            case Phase::Error: {   // fallen over side by side, grey
                int side = s.x < 0 ? -1 : 1, &nth = side < 0 ? left : right;
                float gx = cx + side * (52 + nth++ * (side < 0 ? 14 : 9)), gy = cy + 42 - s.s->h / 2.0f;
                float k = since < 0 ? 1 : fminf(1, (tr - i * 0.04f) / 0.6f);
                if (k > 0) x += (gx - x) * fminf(1, k * 1.6f), y += (gy - y) * bounce(k);
                decoAt(g, *s.s, x, y, *s.t, flip, k > 0.5f, k > 0.5f ? &f.faint : nullptr);
                continue;
            }
        }
        decoAt(g, *s.s, x, y - hop, *s.t, flip);
    }

    // a shadow on the ground in the state's color, smaller the higher she is
    int hw = 24 - (int)(rise * 0.9f);
    for (int dx = -hw; dx <= hw; dx += 2) {
        g->drawPixel(cx + dx, cy + 43, f.c);
        if (abs(dx) < hw - 4) g->drawPixel(cx + dx + 1, cy + 44, f.c);
    }

    Pose p{(int16_t)(cx - W / 2 + lroundf(xo)), (int16_t)(cy - H / 2 - lroundf(rise)), squash, flare, swing, wave, wp, {}, {arm[0], arm[1]}, face, blink, 1};
    memcpy(p.part, part, sizeof part);
    body(g, p);

    if (small) return;   // the card: no sparkles, thoughts or drifting notes around her

    // what goes over her
    if (turning)   // the sparkles of the jump
        for (int i = 0; i < 8; i++) {
            float a = i * TAU / 8 + 0.4f, rr = 40 + tr * 95;
            sparkle(g, cx + cosf(a) * rr, cy - 4 + sinf(a) * rr * 0.62f, tr / 0.62f);
        }
    int twinkles = ph == Phase::Done ? 6 : ph == Phase::Tool ? 2 : ph == Phase::Agent || ph == Phase::Swarm ? 3 : ph == Phase::Idle ? 1 : 0;
    for (int k = 0; k < twinkles; k++) {
        float c = t * (ph == Phase::Idle ? 0.4f : 1.5f) + k * 0.37f;
        uint32_t n = mix((uint32_t)floorf(c) * 16 + k);
        float side = (n & 1) ? 1 : -1;
        sparkle(g, cx + side * (52 + (n >> 4) % 70), cy - 52 + (n >> 12) % 84, frac(c));
    }
    switch (ph) {
        case Phase::Thinking:   // thought dots over her head, in the state's color
            for (int i = 0; i < 3; i++)
                if (fmodf(t, 1.8f) > 0.3f * (i + 1)) g->fillRect(cx + 34 + i * 7, cy - 46 - i * 5, 2 + i, 2 + i, f.c);
            break;
        case Phase::Background: {
            Drift d{NOTES, 2, 4, 3.5f, 1};
            faceDrift(g, d, NOTE_INK, 1, t, 1, f.faint, cx - 110, cx - 60, cx + 58, cx + 110, TOP, cy + 30);
            break;
        }
        case Phase::Error:
            if (f.tired) {
                Drift d{ZEDS, 2, 3, 2.6f, 0};
                faceDrift(g, d, ZED_INK, 1, t, 1, f.faint, cx + 30, cx + 40, cx + 42, cx + 52, TOP, cy - 34);
            }
            break;
        default: break;
    }
}

}  // namespace

const FaceDef FACE_VOCALOID = {"Vocaloid", draw, true};
