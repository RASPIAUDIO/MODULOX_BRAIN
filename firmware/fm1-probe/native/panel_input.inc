/* SPDX-License-Identifier: GPL-3.0-only */
static uint32_t panel_pressed, panel_released, notes_pressed;
static int32_t encoder_steps[7];

static uint32_t fm1_input_edges(uint32_t *released)
{
    const uint32_t pressed = panel_pressed;
    if (released) *released = panel_released;
    panel_pressed = panel_released = 0;
    return pressed;
}

static uint32_t fm1_input_note_edges(void)
{
    const uint32_t pressed = notes_pressed;
    notes_pressed = 0;
    return pressed;
}

static int32_t fm1_enc_take(uint32_t index)
{
    const int32_t steps = encoder_steps[index];
    encoder_steps[index] = 0;
    return steps;
}
