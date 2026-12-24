/*
 * d3d9 front end: IDirect3DQuery9. Which types exist and their sizes, a GPU-finished event, how many pixels
 * draws made visible (behind another draw, across a Clear, a Present and a change of render target, nested,
 * empty) and timestamps. Games use what CreateQuery returns without looking at its result.
 *
 * Build (stand-alone, not part of the meson build):
 *   i686-w64-mingw32-gcc   -O1 -o d3d9_queries32.exe d3d9_queries.c -ld3d9 -lgdi32
 *   x86_64-w64-mingw32-gcc -O1 -o d3d9_queries64.exe d3d9_queries.c -ld3d9 -lgdi32
 *
 * Exit code 0 when all is right, 1 when a value is wrong, 2 when the device can't be made.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

#define SIZE 256
#define TIMEOUT 5000

struct vertex {
  float x, y, z, rhw;
  DWORD color;
};

static IDirect3DDevice9 *device;
static int wrong;

static void
expect(const char *what, unsigned __int64 got, unsigned __int64 want) {
  if (got != want)
    wrong++;
  printf("%s %s: 0x%I64x expected 0x%I64x\n", got == want ? "ok   " : "WRONG", what, got, want);
}

static IDirect3DQuery9 *
create(D3DQUERYTYPE type) {
  IDirect3DQuery9 *query = NULL;
  IDirect3DDevice9_CreateQuery(device, type, &query);
  return query;
}

/* Polls until the result is there; -1 when it never comes. */
static unsigned __int64
result(IDirect3DQuery9 *query, DWORD flags) {
  unsigned __int64 value = 0;
  DWORD start = GetTickCount();
  HRESULT hr;

  while ((hr = IDirect3DQuery9_GetData(query, &value, IDirect3DQuery9_GetDataSize(query), flags)) == S_FALSE) {
    if (GetTickCount() - start > TIMEOUT)
      return ~(unsigned __int64)0;
    Sleep(0);
  }
  return hr == S_OK ? value : (DWORD)hr;
}

static void
rect(float width, float height, float z) {
  struct vertex quad[4] = {{0, 0, z, 1, 0xff30a050}, {width, 0, z, 1, 0xff30a050}, {0, height, z, 1, 0xff30a050},
                           {width, height, z, 1, 0xff30a050}};
  IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
}

static void
clear(void) {
  IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0);
}

static void
present(void) {
  IDirect3DDevice9_EndScene(device);
  IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL);
  IDirect3DDevice9_BeginScene(device);
}

static void
types(void) {
  static const struct {
    D3DQUERYTYPE type;
    HRESULT hr;
    DWORD size;
  } all[] = {
      {D3DQUERYTYPE_VCACHE, D3DERR_NOTAVAILABLE, 0},   {D3DQUERYTYPE_EVENT, D3D_OK, sizeof(BOOL)},
      {D3DQUERYTYPE_OCCLUSION, D3D_OK, sizeof(DWORD)}, {D3DQUERYTYPE_TIMESTAMP, D3D_OK, 8},
      {D3DQUERYTYPE_TIMESTAMPDISJOINT, D3D_OK, 4},     {D3DQUERYTYPE_TIMESTAMPFREQ, D3D_OK, 8},
      {D3DQUERYTYPE_PIPELINETIMINGS, D3DERR_NOTAVAILABLE, 0}};
  IDirect3DQuery9 *query;
  unsigned i;

  for (i = 0; i < sizeof(all) / sizeof(*all); i++) {
    expect("CreateQuery without a pointer", (DWORD)IDirect3DDevice9_CreateQuery(device, all[i].type, NULL),
           (DWORD)all[i].hr);
    query = (IDirect3DQuery9 *)1;
    expect("CreateQuery", (DWORD)IDirect3DDevice9_CreateQuery(device, all[i].type, &query), (DWORD)all[i].hr);
    if (FAILED(all[i].hr) || !query || query == (IDirect3DQuery9 *)1)
      continue;
    expect("GetType", IDirect3DQuery9_GetType(query), all[i].type);
    expect("GetDataSize", IDirect3DQuery9_GetDataSize(query), all[i].size);
    expect("Release", IDirect3DQuery9_Release(query), 0);
  }
}

