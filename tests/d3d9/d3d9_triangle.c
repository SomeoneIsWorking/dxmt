/*
 * d3d9 front end, milestone 1 test: clear the back buffer, draw one
 * pre-transformed triangle, present, read the back buffer back with
 * GetRenderTargetData and check two pixels. Then clear the back buffer to
 * another color without presenting, and read what was presented with
 * GetFrontBufferData: the same two pixels, at the window's place on screen.
 *
 * Build (stand-alone, not part of the meson build):
 *   i686-w64-mingw32-gcc   -O1 -o d3d9_triangle32.exe d3d9_triangle.c -ld3d9 -lgdi32
 *   x86_64-w64-mingw32-gcc -O1 -o d3d9_triangle64.exe d3d9_triangle.c -ld3d9 -lgdi32
 *
 * Run it with d3d9.dll beside the exe and WINEDLLOVERRIDES=d3d9=n,b. The
 * default build marks d3d9.dll as a Wine builtin, and Wine replaces a
 * builtin-marked DLL in the app directory with its own builtin d3d9 (wined3d),
 * so for this kind of run either build with -Dwine_builtin_dll=false or clear
 * the 16-byte "Wine builtin DLL" marker at offset 0x40 of the copy. The
 * adapter line prints "driver winemetal.dll" when the DXMT d3d9 is the one in use.
 *
 * The adapter's Driver must name a file in the system folder dated 2002 or
 * later: PopCap games date it to decide whether the card runs 3D.
 *
 * Exit code 0 when both the clear color (at a corner) and the triangle
 * color (at its centroid) match and the driver file is found, 1 when a pixel is wrong, 2 when a call fails.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

#define WIDTH 256
#define HEIGHT 256
#define CLEAR_COLOR 0xff2040c0u
#define TRI_COLOR 0xffe01010u
#define AFTER_COLOR 0xff10c010u /* drawn after the last Present, never presented */

struct vertex {
  float x, y, z, rhw;
  DWORD color;
};

static int
check(HRESULT hr, const char *what) {
  if (FAILED(hr)) {
    printf("FAIL: %s returned 0x%08lx\n", what, (unsigned long)hr);
    fflush(stdout);
    return 0;
  }
  return 1;
}

/* Checks the clear color at a corner and the triangle color at its centroid,
   with the image's top-left at (ox, oy) in the locked surface. */
static int
check_pixels(const char *label, const D3DLOCKED_RECT *locked, int ox, int oy, int cx, int cy) {
  const BYTE *bits = (const BYTE *)locked->pBits;
  DWORD corner = *(const DWORD *)(bits + (oy + 2) * locked->Pitch + (ox + 2) * 4) & 0x00ffffff;
  DWORD centroid = *(const DWORD *)(bits + (oy + cy) * locked->Pitch + (ox + cx) * 4) & 0x00ffffff;
  int corner_ok = corner == (CLEAR_COLOR & 0x00ffffff);
  int centroid_ok = centroid == (TRI_COLOR & 0x00ffffff);
  printf("%s corner   (2,2):     0x%06lx expected 0x%06x %s\n", label, (unsigned long)corner,
         CLEAR_COLOR & 0x00ffffff, corner_ok ? "ok" : "MISMATCH");
  printf("%s centroid (%d,%d): 0x%06lx expected 0x%06x %s\n", label, cx, cy, (unsigned long)centroid,
         TRI_COLOR & 0x00ffffff, centroid_ok ? "ok" : "MISMATCH");
  return corner_ok && centroid_ok;
}

