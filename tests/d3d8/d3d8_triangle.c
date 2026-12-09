/*
 * d3d8 front end test: clear the back buffer, draw one pre-transformed
 * triangle and read it back twice before Present, from the lockable back
 * buffer itself and through CopyRects into a system-memory image surface,
 * checking the clear color at a corner and the triangle color at its centroid.
 *
 * Build (stand-alone, not part of the meson build):
 *   i686-w64-mingw32-gcc   -O1 -o d3d8_triangle32.exe d3d8_triangle.c -lgdi32
 *   x86_64-w64-mingw32-gcc -O1 -o d3d8_triangle64.exe d3d8_triangle.c -lgdi32
 * (mingw-w64 has no 64-bit d3d8 import library, so Direct3DCreate8 is looked up at run time.)
 *
 * d3d8.dll runs on d3d9.dll, so both must be DXMT's. The adapter line prints
 * "driver winemetal.dll" when they are.
 *
 * The adapter's Driver must name a file in the system folder dated 2002 or
 * later: PopCap games date it to decide whether the card runs 3D.
 *
 * Exit code 0 when every pixel matches and the driver file is found, 1 when
 * a pixel is wrong or the file is missing, 2 when a call fails.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d8.h>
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

/* Checks the clear color at a corner and the triangle color at its centroid. */
static int
check_pixels(const char *label, const D3DLOCKED_RECT *locked, int cx, int cy) {
  const BYTE *bits = (const BYTE *)locked->pBits;
  DWORD corner = *(const DWORD *)(bits + 2 * locked->Pitch + 2 * 4) & 0x00ffffff;
  DWORD centroid = *(const DWORD *)(bits + cy * locked->Pitch + cx * 4) & 0x00ffffff;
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

typedef IDirect3D8 *(WINAPI *create8_fn)(UINT);

int
main(void) {
  char path[MAX_PATH] = "";
  HMODULE d3d8_module;
  create8_fn create8;
  WNDCLASSA wc = {0};
  RECT rect = {0, 0, WIDTH, HEIGHT};
  HWND hwnd;
  IDirect3D8 *d3d;
  IDirect3DDevice8 *device = NULL;
  IDirect3DVertexBuffer8 *vb = NULL;
  IDirect3DSurface8 *backbuffer = NULL, *image = NULL;
  D3DADAPTER_IDENTIFIER8 id;
  D3DPRESENT_PARAMETERS pp = {0};
  D3DLOCKED_RECT locked;
  BYTE *data;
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
  wc.lpszClassName = "d3d8_triangle";
  RegisterClassA(&wc);
  AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
  hwnd = CreateWindowA(
      "d3d8_triangle", "d3d8 triangle", WS_OVERLAPPEDWINDOW, 100, 100, rect.right - rect.left,
      rect.bottom - rect.top, NULL, NULL, wc.hInstance, NULL
  );
  ShowWindow(hwnd, SW_SHOW);
  pump();

  d3d8_module = LoadLibraryA("d3d8.dll");
  create8 = d3d8_module ? (create8_fn)(void (*)(void))GetProcAddress(d3d8_module, "Direct3DCreate8") : NULL;
  if (!create8) {
    printf("FAIL: no Direct3DCreate8 in d3d8.dll\n");
    return 2;
  }
  d3d = create8(D3D_SDK_VERSION);
  GetModuleFileNameA(GetModuleHandleA("d3d8.dll"), path, sizeof(path));
  printf("d3d8.dll: %s\n", path);
  GetModuleFileNameA(GetModuleHandleA("d3d9.dll"), path, sizeof(path));
  printf("d3d9.dll: %s\n", GetModuleHandleA("d3d9.dll") ? path : "not loaded");
  if (!d3d) {
    printf("FAIL: Direct3DCreate8 returned NULL\n");
    return 2;
  }
  if (SUCCEEDED(IDirect3D8_GetAdapterIdentifier(d3d, 0, 0, &id))) {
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
  pp.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
  if (!check(IDirect3D8_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device),
             "CreateDevice"))
    goto out;

  if (!check(IDirect3DDevice8_CreateVertexBuffer(device, sizeof(tri), D3DUSAGE_WRITEONLY,
                                                 D3DFVF_XYZRHW | D3DFVF_DIFFUSE, D3DPOOL_DEFAULT, &vb),
             "CreateVertexBuffer"))
    goto out;
  if (!check(IDirect3DVertexBuffer8_Lock(vb, 0, 0, &data, 0), "Lock"))
    goto out;
  memcpy(data, tri, sizeof(tri));
  IDirect3DVertexBuffer8_Unlock(vb);
  if (!check(IDirect3DDevice8_CreateImageSurface(device, WIDTH, HEIGHT, D3DFMT_X8R8G8B8, &image),
             "CreateImageSurface"))
    goto out;

  printf("device created\n");
  for (frame = 0; frame < 3; frame++) {
    printf("frame %d\n", frame);
    if (!check(IDirect3DDevice8_Clear(device, 0, NULL, D3DCLEAR_TARGET, CLEAR_COLOR, 1.0f, 0), "Clear"))
      goto out;
    if (!check(IDirect3DDevice8_BeginScene(device), "BeginScene"))
      goto out;
    IDirect3DDevice8_SetVertexShader(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice8_SetStreamSource(device, 0, vb, sizeof(struct vertex));
    if (!check(IDirect3DDevice8_DrawPrimitive(device, D3DPT_TRIANGLELIST, 0, 1), "DrawPrimitive"))
      goto out;
    if (!check(IDirect3DDevice8_EndScene(device), "EndScene"))
      goto out;
    /* read back before Present: with DISCARD the back buffer is undefined after it */
    if (frame == 2) {
      if (!check(IDirect3DDevice8_GetBackBuffer(device, 0, D3DBACKBUFFER_TYPE_MONO, &backbuffer), "GetBackBuffer"))
        goto out;
      if (!check(IDirect3DSurface8_LockRect(backbuffer, &locked, NULL, D3DLOCK_READONLY), "LockRect (back buffer)"))
        goto out;
      ok = check_pixels("back buffer", &locked, cx, cy);
      IDirect3DSurface8_UnlockRect(backbuffer);
      if (!check(IDirect3DDevice8_CopyRects(device, backbuffer, NULL, 0, image, NULL), "CopyRects"))
        goto out;
      if (!check(IDirect3DSurface8_LockRect(image, &locked, NULL, D3DLOCK_READONLY), "LockRect (image)"))
        goto out;
      ok = check_pixels("CopyRects  ", &locked, cx, cy) && ok;
      IDirect3DSurface8_UnlockRect(image);
    }
    if (!check(IDirect3DDevice8_Present(device, NULL, NULL, NULL, NULL), "Present"))
      goto out;
    pump();
  }

  ok = ok && driver_ok;
  result = ok ? 0 : 1;
  printf("%s\n", ok ? "PASS" : "FAIL");

out:
  if (image)
    IDirect3DSurface8_Release(image);
  if (backbuffer)
    IDirect3DSurface8_Release(backbuffer);
  if (vb)
    IDirect3DVertexBuffer8_Release(vb);
  if (device) {
    printf("releasing device\n");
    printf("device refs left: %lu\n", (unsigned long)IDirect3DDevice8_Release(device));
  }
  printf("d3d8 refs left: %lu\n", (unsigned long)IDirect3D8_Release(d3d));
  DestroyWindow(hwnd);
  printf("done\n");
  fflush(stdout);
  return result;
}
