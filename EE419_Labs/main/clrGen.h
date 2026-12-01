#ifndef CLR_GEN_H
#define CLR_GEN_H

#include <stddef.h>
#include <stdint.h>

/* Initialize the TFT, generate three target bands, and start player values at zero. */
void clrGen_init(void);

/* Redraw all three encoder values with the supplied 0-9 values. */
void clrGen_set_values(const int32_t values[3]);

/* Redraw one 0-9 player digit without redrawing the other two bands. */
void clrGen_update_digit(size_t index, int32_t value);

/* Copy the current three displayed values. */
void clrGen_get_values(int32_t values[3]);

#endif
