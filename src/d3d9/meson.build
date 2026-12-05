d3d9_res = wrc_generator.process('version.rc')

d3d9_src = [
  'd3d9_main.cpp',
  'd3d9_interface.cpp',
  'd3d9_device.cpp',
  'd3d9_swapchain.cpp',
  'd3d9_surface.cpp',
  'd3d9_buffer.cpp',
  'd3d9_fixed_function.cpp',
  'd3d9_state_defaults.cpp',
]

d3d9_shaders_ir = metalir_generator.process(['d3d9_ff_pretransformed.metal'])
d3d9_shaders_lib = metallib_generator.process(d3d9_shaders_ir)
d3d9_shaders_header = hexdump_generator.process(d3d9_shaders_lib)

d3d9_ld_args      = ['-L' + windows_native_install_dir] # a nice trick to force relink
d3d9_link_depends = []

d3d9_dll = shared_library('d3d9', d3d9_src, d3d9_shaders_header, d3d9_res,
  name_prefix         : '',
  dependencies        : [
    airconv_forward_dep,
    dxmt_dep,
    winemetal_dep,
    util_dep ],
  include_directories : [ dxmt_include_path ],
  install             : true,
  install_dir         : windows_native_install_dir,
  vs_module_defs      : 'd3d9.def',
  link_args           : d3d9_ld_args,
  link_depends        : [ d3d9_link_depends ],
)

if wine_builtin_dll
custom_target('postprocess_libd3d9',
  input : d3d9_dll,
  output: 'd3d9.dll.postproc',
  command : [ winebuild, '--builtin', '@INPUT@' ],
  depends : d3d9_dll,
  build_by_default : true
)
endif
