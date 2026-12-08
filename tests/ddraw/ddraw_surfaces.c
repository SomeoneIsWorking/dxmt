/*
 * ddraw front end, steps 1-2: DirectDraw 7 surfaces on DXMT.
 *
 *   ddraw_surfaces windowed  a window with a clipped primary: an offscreen surface filled through
 *                            Lock gets blitted, stretched, onto a second offscreen surface and to
 *                            the window
 *   ddraw_surfaces flip16    exclusive 640x480x16: a flip chain whose back buffer gets colour fills
 *                            and a source-colour-keyed blit, then flips
 *   ddraw_surfaces flip8     exclusive 640x480x8: a palettised flip chain, indices written through
 *                            Lock, shown through the primary's palette
 *
 * Each case checks pixels by locking the surfaces it drew to, then keeps showing its picture for
 * three seconds so the frame probe catches it. The picture: windowed, left half red and right
 * half blue; flip16, a blue screen with a green square holding a red square (the keyed blit's
 * magenta stays transparent); flip8, four horizontal bands black, red, green, blue.
 *
 * Build (stand-alone, not part of the meson build):
 *   i686-w64-mingw32-gcc -O1 -o ddraw_surfaces.exe ddraw_surfaces.c -lddraw -lgdi32
 *
 * Exit code 0 when every check passes, 1 when a pixel is wrong, 2 when a call fails.
 */

#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>
#include <string.h>

#define WIDTH 256
#define HEIGHT 256

static int failures;

static int
check(HRESULT hr, const char *what) {
  if (FAILED(hr)) {
    printf("FAIL: %s returned 0x%08lx\n", what, (unsigned long)hr);
    fflush(stdout);
    return 0;
  }
  return 1;
}

static void
expect(const char *what, DWORD got, DWORD want) {
  int ok = got == want;
  printf("%s: 0x%08lx expected 0x%08lx %s\n", what, (unsigned long)got, (unsigned long)want, ok ? "ok" : "MISMATCH");
  fflush(stdout);
  if (!ok)
    failures++;
}

static LRESULT CALLBACK
wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  return DefWindowProcA(hwnd, msg, wparam, lparam);
}

static HWND
make_window(int w, int h, DWORD style) {
  WNDCLASSA wc = {0};
  RECT r = {0, 0, w, h};
  HWND hwnd;
  wc.lpfnWndProc = wndproc;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.lpszClassName = "ddraw_surfaces";
  RegisterClassA(&wc);
  AdjustWindowRect(&r, style, FALSE);
  hwnd = CreateWindowA("ddraw_surfaces", "ddraw_surfaces", style, 40, 40, r.right - r.left, r.bottom - r.top, NULL,
                       NULL, wc.hInstance, NULL);
  ShowWindow(hwnd, SW_SHOW);
  UpdateWindow(hwnd);
  return hwnd;
}

static void
pump(void) {
  MSG msg;
  while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageA(&msg);
  }
}

static IDirectDrawSurface7 *
make_surface(IDirectDraw7 *dd, DWORD w, DWORD h, DWORD caps) {
  DDSURFACEDESC2 desc;
  IDirectDrawSurface7 *surface = NULL;
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  desc.dwFlags = DDSD_CAPS;
  /* a primary takes its size from the display */
  if (w) {
    desc.dwFlags |= DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = w;
    desc.dwHeight = h;
  }
  desc.ddsCaps.dwCaps = caps;
  if (!check(IDirectDraw7_CreateSurface(dd, &desc, &surface, NULL), "CreateSurface"))
    return NULL;
  return surface;
}

/* Reads one pixel of `bytes` bytes through Lock. */
static DWORD
read_pixel(IDirectDrawSurface7 *surface, int x, int y, int bytes) {
  DDSURFACEDESC2 desc;
  DWORD value = 0xdeadbeef;
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  if (!check(IDirectDrawSurface7_Lock(surface, NULL, &desc, DDLOCK_WAIT | DDLOCK_READONLY, NULL), "Lock"))
    return value;
  value = 0;
  memcpy(&value, (BYTE *)desc.lpSurface + y * desc.lPitch + x * bytes, bytes);
  IDirectDrawSurface7_Unlock(surface, NULL);
  return value;
}

