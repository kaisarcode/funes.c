/**
 * libfunes.c - Funes.
 * Summary: Report the manifest version of the compiled library.
 *
 * Author: KaisarCode
 * Website: https://kaisarcode.com
 * License: https://www.gnu.org/licenses/lgpl-3.0.html
 */

#include "libfunes.h"

/**
 * Report the compiled version of Funes.
 * @return Borrowed semantic version string valid for the process lifetime.
 */
const char *kc_funes_version(void)
{
    return KC_FUNES_VERSION;
}
