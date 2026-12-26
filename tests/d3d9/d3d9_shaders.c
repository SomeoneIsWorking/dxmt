/*
 * d3d9 front end, SM1-3 shader test: each case draws a quad through its own 64x64 tile of a 256x256
 * back buffer, then one GetRenderTargetData read checks a pixel or two per tile. The shaders are
 * assembled at run time with d3dcompiler_47's D3DAssemble; Wine's takes no exponents and no
 * `dcl vPos`, so the sources avoid both.
 *
 *   row 0: vs_1_1 + ps_1_1, vs_2_0 + ps_2_0 texld, vs_3_0 + ps_3_0 rep/if, ps_1_1 tex with _x2
 *   row 1: shader vertex + fixed-function pixel, fixed-function vertex + shader pixel,
 *          relative constant, texkill
 *   row 2: alpha test after a pixel shader, vertex fog from oFog, static bool if, sincos
 *   row 3: ps_1_4 texld, m4x4 from set constants, cmp, ps_3_0 vPos
 *
 * Build and run like d3d9_triangle.c:
 *   x86_64-w64-mingw32-gcc -O1 -o d3d9_shaders64.exe d3d9_shaders.c -ld3d9 -lgdi32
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

/* The right half of tile (tx, ty) with a second texture coordinate of (0.25, 0.75) throughout. */
static void
draw_half_tile_two_coords(int tx, int ty) {
  const D3DVIEWPORT9 full = {0, 0, SIZE, SIZE, 0.0f, 1.0f};
  float x0 = tx * TILE + TILE / 2, y0 = ty * TILE, x1 = x0 + TILE / 2, y1 = y0 + TILE;
  const float quad[4][8] = {
      {x0, y0, 0.5f, 1.0f, 0.0f, 0.0f, 0.25f, 0.75f},
      {x1, y0, 0.5f, 1.0f, 1.0f, 0.0f, 0.25f, 0.75f},
      {x0, y1, 0.5f, 1.0f, 0.0f, 1.0f, 0.25f, 0.75f},
      {x1, y1, 0.5f, 1.0f, 1.0f, 1.0f, 0.25f, 0.75f},
  };
  IDirect3DDevice9_SetViewport(device, &full);
  IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_TEX2);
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

static void
bind_texture(IDirect3DTexture9 *texture) {
  IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)texture);
  IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
  IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
  IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
}

static const char vs_1_1[] = "vs_1_1\n"
                             "dcl_position v0\n"
                             "dcl_color v1\n"
                             "dcl_texcoord v2\n"
                             "mov oPos, v0\n"
                             "mov oD0, v1\n"
                             "mov oT0, v2\n";

static const char vs_2_0[] = "vs_2_0\n"
                             "dcl_position v0\n"
                             "dcl_color v1\n"
                             "dcl_texcoord v2\n"
                             "mov oPos, v0\n"
                             "mov oD0, v1\n"
                             "mov oT0, v2\n";

