/*
 * d3d9 front end, texture kinds test: volume textures, vertex textures, sRGB reads and writes, and
 * the texture coordinates a shader vertex stage hands the fixed-function pixel stage. Each case
 * draws a quad through its own 64x64 tile of a 256x256 back buffer, then one GetRenderTargetData
 * read checks a pixel or two per tile. Shaders are assembled at run time with d3dcompiler_47's
 * D3DAssemble, as in d3d9_shaders.c.
 *
 *   row 0: ps_2_0 texld of a 2x2x2 volume at w 0.25 and 0.75, the fixed-function pixel stage
 *          sampling it, a volume filled by UpdateTexture from system memory
 *   row 1: vs_3_0 texldl colour from a vertex texture, a vertex texture (R32F) scaling the quad
 *   row 2: D3DSAMP_SRGBTEXTURE read, D3DRS_SRGBWRITEENABLE write, both together
 *   row 3: shader vertex stage into fixed-function stage 0 with TEXCOORDINDEX 1: stage 0 reads oT0;
 *          a layout whose second stream has no buffer, which reads as zeros
 *
 * A dynamic L8, A8L8 and A4L4 texture, which only the GPU holds until the first lock, is also locked
 * without D3DLOCK_DISCARD, then read back after UpdateTexture filled it.
 *
 * Build and run like d3d9_triangle.c:
 *   x86_64-w64-mingw32-gcc -O1 -o d3d9_textures64.exe d3d9_textures.c -ld3d9 -lgdi32
 *
 * Exit code 0 when every tile matches, 1 when a pixel is wrong, 2 when a call fails.
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>

#define SIZE 256
#define TILE 64
#define CLEAR_COLOR 0xff202020u

struct vertex {
  float x, y, z, w;
  DWORD color;
  float u, v;
};

struct tl_vertex {
  float x, y, z, rhw;
  DWORD color;
  float u, v;
};

#define TL_FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)

typedef HRESULT(WINAPI *assemble_fn)(const void *data, SIZE_T size, const char *filename, const void *defines,
                                     void *include, UINT flags, ID3DBlob **shader, ID3DBlob **errors);

static IDirect3DDevice9 *device;
static IDirect3DVertexDeclaration9 *decl;
static assemble_fn assemble;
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

static ID3DBlob *
assemble_source(const char *source) {
  ID3DBlob *code = NULL, *errors = NULL;
  HRESULT hr = assemble(source, strlen(source), NULL, NULL, NULL, 0, &code, &errors);
  if (FAILED(hr)) {
    printf("FAIL: D3DAssemble returned 0x%08lx: %s\n", (unsigned long)hr,
           errors ? (const char *)ID3D10Blob_GetBufferPointer(errors) : "");
    failed_calls++;
  }
  if (errors)
    ID3D10Blob_Release(errors);
  return SUCCEEDED(hr) ? code : NULL;
}

static IDirect3DVertexShader9 *
vertex_shader(const char *source) {
  IDirect3DVertexShader9 *shader = NULL;
  ID3DBlob *code = assemble_source(source);
  if (!code)
    return NULL;
  check(IDirect3DDevice9_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(code), &shader),
        "CreateVertexShader");
  ID3D10Blob_Release(code);
  return shader;
}

static IDirect3DPixelShader9 *
pixel_shader(const char *source) {
  IDirect3DPixelShader9 *shader = NULL;
  ID3DBlob *code = assemble_source(source);
  if (!code)
    return NULL;
  check(IDirect3DDevice9_CreatePixelShader(device, ID3D10Blob_GetBufferPointer(code), &shader),
        "CreatePixelShader");
  ID3D10Blob_Release(code);
  return shader;
}

/* Binds both shaders (either may be NULL for fixed function) and releases them. */
static void
use_shaders(IDirect3DVertexShader9 *vs, IDirect3DPixelShader9 *ps) {
  IDirect3DDevice9_SetVertexShader(device, vs);
  IDirect3DDevice9_SetPixelShader(device, ps);
  if (vs)
    IDirect3DVertexShader9_Release(vs);
  if (ps)
    IDirect3DPixelShader9_Release(ps);
}

