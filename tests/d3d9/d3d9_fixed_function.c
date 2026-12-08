/*
 * d3d9 front end, milestone 2 test: each case draws into its own 64x64 tile of a 256x256 back
 * buffer, then one GetRenderTargetData read checks a pixel or more per tile, and three Presents
 * show the grid (the DXMT frame probe picks it up).
 *
 *   row 0: textured quad (point-filtered 2x2), alpha blend, transformed draw in a viewport,
 *          depth test
 *   row 1: ColorFill + StretchRect same size, StretchRect scaled, UpdateTexture from system
 *          memory, DrawPrimitiveUP fan + state block
 *   row 2: directional light, alpha test, a lock between two draws (tiles 2 and 3)
 *   row 3: DXT1 texture, L8 texture, texture factor with SELECTARG1, scissored Clear
 *
 * Build and run like d3d9_triangle.c:
 *   x86_64-w64-mingw32-gcc -O1 -o d3d9_fixed_function64.exe d3d9_fixed_function.c -ld3d9 -lgdi32
 *
 * Exit code 0 when every tile matches, 1 when a pixel is wrong, 2 when a call fails.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>

#define SIZE 256
#define TILE 64
#define CLEAR_COLOR 0xff202020u

struct tl_vertex {
  float x, y, z, rhw;
  DWORD color;
  float u, v;
};

struct xyz_vertex {
  float x, y, z;
  DWORD color;
};

struct lit_vertex {
  float x, y, z;
  float nx, ny, nz;
};

#define TL_FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)

static IDirect3DDevice9 *device;
static int failed_calls;

static int
check(HRESULT hr, const char *what) {
  if (FAILED(hr)) {
    printf("FAIL: %s returned 0x%08lx\n", what, (unsigned long)hr);
    failed_calls++;
    return 0;
  }
  return 1;
}

/* A screen-space quad over tile (tx, ty), inset by `inset` pixels, at depth z. */
static void
draw_tile_quad(int tx, int ty, int inset, float z, DWORD color) {
  float x0 = tx * TILE + inset, y0 = ty * TILE + inset;
  float x1 = (tx + 1) * TILE - inset, y1 = (ty + 1) * TILE - inset;
  struct tl_vertex quad[4] = {
      {x0, y0, z, 1.0f, color, 0.0f, 0.0f},
      {x1, y0, z, 1.0f, color, 1.0f, 0.0f},
      {x0, y1, z, 1.0f, color, 0.0f, 1.0f},
      {x1, y1, z, 1.0f, color, 1.0f, 1.0f},
  };
  IDirect3DDevice9_SetFVF(device, TL_FVF);
  check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0])), "DrawPrimitiveUP");
}

static IDirect3DTexture9 *
make_texture(UINT w, UINT h, D3DFORMAT format, D3DPOOL pool, const void *pixels, UINT row_bytes, UINT rows) {
  IDirect3DTexture9 *texture = NULL;
  D3DLOCKED_RECT locked;
  UINT y;
  if (!check(IDirect3DDevice9_CreateTexture(device, w, h, 1, 0, format, pool, &texture, NULL), "CreateTexture"))
    return NULL;
  if (!check(IDirect3DTexture9_LockRect(texture, 0, &locked, NULL, 0), "LockRect (texture)"))
    return texture;
  for (y = 0; y < rows; y++)
    memcpy((BYTE *)locked.pBits + y * locked.Pitch, (const BYTE *)pixels + y * row_bytes, row_bytes);
  IDirect3DTexture9_UnlockRect(texture, 0);
  return texture;
}

static void
use_texture(IDirect3DTexture9 *texture) {
  IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)texture);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
  IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
  IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
  IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
}

struct expect {
  const char *what;
  int x, y;
  DWORD rgb;
  int tolerance;
};

