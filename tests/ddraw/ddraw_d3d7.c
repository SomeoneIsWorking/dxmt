/*
 * ddraw front end, step 3: a Direct3D 7 HAL device on DXMT, in the spirit of PopCap's Test3D.
 *
 * Exclusive 640x480x32 with a flip chain and a 16-bit z-buffer on the back buffer. Into the back
 * buffer it draws, then checks by locking it:
 *   - a pre-transformed textured quad (D3DFVF_TLVERTEX) with a 2x2 texture of red, green, blue and
 *     white texels, point-sampled, modulated by a white diffuse;
 *   - a half-transparent red quad blended over the blue clear colour;
 *   - a depth test: a green quad at z 0.5, then a red one at z 0.7 across it and beyond;
 *   - an untransformed D3DFVF_LVERTEX quad (its reserved DWORD after the position) through world,
 *     view and projection matrices, unlit, in yellow;
 *   - a cyan quad from a vertex buffer.
 * Then it flips and keeps showing the picture for three seconds for the frame probe.
 *
 * Build (stand-alone, not part of the meson build):
 *   i686-w64-mingw32-gcc -O1 -o ddraw_d3d7.exe ddraw_d3d7.c -lddraw -lgdi32
 *
 * Exit code 0 when every check passes, 1 when a pixel is wrong, 2 when a call fails.
 */

#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>
#include <stdio.h>
#include <string.h>

#define CLEAR_COLOR 0xff000080u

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

/* within 2 per channel, for blending's rounding */
static void
expect_rgb(const char *what, DWORD got, DWORD want) {
  int ok = 1, shift;
  for (shift = 0; shift < 24; shift += 8) {
    int a = (got >> shift) & 0xff, b = (want >> shift) & 0xff;
    if (a - b > 2 || b - a > 2)
      ok = 0;
  }
  printf("%s: 0x%06lx expected 0x%06lx %s\n", what, (unsigned long)(got & 0xffffff), (unsigned long)(want & 0xffffff),
         ok ? "ok" : "MISMATCH");
  fflush(stdout);
  if (!ok)
    failures++;
}

static LRESULT CALLBACK
wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  return DefWindowProcA(hwnd, msg, wparam, lparam);
}