/* A clip-space quad drawn through a viewport over tile (tx, ty). */
static void
draw_tile(int tx, int ty, DWORD color) {
  D3DVIEWPORT9 vp = {tx * TILE, ty * TILE, TILE, TILE, 0.0f, 1.0f};
  struct vertex quad[4] = {
      {-1.0f, 1.0f, 0.5f, 1.0f, color, 0.0f, 0.0f},
      {1.0f, 1.0f, 0.5f, 1.0f, color, 1.0f, 0.0f},
      {-1.0f, -1.0f, 0.5f, 1.0f, color, 0.0f, 1.0f},
      {1.0f, -1.0f, 0.5f, 1.0f, color, 1.0f, 1.0f},
  };
  IDirect3DDevice9_SetViewport(device, &vp);
  IDirect3DDevice9_SetVertexDeclaration(device, decl);
  check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0])), "DrawPrimitiveUP");
}

/* A pre-transformed quad over tile (tx, ty), for the fixed-function vertex stage. */
static void
draw_tile_tl(int tx, int ty, DWORD color) {
  D3DVIEWPORT9 full = {0, 0, SIZE, SIZE, 0.0f, 1.0f};
  float x0 = tx * TILE, y0 = ty * TILE, x1 = x0 + TILE, y1 = y0 + TILE;
  struct tl_vertex quad[4] = {
      {x0, y0, 0.5f, 1.0f, color, 0.0f, 0.0f},
      {x1, y0, 0.5f, 1.0f, color, 1.0f, 0.0f},
      {x0, y1, 0.5f, 1.0f, color, 0.0f, 1.0f},
      {x1, y1, 0.5f, 1.0f, color, 1.0f, 1.0f},
  };
  IDirect3DDevice9_SetViewport(device, &full);
  IDirect3DDevice9_SetFVF(device, TL_FVF);
  check(IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0])), "DrawPrimitiveUP");
}

static IDirect3DTexture9 *
make_texture(UINT w, UINT h, const DWORD *texels) {
  IDirect3DTexture9 *texture = NULL;
  D3DLOCKED_RECT locked;
  UINT y;
  if (!check(IDirect3DDevice9_CreateTexture(device, w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, NULL),
             "CreateTexture"))
    return NULL;
  if (!check(IDirect3DTexture9_LockRect(texture, 0, &locked, NULL, 0), "LockRect (texture)"))
    return texture;
  for (y = 0; y < h; y++)
    memcpy((BYTE *)locked.pBits + y * locked.Pitch, texels + y * w, w * 4);
  IDirect3DTexture9_UnlockRect(texture, 0);
  return texture;
}

