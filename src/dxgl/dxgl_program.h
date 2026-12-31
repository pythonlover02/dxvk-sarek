#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "../dxvk/dxvk_hash.h"
#include "../dxvk/dxvk_limits.h"
#include "../dxvk/dxvk_shader.h"

#include "dxgl_spirv_glsl.h"

namespace dxvk {

  class DxvkDevice;

  /**
   * \brief Program cache key
   */
  /// Texture units and buffer bindings tracked per program, more than
  /// the combined limits of current drivers
  constexpr uint32_t MaxGlBindings = 256;

  /// Storage views whose format a program can depend on
  constexpr uint32_t MaxImageFormats = 16;

  struct GlProgramKey {
    GlProgramKey() {
      // Compared bytewise, padding included.
      std::memset(this, 0, sizeof(*this));
    }

    DxvkShader* vs  = nullptr;
    DxvkShader* tcs = nullptr;
    DxvkShader* tes = nullptr;
    DxvkShader* gs  = nullptr;
    DxvkShader* fs  = nullptr;
    DxvkShader* cs  = nullptr;
    uint32_t    specConstants[MaxNumSpecConstants];
    uint32_t    sampleCount;
    uint32_t    vsInputMask;
    uint32_t    dualSource;
    uint32_t    alphaToCoverage;
    uint32_t    rtSwizzles[MaxNumRenderTargets];
    uint64_t    boundMask[4];
    uint32_t    rasterizedStream;
    /// Binding in the upper and image unit format in the lower 16 bits,
    /// for storage views the shader reads and for BGRA buffers
    uint32_t    imageFormats[MaxImageFormats];

    bool eq(const GlProgramKey& other) const {
      return !std::memcmp(this, &other, sizeof(*this));
    }

    size_t hash() const {
      DxvkHashState state;
      auto words = reinterpret_cast<const uint32_t*>(this);

      for (size_t i = 0; i < sizeof(*this) / sizeof(uint32_t); i++)
        state.add(words[i]);

      return state;
    }
  };


  /// Transform feedback primitive follows the draw topology
  constexpr GLenum XfbPrimitiveFromDraw = ~GLenum(0);


  /**
   * \brief Linked GL program and its resource interface
   */
  struct GlProgram {
    GLuint id = 0;
    bool   valid = false;

    struct SamplerBinding {
      uint32_t  slot;
      uint32_t  samplerSlot;
      GLint     unit;
      bool      texelBuffer;
      GLenum    target;
    };

    /// Samplers past the texture unit limit of a stage
    struct HandleBinding {
      uint32_t  slot;
      uint32_t  samplerSlot;
      GLint     location;
      GLenum    target;
      GLuint64  handle;
    };

    struct BlockBinding {
      uint32_t  slot;
      GLuint    binding;
    };

    struct ArrayBinding {
      uint32_t  slot;
      GLint     locationF;
      GLint     locationI;
      uint32_t  vec4Count;
      uint64_t  version;
    };

    struct ImageBinding {
      uint32_t  slot;
      GLuint    unit;
      bool      buffer;
      GLenum    target;
    };

    struct StorageBinding {
      uint32_t  slot;
      GLuint    binding;
    };

    struct SizeBinding {
      uint32_t  slot;
      GLint     location;
    };

    struct SwizzleBinding {
      uint32_t  slot;
      GLint     matrixLocation;
      GLint     constLocation;
    };

    std::vector<SamplerBinding> samplers;
    std::vector<HandleBinding>  handles;
    std::vector<BlockBinding>   blocks;
    std::vector<ArrayBinding>   arrays;
    std::vector<ImageBinding>   images;
    std::vector<SizeBinding>    sizes;
    std::vector<SizeBinding>    ranges;
    std::vector<SwizzleBinding> swizzles;
    std::vector<SwizzleBinding> signs;
    std::vector<SizeBinding>    sampleCounts;
    std::vector<SizeBinding>    levelCounts;
    std::vector<StorageBinding> storage;

    GLint     drawParamsLocation = -1;
    int32_t   drawParamsBase     = 0x7fffffff;
    bool      drawParamsBuiltin  = false;
    bool      skipWarned         = false;

    GLint     pushLocationF = -1;
    GLint     pushLocationI = -1;
    uint32_t  pushVec4Count = 0;
    uint64_t  pushVersion   = 0;

    GLint     posFixupLocation = -1;
    uint64_t  posFixupVersion  = 0;

    uint32_t  vsInputMask = 0;

    /// Legacy user clip planes, see GlslShader::clipPlaneSlot
    uint32_t  clipPlaneSlot  = ~0u;
    uint32_t  clipPlaneCount = 0;
    bool      flatColors     = false;

    // Transform feedback
    bool      hasXfb = false;
    bool      rasterizerDiscard = false;
    GLenum    xfbPrimitive = XfbPrimitiveFromDraw;
    uint32_t  xfbStrides[4] = { };
    /// GL vertex stream each buffer captures
    uint32_t  xfbBufferStreams[4] = { };
    int32_t   xfbRasterizedStream = 0;
  };


  /**
   * \brief Per stage translation settings within one program
   */
  struct GlStageOptions {
    uint32_t    definedInputs = ~0u;
    std::string inputPrefix   = "dxgl_varying_";
    std::string outputPrefix  = "dxgl_varying_";
    bool        lastStage     = true;
    gl::GlslStageInfo fragmentInfo;
    gl::GlslStageInfo hullInfo;
  };


  /**
   * \brief Program cache
   */
  class GlProgramCache {

  public:

    GlProgramCache(DxvkDevice* device);

    ~GlProgramCache();

    GlProgram* getProgram(const GlProgramKey& key);

    GlProgram* createBuiltin(const std::string& vs, const std::string& fs);

    void forgetShader(DxvkShader* shader);

    uint64_t bumpVersion() {
      return ++m_version;
    }

  private:

    struct TranslatedShader {
      std::vector<uint32_t> code;
    };

    DxvkDevice* m_device;
    uint64_t    m_version = 0;

    std::unordered_map<GlProgramKey, std::unique_ptr<GlProgram>, DxvkHash, DxvkEq> m_programs;
    std::vector<std::unique_ptr<GlProgram>> m_builtins;
    std::unordered_map<DxvkShader*, std::vector<uint32_t>> m_spirv;

    std::string m_cacheDir;

    const std::vector<uint32_t>& getSpirv(DxvkShader* shader);

    gl::GlslStageInfo getStageInfo(DxvkShader* shader);

    bool translate(DxvkShader* shader, const GlProgramKey& key,
      const GlStageOptions& stageOptions, gl::GlslShader& result);

    void setupXfb(GlProgram& program, const gl::GlslShader& shader, DxvkShader* source);

    void setupXfbVaryings(GlProgram& program, const gl::GlslShader& shader);

    GLuint compileShader(GLenum stage, const std::string& source);

    bool linkProgram(GlProgram& program, const std::vector<const gl::GlslShader*>& shaders);

    void setupInterface(GlProgram& program, const std::vector<const gl::GlslShader*>& shaders);

    bool loadBinary(GlProgram& program, size_t hash, const std::string& sourceHash);

    void storeBinary(GlProgram& program, size_t hash, const std::string& sourceHash);

  };

}
