#pragma once

#include <memory>
#include <string>
#include <vector>

#include "dxso_decoder.h"
#include "dxso_header.h"
#include "dxso_modinfo.h"
#include "dxso_isgn.h"
#include "dxso_util.h"
#include "dxso_analysis.h"

#include "../d3d9/d3d9_constant_layout.h"
#include "../d3d9/d3d9_shader_permutations.h"

#include "../dxvk/dxvk_shader.h"

#include "../dxgl/dxgl_glsl_writer.h"

namespace dxvk {

  enum class DxsoGlslType : uint32_t {
    Uint32  = 0,
    Sint32  = 1,
    Float32 = 2,
    Bool    = 3,
  };

  struct DxsoGlslVectorType {
    DxsoGlslType  ctype;
    uint32_t      ccount;
  };

  /**
   * \brief Value, a GLSL expression
   */
  struct DxsoGlslValue {
    DxsoGlslVectorType  type  = { DxsoGlslType::Float32, 4 };
    std::string         expr;
  };

  /**
   * \brief Register, a GLSL l-value
   */
  struct DxsoGlslPointer {
    DxsoGlslVectorType  type  = { DxsoGlslType::Float32, 4 };
    std::string         name;
  };


  /**
   * \brief Everything the translation of a DXSO shader needs again at link time
   */
  struct DxsoGlslInput {
    std::string             fileName;
    DxsoModuleInfo          moduleInfo;
    DxsoProgramInfo         programInfo;
    DxsoAnalysisInfo        analysis;
    D3D9ConstantLayout      layout;
    std::vector<uint32_t>   code;
  };


  /**
   * \brief DXSO to GLSL compiler
   *
   * Follows the DXSO to SPIR-V compiler instruction by instruction, with
   * GLSL expressions in place of SPIR-V ids. Specialization constants are
   * known when the GL backend links a program, so their branches are taken
   * here instead of in the shader.
   *
   * Without GLSL options, the compiler only gathers the shader info that
   * creating the shader object needs.
   */
  class DxsoGlslCompiler {

  public:

    DxsoGlslCompiler(
      const std::shared_ptr<const DxsoGlslInput>& input,
      const gl::GlslOptions*    options,
            gl::GlslShader*     result,
            bool                flatShade);

    void processInstruction(
      const DxsoInstructionContext& ctx,
            uint32_t                currentCoissueIdx = 0);

    void finalize();

    /// Shader objects, with the GLSL source attached
    DxsoPermutations compile();

    const DxsoIsgn& isgn() { return m_isgn; }
    const DxsoIsgn& osgn() { return m_osgn; }

    const DxsoShaderMetaInfo& meta() { return m_meta; }
    const DxsoDefinedConstants& constants() { return m_constants; }
    uint32_t usedSamplers() const { return m_usedSamplers; }
    uint32_t usedRTs() const { return m_usedRTs; }
    uint32_t maxDefinedConstant() const { return m_maxDefinedConstant; }

    /// Runs the whole compiler over the code
    static bool translate(
      const std::shared_ptr<const DxsoGlslInput>& input,
      const gl::GlslOptions&    options,
            gl::GlslShader&     result,
            bool                flatShade);

  private:

    struct Sampler {
      bool            declared = false;
      DxsoTextureType type     = DxsoTextureType::Texture2D;
    };

    struct LoopBlock {
      DxsoGlslValue   countBackup;
      std::string     stride;
    };

    std::shared_ptr<const DxsoGlslInput> m_input;

    const DxsoModuleInfo&       m_moduleInfo;
    const DxsoProgramInfo&      m_programInfo;
    const DxsoAnalysisInfo*     m_analysis;
    const D3D9ConstantLayout*   m_layout;

    gl::GlslOptions             m_defaultOptions;
    gl::GlslShader              m_defaultResult;
    gl::GlslWriter              m_writer;
    bool                        m_emit;
    bool                        m_flatShade;

    DxsoShaderMetaInfo          m_meta;
    DxsoDefinedConstants        m_constants;
    uint32_t                    m_maxDefinedConstant = 0u;

    std::vector<DxvkResourceSlot> m_resourceSlots;

    DxsoIsgn                    m_isgn;
    DxsoIsgn                    m_osgn;

    std::vector<std::string>    m_cFloat;
    std::vector<std::string>    m_cInt;
    std::vector<std::string>    m_cBool;

    std::vector<bool>           m_rRegs;
    std::array<bool, DxsoMaxTextureRegs> m_tRegs = { };
    bool                        m_pReg = false;
    bool                        m_addr = false;
    bool                        m_loopCounter = false;
    bool                        m_oPos = false;
    bool                        m_oPSize = false;
    bool                        m_fog = false;
    std::array<bool, 4>         m_oColor = { };
    bool                        m_oDepth = false;
    bool                        m_vPos = false;
    bool                        m_vFace = false;
    bool                        m_killState = false;

    uint32_t                    m_cFloatBuffer = 0;
    uint32_t                    m_cIntBuffer = 0;
    uint32_t                    m_cBoolBuffer = 0;
    uint32_t                    m_cBuffer = 0;