static void
events(void) {
  IDirect3DQuery9 *query = create(D3DQUERYTYPE_EVENT);
  BYTE byte = 0;

  if (!query)
    return;
  expect("event before it is issued", result(query, D3DGETDATA_FLUSH), TRUE);
  expect("event, begin", (DWORD)IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN), (DWORD)D3DERR_INVALIDCALL);
  rect(SIZE, SIZE, 0.5f);
  expect("event, end", (DWORD)IDirect3DQuery9_Issue(query, D3DISSUE_END), D3D_OK);
  expect("event", result(query, D3DGETDATA_FLUSH), TRUE);
  expect("event, asked again", result(query, D3DGETDATA_FLUSH), TRUE);
  rect(SIZE, SIZE, 0.5f);
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("event, polled without a flush", result(query, 0), TRUE);
  expect("event, one byte", (DWORD)IDirect3DQuery9_GetData(query, &byte, 1, D3DGETDATA_FLUSH), S_OK);
  expect("event, that byte", byte, TRUE);
  expect("event, no pointer", (DWORD)IDirect3DQuery9_GetData(query, NULL, 4, 0), (DWORD)D3DERR_INVALIDCALL);
  expect("event, nothing asked", (DWORD)IDirect3DQuery9_GetData(query, NULL, 0, 0), S_OK);
  IDirect3DQuery9_Release(query);
}

static void
occlusion(void) {
  IDirect3DQuery9 *query = create(D3DQUERYTYPE_OCCLUSION), *inner = create(D3DQUERYTYPE_OCCLUSION);
  IDirect3DSurface9 *back = NULL, *other = NULL;
  DWORD dword = 0;
  int i;

  if (!query || !inner)
    return;
  expect("pixels before it is issued", result(query, D3DGETDATA_FLUSH), 0);

  clear();
  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(64, 32, 0.5f);
  expect("pixels while counting", (DWORD)IDirect3DQuery9_GetData(query, &dword, 4, D3DGETDATA_FLUSH), S_FALSE);
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  rect(SIZE, SIZE, 0.4f);
  expect("pixels of one draw", result(query, D3DGETDATA_FLUSH), 64 * 32);

  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(64, 32, 0.6f);
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("pixels behind another draw", result(query, D3DGETDATA_FLUSH), 0);

  clear();
  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(16, 16, 0.5f);
  clear();
  rect(16, 16, 0.5f);
  clear();
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("pixels around a Clear", result(query, D3DGETDATA_FLUSH), 2 * 16 * 16);

  clear();
  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(16, 16, 0.5f);
  present();
  clear();
  rect(32, 32, 0.5f);
  present();
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("pixels over two frames, none in the third", result(query, D3DGETDATA_FLUSH), 16 * 16 + 32 * 32);

  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  present();
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("pixels of nothing over two frames", result(query, D3DGETDATA_FLUSH), 0);

  clear();
  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(16, 16, 0.5f);
  IDirect3DQuery9_Issue(inner, D3DISSUE_BEGIN);
  rect(32, 32, 0.4f);
  IDirect3DQuery9_Issue(inner, D3DISSUE_END);
  rect(64, 64, 0.3f);
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("pixels of the inner query", result(inner, D3DGETDATA_FLUSH), 32 * 32);
  expect("pixels of the outer query", result(query, D3DGETDATA_FLUSH), 16 * 16 + 32 * 32 + 64 * 64);

  IDirect3DDevice9_GetRenderTarget(device, 0, &back);
  IDirect3DDevice9_CreateRenderTarget(device, SIZE, SIZE, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &other, NULL);
  clear();
  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(16, 16, 0.5f);
  IDirect3DDevice9_SetRenderTarget(device, 0, other);
  rect(32, 32, 0.4f);
  IDirect3DDevice9_SetRenderTarget(device, 0, back);
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  IDirect3DDevice9_SetRenderTarget(device, 0, other);
  rect(64, 64, 0.3f);
  IDirect3DDevice9_SetRenderTarget(device, 0, back);
  rect(64, 64, 0.2f);
  expect("pixels on two render targets", result(query, D3DGETDATA_FLUSH), 16 * 16 + 32 * 32);

  for (i = 0; i < 20; i++) {
    clear();
    IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
    rect(16, 16, 0.5f);
    IDirect3DDevice9_SetRenderTarget(device, 0, other);
    rect(32, 32, 0.4f);
    IDirect3DDevice9_SetRenderTarget(device, 0, back);
    rect(64, 32, 0.3f);
    IDirect3DDevice9_SetRenderTarget(device, 0, other);
    rect(64, 64, 0.2f);
    IDirect3DDevice9_SetRenderTarget(device, 0, back);
    IDirect3DQuery9_Issue(query, D3DISSUE_END);
    expect("pixels over four passes", result(query, D3DGETDATA_FLUSH), 16 * 16 + 32 * 32 + 64 * 32 + 64 * 64);
  }

  clear();
  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(16, 16, 0.5f);
  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(32, 32, 0.4f);
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("pixels after a second begin", result(query, 0), 32 * 32);
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("pixels of an end alone", result(query, D3DGETDATA_FLUSH), 0);

  IDirect3DQuery9_Issue(inner, D3DISSUE_BEGIN);
  IDirect3DQuery9_Release(inner); /* while it counts */
  clear();
  IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
  rect(16, 16, 0.5f);
  IDirect3DQuery9_Issue(query, D3DISSUE_END);
  expect("pixels after a counting query is released", result(query, D3DGETDATA_FLUSH), 16 * 16);
  if (other)
    IDirect3DSurface9_Release(other);
  if (back)
    IDirect3DSurface9_Release(back);
  IDirect3DQuery9_Release(query);
}