static int
channel_close(DWORD a, DWORD b, int shift, int tolerance) {
  return abs((int)((a >> shift) & 0xff) - (int)((b >> shift) & 0xff)) <= tolerance;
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
  WNDCLASSA wc = {0};
  RECT rect = {0, 0, SIZE, SIZE};
  HWND hwnd;
  IDirect3D9 *d3d;
  D3DADAPTER_IDENTIFIER9 id;
  D3DPRESENT_PARAMETERS pp = {0};
  IDirect3DSurface9 *backbuffer = NULL, *sysmem = NULL, *plain = NULL, *small = NULL;
  IDirect3DTexture9 *quad_tex = NULL, *sys_tex = NULL, *gpu_tex = NULL, *alpha_tex = NULL, *lock_tex = NULL,
                    *dxt_tex = NULL, *l8_tex = NULL;
  IDirect3DStateBlock9 *block = NULL;
  D3DLOCKED_RECT locked;
  DWORD value;
  int ok = 1;
  unsigned i;

  setvbuf(stdout, NULL, _IONBF, 0);
  wc.lpfnWndProc = DefWindowProcA;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.lpszClassName = "d3d9_fixed_function";
  RegisterClassA(&wc);
  AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
  hwnd = CreateWindowA("d3d9_fixed_function", "d3d9 fixed function", WS_OVERLAPPEDWINDOW, 100, 100,
                       rect.right - rect.left, rect.bottom - rect.top, NULL, NULL, wc.hInstance, NULL);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  pump();

  d3d = Direct3DCreate9(D3D_SDK_VERSION);
  if (!d3d) {
    printf("FAIL: Direct3DCreate9 returned NULL\n");
    return 2;
  }
  if (SUCCEEDED(IDirect3D9_GetAdapterIdentifier(d3d, 0, 0, &id)))
    printf("adapter: %s (driver %s)\n", id.Description, id.Driver);

  pp.Windowed = TRUE;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferWidth = SIZE;
  pp.BackBufferHeight = SIZE;
  pp.BackBufferCount = 1;
  pp.hDeviceWindow = hwnd;
  pp.EnableAutoDepthStencil = TRUE;
  pp.AutoDepthStencilFormat = D3DFMT_D24S8;
  pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  if (!check(IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device),
             "CreateDevice"))
    goto out;

  check(IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, CLEAR_COLOR, 1.0f, 0), "Clear");
  check(IDirect3DDevice9_BeginScene(device), "BeginScene");
  IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, D3DZB_FALSE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);

  /* (0,0) a 2x2 texture, point-filtered over the tile: four quadrants */
  {
    DWORD texels[4] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff};
    quad_tex = make_texture(2, 2, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, texels, 8, 2);
    use_texture(quad_tex);
    draw_tile_quad(0, 0, 0, 0.5f, 0xffffffff);
    IDirect3DDevice9_SetTexture(device, 0, NULL);
  }

  /* (1,0) half-transparent red over blue */
  draw_tile_quad(1, 0, 0, 0.5f, 0xff0000ff);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, TRUE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
  IDirect3DDevice9_SetRenderState(device, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
  draw_tile_quad(1, 0, 0, 0.5f, 0x80ff0000);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, FALSE);

  /* (2,0) a transformed quad filling clip space, drawn through a viewport 8 pixels inside the tile */
  {
    D3DVIEWPORT9 vp = {2 * TILE + 8, 8, TILE - 16, TILE - 16, 0.0f, 1.0f}, full = {0, 0, SIZE, SIZE, 0.0f, 1.0f};
    D3DMATRIX identity = {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}};
    struct xyz_vertex quad[4] = {
        {-1.0f, 1.0f, 0.5f, 0xff00c000},
        {1.0f, 1.0f, 0.5f, 0xff00c000},
        {-1.0f, -1.0f, 0.5f, 0xff00c000},
        {1.0f, -1.0f, 0.5f, 0xff00c000},
    };
    IDirect3DDevice9_SetTransform(device, D3DTS_WORLD, &identity);
    IDirect3DDevice9_SetTransform(device, D3DTS_VIEW, &identity);
    IDirect3DDevice9_SetTransform(device, D3DTS_PROJECTION, &identity);
    IDirect3DDevice9_SetViewport(device, &vp);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZ | D3DFVF_DIFFUSE);
    check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0])), "DrawPrimitiveUP");
    IDirect3DDevice9_SetViewport(device, &full);
  }

  /* (3,0) depth: near red, then far green (rejected), then nearer yellow on the left half */
  IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, D3DZB_TRUE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ZWRITEENABLE, TRUE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
  draw_tile_quad(3, 0, 0, 0.2f, 0xffff0000);
  draw_tile_quad(3, 0, 0, 0.8f, 0xff00ff00);
  {
    struct tl_vertex half[4] = {
        {3 * TILE, 0, 0.1f, 1.0f, 0xffffff00, 0, 0},
        {3 * TILE + TILE / 2, 0, 0.1f, 1.0f, 0xffffff00, 0, 0},
        {3 * TILE, TILE, 0.1f, 1.0f, 0xffffff00, 0, 0},
        {3 * TILE + TILE / 2, TILE, 0.1f, 1.0f, 0xffffff00, 0, 0},
    };
    check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, half, sizeof(half[0])), "DrawPrimitiveUP");
  }
  IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, D3DZB_FALSE);

  /* (0,1) ColorFill then a same-size StretchRect; (1,1) a scaled one */
  check(IDirect3DDevice9_GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &backbuffer), "GetBackBuffer");
  if (check(IDirect3DDevice9_CreateOffscreenPlainSurface(device, TILE, TILE, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &plain,
                                                         NULL),
            "CreateOffscreenPlainSurface")) {
    RECT dst = {0, TILE, TILE, 2 * TILE};
    check(IDirect3DDevice9_ColorFill(device, plain, NULL, 0xff00ffff), "ColorFill");
    check(IDirect3DDevice9_StretchRect(device, plain, NULL, backbuffer, &dst, D3DTEXF_NONE), "StretchRect");
  }
  if (check(IDirect3DDevice9_CreateOffscreenPlainSurface(device, 16, 16, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &small,
                                                         NULL),
            "CreateOffscreenPlainSurface (small)")) {
    RECT dst = {TILE, TILE, 2 * TILE, 2 * TILE};
    check(IDirect3DDevice9_ColorFill(device, small, NULL, 0xffff00ff), "ColorFill (small)");
    check(IDirect3DDevice9_StretchRect(device, small, NULL, backbuffer, &dst, D3DTEXF_LINEAR), "StretchRect (scaled)");
  }

  /* (2,1) UpdateTexture from a system-memory texture */
  {
    static DWORD orange[16 * 16];
    for (i = 0; i < 16 * 16; i++)
      orange[i] = 0xffff8000;
    sys_tex = make_texture(16, 16, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, orange, 64, 16);
    check(IDirect3DDevice9_CreateTexture(device, 16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &gpu_tex, NULL),
          "CreateTexture (default)");
    if (sys_tex && gpu_tex) {
      check(IDirect3DDevice9_UpdateTexture(device, (IDirect3DBaseTexture9 *)sys_tex, (IDirect3DBaseTexture9 *)gpu_tex),
            "UpdateTexture");
      use_texture(gpu_tex);
      draw_tile_quad(2, 1, 0, 0.5f, 0xffffffff);
      IDirect3DDevice9_SetTexture(device, 0, NULL);
    }
  }

  /* (3,1) a triangle fan from user memory, inside a state block's capture and apply */
  check(IDirect3DDevice9_CreateStateBlock(device, D3DSBT_ALL, &block), "CreateStateBlock");
  IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_CW);
  {
    float cx = 3 * TILE + TILE / 2, cy = TILE + TILE / 2;
    struct tl_vertex fan[6] = {
        {cx, cy, 0.5f, 1.0f, 0xff8000ff, 0, 0},
        {cx - 30, cy - 30, 0.5f, 1.0f, 0xff8000ff, 0, 0},
        {cx + 30, cy - 30, 0.5f, 1.0f, 0xff8000ff, 0, 0},
        {cx + 30, cy + 30, 0.5f, 1.0f, 0xff8000ff, 0, 0},
        {cx - 30, cy + 30, 0.5f, 1.0f, 0xff8000ff, 0, 0},
        {cx - 30, cy - 30, 0.5f, 1.0f, 0xff8000ff, 0, 0},
    };
    /* clockwise on screen, so CULL_CW drops it */
    IDirect3DDevice9_SetFVF(device, TL_FVF);
    check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLEFAN, 4, fan, sizeof(fan[0])), "DrawPrimitiveUP fan");
    if (block)
      check(IDirect3DStateBlock9_Apply(block), "StateBlock Apply");
    IDirect3DDevice9_GetRenderState(device, D3DRS_CULLMODE, &value);
    printf("cull mode after Apply: %lu expected %d %s\n", (unsigned long)value, D3DCULL_NONE,
           value == D3DCULL_NONE ? "ok" : "MISMATCH");
    ok = ok && value == D3DCULL_NONE;
    IDirect3DDevice9_SetFVF(device, TL_FVF);
    check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLEFAN, 4, fan, sizeof(fan[0])), "DrawPrimitiveUP fan");
  }

  /* (0,2) a directional light straight onto a quad facing it */
  {
    D3DLIGHT9 light = {0};
    D3DMATERIAL9 material = {0};
    D3DVIEWPORT9 vp = {0, 2 * TILE, TILE, TILE, 0.0f, 1.0f}, full = {0, 0, SIZE, SIZE, 0.0f, 1.0f};
    struct lit_vertex quad[4] = {
        {-1.0f, 1.0f, 0.5f, 0, 0, -1},
        {1.0f, 1.0f, 0.5f, 0, 0, -1},
        {-1.0f, -1.0f, 0.5f, 0, 0, -1},
        {1.0f, -1.0f, 0.5f, 0, 0, -1},
    };
    light.Type = D3DLIGHT_DIRECTIONAL;
    light.Diffuse.r = 0.0f;
    light.Diffuse.g = 1.0f;
    light.Diffuse.b = 0.5f;
    light.Direction.z = 1.0f;
    material.Diffuse.r = material.Diffuse.g = material.Diffuse.b = material.Diffuse.a = 1.0f;
    IDirect3DDevice9_SetLight(device, 0, &light);
    IDirect3DDevice9_LightEnable(device, 0, TRUE);
    IDirect3DDevice9_SetMaterial(device, &material);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, TRUE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_AMBIENT, 0);
    IDirect3DDevice9_SetViewport(device, &vp);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZ | D3DFVF_NORMAL);
    check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0])), "DrawPrimitiveUP lit");
    IDirect3DDevice9_SetViewport(device, &full);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
  }

  /* (1,2) alpha test drops the transparent left texel */
  {
    DWORD texels[2] = {0x00ffffff, 0xffffffff};
    alpha_tex = make_texture(2, 1, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, texels, 8, 1);
    use_texture(alpha_tex);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHATESTENABLE, TRUE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAREF, 0x80);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    draw_tile_quad(1, 2, 0, 0.5f, 0xffffffff);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHATESTENABLE, FALSE);
  }

  /* (2,2) and (3,2): draw, lock and change the texture, draw again */
  {
    DWORD red = 0xffff0000;
    lock_tex = make_texture(1, 1, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &red, 4, 1);
    use_texture(lock_tex);
    draw_tile_quad(2, 2, 0, 0.5f, 0xffffffff);
    if (lock_tex && check(IDirect3DTexture9_LockRect(lock_tex, 0, &locked, NULL, 0), "LockRect (between draws)")) {
      *(DWORD *)locked.pBits = 0xff0040ff;
      IDirect3DTexture9_UnlockRect(lock_tex, 0);
    }
    draw_tile_quad(3, 2, 0, 0.5f, 0xffffffff);
  }

  /* (0,3) DXT1: one 4x4 block, both endpoints 565 teal */
  {
    WORD block_data[4] = {0x0410 | 0x001f, 0x0410 | 0x001f, 0, 0};
    dxt_tex = make_texture(4, 4, D3DFMT_DXT1, D3DPOOL_MANAGED, block_data, 8, 1);
    use_texture(dxt_tex);
    draw_tile_quad(0, 3, 0, 0.5f, 0xffffffff);
  }

  /* (1,3) L8 gray */
  {
    BYTE gray[4] = {0x60, 0x60, 0x60, 0x60};
    l8_tex = make_texture(2, 2, D3DFMT_L8, D3DPOOL_MANAGED, gray, 2, 2);
    use_texture(l8_tex);
    draw_tile_quad(1, 3, 0, 0.5f, 0xffffffff);
  }
  IDirect3DDevice9_SetTexture(device, 0, NULL);

  /* (2,3) the texture factor through SELECTARG1 */
  IDirect3DDevice9_SetRenderState(device, D3DRS_TEXTUREFACTOR, 0xffc0c000);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TFACTOR);
  draw_tile_quad(2, 3, 0, 0.5f, 0xffffffff);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);

  /* (3,3) Clear limited by the scissor rectangle to the tile's left half */
  {
    RECT scissor = {3 * TILE, 3 * TILE, 3 * TILE + TILE / 2, 4 * TILE};
    IDirect3DDevice9_SetScissorRect(device, &scissor);
    IDirect3DDevice9_SetRenderState(device, D3DRS_SCISSORTESTENABLE, TRUE);
    check(IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xffffffff, 1.0f, 0), "Clear (scissored)");
    IDirect3DDevice9_SetRenderState(device, D3DRS_SCISSORTESTENABLE, FALSE);
  }
  check(IDirect3DDevice9_EndScene(device), "EndScene");

  if (backbuffer &&
      check(IDirect3DDevice9_CreateOffscreenPlainSurface(device, SIZE, SIZE, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sysmem,
                                                         NULL),
            "CreateOffscreenPlainSurface (read)") &&
      check(IDirect3DDevice9_GetRenderTargetData(device, backbuffer, sysmem), "GetRenderTargetData") &&
      check(IDirect3DSurface9_LockRect(sysmem, &locked, NULL, D3DLOCK_READONLY), "LockRect (read)")) {
    const struct expect expects[] = {
        {"texture red", 16, 16, 0xff0000, 0},
        {"texture green", 48, 16, 0x00ff00, 0},
        {"texture blue", 16, 48, 0x0000ff, 0},
        {"texture white", 48, 48, 0xffffff, 0},
        {"alpha blend", TILE + 32, 32, 0x80007f, 2},
        {"viewport transform", 2 * TILE + 32, 32, 0x00c000, 0},
        {"viewport edge", 2 * TILE + 4, 32, CLEAR_COLOR & 0xffffff, 0},
        {"depth near", 3 * TILE + 48, 32, 0xff0000, 0},
        {"depth nearer", 3 * TILE + 16, 32, 0xffff00, 0},
        {"StretchRect", 32, TILE + 32, 0x00ffff, 0},
        {"StretchRect scaled", TILE + 32, TILE + 32, 0xff00ff, 0},
        {"UpdateTexture", 2 * TILE + 32, TILE + 32, 0xff8000, 0},
        {"fan after Apply", 3 * TILE + 32, TILE + 32, 0x8000ff, 0},
        {"directional light", 32, 2 * TILE + 32, 0x00ff80, 1},
        {"alpha test drop", TILE + 16, 2 * TILE + 32, CLEAR_COLOR & 0xffffff, 0},
        {"alpha test keep", TILE + 48, 2 * TILE + 32, 0xffffff, 0},
        {"before lock", 2 * TILE + 32, 2 * TILE + 32, 0xff0000, 0},
        {"after lock", 3 * TILE + 32, 2 * TILE + 32, 0x0040ff, 0},
        {"DXT1", 32, 3 * TILE + 32, 0x0082ff, 2},
        {"L8", TILE + 32, 3 * TILE + 32, 0x606060, 0},
        {"texture factor", 2 * TILE + 32, 3 * TILE + 32, 0xc0c000, 0},
        {"scissored clear", 3 * TILE + 16, 3 * TILE + 32, 0xffffff, 0},
        {"scissor outside", 3 * TILE + 48, 3 * TILE + 32, CLEAR_COLOR & 0xffffff, 0},
    };
    for (i = 0; i < sizeof(expects) / sizeof(expects[0]); i++) {
      const struct expect *e = &expects[i];
      DWORD got = *(const DWORD *)((const BYTE *)locked.pBits + e->y * locked.Pitch + e->x * 4) & 0xffffff;
      int match = channel_close(got, e->rgb, 0, e->tolerance) && channel_close(got, e->rgb, 8, e->tolerance) &&
                  channel_close(got, e->rgb, 16, e->tolerance);
      printf("%-20s (%3d,%3d): 0x%06lx expected 0x%06lx %s\n", e->what, e->x, e->y, (unsigned long)got,
             (unsigned long)e->rgb, match ? "ok" : "MISMATCH");
      ok = ok && match;
    }
    IDirect3DSurface9_UnlockRect(sysmem);
  } else {
    ok = 0;
  }
  /* a few presents, so the frame probe sees the grid more than once */
  for (i = 0; i < 3; i++) {
    check(IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL), "Present");
    pump();
    Sleep(100);
  }