static HWND
make_window(void) {
  WNDCLASSA wc = {0};
  HWND hwnd;
  wc.lpfnWndProc = wndproc;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.lpszClassName = "ddraw_d3d7";
  RegisterClassA(&wc);
  hwnd = CreateWindowA("ddraw_d3d7", "ddraw_d3d7", WS_POPUP, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
  ShowWindow(hwnd, SW_SHOW);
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

static DWORD
read_pixel(IDirectDrawSurface7 *surface, int x, int y) {
  DDSURFACEDESC2 desc;
  DWORD value = 0xdeadbeef;
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  if (!check(IDirectDrawSurface7_Lock(surface, NULL, &desc, DDLOCK_WAIT | DDLOCK_READONLY, NULL), "Lock"))
    return value;
  value = *(DWORD *)((BYTE *)desc.lpSurface + y * desc.lPitch + x * 4);
  IDirectDrawSurface7_Unlock(surface, NULL);
  return value;
}

static HRESULT CALLBACK
find_hal(char *description, char *name, D3DDEVICEDESC7 *desc, void *ctx) {
  printf("device: %s (%s)\n", name, description);
  if (IsEqualGUID(&desc->deviceGUID, &IID_IDirect3DHALDevice))
    *(int *)ctx = 1;
  return DDENUMRET_OK;
}

static HRESULT CALLBACK
find_z16(DDPIXELFORMAT *format, void *ctx) {
  if (format->dwZBufferBitDepth == 16) {
    *(DDPIXELFORMAT *)ctx = *format;
    return DDENUMRET_CANCEL;
  }
  return DDENUMRET_OK;
}

static HRESULT CALLBACK
find_argb(DDPIXELFORMAT *format, void *ctx) {
  if ((format->dwFlags & DDPF_ALPHAPIXELS) && format->dwRGBBitCount == 32) {
    *(DDPIXELFORMAT *)ctx = *format;
    return DDENUMRET_CANCEL;
  }
  return DDENUMRET_OK;
}

static void
tl_quad(D3DTLVERTEX *v, float x0, float y0, float x1, float y1, float z, D3DCOLOR color) {
  float xs[4] = {x0, x1, x1, x0}, ys[4] = {y0, y0, y1, y1}, us[4] = {0, 1, 1, 0}, vs[4] = {0, 0, 1, 1};
  int i;
  for (i = 0; i < 4; i++) {
    memset(&v[i], 0, sizeof(v[i]));
    v[i].sx = xs[i];
    v[i].sy = ys[i];
    v[i].sz = z;
    v[i].rhw = 1.0f;
    v[i].color = color;
    v[i].specular = 0;
    v[i].tu = us[i];
    v[i].tv = vs[i];
  }
}

int
main(void) {
  HWND hwnd = make_window();
  IDirectDraw7 *dd;
  IDirect3D7 *d3d;
  IDirect3DDevice7 *device;
  IDirectDrawSurface7 *primary, *back, *zbuffer, *texture;
  IDirect3DVertexBuffer7 *vb;
  DDSURFACEDESC2 desc;
  DDSCAPS2 caps;
  DDPIXELFORMAT zformat, tformat;
  D3DTLVERTEX quad[4];
  D3DLVERTEX lquad[4];
  D3DVERTEXBUFFERDESC vbdesc;
  D3DMATRIX identity;
  D3DTLVERTEX *vbdata;
  DWORD start;
  int hal = 0;

  if (!check(DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL), "DirectDrawCreateEx") ||
      !check(IDirectDraw7_SetCooperativeLevel(dd, hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN), "SetCooperativeLevel") ||
      !check(IDirectDraw7_SetDisplayMode(dd, 640, 480, 32, 0, 0), "SetDisplayMode") ||
      !check(IDirectDraw7_QueryInterface(dd, &IID_IDirect3D7, (void **)&d3d), "QueryInterface IDirect3D7"))
    return 2;
  IDirect3D7_EnumDevices(d3d, find_hal, &hal);
  if (!hal) {
    printf("FAIL: no HAL device\n");
    return 2;
  }

  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  desc.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
  desc.dwBackBufferCount = 1;
  desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE;
  if (!check(IDirectDraw7_CreateSurface(dd, &desc, &primary, NULL), "CreateSurface flip chain"))
    return 2;
  memset(&caps, 0, sizeof(caps));
  caps.dwCaps = DDSCAPS_BACKBUFFER;
  if (!check(IDirectDrawSurface7_GetAttachedSurface(primary, &caps, &back), "GetAttachedSurface"))
    return 2;

  memset(&zformat, 0, sizeof(zformat));
  IDirect3D7_EnumZBufferFormats(d3d, &IID_IDirect3DHALDevice, find_z16, &zformat);
  if (zformat.dwZBufferBitDepth != 16) {
    printf("FAIL: no 16-bit z-buffer format\n");
    return 2;
  }
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
  desc.dwWidth = 640;
  desc.dwHeight = 480;
  desc.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
  desc.ddpfPixelFormat = zformat;
  if (!check(IDirectDraw7_CreateSurface(dd, &desc, &zbuffer, NULL), "CreateSurface z-buffer") ||
      !check(IDirectDrawSurface7_AddAttachedSurface(back, zbuffer), "AddAttachedSurface z-buffer"))
    return 2;
  if (!check(IDirect3D7_CreateDevice(d3d, &IID_IDirect3DHALDevice, back, &device), "CreateDevice"))
    return 2;

  /* a 2x2 texture: red, green / blue, white */
  memset(&tformat, 0, sizeof(tformat));
  IDirect3DDevice7_EnumTextureFormats(device, find_argb, &tformat);
  if (tformat.dwRGBBitCount != 32) {
    printf("FAIL: no 32-bit ARGB texture format\n");
    return 2;
  }
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
  desc.dwWidth = 2;
  desc.dwHeight = 2;
  desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
  desc.ddpfPixelFormat = tformat;
  if (!check(IDirectDraw7_CreateSurface(dd, &desc, &texture, NULL), "CreateSurface texture"))
    return 2;
  memset(&desc, 0, sizeof(desc));
  desc.dwSize = sizeof(desc);
  if (!check(IDirectDrawSurface7_Lock(texture, NULL, &desc, DDLOCK_WAIT, NULL), "Lock texture"))
    return 2;
  ((DWORD *)desc.lpSurface)[0] = 0xffff0000;
  ((DWORD *)desc.lpSurface)[1] = 0xff00ff00;
  ((DWORD *)((BYTE *)desc.lpSurface + desc.lPitch))[0] = 0xff0000ff;
  ((DWORD *)((BYTE *)desc.lpSurface + desc.lPitch))[1] = 0xffffffff;
  IDirectDrawSurface7_Unlock(texture, NULL);

  if (!check(IDirect3DDevice7_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, CLEAR_COLOR, 1.0f, 0),
             "Clear") ||
      !check(IDirect3DDevice7_BeginScene(device), "BeginScene"))
    return 2;
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_LIGHTING, FALSE);

  /* textured quad at (40,40)-(240,240), z test off */
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
  IDirect3DDevice7_SetTexture(device, 0, texture);
  IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
  IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_MAGFILTER, D3DTFG_POINT);
  IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_MINFILTER, D3DTFN_POINT);
  tl_quad(quad, 40, 40, 240, 240, 0.0f, 0xffffffff);
  if (!check(IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLEFAN, D3DFVF_TLVERTEX, quad, 4, 0),
             "DrawPrimitive textured"))
    return 2;
  IDirect3DDevice7_SetTexture(device, 0, NULL);
  /* untextured from here: colour and alpha from the diffuse */
  IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
  IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);

  /* half-transparent red at (300,40)-(400,140) over the clear colour */
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
  tl_quad(quad, 300, 40, 400, 140, 0.0f, 0x80ff0000);
  IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLEFAN, D3DFVF_TLVERTEX, quad, 4, 0);
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);

  /* depth: green at z 0.5 over (300,200)-(400,300), then red at z 0.7 over (350,200)-(450,300) */
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);
  tl_quad(quad, 300, 200, 400, 300, 0.5f, 0xff00ff00);
  IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLEFAN, D3DFVF_TLVERTEX, quad, 4, 0);
  tl_quad(quad, 350, 200, 450, 300, 0.7f, 0xffff0000);
  IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLEFAN, D3DFVF_TLVERTEX, quad, 4, 0);
  IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);

  /* yellow LVERTEX quad through identity world and view and a projection that maps x and y from
     clip space: (-0.5..0) x (-0.5..0) lands at (160..320) x (240..360) */
  memset(&identity, 0, sizeof(identity));
  identity._11 = identity._22 = identity._33 = identity._44 = 1.0f;
  IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_WORLD, &identity);
  IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_VIEW, &identity);
  IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_PROJECTION, &identity);
  {
    float xs[4] = {-0.5f, 0.0f, 0.0f, -0.5f}, ys[4] = {0.0f, 0.0f, -0.5f, -0.5f};
    int i;
    for (i = 0; i < 4; i++) {
      memset(&lquad[i], 0, sizeof(lquad[i]));
      lquad[i].x = xs[i];
      lquad[i].y = ys[i];
      lquad[i].z = 0.5f;
      lquad[i].color = 0xffffff00;
    }
  }
  if (!check(IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLEFAN, D3DFVF_LVERTEX, lquad, 4, 0),
             "DrawPrimitive LVERTEX"))
    return 2;

  /* cyan from a vertex buffer at (480,40)-(600,160) */
  memset(&vbdesc, 0, sizeof(vbdesc));
  vbdesc.dwSize = sizeof(vbdesc);
  vbdesc.dwFVF = D3DFVF_TLVERTEX;
  vbdesc.dwNumVertices = 4;
  if (!check(IDirect3D7_CreateVertexBuffer(d3d, &vbdesc, &vb, 0), "CreateVertexBuffer") ||
      !check(IDirect3DVertexBuffer7_Lock(vb, DDLOCK_WRITEONLY, (void **)&vbdata, NULL), "Lock vertex buffer"))
    return 2;
  tl_quad(vbdata, 480, 40, 600, 160, 0.0f, 0xff00ffff);
  IDirect3DVertexBuffer7_Unlock(vb);
  if (!check(IDirect3DDevice7_DrawPrimitiveVB(device, D3DPT_TRIANGLEFAN, vb, 0, 4, 0), "DrawPrimitiveVB"))
    return 2;
  if (!check(IDirect3DDevice7_EndScene(device), "EndScene"))
    return 2;

  expect_rgb("texel red", read_pixel(back, 90, 90), 0xff0000);
  expect_rgb("texel green", read_pixel(back, 190, 90), 0x00ff00);
  expect_rgb("texel blue", read_pixel(back, 90, 190), 0x0000ff);
  expect_rgb("texel white", read_pixel(back, 190, 190), 0xffffff);
  expect_rgb("blended", read_pixel(back, 350, 90), 0x80003f);
  expect_rgb("depth kept green", read_pixel(back, 375, 250), 0x00ff00);
  expect_rgb("depth passed red", read_pixel(back, 425, 250), 0xff0000);
  expect_rgb("transformed yellow", read_pixel(back, 240, 300), 0xffff00);
  expect_rgb("vertex buffer cyan", read_pixel(back, 540, 100), 0x00ffff);
  expect_rgb("clear", read_pixel(back, 620, 460), CLEAR_COLOR);

  if (!check(IDirectDrawSurface7_Flip(primary, NULL, DDFLIP_WAIT), "Flip"))
    return 2;
  start = GetTickCount();
  while (GetTickCount() - start < 3000) {
    pump();
    /* flip the drawn picture back and forth: the back buffer is redrawn as the same picture */
    IDirectDrawSurface7_BltFast(back, 0, 0, primary, NULL, DDBLTFAST_WAIT);
    IDirectDrawSurface7_Flip(primary, NULL, DDFLIP_WAIT);
    Sleep(16);
  }

  IDirect3DVertexBuffer7_Release(vb);
  IDirectDrawSurface7_Release(texture);
  IDirect3DDevice7_Release(device);
  IDirectDrawSurface7_Release(zbuffer);
  IDirectDrawSurface7_Release(back);
  IDirectDrawSurface7_Release(primary);
  IDirect3D7_Release(d3d);
  IDirectDraw7_RestoreDisplayMode(dd);
  IDirectDraw7_Release(dd);
  DestroyWindow(hwnd);
  printf("d3d7: %s\n", failures ? "FAIL" : "PASS");
  return failures ? 1 : 0;
}
