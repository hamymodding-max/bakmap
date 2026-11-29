/* bak_image.h — PNG thumbnail loading for the mesh browser (implemented in
   img.cpp with GDI+; callers stay pure C and never see a GDI+ type).
   All handles are opaque void*; every function tolerates NULL. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

int   bakimg_init(void);                       /* 1 = GDI+ available */
void *bakimg_load(const char *utf8Path);       /* NULL if missing/bad */
void  bakimg_size(void *img, int *w, int *h);
void  bakimg_draw(void *img, void *hdc, int x, int y, int w, int h);
void  bakimg_free(void *img);

#ifdef __cplusplus
}
#endif
