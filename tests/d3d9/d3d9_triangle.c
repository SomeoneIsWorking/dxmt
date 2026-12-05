/*
 * d3d9 front end, milestone 1 test: clear the back buffer, draw one
 * pre-transformed triangle, present, read the back buffer back with
 * GetRenderTargetData and check two pixels.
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
 * adapter line prints "driver dxmt" when the DXMT d3d9 is the one in use.
 *
 * Exit code 0 when both the clear color (at a corner) and the triangle
 * color (at its centroid) match, 1 when a pixel is wrong, 2 when a call fails.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

#define WIDTH 256
#define HEIGHT 256
#define CLEAR_COLOR 0xff2040c0u
#define TRI_COLOR 0xffe01010u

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
  IDirect3DSurface9 *backbuffer = NULL, *sysmem = NULL;
  D3DADAPTER_IDENTIFIER9 id;
  D3DPRESENT_PARAMETERS pp = {0};
  D3DLOCKED_RECT locked;
  void *data;
  int frame, ok = 0, result = 2;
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
  if (SUCCEEDED(IDirect3D9_GetAdapterIdentifier(d3d, 0, 0, &id)))
    printf("adapter: %s (driver %s)\n", id.Description, id.Driver);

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
  {
    const BYTE *bits = (const BYTE *)locked.pBits;
    DWORD corner = *(const DWORD *)(bits + 2 * locked.Pitch + 2 * 4) & 0x00ffffff;
    DWORD centroid = *(const DWORD *)(bits + cy * locked.Pitch + cx * 4) & 0x00ffffff;
    DWORD outside = *(const DWORD *)(bits + 40 * locked.Pitch + 40 * 4) & 0x00ffffff;
    int corner_ok = corner == (CLEAR_COLOR & 0x00ffffff);
    int centroid_ok = centroid == (TRI_COLOR & 0x00ffffff);
    printf("corner   (2,2):     0x%06lx expected 0x%06x %s\n", (unsigned long)corner, CLEAR_COLOR & 0x00ffffff,
           corner_ok ? "ok" : "MISMATCH");
    printf("centroid (%d,%d): 0x%06lx expected 0x%06x %s\n", cx, cy, (unsigned long)centroid,
           TRI_COLOR & 0x00ffffff, centroid_ok ? "ok" : "MISMATCH");
    printf("outside  (40,40):   0x%06lx (clear color expected)\n", (unsigned long)outside);
    ok = corner_ok && centroid_ok;
  }
  IDirect3DSurface9_UnlockRect(sysmem);
  result = ok ? 0 : 1;
  printf("%s\n", ok ? "PASS" : "FAIL");

out:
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
  /* No DestroyWindow: on GE-Proton11-12-macos with DXMT 0df86108, destroying a
     window after its Metal view was released crashes the Cocoa main thread and
     the process hangs. DXMT's d3d11 does the same. Process exit cleans up. */
  printf("done\n");
  fflush(stdout);
  return result;
}
