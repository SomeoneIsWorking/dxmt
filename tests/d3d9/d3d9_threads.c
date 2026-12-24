/*
 * d3d9 front end: a device made with D3DCREATE_MULTITHREADED, used from two threads. One creates
 * textures, fills them through locks, copies them to the GPU with UpdateTexture and releases them, as
 * a game's loader does, while the other draws and presents. At the end a texture loaded that way is
 * drawn and its color read back.
 *
 * Build (stand-alone, not part of the meson build):
 *   i686-w64-mingw32-gcc   -O1 -o d3d9_threads32.exe d3d9_threads.c -ld3d9 -lgdi32
 *   x86_64-w64-mingw32-gcc -O1 -o d3d9_threads64.exe d3d9_threads.c -ld3d9 -lgdi32
 *
 * Exit code 0 when every call succeeds and the color is right, 1 when it is wrong, 2 when a call
 * fails. Without the device's lock it crashes within seconds.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

#define SIZE 256
#define SECONDS 8
#define TEXTURE_COLOR 0xff30a050u

struct vertex {
  float x, y, z, rhw;
  float u, v;
};

static IDirect3DDevice9 *device;
static volatile LONG stop, loaded, failed;

static int
check(HRESULT hr, const char *what) {
  if (SUCCEEDED(hr))
    return 1;
  if (!InterlockedExchange(&failed, 1))
    printf("FAIL: %s returned 0x%08lx\n", what, (unsigned long)hr);
  return 0;
}

/* Returns a texture on the GPU filled with the color, NULL on failure. */
static IDirect3DTexture9 *
load(UINT size, DWORD color) {
  IDirect3DTexture9 *system = NULL, *texture = NULL;
  D3DLOCKED_RECT locked;
  UINT x, y;

  if (!check(IDirect3DDevice9_CreateTexture(device, size, size, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &system, NULL),
             "CreateTexture (system memory)"))
    return NULL;
  if (check(IDirect3DTexture9_LockRect(system, 0, &locked, NULL, 0), "LockRect")) {
    for (y = 0; y < size; y++)
      for (x = 0; x < size; x++)
        ((DWORD *)((BYTE *)locked.pBits + y * locked.Pitch))[x] = color;
    IDirect3DTexture9_UnlockRect(system, 0);
    if (check(IDirect3DDevice9_CreateTexture(device, size, size, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &texture, NULL),
              "CreateTexture (GPU)") &&
        !check(IDirect3DDevice9_UpdateTexture(device, (IDirect3DBaseTexture9 *)system, (IDirect3DBaseTexture9 *)texture),
               "UpdateTexture")) {
      IDirect3DTexture9_Release(texture);
      texture = NULL;
    }
  }
  IDirect3DTexture9_Release(system);
  return texture;
}

static DWORD WINAPI
loader(void *arg) {
  IDirect3DTexture9 *texture;
  UINT i;

  (void)arg;
  for (i = 0; !stop && !failed; i++) {
    if ((texture = load(16u << (i % 4), 0xff000000u | i)))
      IDirect3DTexture9_Release(texture);
    InterlockedIncrement(&loaded);
  }
  return 0;
}

static int
draw(IDirect3DTexture9 *texture) {
  static const struct vertex quad[4] = {
      {0, 0, 0.5f, 1, 0, 0}, {SIZE, 0, 0.5f, 1, 1, 0}, {0, SIZE, 0.5f, 1, 0, 1}, {SIZE, SIZE, 0.5f, 1, 1, 1}};
  int i;

  if (!check(IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff000000u, 1, 0), "Clear") ||
      !check(IDirect3DDevice9_BeginScene(device), "BeginScene"))
    return 0;
  IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_TEX1);
  IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)texture);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
  for (i = 0; i < 50; i++)
    if (!check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0])), "DrawPrimitiveUP"))
      return 0;
  return check(IDirect3DDevice9_EndScene(device), "EndScene");
}

int
main(void) {
  WNDCLASSA wc = {0};
  D3DPRESENT_PARAMETERS pp = {0};
  IDirect3D9 *d3d;
  IDirect3DTexture9 *texture;
  IDirect3DSurface9 *back = NULL, *system = NULL;
  D3DLOCKED_RECT locked;
  HANDLE thread;
  HWND hwnd;
  MSG msg;
  DWORD start, color = 0;
  unsigned frames = 0;

  setvbuf(stdout, NULL, _IONBF, 0);
  wc.lpfnWndProc = DefWindowProcA;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.lpszClassName = "d3d9_threads";
  RegisterClassA(&wc);
  hwnd = CreateWindowA("d3d9_threads", "d3d9 threads", WS_POPUP | WS_VISIBLE, 100, 100, SIZE, SIZE, NULL, NULL,
                       wc.hInstance, NULL);
  if (!(d3d = Direct3DCreate9(D3D_SDK_VERSION)))
    return 2;
  pp.Windowed = TRUE;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferWidth = pp.BackBufferHeight = SIZE;
  pp.hDeviceWindow = hwnd;
  pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  if (!check(IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, hwnd,
                                     D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &pp, &device),
             "CreateDevice"))
    return 2;
  if (!(texture = load(64, TEXTURE_COLOR)))
    return 2;

  thread = CreateThread(NULL, 0, loader, NULL, 0, NULL);
  for (start = GetTickCount(); !failed && GetTickCount() - start < SECONDS * 1000; frames++) {
    if (!draw(texture) || !check(IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL), "Present"))
      break;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
      DispatchMessageA(&msg);
  }
  IDirect3DTexture9_Release(texture);
  texture = load(64, TEXTURE_COLOR); /* while the loader still runs */
  if (texture && draw(texture) &&
      check(IDirect3DDevice9_GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back), "GetBackBuffer") &&
      check(IDirect3DDevice9_CreateOffscreenPlainSurface(device, SIZE, SIZE, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &system,
                                                         NULL), "CreateOffscreenPlainSurface") &&
      check(IDirect3DDevice9_GetRenderTargetData(device, back, system), "GetRenderTargetData") &&
      check(IDirect3DSurface9_LockRect(system, &locked, NULL, D3DLOCK_READONLY), "LockRect")) {
    color = *(DWORD *)((BYTE *)locked.pBits + SIZE / 2 * locked.Pitch + SIZE / 2 * 4) & 0xffffff;
    IDirect3DSurface9_UnlockRect(system);
  }
  stop = 1;
  WaitForSingleObject(thread, 10000);
  printf("drew frames: %s, loaded textures: %s, color 0x%06lx expected 0x%06x %s\n", frames > 10 ? "ok" : "too few",
         loaded > 10 ? "ok" : "too few", (unsigned long)color, TEXTURE_COLOR & 0xffffff,
         color == (TEXTURE_COLOR & 0xffffff) ? "ok" : "MISMATCH");
  if (failed)
    return 2;
  return !(color == (TEXTURE_COLOR & 0xffffff) && frames > 10 && loaded > 10);
}
