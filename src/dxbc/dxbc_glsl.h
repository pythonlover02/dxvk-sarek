#pragma once

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "dxbc_analysis.h"
#include "dxbc_chunk_isgn.h"
#include "dxbc_chunk_shex.h"
#include "dxbc_decoder.h"
#include "dxbc_defs.h"
#include "dxbc_modinfo.h"
#include "dxbc_names.h"
#include "dxbc_util.h"

#include "../dxvk/dxvk_shader.h"

#include "../dxgl/dxgl_glsl_writer.h"

namespace dxvk {

  /**
   * \brief Vector type of a GLSL value
   */
  struct DxbcGlslType {
    DxbcScalarType    ctype;
    uint32_t          ccount;
  };


  /**
   * \brief GLSL value
   *
   * An expression and its type. Expressions that are
   * used more than once are kept in temporaries.
   */
  struct DxbcGlslValue {
    DxbcGlslType      type;
    std::string       expr;
  };


  /**
   * \brief GLSL register
   *
   * An lvalue and the type it is stored as.
   */
  struct DxbcGlslPointer {
    DxbcGlslType      type;
    std::string       name;
  };


  /**
   * \brief Everything a DXBC shader needs to be translated again
   *
   * Kept alive by the GLSL source of the shader, the GL backend
   * translates it once for every program it ends up in.
   */
  struct DxbcGlslInput {
    std::string           fileName;
    DxbcOptions           options;
    bool                  hasTess = false;
    DxbcTessInfo          tess    = { };
    bool                  hasXfb  = false;
    DxbcXfbInfo           xfb     = { };
    std::vector<std::string> xfbNames;
    DxbcProgramInfo       programInfo;
    Rc<DxbcIsgn>          isgn;
    Rc<DxbcIsgn>          osgn;
    Rc<DxbcIsgn>          psgn;
    Rc<DxbcShex>          shex;
    bool                  passthrough = false;

    DxbcModuleInfo moduleInfo() const {
      DxbcModuleInfo info;
      info.options = options;
      info.tess = hasTess ? const_cast<DxbcTessInfo*>(&tess) : nullptr;
      info.xfb  = hasXfb  ? const_cast<DxbcXfbInfo*>(&xfb)   : nullptr;
      return info;
    }
  };


  /**
   * \brief Creates the shader of a DXBC module for the GL backend
   *
   * The shader carries the interface the SPIR-V compiler would give
   * it and a GLSL source that translates the bytecode to GLSL.
   */
  Rc<DxvkShader> createDxbcGlslShader(
    const std::shared_ptr<DxbcGlslInput>& input);

}
