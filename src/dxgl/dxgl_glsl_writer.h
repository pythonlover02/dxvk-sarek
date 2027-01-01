#pragma once

#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "dxgl_glsl.h"

namespace dxvk::gl {

  /**
   * \brief How a texture lookup picks its level
   */
  enum class GlslLod : uint32_t {
    Implicit,
    Bias,
    Explicit,
    Grad,
  };


  /**
   * \brief Texture lookup
   */
  struct GlslSample {
    std::string sampler;
    GLenum      target  = GL_TEXTURE_2D;
    bool        shadow  = false;
    /// Coordinates, with as many components as the target needs
    std::string coord;
    std::string reference;
    GlslLod     lod     = GlslLod::Implicit;
    std::string lodValue;
    std::string gradX;
    std::string gradY;
  };


  /**
   * \brief Declarations and stage plumbing shared by the GLSL frontends
   *
   * Emits the declarations the GL backend expects for the interface of
   * a stage, the same names and resources for every shader, so that the
   * program cache binds them all the same way.
   */
  class GlslWriter {

  public:

    GlslWriter(
            GLenum              stage,
      const GlslOptions&        options,
            GlslShader&         result);

    bool legacy() const {
      return m_options.dialect == GlslDialect::Glsl120;
    }

    GLenum stage() const {
      return m_stage;
    }

    void setStage(GLenum stage) {
      m_stage = stage;
      m_result.stage = stage;
    }

    const GlslOptions& options() const {
      return m_options;
    }

    /// Value of a specialization constant
    uint32_t specValue(uint32_t id, uint32_t defaultValue = 0) const;

    /// Enables an extension that is core in the dialect or not
    bool require(const char* ext);

    void enable(const char* ext) {
      m_extensions.insert(ext);
    }

    /// Floating point literal
    std::string floatLiteral(float value) const;

    /// Vertex input at a location, zero if the vertex layout has none
    std::string vertexInput(uint32_t location);

    /// Varying input at a location, as a vec4
    std::string varyingIn(uint32_t location, uint8_t interpolation);

    /// Varying output at a location, as a vec4
    std::string varyingOut(uint32_t location);

    /// Fragment output at a location
    std::string fragmentOutput(uint32_t location);

    /// Float vec4 of a uniform buffer
    std::string uniformFloat(uint32_t slot, uint32_t vec4Count, const std::string& index);

    /// Integer vec4 of a uniform buffer
    std::string uniformInt(uint32_t slot, uint32_t vec4Count, const std::string& index);

    /// Reads a vec4 of a storage buffer, declared on first use
    std::string storageFloat(uint32_t slot, const std::string& index);

    /// Float at a byte offset of the push constants
    std::string pushFloat(uint32_t byteOffset, uint32_t components = 1);

    /// Integer at a byte offset of the push constants
    std::string pushInt(uint32_t byteOffset, uint32_t components = 1);

    /// Declares a sampler for a binding slot
    std::string sampler(uint32_t slot, GLenum target, bool shadow);

    /// Texture lookup
    std::string sample(const GlslSample& sample);

    /// Gather of the first component, the 2x2 footprint of a 2D lookup
    std::string gather(const std::string& sampler, const std::string& coord);

    /// Size of the base level as a float vector
    std::string textureSize(const std::string& sampler, GLenum target);

    /// Writes a statement to the body
    void line(const std::string& text);

    void indent() {
      m_indent += 1;
    }

    void outdent() {
      m_indent -= 1;
    }

    std::stringstream& decls() {
      return m_decls;
    }

    /// Vertex input of a given type at a location, zero if missing
    std::string vertexInput(uint32_t location, const std::string& type);

    /// Varying input array of a geometry or tessellation stage
    std::string varyingInArray(uint32_t location);

    /// Fragment output of a given type at a location
    std::string fragmentOutput(uint32_t location, const std::string& type);

    /// Base vertex of the draw, as the vertex index includes it
    std::string baseVertex();