static int
fill(IDirectDrawSurface7 *surface, const RECT *rect, DWORD color) {
  DDBLTFX fx;
  memset(&fx, 0, sizeof(fx));
  fx.dwSize = sizeof(fx);
  fx.dwFillColor = color;
  return check(IDirectDrawSurface7_Blt(surface, (RECT *)rect, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx),
               "Blt colour fill");
}

static int
run_windowed(IDirectDraw7 *dd) {
  HWND hwnd = make_window(WIDTH, HEIGHT, WS_OVERLAPPEDWINDOW);
  IDirectDrawSurface7 *primary, *source, *copy;
  IDirectDrawClipper *clipper;
  DDSURFACEDESC2 desc;
  RECT half = {0, 0, 8, 16};
  POINT origin = {0, 0};
  RECT client;
  DWORD start;
  int x, y;

  if (!check(IDirectDraw7_SetCooperativeLevel(dd, hwnd, DDSCL_NORMAL), "SetCooperativeLevel normal"))
    return 2;
  if (!(primary = make_surface(dd, 0, 0, DDSCAPS_PRIMARYSURFACE)))
    return 2;
  if (!check(IDirectDraw7_CreateClipper(dd, 0, &clipper, NULL), "CreateClipper") ||
      !check(IDirectDrawClipper_SetHWnd(clipper, 0, hwnd), "SetHWnd") ||
      !check(IDirectDrawSurface7_SetClipper(primary, clipper), "SetClipper"))
    return 2;

  /* 16x16, left half red and right half blue, written through Lock in the display's 32-bit format */
  if (!(source = make_surface(dd, 16, 16, DDSCAPS_OFFSCREENPLAIN)) ||
      !(copy = make_surface(dd, WIDTH, HEIGHT, DDSCAPS_OFFSCREENPLAIN)))
    return 2;
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  if (!check(IDirectDrawSurface7_Lock(source, NULL, &desc, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL), "Lock source"))
    return 2;
  expect("source bits per pixel", desc.ddpfPixelFormat.dwRGBBitCount, 32);
  for (y = 0; y < 16; y++)
    for (x = 0; x < 16; x++)
      ((DWORD *)((BYTE *)desc.lpSurface + y * desc.lPitch))[x] = x < 8 ? 0x00ff0000 : 0x000000ff;
  IDirectDrawSurface7_Unlock(source, NULL);

  /* a stretched GPU blit, read back through Lock */
  if (!check(IDirectDrawSurface7_Blt(copy, NULL, source, NULL, DDBLT_WAIT, NULL), "Blt stretch"))
    return 2;
  expect("stretched left", read_pixel(copy, 40, 128, 4) & 0xffffff, 0xff0000);
  expect("stretched right", read_pixel(copy, 200, 128, 4) & 0xffffff, 0x0000ff);
  /* a colour fill on part of the source, then a same-size blit of that part */
  if (!fill(source, &half, 0x0000ff00))
    return 2;
  expect("filled", read_pixel(source, 2, 2, 4) & 0xffffff, 0x00ff00);
  if (!check(IDirectDrawSurface7_BltFast(copy, 100, 100, source, &half, DDBLTFAST_WAIT), "BltFast"))
    return 2;
  expect("BltFast copy", read_pixel(copy, 104, 104, 4) & 0xffffff, 0x00ff00);
  expect("BltFast outside", read_pixel(copy, 120, 104, 4) & 0xffffff, 0xff0000);

  /* the window shows the stretched source, its fill undone: the primary is the screen, so the blit
     goes to the client area's place on it */
  if (!fill(source, &half, 0x00ff0000))
    return 2;
  start = GetTickCount();
  while (GetTickCount() - start < 3000) {
    pump();
    GetClientRect(hwnd, &client);
    origin.x = origin.y = 0;
    ClientToScreen(hwnd, &origin);
    OffsetRect(&client, origin.x, origin.y);
    IDirectDrawSurface7_Blt(primary, &client, source, NULL, DDBLT_WAIT, NULL);
    Sleep(16);
  }
  IDirectDrawSurface7_Release(copy);
  IDirectDrawSurface7_Release(source);
  IDirectDrawSurface7_Release(primary);
  IDirectDrawClipper_Release(clipper);
  DestroyWindow(hwnd);
  return failures ? 1 : 0;
}