static const char ps_color[] = "ps_2_0\n"
                               "dcl v0\n"
                               "mov oC0, v0\n";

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
  static const D3DVERTEXELEMENT9 elements[] = {
      {0, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0},
      {0, 16, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0},
      {0, 20, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0},
      D3DDECL_END(),
  };
  WNDCLASSA wc = {0};
  RECT rect = {0, 0, SIZE, SIZE};
  HWND hwnd;
  HMODULE compiler;
  IDirect3D9 *d3d;
  D3DCAPS9 caps;
  D3DPRESENT_PARAMETERS pp = {0};
  IDirect3DSurface9 *backbuffer = NULL, *sysmem = NULL;
  IDirect3DTexture9 *quad_tex = NULL, *grey_tex = NULL, *green_tex = NULL;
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
  wc.lpszClassName = "d3d9_shaders";
  RegisterClassA(&wc);
  AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
  hwnd = CreateWindowA("d3d9_shaders", "d3d9 shaders", WS_OVERLAPPEDWINDOW, 100, 100, rect.right - rect.left,
                       rect.bottom - rect.top, NULL, NULL, wc.hInstance, NULL);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  pump();

  d3d = Direct3DCreate9(D3D_SDK_VERSION);
  if (!d3d) {
    printf("FAIL: Direct3DCreate9 returned NULL\n");
    return 2;
  }
  if (check(IDirect3D9_GetDeviceCaps(d3d, 0, D3DDEVTYPE_HAL, &caps), "GetDeviceCaps"))
    printf("caps: vs %lx ps %lx, %lu vs constants\n", (unsigned long)caps.VertexShaderVersion,
           (unsigned long)caps.PixelShaderVersion, (unsigned long)caps.MaxVertexShaderConst);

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
  check(IDirect3DDevice9_CreateVertexDeclaration(device, elements, &decl), "CreateVertexDeclaration");

  {
    DWORD quadrants[4] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff};
    DWORD grey = 0xff808080, green = 0xff00ff00;
    quad_tex = make_texture(2, 2, quadrants);
    grey_tex = make_texture(1, 1, &grey);
    green_tex = make_texture(1, 1, &green);
  }

  check(IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, CLEAR_COLOR, 1.0f, 0), "Clear");
  check(IDirect3DDevice9_BeginScene(device), "BeginScene");
  IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, D3DZB_FALSE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);

  /* (0,0) vs_1_1 + ps_1_1 passing the vertex colour */
  use_shaders(vertex_shader(vs_1_1), pixel_shader("ps_1_1\nmov r0, v0\n"));
  draw_tile(0, 0, 0xffffff00);

  /* (1,0) ps_2_0 texld of the quadrant texture, red halved by a set constant */
  {
    const float half_red[4] = {0.5f, 1.0f, 1.0f, 1.0f};
    use_shaders(vertex_shader(vs_2_0), pixel_shader("ps_2_0\n"
                                                    "dcl t0.xy\n"
                                                    "dcl_2d s0\n"
                                                    "texld r0, t0, s0\n"
                                                    "mul r0, r0, c0\n"
                                                    "mov oC0, r0\n"));
    IDirect3DDevice9_SetPixelShaderConstantF(device, 0, half_red, 1);
    bind_texture(quad_tex);
    draw_tile(1, 0, 0xffffffff);
  }

  /* (2,0) vs_3_0 + ps_3_0: rep adds green four times, if_gt on the linked colour adds blue */
  use_shaders(vertex_shader("vs_3_0\n"
                            "dcl_position v0\n"
                            "dcl_color v1\n"
                            "dcl_position o0\n"
                            "dcl_color o1\n"
                            "mov o0, v0\n"
                            "mov o1, v1\n"),
              pixel_shader("ps_3_0\n"
                           "defi i0, 4, 0, 0, 0\n"
                           "def c0, 0, 0, 0, 0\n"
                           "def c1, 0, 0.25, 0, 0.25\n"
                           "dcl_color v0\n"
                           "mov r0, c0\n"
                           "rep i0\n"
                           "add r0, r0, c1\n"
                           "endrep\n"
                           "if_gt v0.x, c0.x\n"
                           "add r0.z, r0.z, v0.x\n"
                           "endif\n"
                           "mov oC0, r0\n"));
  draw_tile(2, 0, 0xffff0000);

  /* (3,0) ps_1_1 tex of a grey texel, doubled by _x2 against red */
  use_shaders(vertex_shader(vs_1_1), pixel_shader("ps_1_1\n"
                                                  "tex t0\n"
                                                  "mul_x2 r0, t0, v0\n"));
  bind_texture(grey_tex);
  draw_tile(3, 0, 0xffff0000);

  /* (0,1) shader vertex stage feeding the fixed-function pixel stage (texture times diffuse) */
  use_shaders(vertex_shader(vs_2_0), NULL);
  bind_texture(green_tex);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
  IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
  draw_tile(0, 1, 0xffffffff);
  IDirect3DDevice9_SetTexture(device, 0, NULL);

  /* (1,1) fixed-function vertex stage feeding a pixel shader that swaps red and blue */
  use_shaders(NULL, pixel_shader("ps_2_0\n"
                                 "dcl v0\n"
                                 "mov r0, v0.zyxw\n"
                                 "mov oC0, r0\n"));
  draw_tile_tl(1, 1, 0xff0000ff);

  /* its right half: a shader reading the second coordinate while stage 1 is disabled */
  use_shaders(NULL, pixel_shader("ps_2_0\n"
                                 "def c0, 0, 0, 0, 1\n"
                                 "dcl t1.xy\n"
                                 "mov r0, c0\n"
                                 "mov r0.xy, t1\n"
                                 "mov oC0, r0\n"));
  draw_half_tile_two_coords(1, 1);

  /* (2,1) a relative constant: c1[a0.x] with a0.x = 2 reads c3 */
  {
    const float black[4] = {0, 0, 0, 1}, magenta[4] = {1, 0, 1, 1};
    use_shaders(vertex_shader("vs_2_0\n"
                              "def c0, 2, 0, 0, 0\n"
                              "dcl_position v0\n"
                              "mova a0.x, c0.x\n"
                              "mov oPos, v0\n"
                              "mov oD0, c1[a0.x]\n"),
                pixel_shader(ps_color));
    IDirect3DDevice9_SetVertexShaderConstantF(device, 1, black, 1);
    IDirect3DDevice9_SetVertexShaderConstantF(device, 2, black, 1);
    IDirect3DDevice9_SetVertexShaderConstantF(device, 3, magenta, 1);
    draw_tile(2, 1, 0xff000000);
  }

  /* (3,1) texkill drops the left half */
  use_shaders(vertex_shader(vs_2_0), pixel_shader("ps_2_0\n"
                                                  "def c0, -0.5, 0, 0, 0\n"
                                                  "def c1, 1, 1, 1, 1\n"
                                                  "dcl t0.xy\n"
                                                  "add r0, t0.x, c0.x\n"
                                                  "texkill r0\n"
                                                  "mov oC0, c1\n"));
  draw_tile(3, 1, 0xffffffff);

  /* (0,2) the alpha test drops a pixel shader's alpha 0.25 against 0x80 */
  use_shaders(vertex_shader(vs_2_0), pixel_shader("ps_2_0\n"
                                                  "def c0, 1, 1, 1, 0.25\n"
                                                  "mov oC0, c0\n"));
  IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHATESTENABLE, TRUE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAFUNC, D3DCMP_GREATER);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAREF, 0x80);
  draw_tile(0, 2, 0xffffffff);
  IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHATESTENABLE, FALSE);

  /* (1,2) vertex fog: oFog 0 gives the whole fog colour */
  use_shaders(vertex_shader("vs_2_0\n"
                            "def c0, 0, 0, 0, 0\n"
                            "dcl_position v0\n"
                            "dcl_color v1\n"
                            "mov oPos, v0\n"
                            "mov oD0, v1\n"
                            "mov oFog, c0.x\n"),
              pixel_shader(ps_color));
  IDirect3DDevice9_SetRenderState(device, D3DRS_FOGENABLE, TRUE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_FOGCOLOR, 0xff00ff00);
  IDirect3DDevice9_SetRenderState(device, D3DRS_FOGTABLEMODE, D3DFOG_NONE);
  IDirect3DDevice9_SetRenderState(device, D3DRS_FOGVERTEXMODE, D3DFOG_NONE);
  draw_tile(1, 2, 0xffff0000);
  IDirect3DDevice9_SetRenderState(device, D3DRS_FOGENABLE, FALSE);

  /* (2,2) a static if on b0, set by the application */
  {
    const BOOL on = TRUE;
    use_shaders(vertex_shader("vs_2_0\n"
                              "def c0, 1, 0, 0, 1\n"
                              "def c1, 0, 0, 1, 1\n"
                              "dcl_position v0\n"
                              "mov oPos, v0\n"
                              "mov oD0, c0\n"
                              "if b0\n"
                              "mov oD0, c1\n"
                              "endif\n"),
                pixel_shader(ps_color));
    IDirect3DDevice9_SetVertexShaderConstantB(device, 0, &on, 1);
    draw_tile(2, 2, 0xff000000);
  }

  /* (3,2) sincos of pi/2: sine into red, cosine into green */
  use_shaders(vertex_shader("vs_2_0\n"
                            "def c0, 1.5707964, 0, 0, 1\n"
                            "def c1, -0.0000015500992, -0.000021701389, 0.0026041667, 0.00026041668\n"
                            "def c2, -0.020833334, -0.125, 1, 0.5\n"
                            "dcl_position v0\n"
                            "mov oPos, v0\n"
                            "sincos r0.xy, c0.x, c1, c2\n"
                            "mov r1, c0.yyyw\n"
                            "mov r1.x, r0.y\n"
                            "mov r1.y, r0.x\n"
                            "mov oD0, r1\n"),
              pixel_shader(ps_color));
  draw_tile(3, 2, 0xff000000);

  /* (0,3) ps_1_4 texld of the quadrant texture */
  use_shaders(vertex_shader(vs_2_0), pixel_shader("ps_1_4\n"
                                                  "texld r0, t0\n"
                                                  "mul r0, r0, v0\n"));
  bind_texture(quad_tex);
  draw_tile(0, 3, 0xffffffff);
  IDirect3DDevice9_SetTexture(device, 0, NULL);

  /* (1,3) m4x4 by a matrix from SetVertexShaderConstantF that halves the quad */
  {
    const float half[16] = {0.5f, 0, 0, 0, 0, 0.5f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    use_shaders(vertex_shader("vs_2_0\n"
                              "dcl_position v0\n"
                              "dcl_color v1\n"
                              "m4x4 oPos, v0, c0\n"
                              "mov oD0, v1\n"),
                pixel_shader(ps_color));
    IDirect3DDevice9_SetVertexShaderConstantF(device, 0, half, 4);
    draw_tile(1, 3, 0xffffffff);
  }

  /* (2,3) cmp on u - 0.5: blue left, red right */
  use_shaders(vertex_shader(vs_2_0), pixel_shader("ps_2_0\n"
                                                  "def c0, 0.5, 0, 0, 0\n"
                                                  "def c1, 1, 0, 0, 1\n"
                                                  "def c2, 0, 0, 1, 1\n"
                                                  "dcl t0.xy\n"
                                                  "sub r0, t0.x, c0.x\n"
                                                  "cmp r1, r0, c1, c2\n"
                                                  "mov oC0, r1\n"));
  draw_tile(2, 3, 0xffffffff);

  /* (3,3) ps_3_0 vPos.x / 256 into red: screen position, not the tile's */
  use_shaders(vertex_shader("vs_3_0\n"
                            "dcl_position v0\n"
                            "dcl_position o0\n"
                            "mov o0, v0\n"),
              pixel_shader("ps_3_0\n"
                           "def c0, 0.00390625, 0, 0, 1\n"
                           "mov r0, c0.yyyw\n"
                           "mul r0.x, vPos.x, c0.x\n"
                           "mov oC0, r0\n"));
  draw_tile(3, 3, 0xffffffff);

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
        {"vs1.1 ps1.1", 32, 32, 0xffff00, 0},
        {"ps2.0 texld red", TILE + 16, 16, 0x800000, 1},
        {"ps2.0 texld white", TILE + 48, 48, 0x80ffff, 1},
        {"ps3.0 rep and if", 2 * TILE + 32, 32, 0x00ffff, 0},
        {"ps1.1 tex _x2", 3 * TILE + 32, 32, 0xff0000, 1},
        {"vs into ff ps", 32, TILE + 32, 0x00ff00, 0},
        {"ff vs into ps", TILE + 16, TILE + 32, 0xff0000, 0},
        {"ff vs second coord", TILE + 48, TILE + 32, 0x40bf00, 1},
        {"relative constant", 2 * TILE + 32, TILE + 32, 0xff00ff, 0},
        {"texkill drop", 3 * TILE + 16, TILE + 32, CLEAR_COLOR & 0xffffff, 0},
        {"texkill keep", 3 * TILE + 48, TILE + 32, 0xffffff, 0},
        {"alpha test drop", 32, 2 * TILE + 32, CLEAR_COLOR & 0xffffff, 0},
        {"vertex fog", TILE + 32, 2 * TILE + 32, 0x00ff00, 1},
        {"static if", 2 * TILE + 32, 2 * TILE + 32, 0x0000ff, 0},
        {"sincos", 3 * TILE + 32, 2 * TILE + 32, 0xff0000, 2},
        {"ps1.4 texld", 16, 3 * TILE + 16, 0xff0000, 0},
        {"m4x4 centre", TILE + 32, 3 * TILE + 32, 0xffffff, 0},
        {"m4x4 edge", TILE + 4, 3 * TILE + 32, CLEAR_COLOR & 0xffffff, 0},
        {"cmp left", 2 * TILE + 16, 3 * TILE + 32, 0x0000ff, 0},
        {"cmp right", 2 * TILE + 48, 3 * TILE + 32, 0xff0000, 0},
        {"vPos", 3 * TILE + 32, 3 * TILE + 32, 0xdf0000, 1},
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
  if (quad_tex)
    IDirect3DTexture9_Release(quad_tex);
  if (grey_tex)
    IDirect3DTexture9_Release(grey_tex);
  if (green_tex)
    IDirect3DTexture9_Release(green_tex);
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