    /// Layer or viewport builtin, a plain variable without support
    std::string layerViewport(bool layer, bool input);

    /// Cull distance array, a plain variable without support
    std::string cullDistance(bool input, uint32_t count);

    /// Stencil reference output, a plain variable without support
    std::string stencilRef();

    /// Sample mask builtins
    std::string sampleMask(bool input);

    /// Sample index and position
    std::string sampleId();
    std::string samplePosition();

    /// Helper invocation test
    std::string helperInvocation();

    /// Invocation index of a geometry or hull shader
    std::string invocationId();

    /// Code that applies the position fixup now, for geometry shaders
    /// that write the position before each vertex they emit
    std::string positionFixupCode(const std::string& indent);

    /// Name for a texture, with or without a sampler
    std::string combinedSampler(uint32_t imageSlot, uint32_t samplerSlot,
      const std::string& type, GLenum target);

    /// Texel buffer or storage image with a buffer range uniform
    std::string imageResource(uint32_t slot, const std::string& qualifiers,
      const std::string& type, GlslResourceKind kind, GLenum target, bool range, bool buffer);

    /// Whether storage blocks are there, uniform arrays stand in otherwise
    bool storageBuffers();

    /// Reads a uint of a storage block, or of a uniform array without them
    std::string storageUintRead(uint32_t slot, bool coherent, const std::string& index);

    /// Storage block of uint
    std::string storageUint(uint32_t slot, bool coherent, bool readonly, bool writeonly);

    /// Rebuilds texels of buffer views GL texture buffers cannot hold
    std::string convertTexel(const std::string& value, const std::string& code, bool integer);

    /// Derivative function, fine or coarse where it can
    std::string derivative(const char* fn, bool fine, bool coarse);

    /// Per texture uniform the backend fills in, like the level count
    std::string textureUniform(const std::string& sampler, const char* suffix,
      const char* type, GlslResourceKind kind);

    /// Returns whether GLSL 4.00 functions are there, enabling them if needed
    bool gpuShader5();

    /// Clips the position through gl_ClipVertex, GLSL 1.20 only
    void legacyClipVertex(const std::string& position, uint32_t slot, uint32_t planeCount);

    /// Marks gl_Position as written, the position fixup applies then
    void writesPosition() {
      m_result.usesPosFixup = true;
    }

    /// Statements main() runs after the body, the position fixup and
    /// alpha to coverage are added here
    void finish();

  private:

    GLenum              m_stage;
    const GlslOptions&  m_options;
    GlslShader&         m_result;

    std::set<std::string> m_extensions;
    std::stringstream     m_decls;
    std::stringstream     m_body;
    uint32_t              m_indent = 1;

    std::map<uint32_t, uint32_t> m_specValues;

    std::set<uint32_t>    m_declaredInputs;
    std::set<uint32_t>    m_declaredVaryings;
    std::set<uint32_t>    m_declaredOutputs;
    std::set<std::string> m_declaredUniforms;
    std::map<uint32_t, size_t> m_arrays;
    std::map<std::string, uint32_t> m_samplerSlots;

    std::string           m_fragOut0;

    std::string dummyBuiltin(const std::string& what, const std::string& type);

    std::string pushValue(const char* array, const char* vecType, uint32_t byteOffset, uint32_t components);

    void markBindlessSamplers(std::string& decls);
    bool                  m_manualPosFixup = false;
    bool                  m_texelHelper    = false;
    bool                  m_texelHelperU   = false;

    std::string legacyFlatColor(uint32_t location, bool input, bool flat);

    std::string qualifiers(uint8_t bits, bool input, uint32_t location);

    std::string uniformArray(uint32_t slot, uint32_t vec4Count, bool integer, const std::string& index, bool forceFlat = false);

    std::string swizzleUniform(const std::string& sampler, const std::string& value);

    std::string signUniform(const std::string& sampler, const std::string& value);

    std::string sizeUniform(const std::string& sampler);

  };

}