static void
timestamps(void) {
  IDirect3DQuery9 *first = create(D3DQUERYTYPE_TIMESTAMP), *second = create(D3DQUERYTYPE_TIMESTAMP);
  IDirect3DQuery9 *frequency = create(D3DQUERYTYPE_TIMESTAMPFREQ), *disjoint = create(D3DQUERYTYPE_TIMESTAMPDISJOINT);
  unsigned __int64 a, b, hz;

  if (!first || !second || !frequency || !disjoint)
    return;
  IDirect3DQuery9_Issue(frequency, D3DISSUE_END);
  expect("timestamps, begin disjoint", (DWORD)IDirect3DQuery9_Issue(disjoint, D3DISSUE_BEGIN), D3D_OK);
  expect("timestamps, begin", (DWORD)IDirect3DQuery9_Issue(first, D3DISSUE_BEGIN), (DWORD)D3DERR_INVALIDCALL);
  IDirect3DQuery9_Issue(first, D3DISSUE_END);
  rect(SIZE, SIZE, 0.5f);
  present();
  Sleep(100);
  rect(SIZE, SIZE, 0.5f);
  IDirect3DQuery9_Issue(second, D3DISSUE_END);
  IDirect3DQuery9_Issue(disjoint, D3DISSUE_END);
  a = result(first, D3DGETDATA_FLUSH);
  b = result(second, D3DGETDATA_FLUSH);
  hz = result(frequency, D3DGETDATA_FLUSH);
  expect("timestamps, disjoint", result(disjoint, D3DGETDATA_FLUSH), FALSE);
  printf("%I64u ms between timestamps\n", hz ? (b - a) * 1000 / hz : 0);
  expect("timestamps, 50 to 5000 ms apart", hz && b > a && (b - a) * 1000 / hz >= 50 && (b - a) * 1000 / hz <= 5000, TRUE);
  IDirect3DQuery9_Release(first);
  IDirect3DQuery9_Release(second);
  IDirect3DQuery9_Release(frequency);
  IDirect3DQuery9_Release(disjoint);
}

int
main(void) {
  WNDCLASSA wc = {0};
  D3DPRESENT_PARAMETERS pp = {0};
  IDirect3D9 *d3d;
  HWND hwnd;
  HRESULT hr;

  setvbuf(stdout, NULL, _IONBF, 0);
  wc.lpfnWndProc = DefWindowProcA;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.lpszClassName = "d3d9_queries";
  RegisterClassA(&wc);
  hwnd = CreateWindowA("d3d9_queries", "d3d9 queries", WS_POPUP | WS_VISIBLE, 100, 100, SIZE, SIZE, NULL, NULL,
                       wc.hInstance, NULL);
  if (!(d3d = Direct3DCreate9(D3D_SDK_VERSION)))
    return 2;
  pp.Windowed = TRUE;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferWidth = pp.BackBufferHeight = SIZE;
  pp.EnableAutoDepthStencil = TRUE;
  pp.AutoDepthStencilFormat = D3DFMT_D24S8;
  pp.hDeviceWindow = hwnd;
  pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  hr = IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device);
  if (FAILED(hr)) {
    printf("FAIL: CreateDevice returned 0x%08lx\n", (unsigned long)hr);
    return 2;
  }
  IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
  IDirect3DDevice9_BeginScene(device);
  clear();
  types();
  events();
  occlusion();
  timestamps();
  IDirect3DDevice9_EndScene(device);
  printf("%d wrong\n", wrong);
  return wrong != 0;
}
