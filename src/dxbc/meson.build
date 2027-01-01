dxbc_src = files([
  'dxbc_analysis.cpp',
  'dxbc_chunk_isgn.cpp',
  'dxbc_chunk_shex.cpp',
  'dxbc_common.cpp',
  'dxbc_compiler.cpp',
  'dxbc_defs.cpp',
  'dxbc_decoder.cpp',
  'dxbc_header.cpp',
  'dxbc_module.cpp',
  'dxbc_names.cpp',
  'dxbc_options.cpp',
  'dxbc_reader.cpp',
  'dxbc_util.cpp',
])

dxbc_lib = static_library('dxbc', dxbc_src,
  include_directories : [ dxvk_include_path ],
)

dxbc_dep = declare_dependency(
  link_with           : [ dxbc_lib ],
  include_directories : [ dxvk_include_path ],
)

if get_option('enable_gl')
  dxbc_gl_src = files([
    'dxbc_analysis.cpp',
    'dxbc_chunk_isgn.cpp',
    'dxbc_chunk_shex.cpp',
    'dxbc_common.cpp',
    'dxbc_defs.cpp',
    'dxbc_decoder.cpp',
    'dxbc_header.cpp',
    'dxbc_module.cpp',
    'dxbc_names.cpp',
    'dxbc_options.cpp',
    'dxbc_reader.cpp',
    'dxbc_util.cpp',
    'dxbc_glsl.cpp',
    'dxbc_glsl_alu.cpp',
    'dxbc_glsl_cf.cpp',
    'dxbc_glsl_res.cpp',
    'dxbc_glsl_shader.cpp',
    'dxbc_glsl_stage.cpp',
  ])

  dxbc_gl_lib = static_library('dxbc_gl', dxbc_gl_src,
    include_directories : [ dxvk_include_path ],
    cpp_args            : [ '-DDXVK_BACKEND_GL' ],
  )

  dxbc_gl_dep = declare_dependency(
    link_with           : [ dxbc_gl_lib ],
    include_directories : [ dxvk_include_path ],
  )
endif