out:
  if (block)
    IDirect3DStateBlock9_Release(block);
  if (quad_tex)
    IDirect3DTexture9_Release(quad_tex);
  if (sys_tex)
    IDirect3DTexture9_Release(sys_tex);
  if (gpu_tex)
    IDirect3DTexture9_Release(gpu_tex);
  if (alpha_tex)
    IDirect3DTexture9_Release(alpha_tex);
  if (lock_tex)
    IDirect3DTexture9_Release(lock_tex);
  if (dxt_tex)
    IDirect3DTexture9_Release(dxt_tex);
  if (l8_tex)
    IDirect3DTexture9_Release(l8_tex);
  if (small)
    IDirect3DSurface9_Release(small);
  if (plain)
    IDirect3DSurface9_Release(plain);
  if (sysmem)
    IDirect3DSurface9_Release(sysmem);
  if (backbuffer)
    IDirect3DSurface9_Release(backbuffer);
  if (device)
    printf("device refs left: %lu\n", (unsigned long)IDirect3DDevice9_Release(device));
  printf("d3d9 refs left: %lu\n", (unsigned long)IDirect3D9_Release(d3d));
  DestroyWindow(hwnd);
  if (failed_calls)
    ok = 0;
  printf("%s\n", ok ? "PASS" : "FAIL");
  return failed_calls ? 2 : ok ? 0 : 1;
}