static IDirectDrawSurface7 *
make_flip_chain(IDirectDraw7 *dd, IDirectDrawSurface7 **back) {
  DDSURFACEDESC2 desc;
  DDSCAPS2 caps;
  IDirectDrawSurface7 *primary = NULL;
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  desc.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
  desc.dwBackBufferCount = 1;
  desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX;
  if (!check(IDirectDraw7_CreateSurface(dd, &desc, &primary, NULL), "CreateSurface flip chain"))
    return NULL;
  memset(&caps, 0, sizeof(caps));
  caps.dwCaps = DDSCAPS_BACKBUFFER;
  if (!check(IDirectDrawSurface7_GetAttachedSurface(primary, &caps, back), "GetAttachedSurface back buffer"))
    return NULL;
  return primary;
}

static int
run_flip16(IDirectDraw7 *dd) {
  HWND hwnd = make_window(640, 480, WS_POPUP);
  IDirectDrawSurface7 *primary, *back, *sprite;
  DDSURFACEDESC2 desc;
  DDCOLORKEY key;
  RECT square = {220, 140, 420, 340};
  RECT inner = {0, 0, 32, 32};
  DWORD start;
  int first = 1;

  if (!check(IDirectDraw7_SetCooperativeLevel(dd, hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN), "SetCooperativeLevel"))
    return 2;
  if (!check(IDirectDraw7_SetDisplayMode(dd, 640, 480, 16, 0, 0), "SetDisplayMode 640x480x16"))
    return 2;
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  if (!check(IDirectDraw7_GetDisplayMode(dd, &desc), "GetDisplayMode"))
    return 2;
  expect("display width", desc.dwWidth, 640);
  expect("display bits per pixel", desc.ddpfPixelFormat.dwRGBBitCount, 16);
  expect("display green mask", desc.ddpfPixelFormat.dwGBitMask, 0x07e0);
  if (!(primary = make_flip_chain(dd, &back)))
    return 2;

  /* a 64x64 sprite: magenta, the key, with a red 32x32 square in its middle */
  if (!(sprite = make_surface(dd, 64, 64, DDSCAPS_OFFSCREENPLAIN)))
    return 2;
  if (!fill(sprite, NULL, 0xf81f))
    return 2;
  OffsetRect(&inner, 16, 16);
  if (!fill(sprite, &inner, 0xf800))
    return 2;
  key.dwColorSpaceLowValue = key.dwColorSpaceHighValue = 0xf81f;
  if (!check(IDirectDrawSurface7_SetColorKey(sprite, DDCKEY_SRCBLT, &key), "SetColorKey"))
    return 2;

  start = GetTickCount();
  while (GetTickCount() - start < 3000) {
    pump();
    if (!fill(back, NULL, 0x001f) || !fill(back, &square, 0x07e0))
      return 2;
    if (!check(IDirectDrawSurface7_BltFast(back, 288, 208, sprite, NULL, DDBLTFAST_SRCCOLORKEY | DDBLTFAST_WAIT),
               "BltFast keyed"))
      return 2;
    if (first) {
      first = 0;
      expect("back buffer blue", read_pixel(back, 10, 10, 2), 0x001f);
      expect("back buffer green", read_pixel(back, 230, 150, 2), 0x07e0);
      expect("keyed blit kept green", read_pixel(back, 290, 210, 2), 0x07e0);
      expect("keyed blit drew red", read_pixel(back, 320, 240, 2), 0xf800);
    }
    if (!check(IDirectDrawSurface7_Flip(primary, NULL, DDFLIP_WAIT), "Flip"))
      return 2;
    Sleep(16);
  }
  /* after a flip the old front is the back buffer, and the front shows what was drawn */
  expect("front after flip", read_pixel(primary, 320, 240, 2), 0xf800);
  IDirectDrawSurface7_Release(sprite);
  IDirectDrawSurface7_Release(back);
  IDirectDrawSurface7_Release(primary);
  IDirectDraw7_RestoreDisplayMode(dd);
  DestroyWindow(hwnd);
  return failures ? 1 : 0;
}

