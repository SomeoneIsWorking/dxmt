ddraw_res = wrc_generator.process('version.rc')

ddraw_src = [
  'ddraw_main.cpp',
  'ddraw_interface.cpp',
  'ddraw_present.cpp',
  'ddraw_surface.cpp',
  'ddraw_surface_iface.cpp',
  'ddraw_clipper.cpp',
  'ddraw_palette.cpp',
  'ddraw_format.cpp',
  'ddraw_d3d7.cpp',
  'ddraw_device7.cpp',
]

ddraw_ld_args = ['-L' + windows_native_install_dir] # a nice trick to force relink

ddraw_dll = shared_library('ddraw', ddraw_src, ddraw_res,
  name_prefix         : '',
  dependencies        : [ d3d9_core_dep ],
  include_directories : [ dxmt_include_path ],
  install             : true,
  install_dir         : windows_native_install_dir,
  vs_module_defs      : 'ddraw.def',
  link_args           : ddraw_ld_args,
)

if wine_builtin_dll
custom_target('postprocess_libddraw',
  input : ddraw_dll,
  output: 'ddraw.dll.postproc',
  command : [ winebuild, '--builtin', '@INPUT@' ],
  depends : ddraw_dll,
  build_by_default : true
)
endif
