/*
 * zimwiki - platform interface.  Implemented by device/plat_grifo.c on
 * the WikiReader and by host/plat_*.c for the simulators.
 */
#ifndef PLAT_H
#define PLAT_H

#include "zw.h"

enum plat_event_type {
	PE_NONE, PE_TOUCH_DOWN, PE_TOUCH_MOVE, PE_TOUCH_UP,
	PE_BUTTON_DOWN, PE_BUTTON_UP, PE_KEY, PE_QUIT, PE_IDLE_TIMEOUT,
};

enum plat_button {
	BTN_SEARCH, BTN_HISTORY, BTN_RANDOM, BTN_POWER,
};

typedef struct plat_event {
	int type;
	int x, y;		/* touch */
	int code;		/* button or key (host keyboard, ASCII / 8 = backspace) */
	uint32_t ms;
} plat_event_t;

/* storage */
int plat_sector_read(uint32_t lba, void *buf, uint32_t count);

/* small files for state: name is 8.3 in the card root */
int plat_load(const char *name, uint8_t **data, uint32_t *len);	/* zw_alloc'd */
/* the same, at most max bytes (the start of the file) */
int plat_load_max(const char *name, uint32_t max, uint8_t **data, uint32_t *len);
int plat_save(const char *name, const void *data, uint32_t len);

/* display: SCREEN_H rows of SCREEN_STRIDE bytes */
void plat_present(const uint8_t *fb);

/* input */
int plat_poll(plat_event_t *e);			/* non-blocking: 0 if none */
/* the buttons held down right now (1 << BTN_...), for safe mode at start */
int plat_buttons_held(void);
/* tests: called at each progress report of an opening (stage 1-4);
 * the PC build can queue a tap there (does nothing on the device) */
void plat_test_progress(int stage);
int plat_wait(plat_event_t *e);			/* block until something happens */
uint32_t plat_ms(void);

void plat_power_off(void);

/* long work in progress: lets the device's watchdog know (no-op on PC) */
void plat_keepalive(void);

/* the battery: millivolts across the two AAA cells, -1 if not known */
int plat_battery_mv(void);
/* the largest block that can be allocated now, in bytes */
uint32_t plat_mem_free(void);

/* below this the batteries are nearly flat: nothing is written to the
 * card (a write cut off as they die can spoil the card).  Two cells:
 * grifo's board file has full 3000 mV, low 2250, empty 2100 */
#define BATTERY_NO_WRITE_MV 2200
/* the battery as a rough percentage from its voltage (alkaline cells:
 * rechargeable ones read low), -1 if not known */
int battery_percent(int mv);

#endif
