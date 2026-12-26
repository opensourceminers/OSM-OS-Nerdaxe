// The name of the board this image is built for, right behind the app
// descriptor. The rust core contains the names of all boards, so tools that read
// the flash or an image (the web flashers) could not tell the boards apart:
// they take the first model name in the first 64 KB of the app.
// Same names as `device_model` in rust_core/src/board/profile.rs.

#if defined(NERDQAXEPLUS)
#define MODEL "NerdQAxe+"
#elif defined(NERDQAXEPLUS2)
#define MODEL "NerdQAxe++"
#elif defined(NERDAXE)
#define MODEL "NerdAxe"
#elif defined(NERDAXEGAMMA)
#define MODEL "NerdAxeGamma"
#elif defined(NERDAXEGAIA)
#define MODEL "NerdAxeGaia"
#elif defined(NERDAXEGAIAPRO)
#define MODEL "NerdAxeGaiaPro"
#elif defined(NEXUSS1_1)
#define MODEL "Nexus S1-1"
#elif defined(NEXUSS1)
#define MODEL "Nexus S1-2"
#elif defined(NERDOCTAXEPLUS)
#define MODEL "NerdOCTAXE+"
#elif defined(NERDOCTAXEGAMMA)
#define MODEL "NerdOCTAXE-\xce\xb3"
#elif defined(NERDQX)
#define MODEL "NerdQX"
#elif defined(NERDHAXEGAMMA)
#define MODEL "NerdHaxe-\xce\xb3"
#elif defined(NERDEKO)
#define MODEL "NerdEKO"
#elif defined(Q1370)
#define MODEL "Q1370"
#elif defined(Q1373)
#define MODEL "Q1373"
#else
#error "unknown BOARD: add its model name here"
#endif

// a zero byte in front and behind: the flashers look for whole words
__attribute__((section(".rodata_custom_desc"), used)) const char osm_board_model[32] = "\0" MODEL;
