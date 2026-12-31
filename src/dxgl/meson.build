dxgl_args = [ '-DDXVK_BACKEND_GL' ]

dxgl_src = files([
  'dxgl_adapter.cpp',
  'dxgl_bcdec.cpp',
  'dxgl_buffer.cpp',
  'dxgl_cmdlist.cpp',
  'dxgl_context.cpp',
  'dxgl_device.cpp',
  'dxgl_fence.cpp',
  'dxgl_format.cpp',
  'dxgl_gl.cpp',
  'dxgl_glsl_writer.cpp',
  'dxgl_hud_renderer.cpp',
  'dxgl_image.cpp',
  'dxgl_instance.cpp',
  'dxgl_memory.cpp',
  'dxgl_objects.cpp',
  'dxgl_presenter.cpp',
  'dxgl_program.cpp',
  'dxgl_spirv_glsl.cpp',
  'dxgl_state.cpp',
  'dxgl_swapchain_blitter.cpp',
])

# Backend independent parts of the Vulkan backend, built
# against the GL implementations of the objects they use.
dxgl_shared_src = files([
  '../dxvk/dxvk_cs.cpp',
  '../dxvk/dxvk_data.cpp',
  '../dxvk/dxvk_extensions.cpp',
  '../dxvk/dxvk_format.cpp',
  '../dxvk/dxvk_options.cpp',
  '../dxvk/dxvk_pipelayout.cpp',
  '../dxvk/dxvk_resource.cpp',
  '../dxvk/dxvk_shader.cpp',
  '../dxvk/dxvk_shader_key.cpp',
  '../dxvk/dxvk_spec_const.cpp',
  '../dxvk/dxvk_staging.cpp',
  '../dxvk/dxvk_stats.cpp',
  '../dxvk/dxvk_util.cpp',
  '../dxvk/framepacer/dxvk_framepacer.cpp',
  '../dxvk/hud/dxvk_hud.cpp',
  '../dxvk/hud/dxvk_hud_font.cpp',
  '../dxvk/hud/dxvk_hud_item.cpp',
  '../vulkan/vulkan_loader.cpp',
  '../vulkan/vulkan_names.cpp',
])

lib_opengl32 = cpp.find_library('opengl32')
lib_gdi32    = cpp.find_library('gdi32')

dxgl_lib = static_library('dxgl', dxgl_src, dxgl_shared_src, dxvk_version,
  link_with           : [ util_lib, spirv_lib, wsi_lib ],
  dependencies        : [ thread_dep, lib_opengl32, lib_gdi32 ],
  include_directories : [ dxvk_include_path ],
  cpp_args            : dxgl_args,
)

dxgl_dep = declare_dependency(
  link_with           : [ dxgl_lib ],
  dependencies        : [ lib_opengl32, lib_gdi32 ],
  include_directories : [ dxvk_include_path ],
  compile_args        : dxgl_args,
)