    std::vector<LoopBlock>      m_loops;
    std::vector<bool>           m_ifs;

    std::array<Sampler, 17>     m_samplers;

    uint16_t                    m_explicitInputs  = 0;
    uint16_t                    m_explicitOutputs = 0;

    uint32_t                    m_inputMask = 0u;
    uint32_t                    m_outputMask = 0u;

    uint32_t                    m_pushConstOffset = 0u;
    uint32_t                    m_pushConstSize = 0u;

    uint32_t                    m_usedSamplers = 0u;
    uint32_t                    m_usedRTs = 0u;

    std::vector<std::string>    m_body;
    std::vector<std::string>    m_mainBody;
    std::vector<std::string>*   m_out;
    uint32_t                    m_indent = 1;
    uint32_t                    m_tempCount = 0;

    std::string                 m_decls;

    bool isVertex() const {
      return m_programInfo.type() == DxsoProgramTypes::VertexShader;
    }

    bool isPixel() const {
      return m_programInfo.type() == DxsoProgramTypes::PixelShader;
    }

    bool isSwvp() const {
      return m_layout->bitmaskCount != 1;
    }

    // Vertex shaders always declare their sampler types
    bool implicitSamplerTypes() const {
      return m_programInfo.majorVersion() < 2
        || (m_moduleInfo.options.forceSamplerTypeSpecConstants
         && m_programInfo.type() == DxsoProgramType::PixelShader);
    }

    uint32_t spec(uint32_t id) const;

    void line(const std::string& text);

    void open(const std::string& header);

    void close(const std::string& footer = "}");

    std::string temp(const DxsoGlslVectorType& type, const std::string& expr);

    DxsoGlslValue value(const DxsoGlslVectorType& type, const std::string& expr) {
      return DxsoGlslValue { type, expr };
    }

    DxsoGlslValue materialize(const DxsoGlslValue& value);

    std::string typeName(const DxsoGlslVectorType& type) const;

    std::string fconst(float value) const;

    std::string freplicant(float value, uint32_t count) const;

    std::string ireplicant(int32_t value, uint32_t count) const;

    std::string breplicant(bool value, uint32_t count) const;

    std::string component(const std::string& expr, uint32_t index, uint32_t count) const;

    void addResourceSlot(uint32_t slot, VkDescriptorType type, VkImageViewType view, VkAccessFlags access);

    void emitDclConstantBuffer();

    uint32_t emitDclSwvpConstantBuffer(DxsoConstantBufferType type);

    void emitDclInterface(
            bool         input,
            uint32_t     regNumber,
            DxsoSemantic semantic,
            DxsoRegMask  mask,
            bool         centroid);

    void emitDclSampler(
            uint32_t        idx,
            DxsoTextureType type);

    std::string emitArrayIndex(
            uint32_t          idx,
      const DxsoBaseRegister* relative);

    DxsoGlslPointer emitInputPtr(
            bool              texture,
      const DxsoBaseRegister& reg,
      const DxsoBaseRegister* relative);

    DxsoGlslPointer emitRegisterPtr(
      const std::string&      name,
            DxsoGlslType      ctype,
            uint32_t          ccount,
      const std::string&      defaultValue);

    DxsoGlslValue emitLoadConstant(
      const DxsoBaseRegister& reg,
      const DxsoBaseRegister* relative);

    DxsoGlslPointer emitOutputPtr(
            bool              texcrdOut,
      const DxsoBaseRegister& reg,
      const DxsoBaseRegister* relative);

    DxsoGlslPointer emitGetOperandPtr(
      const DxsoBaseRegister& reg,
      const DxsoBaseRegister* relative = nullptr);

    DxsoGlslPointer emitGetOperandPtr(
      const DxsoRegister& reg) {
      return emitGetOperandPtr(reg,
        reg.hasRelative ? &reg.relative : nullptr);
    }

    std::string emitBoolComparison(DxsoGlslVectorType type, DxsoComparison cmp, const std::string& a, const std::string& b);

    DxsoGlslValue emitValueLoad(
      const DxsoGlslPointer&  ptr);

    DxsoGlslValue applyPredicate(DxsoGlslValue pred, DxsoGlslValue dst, DxsoGlslValue src);

    void emitDstStore(
            DxsoGlslPointer     ptr,
            DxsoGlslValue       value,
            DxsoRegMask         writeMask,
            bool                saturate,
            DxsoGlslValue       predicate,
            int8_t              shift,
            DxsoRegisterId      regId);

    void emitValueStore(
            DxsoGlslPointer     ptr,
            DxsoGlslValue       value,
            DxsoRegMask         writeMask,
            DxsoGlslValue       predicate);

    DxsoGlslValue emitClampBoundReplicant(
            DxsoGlslValue       srcValue,
            float               lb,
            float               ub);

    DxsoGlslValue emitSaturate(
            DxsoGlslValue       srcValue);

    DxsoGlslValue emitMulOperand(
            DxsoGlslValue       operand,
            DxsoGlslValue       other);