/* PopCap's card test: GetSystemDirectory + "\\" + Driver, opened and dated by its last write. */
static int
check_driver_file(const char *driver) {
  char path[MAX_PATH];
  FILETIME written;
  SYSTEMTIME date;
  HANDLE file;
  int ok = 0;

  GetSystemDirectoryA(path, MAX_PATH);
  lstrcatA(path, "\\");
  lstrcatA(path, driver);
  file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
  if (file != INVALID_HANDLE_VALUE) {
    ok = GetFileTime(file, NULL, NULL, &written) && FileTimeToSystemTime(&written, &date) && date.wYear >= 2002;
    CloseHandle(file);
  }
  printf("driver file %s: %s\n", path, ok ? "ok" : "MISSING or undated");
  return ok;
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
main(void) {
  char path[MAX_PATH] = "";
  WNDCLASSA wc = {0};
  RECT rect = {0, 0, WIDTH, HEIGHT};
  HWND hwnd;
  IDirect3D9 *d3d;
  IDirect3DDevice9 *device = NULL;
  IDirect3DVertexBuffer9 *vb = NULL;
  IDirect3DSurface9 *backbuffer = NULL, *sysmem = NULL, *front = NULL;
  D3DDISPLAYMODE mode;
  POINT origin = {0, 0};
  D3DADAPTER_IDENTIFIER9 id;
  D3DPRESENT_PARAMETERS pp = {0};
  D3DLOCKED_RECT locked;
  void *data;
  int frame, ok = 0, driver_ok = 0, result = 2;
  const struct vertex tri[3] = {
      {64.0f, 192.0f, 0.5f, 1.0f, TRI_COLOR},
      {128.0f, 48.0f, 0.5f, 1.0f, TRI_COLOR},
      {192.0f, 192.0f, 0.5f, 1.0f, TRI_COLOR},
  };
  const int cx = (64 + 128 + 192) / 3, cy = (192 + 48 + 192) / 3;

  setvbuf(stdout, NULL, _IONBF, 0);
  wc.lpfnWndProc = DefWindowProcA;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.lpszClassName = "d3d9_triangle";
  RegisterClassA(&wc);
  AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
  hwnd = CreateWindowA(
      "d3d9_triangle", "d3d9 triangle", WS_OVERLAPPEDWINDOW, 100, 100, rect.right - rect.left,
      rect.bottom - rect.top, NULL, NULL, wc.hInstance, NULL
  );
  ShowWindow(hwnd, SW_SHOW);
  pump();

  d3d = Direct3DCreate9(D3D_SDK_VERSION);
  GetModuleFileNameA(GetModuleHandleA("d3d9.dll"), path, sizeof(path));
  printf("d3d9.dll: %s\n", path);
  if (!d3d) {
    printf("FAIL: Direct3DCreate9 returned NULL\n");
    return 2;
  }
  if (SUCCEEDED(IDirect3D9_GetAdapterIdentifier(d3d, 0, 0, &id))) {
    printf("adapter: %s (driver %s)\n", id.Description, id.Driver);
    driver_ok = check_driver_file(id.Driver);
  }

  pp.Windowed = TRUE;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferWidth = WIDTH;
  pp.BackBufferHeight = HEIGHT;
  pp.BackBufferCount = 1;
  pp.hDeviceWindow = hwnd;
  pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  if (!check(IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device),
             "CreateDevice"))
    goto out;

  if (!check(IDirect3DDevice9_CreateVertexBuffer(device, sizeof(tri), D3DUSAGE_WRITEONLY,
                                                 D3DFVF_XYZRHW | D3DFVF_DIFFUSE, D3DPOOL_DEFAULT, &vb, NULL),
             "CreateVertexBuffer"))
    goto out;
  if (!check(IDirect3DVertexBuffer9_Lock(vb, 0, 0, &data, 0), "Lock"))
    goto out;
  memcpy(data, tri, sizeof(tri));
  IDirect3DVertexBuffer9_Unlock(vb);

  printf("device created\n");
  for (frame = 0; frame < 3; frame++) {
    printf("frame %d\n", frame);
    if (!check(IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, CLEAR_COLOR, 1.0f, 0), "Clear"))
      goto out;
    if (!check(IDirect3DDevice9_BeginScene(device), "BeginScene"))
      goto out;
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice9_SetStreamSource(device, 0, vb, 0, sizeof(struct vertex));
    if (!check(IDirect3DDevice9_DrawPrimitive(device, D3DPT_TRIANGLELIST, 0, 1), "DrawPrimitive"))
      goto out;
    if (!check(IDirect3DDevice9_EndScene(device), "EndScene"))
      goto out;
    /* read back before Present: with DISCARD the back buffer is undefined after it */
    if (frame == 2) {
      if (!check(IDirect3DDevice9_GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &backbuffer), "GetBackBuffer"))
        goto out;
      if (!check(IDirect3DDevice9_CreateOffscreenPlainSurface(device, WIDTH, HEIGHT, D3DFMT_X8R8G8B8,
                                                              D3DPOOL_SYSTEMMEM, &sysmem, NULL),
                 "CreateOffscreenPlainSurface"))
        goto out;
      if (!check(IDirect3DDevice9_GetRenderTargetData(device, backbuffer, sysmem), "GetRenderTargetData"))
        goto out;
    }
    if (!check(IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL), "Present"))
      goto out;
    pump();
  }

  if (!check(IDirect3DSurface9_LockRect(sysmem, &locked, NULL, D3DLOCK_READONLY), "LockRect"))
    goto out;
  ok = check_pixels("back ", &locked, 0, 0, cx, cy);
  IDirect3DSurface9_UnlockRect(sysmem);

  /* After Present: draw something else into the back buffer, then read the front buffer. */
  if (!check(IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, AFTER_COLOR, 1.0f, 0), "Clear after Present"))
    goto out;
  if (!check(IDirect3DDevice9_GetDisplayMode(device, 0, &mode), "GetDisplayMode"))
    goto out;
  if (!check(IDirect3DDevice9_CreateOffscreenPlainSurface(device, mode.Width, mode.Height, D3DFMT_A8R8G8B8,
                                                          D3DPOOL_SYSTEMMEM, &front, NULL),
             "CreateOffscreenPlainSurface (front)"))
    goto out;
  if (!check(IDirect3DDevice9_GetFrontBufferData(device, 0, front), "GetFrontBufferData"))
    goto out;
  ClientToScreen(hwnd, &origin);
  printf("display %ux%u, client area at (%ld,%ld)\n", mode.Width, mode.Height, origin.x, origin.y);
  if (!check(IDirect3DSurface9_LockRect(front, &locked, NULL, D3DLOCK_READONLY), "LockRect (front)"))
    goto out;
  ok = check_pixels("front", &locked, origin.x, origin.y, cx, cy) && ok && driver_ok;
  IDirect3DSurface9_UnlockRect(front);
  result = ok ? 0 : 1;
  printf("%s\n", ok ? "PASS" : "FAIL");

out:
  if (front)
    IDirect3DSurface9_Release(front);
  if (sysmem)
    IDirect3DSurface9_Release(sysmem);
  if (backbuffer)
    IDirect3DSurface9_Release(backbuffer);
  if (vb)
    IDirect3DVertexBuffer9_Release(vb);
  if (device) {
    printf("releasing device\n");
    printf("device refs left: %lu\n", (unsigned long)IDirect3DDevice9_Release(device));
  }
  printf("d3d9 refs left: %lu\n", (unsigned long)IDirect3D9_Release(d3d));
  /* Needs a Wine with SomeoneIsWorking/wine 20952971 (GE-Proton11-12-macos-3):
     before it, destroying a window whose Metal view was released crashed the
     Cocoa main thread and the process hung. */
  DestroyWindow(hwnd);
  printf("done\n");
  fflush(stdout);
  return result;
}
