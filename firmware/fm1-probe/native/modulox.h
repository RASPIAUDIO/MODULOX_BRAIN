#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HW_LCD_W 240u
#define HW_LCD_H 240u

void hw_lcd_window(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);
void hw_lcd_pixels(const void *p, uint32_t bytes);
void hw_lcd_fill(uint32_t n, uint16_t color);
void hw_lcd_cmd(uint8_t command);
void hw_present(void);
uint32_t hw_us(void);
int hw_on_audio_core(void);
void hw_delay_ms(uint32_t ms);
void hw_lock(void);
void hw_unlock(void);
void hw_audio_start(uint32_t rate, uint32_t frames);
int hw_start_audio(void (*entry)(void));
void hw_audio_write(const int16_t *samples, uint32_t frames);
uint32_t hw_audio_errors(void);
uint32_t hw_audio_underruns(void);
int hw_midi_read(uint8_t *bytes, uint32_t capacity);
int hw_demo_toggle(void);
void hw_finish(int result);
void felucca_start(uint8_t *flash_image);

#ifdef FELUCCA_DUAL_VOICES
void hw_dispatch_voices(void (*job)(void));
void hw_join_voices(void);
#endif

#ifdef FELUCCA_WEB_PANEL
typedef struct {
    char kind;
    int a, b, c;
} FeluccaEvent;
#define FELUCCA_JACK_DEFAULT 65
#define FELUCCA_JACK_MAX 90
int hw_next_event(FeluccaEvent *event);
void hw_set_speaker(unsigned output, int db);
void hw_set_jack(unsigned percent);
int hw_jack_level(void);
void hw_panel_ready(void);
void hw_audio_meter(unsigned peak, unsigned parallel_blocks, unsigned late_blocks);
#endif

#ifdef __cplusplus
}
#endif
