/**
 * surface.h - Funes.
 * Summary: Shared contracts for the terminal and MCP interfaces.
 *
 * Author: KaisarCode
 * Website: https://kaisarcode.com
 * License: https://www.gnu.org/licenses/lgpl-3.0.html
 */

#ifndef KC_FUNES_SURFACE_H
#define KC_FUNES_SURFACE_H

#include "libfunes.h"

#include <stdio.h>

/**
 * Read one bounded line, distinguishing end of stream and malformed input.
 * @param input Source stream.
 * @param line Destination buffer.
 * @param capacity Buffer size.
 * @return One for input, zero at EOF, or minus one on malformed input.
 */
int kc_funes_line(FILE *input, char *line, size_t capacity);

/**
 * Print one valid UTF-8 text as a JSON string.
 * @param text String to encode.
 * @return void
 */
void kc_funes_quote(const char *text);

/**
 * Atomically apply only the specified configuration fields.
 * @param memory Open memory.
 * @param config Requested values.
 * @param mask Bits for candidates, results, recency, reinforcement.
 * @return Funes status.
 */
int kc_funes_patch_config(kc_funes_t *memory, const kc_funes_config_t *config,
    unsigned int mask);

/**
 * Serve MCP tool requests over standard input and output.
 * @param memory Open memory selected at startup.
 * @return Process exit status.
 */
int kc_funes_mcp(kc_funes_t *memory);

#endif