    DxsoGlslValue emitMul(
            DxsoGlslValue       a,
            DxsoGlslValue       b);

    DxsoGlslValue emitFma(
            DxsoGlslValue       a,
            DxsoGlslValue       b,
            DxsoGlslValue       c);

    DxsoGlslValue emitDot(
            DxsoGlslValue       a,
            DxsoGlslValue       b);

    DxsoGlslValue emitMix(
            DxsoGlslValue       x,
            DxsoGlslValue       y,
            DxsoGlslValue       a);

    DxsoGlslValue emitCross(
            DxsoGlslValue       a,
            DxsoGlslValue       b);

    DxsoGlslValue emitRegisterInsert(
            DxsoGlslValue       dstValue,
            DxsoGlslValue       srcValue,
            DxsoRegMask         srcMask);

    DxsoGlslValue emitRegisterLoadRaw(
      const DxsoBaseRegister&   reg,
      const DxsoBaseRegister*   relative);

    DxsoGlslValue emitRegisterExtend(
            DxsoGlslValue       value,
            uint32_t            size);

    DxsoGlslValue emitRegisterSwizzle(
            DxsoGlslValue       value,
            DxsoRegSwizzle      swizzle,
            DxsoRegMask         writeMask);

    DxsoGlslValue emitSrcOperandPreSwizzleModifiers(
            DxsoGlslValue       value,
            DxsoRegModifier     modifier);

    DxsoGlslValue emitSrcOperandPostSwizzleModifiers(
            DxsoGlslValue       value,
            DxsoRegModifier     modifier);

    DxsoGlslValue emitRegisterLoad(
      const DxsoBaseRegister&   reg,
            DxsoRegMask         writeMask,
      const DxsoBaseRegister*   relative);

    DxsoGlslValue emitRegisterLoad(
      const DxsoRegister&       reg,
            DxsoRegMask         writeMask) {
      return emitRegisterLoad(reg, writeMask,
        reg.hasRelative ? &reg.relative : nullptr);
    }

    DxsoGlslValue emitPredicateLoad(const DxsoInstructionContext& ctx) {
      if (!ctx.instruction.predicated)
        return DxsoGlslValue();

      return emitRegisterLoad(ctx.pred, IdentityWriteMask);
    }

    DxsoGlslValue emitRegisterLoadTexcoord(
      const DxsoRegister&       reg,
            DxsoRegMask         writeMask) {
      DxsoRegister lookup = reg;
      if (reg.id.type == DxsoRegisterType::Texture)
        lookup.id.type = DxsoRegisterType::PixelTexcoord;

      return emitRegisterLoad(lookup, writeMask);
    }

    std::array<std::string, 2> emitBem(
      const DxsoInstructionContext& ctx,
      const DxsoGlslValue&      src0,
      const DxsoGlslValue&      src1);

    std::string sharedPs(uint32_t stage, uint32_t member);

    std::string renderState(uint32_t byteOffset, uint32_t components = 1);

    void emitDcl(const DxsoInstructionContext& ctx);

    void emitDef(const DxsoInstructionContext& ctx);

    bool isScalarRegister(DxsoRegisterId id);

    void emitMov(const DxsoInstructionContext& ctx);

    void emitPredicateOp(const DxsoInstructionContext& ctx);

    void emitVectorAlu(const DxsoInstructionContext& ctx);

    void emitMatrixAlu(const DxsoInstructionContext& ctx);

    void emitControlFlowGenericLoop(
            bool                count,
      const std::string&        initial,
      const std::string&        stride,
      const std::string&        iterationCount);

    void emitControlFlowGenericLoopEnd();

    void emitControlFlowBreak(const DxsoInstructionContext& ctx);

    void emitControlFlowBreakC(const DxsoInstructionContext& ctx);

    void emitControlFlowIf(const DxsoInstructionContext& ctx);

    void emitControlFlowElse(const DxsoInstructionContext& ctx);

    void emitControlFlowEndIf(const DxsoInstructionContext& ctx);

    void emitTexCoord(const DxsoInstructionContext& ctx);

    void emitTextureSample(const DxsoInstructionContext& ctx);

    void emitTextureKill(const DxsoInstructionContext& ctx);

    void emitTextureDepth(const DxsoInstructionContext& ctx);

    std::string emitSample(
            uint32_t            samplerIdx,
            DxsoTextureType     type,
            bool                depth,
      const DxsoGlslValue&      coordinates,
      const std::string&        reference,
            bool                fetch4,
            gl::GlslLod         lod,
      const std::string&        lodValue,
      const std::string&        gradX,
      const std::string&        gradY);

    void emitInputSetup();

    void emitLinkerOutputSetup();

    void emitVsClipping();

    void setupRenderStateInfo();

    void emitFog();

    void emitPsProcessing();

    void emitOutputDepthClamp();

    void emitVsFinalize();

    void emitPsFinalize();

    void flushMainBody();

    gl::GlslStageInfo stageInfo() const;

  };

}
