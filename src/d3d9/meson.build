d3d9_res = wrc_generator.process('version.rc')

# the core is shared with ddraw, which runs DirectDraw and Direct3D 1-7 on it
d3d9_core_src = [
  'd3d9_interface.cpp',
  'd3d9_device.cpp',
  'd3d9_device_resources.cpp',
  'd3d9_device_copy.cpp',
  'd3d9_device_state.cpp',
  'd3d9_device_draw.cpp',
  'd3d9_device_shader.cpp',
  'd3d9_swapchain.cpp',
  'd3d9_surface.cpp',
  'd3d9_volume.cpp',
  'd3d9_texture.cpp',
  'd3d9_msl_prelude.cpp',
  'd3d9_image.cpp',
  'd3d9_format.cpp',
  'd3d9_buffer.cpp',
  'd3d9_vertex_declaration.cpp',
  'd3d9_query.cpp',
  'd3d9_state.cpp',
  'd3d9_state_defaults.cpp',
  'd3d9_state_block.cpp',
  'd3d9_command_stream.cpp',
  'd3d9_math.cpp',
  'd3d9_ff_shader.cpp',
  'd3d9_pipelines.cpp',
  'd3d9_renderer.cpp',
  'd3d9_sampler_key.cpp',
  'd3d9_shader_bytecode.cpp',
  'd3d9_shader_msl.cpp',
  'd3d9_display.cpp',
  'd3d9_frame_pacer.cpp',
  'd3d9_legacy_bridge.cpp',
  'd3d9_trace.cpp',
  'd3d9_call_log.cpp',
]

d3d9_ld_args      = ['-L' + windows_native_install_dir] # a nice trick to force relink
d3d9_link_depends = []

d3d9_core_deps = [ airconv_forward_dep, dxmt_dep, winemetal_dep, util_dep ]

d3d9_core_lib = static_library('d3d9_core', d3d9_core_src,
  dependencies        : d3d9_core_deps,
  include_directories : [ dxmt_include_path ],
)

d3d9_core_dep = declare_dependency(
  link_with           : d3d9_core_lib,
  dependencies        : d3d9_core_deps,
  include_directories : include_directories('.'),
)

d3d9_dll = shared_library('d3d9', 'd3d9_main.cpp', d3d9_res,
  name_prefix         : '',
  dependencies        : [ d3d9_core_dep ],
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