/* Binds a texture to a sampler (pixel 0-15 or D3DVERTEXTEXTURESAMPLER0-3) with point filtering. */
static void
bind_sampler(DWORD sampler, void *texture) {
  IDirect3DDevice9_SetTexture(device, sampler, (IDirect3DBaseTexture9 *)texture);
  IDirect3DDevice9_SetSamplerState(device, sampler, D3DSAMP_MINFILTER, D3DTEXF_POINT);
  IDirect3DDevice9_SetSamplerState(device, sampler, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
  IDirect3DDevice9_SetSamplerState(device, sampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
}


/* The texels of a 4x2 `format` texture filled by UpdateTexture must come back from a plain lock. */
static int
luminance_lock(D3DFORMAT format, unsigned texel_bytes, const char *name) {
  IDirect3DTexture9 *gpu = NULL, *sys = NULL;
  D3DLOCKED_RECT locked;
  unsigned x, y, row = 4 * texel_bytes;
  int ok = 0;

  if (!check(IDirect3DDevice9_CreateTexture(device, 4, 2, 1, D3DUSAGE_DYNAMIC, format, D3DPOOL_DEFAULT, &gpu, NULL),
             "CreateTexture (dynamic luminance)") ||
      !check(IDirect3DDevice9_CreateTexture(device, 4, 2, 1, 0, format, D3DPOOL_SYSTEMMEM, &sys, NULL),
             "CreateTexture (luminance in system memory)"))
    goto done;
  if (!check(IDirect3DTexture9_LockRect(gpu, 0, &locked, NULL, 0), "LockRect (dynamic luminance)"))
    goto done;
  IDirect3DTexture9_UnlockRect(gpu, 0);
  if (!check(IDirect3DTexture9_LockRect(sys, 0, &locked, NULL, 0), "LockRect (luminance in system memory)"))
    goto done;
  for (y = 0; y < 2; y++)
    for (x = 0; x < row; x++)
      ((BYTE *)locked.pBits)[y * locked.Pitch + x] = (BYTE)(0x1b + 0x25 * (y * row + x));
  IDirect3DTexture9_UnlockRect(sys, 0);
  if (!check(IDirect3DDevice9_UpdateTexture(device, (IDirect3DBaseTexture9 *)sys, (IDirect3DBaseTexture9 *)gpu),
             "UpdateTexture (luminance)") ||
      !check(IDirect3DTexture9_LockRect(gpu, 0, &locked, NULL, D3DLOCK_READONLY), "LockRect (luminance read)"))
    goto done;
  ok = 1;
  for (y = 0; y < 2; y++)
    for (x = 0; x < row; x++)
      ok = ok && ((BYTE *)locked.pBits)[y * locked.Pitch + x] == (BYTE)(0x1b + 0x25 * (y * row + x));
  IDirect3DTexture9_UnlockRect(gpu, 0);
  printf("%s read back: %s\n", name, ok ? "ok" : "MISMATCH");
done:
  if (gpu)
    IDirect3DTexture9_Release(gpu);
  if (sys)
    IDirect3DTexture9_Release(sys);
  return ok;
}

/* A 2x2xdepth A8R8G8B8 volume in `pool`, filled through LockBox with texels[z][y][x]. */
static IDirect3DVolumeTexture9 *
make_volume(UINT depth, D3DPOOL pool, const DWORD *texels) {
  IDirect3DVolumeTexture9 *volume = NULL;
  D3DLOCKED_BOX locked;
  UINT y, z;
  if (!check(IDirect3DDevice9_CreateVolumeTexture(device, 2, 2, depth, 1, 0, D3DFMT_A8R8G8B8, pool, &volume, NULL),
             "CreateVolumeTexture"))
    return NULL;
  if (!check(IDirect3DVolumeTexture9_LockBox(volume, 0, &locked, NULL, 0), "LockBox"))
    return volume;
  for (z = 0; z < depth; z++)
    for (y = 0; y < 2; y++)
      memcpy((BYTE *)locked.pBits + z * locked.SlicePitch + y * locked.RowPitch, texels + (z * 2 + y) * 2, 8);
  IDirect3DVolumeTexture9_UnlockBox(volume, 0);
  return volume;
}

/* vs_2_0 passing position and colour, with oT0 = (u, v, c1.z, 1): c1.z picks the volume slice. */
static const char vs_volume[] = "vs_2_0\n"
                                "dcl_position v0\n"
                                "dcl_color v1\n"
                                "dcl_texcoord v2\n"
                                "mov oPos, v0\n"
                                "mov oD0, v1\n"
                                "mov oT0, c1\n"
                                "mov oT0.xy, v2\n";

static const char ps_volume[] = "ps_2_0\n"
                                "dcl t0.xyz\n"
                                "dcl_volume s0\n"
                                "texld r0, t0, s0\n"
                                "mov oC0, r0\n";

/* A quad over tile (tx, ty) from a vertex buffer, with a layout whose colour comes from stream 1, left
   without a buffer: c0 plus that colour. */
static void
draw_tile_empty_stream(int tx, int ty) {
  static const D3DVERTEXELEMENT9 elements[] = {
      {0, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0},
      {1, 4, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0},
      D3DDECL_END(),
  };
  static const float corners[4][4] = {{-1, 1, 0.5f, 1}, {1, 1, 0.5f, 1}, {-1, -1, 0.5f, 1}, {1, -1, 0.5f, 1}};
  const float green[4] = {0, 1, 0, 0};
  D3DVIEWPORT9 vp = {tx * TILE, ty * TILE, TILE, TILE, 0.0f, 1.0f};
  IDirect3DVertexDeclaration9 *layout = NULL;
  IDirect3DVertexBuffer9 *buffer = NULL;
  void *data;
  if (!check(IDirect3DDevice9_CreateVertexDeclaration(device, elements, &layout), "CreateVertexDeclaration (2 streams)") ||
      !check(IDirect3DDevice9_CreateVertexBuffer(device, sizeof(corners), 0, 0, D3DPOOL_MANAGED, &buffer, NULL),
             "CreateVertexBuffer") ||
      !check(IDirect3DVertexBuffer9_Lock(buffer, 0, 0, &data, 0), "Lock"))
    goto done;
  memcpy(data, corners, sizeof(corners));
  IDirect3DVertexBuffer9_Unlock(buffer);
  use_shaders(vertex_shader("vs_3_0\n"
                            "dcl_position v0\n"
                            "dcl_color v1\n"
                            "dcl_position o0\n"
                            "dcl_color o1\n"
                            "mov o0, v0\n"
                            "add o1, c0, v1\n"),
              pixel_shader("ps_3_0\n"
                           "dcl_color v0\n"
                           "mov oC0, v0\n"));
  IDirect3DDevice9_SetVertexShaderConstantF(device, 0, green, 1);
  IDirect3DDevice9_SetViewport(device, &vp);
  IDirect3DDevice9_SetVertexDeclaration(device, layout);
  IDirect3DDevice9_SetStreamSource(device, 0, buffer, 0, sizeof(corners[0]));
  check(IDirect3DDevice9_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, 0, 2), "DrawPrimitive (empty stream)");
  IDirect3DDevice9_SetStreamSource(device, 0, NULL, 0, 0);
done:
  if (buffer)
    IDirect3DVertexBuffer9_Release(buffer);
  if (layout)
    IDirect3DVertexDeclaration9_Release(layout);
}

static void
set_slice(float w) {
  const float c1[4] = {0, 0, w, 1};
  IDirect3DDevice9_SetVertexShaderConstantF(device, 1, c1, 1);
}

static void
stage0(DWORD op, DWORD arg1) {
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, op);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, arg1);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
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

