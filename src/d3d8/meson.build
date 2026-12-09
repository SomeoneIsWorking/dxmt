d3d8_res = wrc_generator.process('version.rc')

# D3D8 runs on d3d9.dll's Direct3DCreate9 and reaches the core through d3d9_bridge.hpp
d3d8_src = [
  'd3d8_buffer.cpp',
  'd3d8_device.cpp',
  'd3d8_interface.cpp',
  'd3d8_main.cpp',
  'd3d8_options.cpp',
  'd3d8_shader.cpp',
  'd3d8_state_block.cpp',
  'd3d8_surface.cpp',
  'd3d8_swapchain.cpp',
  'd3d8_texture.cpp',
  'd3d8_volume.cpp',
]

d3d8_ld_args = ['-L' + windows_native_install_dir] # a nice trick to force relink

d3d8_dll = shared_library('d3d8', d3d8_src, d3d8_res,
  name_prefix         : '',
  dependencies        : [ cpp.find_library('d3d9'), util_dep ],
  include_directories : [ dxmt_include_path ],
  install             : true,
  install_dir         : windows_native_install_dir,
  vs_module_defs      : 'd3d8.def',
  link_args           : d3d8_ld_args,
)

if wine_builtin_dll
custom_target('postprocess_libd3d8',
  input : d3d8_dll,
  output: 'd3d8.dll.postproc',
  command : [ winebuild, '--builtin', '@INPUT@' ],
  depends : d3d8_dll,
  build_by_default : true
)
endif
