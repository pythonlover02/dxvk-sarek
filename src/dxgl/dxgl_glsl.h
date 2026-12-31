#pragma once

#include <array>
#include <string>
#include <vector>

#include "../dxvk/dxvk_include.h"

#include <GL/gl.h>
#include <GL/glext.h>

namespace dxvk::gl {

  /**
   * \brief GLSL dialect to emit
   */
  enum class GlslDialect : uint32_t {
    Glsl120,
    Glsl330,
    Glsl430,
  };


  /**
   * \brief Kind of resource a shader declares
   */
  enum class GlslResourceKind : uint32_t {
    UniformBlock,
    UniformArray,
    Sampler,
    TexelBuffer,
    StorageImage,
    StorageBuffer,
    TextureSize,
    TextureSamples,
    TextureSwizzle,
    TextureLevels,
    TextureSign,
  };


  struct GlslResource {
    uint32_t          slot      = 0;
    uint32_t          samplerSlot = ~0u;
    GlslResourceKind  kind      = GlslResourceKind::UniformBlock;
    std::string       name;
    uint32_t          vec4Count = 0;
    bool              usesInt   = false;
    bool              usesFloat = false;
    bool              buffer    = false;
    /// Buffer views read their element offset and count from
    /// a uniform named after the resource with a _range suffix
    bool              range     = false;
    /// Texture target the shader declares, for samplers and images
    GLenum            target    = 0;
    /// Sampled through a texture handle instead of a texture unit
    bool              bindless  = false;
  };


  /**
   * \brief Translation options
   */
  struct GlslOptions {
    GlslDialect   dialect       = GlslDialect::Glsl330;
    bool          clipControl   = false;
    std::vector<std::pair<uint32_t, uint32_t>> specValues;
    uint32_t      definedInputs = ~0u;
    bool          dualSource    = false;
    /// Discards fragments whose first output has an alpha below one
    /// half, alpha to coverage for single sample targets, which GL
    /// leaves without effect
    bool          alphaToCoverage = false;
    uint32_t      maxUniformBlockSize = 16384;
    uint32_t      maxVertexAttribs = 16;
    /// Optional GL features the shader may use
    bool          drawParameters      = false;
    bool          viewportLayerArray  = false;
    bool          cullDistance        = false;
    bool          stencilExport       = false;
    bool          textureSamples      = false;
    bool          derivativeControl   = false;
    bool          storageBuffers      = false;
    /// Texture units of the stage. Past that, samplers become bindless
    /// if the driver has texture handles, D3D11 allows 128 per stage.
    uint32_t      maxSamplers         = 16;
    bool          bindlessTextures    = false;
    /// Image unit format of storage images by binding, for typed loads
    /// and BGRA buffers. GL_BGRA stands for RGBA8 with the channels of
    /// BGRA memory, see storageImageFormat.
    std::vector<std::pair<uint32_t, uint32_t>> imageFormats;
    /// Apply view swizzles in the shader, for drivers without texture swizzle
    bool          emulateSwizzle      = false;
    /// Scale and bias samples in the shader, for signed data kept in
    /// unsigned formats. Folded into the swizzle when that is emulated.
    bool          emulateSigned       = false;
    bool          queryLevels         = false;
    /// Legacy mode flat inputs: EXT_gpu_shader4 qualifiers when true,
    /// else the built-in color varyings, which glShadeModel flattens
    bool          gpuShader4          = false;
    /// Varying names of the previous stage and of this one
    std::string   inputPrefix         = "dxgl_varying_";
    std::string   outputPrefix        = "dxgl_varying_";
    /// Last stage before rasterization, which applies the position fixup
    bool          lastStage           = true;
    /// Interpolation the fragment shader wants, for the outputs of the last stage
    std::array<uint8_t, 32> outputInterpolation = { };
    /// Stream D3D rasterizes, minus one for none. GL only rasterizes
    /// vertex stream 0, so that stream and stream 0 trade places.
    int32_t       rasterizedStream    = 0;
    /// Tessellation state only the hull shader declares
    uint32_t      tessSpacing         = 0;
    uint32_t      tessVertexOrder     = 0;
    bool          tessPointMode       = false;
  };


  /**
   * \brief Interpolation bits for inputs
   */
  enum GlslInterpolation : uint8_t {
    GlslInterpolationFlat          = 1,
    GlslInterpolationNoPerspective = 2,
    GlslInterpolationCentroid      = 4,
    GlslInterpolationSample        = 8,
  };


  /**
   * \brief Reads what the translator needs from another stage
   */
  struct GlslStageInfo {
    std::array<uint8_t, 32> inputInterpolation = { };
    uint32_t  inputMask       = 0;
    uint32_t  tessSpacing     = 0;
    uint32_t  tessVertexOrder = 0;
    bool      tessPointMode   = false;
  };


  /**
   * \brief Maps a vertex input location to an attribute index
   */
  inline uint32_t getAttribIndex(uint32_t mask, uint32_t location) {
    // D3D9 puts some inputs past the 16 attributes most GL drivers
    // have, so pack the used locations instead.
    return bit::popcnt(mask & ((1u << location) - 1u));
  }


  /**
   * \brief Translation result
   */
  struct GlslShader {
    GLenum                    stage = 0;
    std::string               source;
    std::vector<GlslResource> resources;
    std::vector<std::pair<uint32_t, std::string>> inputs;
    std::vector<std::pair<uint32_t, std::string>> outputs;
    /// Transform feedback outputs: buffer, offset, components, GL stream, name
    struct XfbOutput { uint32_t buffer, offset, components, stream; std::string name; };
    std::vector<XfbOutput>    xfbOutputs;
    uint32_t                  xfbStrides[4] = { };
    /// Primitive a geometry shader emits, zero for other stages
    GLenum                    outputPrimitive = 0;
    uint32_t                  pushVec4Count = 0;
    bool                      pushUsesInt   = false;
    bool                      pushUsesFloat = false;
    uint32_t                  outputMask    = 0;
    bool                      usesPosFixup  = false;
    /// Legacy mode clips with gl_ClipVertex against GL clip planes,
    /// which the state reads from this uniform buffer slot
    uint32_t                  clipPlaneSlot = ~0u;
    uint32_t                  clipPlaneCount = 0;
    /// Legacy mode passes flat colors through gl_FrontColor and gl_Color
    bool                      flatColors    = false;
    bool                      usesDrawParams = false;
    bool                      dualSource    = false;
    /// Texture units the stage needs, past the limit if bindless could not help
    uint32_t                  samplerUnits  = 0;
    std::string               error;
  };



  /// Helper functions that rebuild texels of buffer views GL
  /// texture buffers cannot hold, codes as in gl::TexelConversion
  const char* glslTexelHelper(bool integer);

  /// Format qualifier for an image unit format, null if there is none or it
  /// does not fit the kind: 0 float or normalized, 1 signed, 2 unsigned integer
  const char* glslImageFormatQualifier(uint32_t unitFormat, int kind);

}