static const char *
format_result(IDirect3D9 *d3d, DWORD usage, D3DRESOURCETYPE type, D3DFORMAT format) {
  return SUCCEEDED(IDirect3D9_CheckDeviceFormat(d3d, 0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, usage, type, format))
             ? "yes"
             : "no";
}

int
main(void) {
  static const D3DVERTEXELEMENT9 elements[] = {
      {0, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0},
      {0, 16, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0},
      {0, 20, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0},
      D3DDECL_END(),
  };
  /* slice 0: red, green / blue, white; slice 1: yellow, cyan / magenta, black */
  static const DWORD volume_texels[8] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff,
                                         0xffffff00, 0xff00ffff, 0xffff00ff, 0xff000000};
  static const DWORD grey_slices[8] = {0xff404040, 0xff404040, 0xff404040, 0xff404040,
                                       0xffc0c0c0, 0xffc0c0c0, 0xffc0c0c0, 0xffc0c0c0};
  WNDCLASSA wc = {0};
  RECT rect = {0, 0, SIZE, SIZE};
  HWND hwnd;
  HMODULE compiler;
  IDirect3D9 *d3d;
  D3DPRESENT_PARAMETERS pp = {0};
  IDirect3DSurface9 *backbuffer = NULL, *sysmem = NULL;
  IDirect3DTexture9 *quad_tex = NULL, *srgb_grey = NULL, *half_r32f = NULL;
  IDirect3DVolumeTexture9 *volume = NULL, *volume_sys = NULL, *volume_gpu = NULL;
  D3DLOCKED_RECT locked;
  int ok = 1;
  unsigned i;

  setvbuf(stdout, NULL, _IONBF, 0);
  compiler = LoadLibraryA("d3dcompiler_47.dll");
  assemble = compiler ? (assemble_fn)(void *)GetProcAddress(compiler, "D3DAssemble") : NULL;
  if (!assemble) {
    printf("FAIL: no D3DAssemble in d3dcompiler_47.dll\n");
    return 2;
  }

  wc.lpfnWndProc = DefWindowProcA;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.lpszClassName = "d3d9_textures";
  RegisterClassA(&wc);
  AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
  hwnd = CreateWindowA("d3d9_textures", "d3d9 textures", WS_OVERLAPPEDWINDOW, 100, 100, rect.right - rect.left,
                       rect.bottom - rect.top, NULL, NULL, wc.hInstance, NULL);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  pump();

  d3d = Direct3DCreate9(D3D_SDK_VERSION);
  if (!d3d) {
    printf("FAIL: Direct3DCreate9 returned NULL\n");
    return 2;
  }
  printf("formats: volume A8R8G8B8 %s, vertex texture R32F %s, sRGB read A8R8G8B8 %s, sRGB write X8R8G8B8 %s\n",
         format_result(d3d, 0, D3DRTYPE_VOLUMETEXTURE, D3DFMT_A8R8G8B8),
         format_result(d3d, D3DUSAGE_QUERY_VERTEXTEXTURE, D3DRTYPE_TEXTURE, D3DFMT_R32F),
         format_result(d3d, D3DUSAGE_QUERY_SRGBREAD, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8),
         format_result(d3d, D3DUSAGE_QUERY_SRGBWRITE | D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, D3DFMT_X8R8G8B8));

  pp.Windowed = TRUE;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferWidth = SIZE;
  pp.BackBufferHeight = SIZE;
  pp.BackBufferCount = 1;
  pp.hDeviceWindow = hwnd;
  pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  if (!check(IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device),
             "CreateDevice"))
    goto out;
  check(IDirect3DDevice9_CreateVertexDeclaration(device, elements, &decl), "CreateVertexDeclaration");

  {
    DWORD quadrants[4] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff};
    DWORD grey = 0xff808080;
    quad_tex = make_texture(2, 2, quadrants);
    srgb_grey = make_texture(1, 1, &grey);
  }
  volume = make_volume(2, D3DPOOL_MANAGED, volume_texels);
  volume_sys = make_volume(2, D3DPOOL_SYSTEMMEM, grey_slices);
  check(IDirect3DDevice9_CreateVolumeTexture(device, 2, 2, 2, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &volume_gpu, NULL),
        "CreateVolumeTexture (default)");
  if (volume_sys && volume_gpu)
    check(IDirect3DDevice9_UpdateTexture(device, (IDirect3DBaseTexture9 *)volume_sys,
                                         (IDirect3DBaseTexture9 *)volume_gpu),
          "UpdateTexture (volume)");
  if (check(IDirect3DDevice9_CreateTexture(device, 1, 1, 1, 0, D3DFMT_R32F, D3DPOOL_MANAGED, &half_r32f, NULL),
            "CreateTexture (R32F)") &&
      check(IDirect3DTexture9_LockRect(half_r32f, 0, &locked, NULL, 0), "LockRect (R32F)")) {
    *(float *)locked.pBits = 0.5f;
    IDirect3DTexture9_UnlockRect(half_r32f, 0);
  }

  check(IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, CLEAR_COLOR, 1.0f, 0), "Clear");
  check(IDirect3DDevice9_BeginScene(device), "BeginScene");
  IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, D3DZB_FALSE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);

  /* (0,0) and (1,0): ps_2_0 texld of the volume, slice 0 then slice 1 */
  use_shaders(vertex_shader(vs_volume), pixel_shader(ps_volume));
  bind_sampler(0, volume);
  set_slice(0.25f);
  draw_tile(0, 0, 0xffffffff);
  set_slice(0.75f);
  draw_tile(1, 0, 0xffffffff);

  /* (2,0) the fixed-function pixel stage sampling the volume with a shader's xyz coordinate */
  use_shaders(vertex_shader(vs_volume), NULL);
  stage0(D3DTOP_SELECTARG1, D3DTA_TEXTURE);
  set_slice(0.75f);
  draw_tile(2, 0, 0xffffffff);

  /* (3,0) a default-pool volume filled by UpdateTexture, slice 1 */
  use_shaders(vertex_shader(vs_volume), pixel_shader(ps_volume));
  bind_sampler(0, volume_gpu);
  set_slice(0.75f);
  draw_tile(3, 0, 0xffffffff);
  IDirect3DDevice9_SetTexture(device, 0, NULL);

  /* (0,1) vs_3_0 texldl at (0.75, 0.25) of a vertex texture: green */
  {
    const float at[4] = {0.75f, 0.25f, 0, 0};
    use_shaders(vertex_shader("vs_3_0\n"
                              "dcl_position v0\n"
                              "dcl_2d s0\n"
                              "dcl_position o0\n"
                              "dcl_color o1\n"
                              "mov o0, v0\n"
                              "texldl r0, c0, s0\n"
                              "mov o1, r0\n"),
                pixel_shader("ps_3_0\n"
                             "dcl_color v0\n"
                             "mov oC0, v0\n"));
    IDirect3DDevice9_SetVertexShaderConstantF(device, 0, at, 1);
    bind_sampler(D3DVERTEXTEXTURESAMPLER0, quad_tex);
    draw_tile(0, 1, 0xff000000);
  }

  /* (1,1) an R32F vertex texture holding 0.5 halves the quad */
  use_shaders(vertex_shader("vs_3_0\n"
                            "def c1, 0, 0, 0, 0\n"
                            "def c2, 1, 1, 1, 1\n"
                            "dcl_position v0\n"
                            "dcl_2d s0\n"
                            "dcl_position o0\n"
                            "dcl_color o1\n"
                            "texldl r0, c1, s0\n"
                            "mov r1, v0\n"
                            "mul r1.xy, v0, r0.x\n"
                            "mov o0, r1\n"
                            "mov o1, c2\n"),
              pixel_shader("ps_3_0\n"
                           "dcl_color v0\n"
                           "mov oC0, v0\n"));
  bind_sampler(D3DVERTEXTEXTURESAMPLER0, half_r32f);
  draw_tile(1, 1, 0xff000000);
  IDirect3DDevice9_SetTexture(device, D3DVERTEXTEXTURESAMPLER0, NULL);

  /* (0,2) sRGB read: texel 0x80 decodes to 0x37 */
  use_shaders(NULL, NULL);
  stage0(D3DTOP_SELECTARG1, D3DTA_TEXTURE);
  bind_sampler(0, srgb_grey);
  IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_SRGBTEXTURE, TRUE);
  draw_tile_tl(0, 2, 0xffffffff);

  /* (2,2) sRGB read and write: 0x80 back to 0x80 */
  IDirect3DDevice9_SetRenderState(device, D3DRS_SRGBWRITEENABLE, TRUE);
  draw_tile_tl(2, 2, 0xffffffff);
  IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_SRGBTEXTURE, FALSE);
  IDirect3DDevice9_SetTexture(device, 0, NULL);

  /* (1,2) sRGB write: diffuse 0x37 encodes to 0x80 */
  stage0(D3DTOP_SELECTARG1, D3DTA_DIFFUSE);
  draw_tile_tl(1, 2, 0xff373737);
  IDirect3DDevice9_SetRenderState(device, D3DRS_SRGBWRITEENABLE, FALSE);

  draw_tile_empty_stream(1, 3);

  /* (0,3) a shader vertex stage writes oT0 at red and oT1 at green; stage 0 with TEXCOORDINDEX 1
     still reads oT0, as D3D9 defines it for vertex shaders */
  use_shaders(vertex_shader("vs_2_0\n"
                            "def c0, 0.25, 0.25, 0, 1\n"
                            "def c1, 0.75, 0.25, 0, 1\n"
                            "dcl_position v0\n"
                            "mov oPos, v0\n"
                            "mov oD0, c0.w\n"
                            "mov oT0, c0\n"
                            "mov oT1, c1\n"),
              NULL);
  stage0(D3DTOP_SELECTARG1, D3DTA_TEXTURE);
  bind_sampler(0, quad_tex);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_TEXCOORDINDEX, 1);
  draw_tile(0, 3, 0xffffffff);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_TEXCOORDINDEX, 0);
  IDirect3DDevice9_SetTexture(device, 0, NULL);

  use_shaders(NULL, NULL);
  check(IDirect3DDevice9_EndScene(device), "EndScene");

  check(IDirect3DDevice9_GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &backbuffer), "GetBackBuffer");
  if (backbuffer &&
      check(IDirect3DDevice9_CreateOffscreenPlainSurface(device, SIZE, SIZE, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sysmem,
                                                         NULL),
            "CreateOffscreenPlainSurface (read)") &&
      check(IDirect3DDevice9_GetRenderTargetData(device, backbuffer, sysmem), "GetRenderTargetData") &&
      check(IDirect3DSurface9_LockRect(sysmem, &locked, NULL, D3DLOCK_READONLY), "LockRect (read)")) {
    const struct expect expects[] = {
        {"volume w0.25 red", 16, 16, 0xff0000, 0},
        {"volume w0.25 white", 48, 48, 0xffffff, 0},
        {"volume w0.75 yellow", TILE + 16, 16, 0xffff00, 0},
        {"volume w0.75 magenta", TILE + 16, 48, 0xff00ff, 0},
        {"ff volume cyan", 2 * TILE + 48, 16, 0x00ffff, 0},
        {"UpdateTexture volume", 3 * TILE + 32, 32, 0xc0c0c0, 0},
        {"vertex texture", 32, TILE + 32, 0x00ff00, 0},
        {"r32f vertex centre", TILE + 32, TILE + 32, 0xffffff, 0},
        {"r32f vertex edge", TILE + 4, TILE + 32, CLEAR_COLOR & 0xffffff, 0},
        {"srgb read", 32, 2 * TILE + 32, 0x373737, 2},
        {"srgb write", TILE + 32, 2 * TILE + 32, 0x808080, 2},
        {"srgb read+write", 2 * TILE + 32, 2 * TILE + 32, 0x808080, 2},
        {"vs into ff tci 1", 32, 3 * TILE + 32, 0xff0000, 0},
        {"empty stream", TILE + 32, 3 * TILE + 32, 0x00ff00, 0},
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
  ok = luminance_lock(D3DFMT_L8, 1, "L8") && ok;
  ok = luminance_lock(D3DFMT_A8L8, 2, "A8L8") && ok;
  ok = luminance_lock(D3DFMT_A4L4, 1, "A4L4") && ok;
  /* a few presents, so the frame probe sees the grid more than once */
  for (i = 0; i < 3; i++) {
    check(IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL), "Present");
    pump();
    Sleep(100);
  }

out:
  if (quad_tex)
    IDirect3DTexture9_Release(quad_tex);
  if (srgb_grey)
    IDirect3DTexture9_Release(srgb_grey);
  if (half_r32f)
    IDirect3DTexture9_Release(half_r32f);
  if (volume)
    IDirect3DVolumeTexture9_Release(volume);
  if (volume_sys)
    IDirect3DVolumeTexture9_Release(volume_sys);
  if (volume_gpu)
    IDirect3DVolumeTexture9_Release(volume_gpu);
  if (decl)
    IDirect3DVertexDeclaration9_Release(decl);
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
