// MPayne-nx (2026-12-02, series a45): the pad the game's section ordering file (config/section_order.ld, made by
// tools/section_order.py) places right after crt0, PORT_TEXT_PAD bytes (the "pad" line of that file), so the game's
// hot region (.text.hot) starts at the address it had before the file existed. Never executed; built without LTO.
#ifndef PORT_TEXT_PAD
#define PORT_TEXT_PAD 0
#endif
#define PAD_STR2(x) #x
#define PAD_STR(x) PAD_STR2(x)
__asm__(".section .text.mp_pad,\"ax\",%progbits\n\t.space " PAD_STR(PORT_TEXT_PAD) "\n\t.previous");
