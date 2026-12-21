loader_lib = static_library('loader', files('loader_backend.cpp'),
  dependencies        : [ util_dep ],
  include_directories : dxvk_include_path,
)

loader_dep = declare_dependency(
  link_with           : [ loader_lib ],
)
