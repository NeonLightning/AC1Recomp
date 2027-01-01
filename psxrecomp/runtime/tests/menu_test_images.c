/* Menu model tests never read launcher assets or create an SDL window. */
#include <stddef.h>

const char *SDL_GetBasePath(void) { return NULL; }
unsigned char *launcher_image_load_rgba(const char *path, int *width, int *height) {
    (void)path;
    (void)width;
    (void)height;
    return NULL;
}
void launcher_image_free(unsigned char *pixels) { (void)pixels; }
