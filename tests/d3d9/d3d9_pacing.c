/*
 * d3d9 front end: how often Present returns. Each presentation interval, D3DPRESENT_INTERVAL_IMMEDIATE
 * included, holds the game to the display's refresh rate (or a fraction of it), evenly; a slow frame isn't
 * made up for by quick ones after it.
 *
 * Build (stand-alone, not part of the meson build):
 *   i686-w64-mingw32-gcc   -O1 -o d3d9_pacing32.exe d3d9_pacing.c -ld3d9 -lgdi32
 *   x86_64-w64-mingw32-gcc -O1 -o d3d9_pacing64.exe d3d9_pacing.c -ld3d9 -lgdi32
 *
 * Exit code 0 when all is right, 1 when a rate is wrong, 2 when the device can't be made.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>

#define FRAMES 150
#define WARMUP 20

static int wrong;

static double
now(void) {
  LARGE_INTEGER count, rate;
  QueryPerformanceCounter(&count);
  QueryPerformanceFrequency(&rate);
  return count.QuadPart * 1000.0 / rate.QuadPart;
}

static int
ascending(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

static void
check(IDirect3D9 *d3d, HWND window, const char *name, UINT interval, double want) {
  D3DPRESENT_PARAMETERS params = {0};
  IDirect3DDevice9 *device;
  double at[FRAMES], gap[FRAMES], middle, spread;
  int i, count = 0, ok, quick = 0;

  params.BackBufferWidth = params.BackBufferHeight = 256;
  params.BackBufferFormat = D3DFMT_X8R8G8B8;
  params.SwapEffect = D3DSWAPEFFECT_DISCARD;
  params.hDeviceWindow = window;
  params.Windowed = TRUE;
  params.PresentationInterval = interval;
  if (FAILED(IDirect3D9_CreateDevice(
          d3d, 0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &params, &device
      )))
    exit(2);
  for (i = 0; i < FRAMES; i++) {
    MSG message;
    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
      DispatchMessageA(&message);
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff000000 | i, 1, 0);
    if (i == FRAMES / 2)
      Sleep(100);
    IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL);
    at[i] = now();
  }
  for (i = WARMUP; i < FRAMES; i++)
    gap[count++] = at[i] - at[i - 1];
  for (i = FRAMES / 2 + 1; i < FRAMES / 2 + 6; i++)
    quick += at[i] - at[i - 1] < want * 0.7;
  qsort(gap, count, sizeof(*gap), ascending);
  middle = gap[count / 2];
  spread = gap[count * 95 / 100] - gap[count * 5 / 100];
  ok = middle > want * 0.95 && middle < want * 1.05 && spread < 3 && !quick;
  wrong += !ok;
  printf(
      "%s %s: %.2f ms a frame expected %.2f, spread %.2f ms, quick frames after a slow one %d\n", ok ? "ok   " : "WRONG",
      name, middle, want, spread, quick
  );
  fflush(stdout);
  IDirect3DDevice9_Release(device);
}

int
main(void) {
  HWND window = CreateWindowA("static", "pacing", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 300, 300, 0, 0, 0, 0);
  IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
  D3DDISPLAYMODE mode = {0};
  double refresh;

  if (!d3d)
    return 2;
  IDirect3D9_GetAdapterDisplayMode(d3d, 0, &mode);
  refresh = 1000.0 / (mode.RefreshRate > 1 ? mode.RefreshRate : 60);
  printf("display %u Hz\n", mode.RefreshRate);
  check(d3d, window, "default", D3DPRESENT_INTERVAL_DEFAULT, refresh);
  check(d3d, window, "one", D3DPRESENT_INTERVAL_ONE, refresh);
  check(d3d, window, "two", D3DPRESENT_INTERVAL_TWO, refresh * 2);
  check(d3d, window, "immediate", D3DPRESENT_INTERVAL_IMMEDIATE, refresh);
  IDirect3D9_Release(d3d);
  return wrong != 0;
}
