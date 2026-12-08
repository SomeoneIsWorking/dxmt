/*
 * d3d9 front end: a full-screen device. The adapter lists 800x600 among its modes; creating a
 * full-screen 800x600 device switches the display to it and makes the window a screen-sized popup; a
 * Clear reads back; releasing the device puts the display mode back. With the argument 16 the same
 * runs in R5G6B5, a mode Windows offers and the Mac display emulates: the display stays 32-bit and
 * the 16-bit back buffer is converted when shown.
 *
 * Run it inside a Wine virtual desktop (tests/desktop_run.py --exe), where a mode switch resizes the
 * virtual desktop and nothing else.
 *   x86_64-w64-mingw32-gcc -O1 -o d3d9_fullscreen64.exe d3d9_fullscreen.c -ld3d9 -lgdi32
 *
 * Exit code 0 when every check holds, 1 when one doesn't, 2 when a call fails.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <string.h>

#define WIDTH 800
#define HEIGHT 600
#define CLEAR_COLOR 0xff3070a0u

static int ok = 1;

static void
expect(int condition, const char *what) {
  printf("%-40s %s\n", what, condition ? "ok" : "MISMATCH");
  ok = ok && condition;
}

static void
pump(void) {
  MSG msg;
  while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageA(&msg);
  }
}

int
main(int argc, char **argv) {
  int bits16 = argc > 1 && !strcmp(argv[1], "16");
  D3DFORMAT format = bits16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
  WNDCLASSA wc = {0};
  HWND hwnd;
  IDirect3D9 *d3d;
  IDirect3DDevice9 *device = NULL;
  IDirect3DSurface9 *backbuffer = NULL, *sysmem = NULL;
  D3DPRESENT_PARAMETERS pp = {0};
  D3DDISPLAYMODE mode, before, during, after;
  D3DLOCKED_RECT locked;
  RECT window_rect;
  UINT count, i;
  int listed = 0, result = 2;
  HRESULT hr;

  setvbuf(stdout, NULL, _IONBF, 0);
  wc.lpfnWndProc = DefWindowProcA;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.lpszClassName = "d3d9_fullscreen";
  RegisterClassA(&wc);
  hwnd = CreateWindowA("d3d9_fullscreen", "d3d9 fullscreen", WS_OVERLAPPEDWINDOW, 50, 50, 320, 240, NULL, NULL,
                       wc.hInstance, NULL);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  pump();

  d3d = Direct3DCreate9(D3D_SDK_VERSION);
  if (!d3d) {
    printf("FAIL: Direct3DCreate9 returned NULL\n");
    return 2;
  }
  IDirect3D9_GetAdapterDisplayMode(d3d, 0, &before);
  printf("display before: %ux%u\n", before.Width, before.Height);
  expect(SUCCEEDED(IDirect3D9_CheckDeviceType(d3d, 0, D3DDEVTYPE_HAL, format, format, FALSE)),
         "full-screen device type available");
  count = IDirect3D9_GetAdapterModeCount(d3d, 0, format);
  for (i = 0; i < count; i++) {
    if (SUCCEEDED(IDirect3D9_EnumAdapterModes(d3d, 0, format, i, &mode)) && mode.Format == format && mode.Width == WIDTH &&
        mode.Height == HEIGHT)
      listed = 1;
  }
  printf("%u modes\n", count);
  expect(listed, "800x600 listed");

  pp.Windowed = FALSE;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.BackBufferFormat = format;
  pp.BackBufferWidth = WIDTH;
  pp.BackBufferHeight = HEIGHT;
  pp.BackBufferCount = 1;
  pp.hDeviceWindow = hwnd;
  pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  hr = IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device);
  if (FAILED(hr)) {
    printf("FAIL: CreateDevice (full screen) returned 0x%08lx\n", (unsigned long)hr);
    goto out;
  }
  pump();
  IDirect3D9_GetAdapterDisplayMode(d3d, 0, &during);
  printf("display during: %ux%u\n", during.Width, during.Height);
  expect(during.Width == WIDTH && during.Height == HEIGHT, "display switched to 800x600");
  GetWindowRect(hwnd, &window_rect);
  printf("window: (%ld,%ld)-(%ld,%ld)\n", window_rect.left, window_rect.top, window_rect.right, window_rect.bottom);
  /* where the window may sit is the window system's: winemac keeps it below the macOS menu bar */
  expect(window_rect.right - window_rect.left == WIDTH && window_rect.bottom - window_rect.top == HEIGHT,
         "window is the screen's size");
  expect((GetWindowLongA(hwnd, GWL_STYLE) & (WS_POPUP | WS_CAPTION | WS_THICKFRAME)) == WS_POPUP,
         "window is a frameless popup");

  IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, CLEAR_COLOR, 1.0f, 0);
  if (SUCCEEDED(IDirect3DDevice9_GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &backbuffer)) &&
      SUCCEEDED(IDirect3DDevice9_CreateOffscreenPlainSurface(device, WIDTH, HEIGHT, format, D3DPOOL_SYSTEMMEM,
                                                             &sysmem, NULL)) &&
      SUCCEEDED(IDirect3DDevice9_GetRenderTargetData(device, backbuffer, sysmem)) &&
      SUCCEEDED(IDirect3DSurface9_LockRect(sysmem, &locked, NULL, D3DLOCK_READONLY))) {
    const BYTE *row = (const BYTE *)locked.pBits + 300 * locked.Pitch;
    DWORD pixel = bits16 ? *(const WORD *)(row + 400 * 2) : *(const DWORD *)(row + 400 * 4) & 0xffffff;
    /* the clear colour in 5-6-5, each channel rounded to the nearest step as the GPU converts it */
    DWORD r5 = (((CLEAR_COLOR >> 16) & 0xff) * 31 + 127) / 255, g6 = (((CLEAR_COLOR >> 8) & 0xff) * 63 + 127) / 255,
          b5 = ((CLEAR_COLOR & 0xff) * 31 + 127) / 255;
    DWORD want = bits16 ? (r5 << 11) | (g6 << 5) | b5 : CLEAR_COLOR & 0xffffff;
    printf("pixel (400,300): 0x%06lx expected 0x%06lx\n", (unsigned long)pixel, (unsigned long)want);
    expect(pixel == want, "clear color read back");
    IDirect3DSurface9_UnlockRect(sysmem);
  } else {
    expect(0, "read back");
  }
  for (i = 0; i < 3; i++) {
    IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL);
    pump();
    Sleep(100);
  }
  result = 0;

out:
  if (sysmem)
    IDirect3DSurface9_Release(sysmem);
  if (backbuffer)
    IDirect3DSurface9_Release(backbuffer);
  if (device)
    printf("device refs left: %lu\n", (unsigned long)IDirect3DDevice9_Release(device));
  pump();
  IDirect3D9_GetAdapterDisplayMode(d3d, 0, &after);
  printf("display after: %ux%u\n", after.Width, after.Height);
  expect(after.Width == before.Width && after.Height == before.Height, "display mode put back");
  IDirect3D9_Release(d3d);
  DestroyWindow(hwnd);
  if (result == 0 && !ok)
    result = 1;
  printf("%s\n", result == 0 ? "PASS" : "FAIL");
  return result;
}
