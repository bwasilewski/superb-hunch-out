/* Per-frame game hooks: cheats and (later) training aids. Runs once per frame, right after the emulator has finished
 * the frame, by writing into the game's work RAM. Nothing here changes the emulator's behaviour; it only edits
 * memory the way a cheat device would. With every option off, nothing is written.
 *
 * Config (~/.config/spo/cheats.cfg):
 *     infinite_stamina = off      on | off   keeps your stamina full during a fight
 *     ram = 0B01:80               ADDR:VALUE (hex, work RAM 0000-1FFFF), written every frame while cheats are enabled
 *                                 (any number of 'ram' lines; each is also switched on/off by 'custom_ram')
 *     custom_ram = off            on | off   enable the 'ram' lines
 */
#ifndef SPO_HOOKS_H
#define SPO_HOOKS_H
#include <stdint.h>

typedef struct { int infinite_stamina, custom_ram; } Cheats;
extern Cheats cheats;

void hooks_init(const char *path);              /* defaults, then the file (NULL = standard location) */
void hooks_save(void);
void hooks_frame(uint8_t *wram, int bgmode);    /* call once per emulated frame; 'wram' is the 128 KiB work RAM, 'bgmode' the PPU BG mode */
int hooks_custom_count(void);
int hooks_assisted(void);                       /* true if any option that changes the game is on */
int hooks_in_fight(const uint8_t *wram, int bgmode);   /* true while a bout is running */

/* Verified work-RAM locations (see docs/ram_map.md) */
enum {
    RAM_PLAYER_STAMINA = 0x089F, RAM_OPPONENT_STAMINA = 0x099F,
    RAM_PLAYER_STAMINA_SHOWN = 0x0B14, RAM_OPPONENT_STAMINA_SHOWN = 0x0B1A,
    STAMINA_FULL = 0x50
};

#endif
