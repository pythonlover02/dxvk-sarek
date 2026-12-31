#pragma once

#include "dxgl_glsl.h"

namespace dxvk::gl {

  /**
   * \brief Reads the stage info of SPIR-V code
   */
  GlslStageInfo scanStage(
    const uint32_t*           code,
          size_t              wordCount);


  /**
   * \brief Translates SPIR-V to GLSL
   */
  bool translateSpirvToGlsl(
    const uint32_t*           code,
          size_t              wordCount,
    const GlslOptions&        options,
          GlslShader&         result);

}