static int
run_flip8(IDirectDraw7 *dd) {
  HWND hwnd = make_window(640, 480, WS_POPUP);
  IDirectDrawSurface7 *primary, *back;
  IDirectDrawPalette *palette;
  PALETTEENTRY entries[256];
  DDSURFACEDESC2 desc;
  DWORD start;
  int y;

  if (!check(IDirectDraw7_SetCooperativeLevel(dd, hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN), "SetCooperativeLevel"))
    return 2;
  if (!check(IDirectDraw7_SetDisplayMode(dd, 640, 480, 8, 0, 0), "SetDisplayMode 640x480x8"))
    return 2;
  if (!(primary = make_flip_chain(dd, &back)))
    return 2;
  memset(entries, 0, sizeof(entries));
  entries[1].peRed = 255;
  entries[2].peGreen = 255;
  entries[3].peBlue = 255;
  if (!check(IDirectDraw7_CreatePalette(dd, DDPCAPS_8BIT | DDPCAPS_ALLOW256, entries, &palette, NULL),
             "CreatePalette") ||
      !check(IDirectDrawSurface7_SetPalette(primary, palette), "SetPalette"))
    return 2;

  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  if (!check(IDirectDrawSurface7_Lock(back, NULL, &desc, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL), "Lock back buffer"))
    return 2;
  expect("back buffer bits per pixel", desc.ddpfPixelFormat.dwRGBBitCount, 8);
  for (y = 0; y < 480; y++)
    memset((BYTE *)desc.lpSurface + y * desc.lPitch, y / 120, 640);
  IDirectDrawSurface7_Unlock(back, NULL);
  if (!check(IDirectDrawSurface7_Flip(primary, NULL, DDFLIP_WAIT), "Flip"))
    return 2;
  expect("front band 2", read_pixel(primary, 320, 300, 1), 2);

  /* the front stays as drawn; presenting again shows it through the palette */
  start = GetTickCount();
  while (GetTickCount() - start < 3000) {
    pump();
    IDirectDrawPalette_SetEntries(palette, 0, 1, 3, &entries[1]);
    Sleep(16);
  }
  IDirectDrawPalette_Release(palette);
  IDirectDrawSurface7_Release(back);
  IDirectDrawSurface7_Release(primary);
  IDirectDraw7_RestoreDisplayMode(dd);
  DestroyWindow(hwnd);
  return failures ? 1 : 0;
}

int
main(int argc, char **argv) {
  const char *which = argc > 1 ? argv[1] : "windowed";
  IDirectDraw7 *dd;
  DDDEVICEIDENTIFIER2 id;
  int result;

  if (!check(DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL), "DirectDrawCreateEx"))
    return 2;
  memset(&id, 0, sizeof(id));
  if (check(IDirectDraw7_GetDeviceIdentifier(dd, &id, 0), "GetDeviceIdentifier"))
    printf("device: %s (driver %s)\n", id.szDescription, id.szDriver);
  fflush(stdout);

  if (!strcmp(which, "flip16"))
    result = run_flip16(dd);
  else if (!strcmp(which, "flip8"))
    result = run_flip8(dd);
  else
    result = run_windowed(dd);
  IDirectDraw7_Release(dd);
  printf("%s: %s\n", which, result == 0 ? "PASS" : "FAIL");
  return result;
}
