#pragma once

#include <set>
#include <sstream>

#include "dxbc_glsl.h"

namespace dxvk {

  struct DxbcGlslIndexRange {
    DxbcOperandType type;
    uint32_t start;
    uint32_t length;
  };


  struct DxbcGlslXreg {
    uint32_t ccount  = 0;
    uint32_t alength = 0;
  };


  struct DxbcGlslGreg {
    DxbcResourceType type  = DxbcResourceType::Raw;
    uint32_t elementStride = 0;
    uint32_t elementCount  = 0;
    std::string name;
  };


  /// How a raw or structured buffer is accessed
  enum class DxbcGlslBufferKind : uint32_t {
    None,
    Storage,      ///< uint array of a storage block
    Texel,        ///< usamplerBuffer or uimageBuffer
    Shared,       ///< shared uint array
  };


  struct DxbcGlslResource {
    bool              declared      = false;
    DxbcResourceType  type          = DxbcResourceType::Typed;
    DxbcImageInfo     imageInfo;
    DxbcScalarType    sampledType   = DxbcScalarType::Float32;
    uint32_t          slot          = 0;
    uint32_t          structStride  = 0;
    uint32_t          structAlign   = 0;
    DxbcGlslBufferKind bufferKind   = DxbcGlslBufferKind::None;
    bool              coherent      = false;
    VkAccessFlags     access        = 0;
    std::string       name;
  };


  struct DxbcGlslUav : DxbcGlslResource {
    uint32_t          ctrSlot       = 0;
    bool              hasCounter    = false;
    bool              bgra          = false;
  };


  struct DxbcGlslXfbVar {
    std::string name;
    uint32_t    outputId  = 0;
    uint32_t    components = 0;
    uint32_t    streamId  = 0;
    DxbcRegMask srcMask   = 0;
    DxbcRegMask dstMask   = 0;
    uint32_t    location  = 0;
    uint32_t    component = 0;
    uint32_t    buffer    = 0;
    uint32_t    offset    = 0;
  };


  enum class DxbcGlslCfgType : uint32_t {
    If, Loop, Switch,
  };


  struct DxbcGlslCfgBlock {
    DxbcGlslCfgType type;
    bool            hasElse   = false;
    bool            hasCase   = false;
    bool            hasDefault = false;
  };


  enum class DxbcGlslHsPhase : uint32_t {
    None, Decl, ControlPoint, Fork, Join,
  };


  struct DxbcGlslHsForkJoinPhase {
    std::string functionName;
    uint32_t    instanceCount = 1;
    bool        usesInstanceId = false;
  };


  /**
   * \brief DXBC to GLSL compiler
   *
   * Same structure as the SPIR-V compiler, written for GL. Without
   * options it only works out the interface of the shader, which has
   * to match what the SPIR-V compiler reports for the same code.
   */
  class DxbcGlslCompiler {

  public:

    DxbcGlslCompiler(
      const DxbcGlslInput&      input,
      const DxbcAnalysisInfo&   analysis,
      const gl::GlslOptions*    options,
            gl::GlslShader*     result);

    void processInstruction(
      const DxbcShaderInstruction&  ins);

    void processXfbPassthrough();

    void finalize();

    DxvkShaderCreateInfo info() const;

    gl::GlslStageInfo stageInfo() const;

    const std::vector<char>& uniformData() const {
      return m_immConstData;
    }

    DxvkShaderFlags flags() const {
      DxvkShaderFlags result;

      if (m_ps.builtinStencilRef)
        result.set(DxvkShaderFlag::ExportsStencilRef);

      if (m_moduleInfo.xfb != nullptr && isGeometry())
        result.set(DxvkShaderFlag::HasTransformFeedback);

      if (m_ps.sampleRateShading)
        result.set(DxvkShaderFlag::HasSampleRateShading);

      if (m_viewportLayerFromVertex)
        result.set(DxvkShaderFlag::ExportsViewportIndexLayerFromVertexStage);

      return result;
    }

  private:

    const DxbcGlslInput&  m_input;
    DxbcModuleInfo        m_moduleInfo;
    DxbcProgramInfo       m_programInfo;
    Rc<DxbcIsgn>          m_isgn;
    Rc<DxbcIsgn>          m_osgn;
    Rc<DxbcIsgn>          m_psgn;

    const DxbcAnalysisInfo* m_analysis;

    gl::GlslOptions       m_defaultOptions;
    gl::GlslShader        m_defaultResult;
    gl::GlslWriter        m_writer;
    gl::GlslShader&       m_result;
    bool                  m_emit;

    std::vector<DxvkResourceSlot> m_resourceSlots;

    // Code. The body of the current function goes to m_code, functions
    // are collected separately and declared before main.
    std::vector<std::string>* m_code = nullptr;
    std::vector<std::string>  m_mainCode;
    std::vector<std::string>  m_finalCode;
    std::vector<std::pair<std::string, std::vector<std::string>>> m_functions;
    std::stringstream         m_decls;
    uint32_t                  m_indent = 1;
    uint32_t                  m_tempCount = 0;

    std::vector<bool>         m_rRegs;
    std::vector<DxbcGlslXreg> m_xRegs;
    std::vector<DxbcGlslGreg> m_gRegs;

    std::array<DxbcGlslPointer, DxbcMaxInterfaceRegs> m_vRegs;
    std::vector<DxbcSvMapping> m_vMappings;
    std::array<uint8_t, DxbcMaxInterfaceRegs> m_vInterpolation = { };
    std::array<uint32_t, DxbcMaxInterfaceRegs> m_vRegDims = { };

    std::array<DxbcGlslPointer, DxbcMaxInterfaceRegs> m_oRegs;
    std::vector<DxbcSvMapping> m_oMappings;
    uint32_t m_oOutputs = 0u;
    bool m_invariantPosition = false;

    std::vector<DxbcGlslXfbVar> m_xfbVars;

    std::vector<DxbcGlslIndexRange> m_indexRanges;

    std::array<uint32_t,          16> m_constantBuffers = { };
    std::array<bool,              16> m_constantBufferSsbo = { };
    std::array<uint32_t,          16> m_samplers = { };
    std::array<DxbcGlslResource, 128> m_textures;
    std::array<DxbcGlslUav,       64> m_uavs;

    std::vector<DxbcGlslCfgBlock> m_controlFlowBlocks;

    bool m_insideFunction = false;

    uint32_t m_vArrayLength = 0;
    bool     m_vArray       = false;

    bool m_clipDistances = false;
    bool m_cullDistances = false;
    uint32_t m_clipDistanceCount = 0;
    uint32_t m_cullDistanceCount = 0;

    bool m_primitiveIdIn  = false;

    uint32_t m_immConstBufLength = 0;
    bool     m_immConstBufBaked  = false;
    std::vector<char> m_immConstData;

    bool m_samplePositions = false;

    std::unordered_map<uint32_t, std::string> m_subroutines;

    uint32_t m_inputMask = 0u;
    uint32_t m_outputMask = 0u;

    // Stage state
    struct {
      DxbcPrimitive         inputPrimitive    = DxbcPrimitive::Undefined;
      DxbcPrimitiveTopology outputTopology    = DxbcPrimitiveTopology::Undefined;
      uint32_t              outputVertexCount = 0;
      uint32_t              invocationCount   = 0;
      bool                  builtinInvocationId = false;
    } m_gs;

    struct {
      bool builtinDepth        = false;
      bool builtinStencilRef   = false;
      bool builtinSampleMaskIn = false;
      bool builtinSampleMaskOut = false;
      bool killState           = false;
      bool earlyFragmentTests  = false;
      bool depthGreater        = false;
      bool depthLess           = false;
      bool sampleRateShading   = false;
      bool demote              = false;
    } m_ps;

    struct {
      uint32_t workgroupSizeX = 0;
      uint32_t workgroupSizeY = 0;
      uint32_t workgroupSizeZ = 0;
      bool builtinGlobalInvocationId   = false;
      bool builtinLocalInvocationId    = false;
      bool builtinLocalInvocationIndex = false;
      bool builtinWorkgroupId          = false;
    } m_cs;

    struct {
      DxbcGlslHsPhase currPhaseType = DxbcGlslHsPhase::None;
      size_t          currPhaseId   = 0;
      float           maxTessFactor = 64.0f;
      uint32_t        vertexCountIn  = 0;
      uint32_t        vertexCountOut = 0;
      uint32_t        outputPerPatchMask = 0;
      bool            hasControlPointPhase = false;
      std::vector<DxbcGlslHsForkJoinPhase> forkPhases;
      std::vector<DxbcGlslHsForkJoinPhase> joinPhases;
      uint32_t        domain        = 0;
      uint32_t        partitioning  = 0;
      uint32_t        primitive     = 0;
    } m_hs;

    struct {
      uint32_t vertexCountIn = 0;
      bool     builtinTessCoord = false;
    } m_ds;

    std::string m_tessVertexName;
    std::string m_tessPatchName;
    std::set<std::string> m_declaredClip;
    bool m_clipCullInput = false;
    bool m_viewportLayerFromVertex = false;
    bool m_oPosition = false;

    DxbcOpcode m_lastOp = DxbcOpcode::Nop;
    DxbcOpcode m_currOp = DxbcOpcode::Nop;

    ///////////////////////////////////////////////
    // Code helpers
    void line(const std::string& text);
    void open(const std::string& header);
    void close(const std::string& footer = "}");
    void elseBranch(const std::string& header = "} else {");

    std::string temp(const DxbcGlslType& type, const std::string& expr);
    DxbcGlslValue materialize(const DxbcGlslValue& value);
    DxbcGlslValue value(DxbcGlslType type, const std::string& expr) const {
      return DxbcGlslValue { type, expr };
    }

    std::string typeName(const DxbcGlslType& type) const;
    std::string scalarTypeName(DxbcScalarType type) const;
    std::string vectorTypeName(DxbcScalarType type, uint32_t count) const;

    std::string literal(DxbcScalarType type, uint32_t bits) const;
    std::string floatLiteral(float value) const;
    std::string component(const std::string& expr, uint32_t index, uint32_t count) const;
    std::string componentName(uint32_t index) const {
      return std::string(1, "xyzw"[index]);
    }

    void addResourceSlot(uint32_t slot, VkDescriptorType type, VkImageViewType view, VkAccessFlags access);

    uint32_t spec(uint32_t id, uint32_t defaultValue) const {
      return m_writer.specValue(id, defaultValue);
    }

    bool isBound(uint32_t slot) const {
      return spec(slot, 1u) != 0;
    }

    ///////////////////////////////////////////////
    // Declarations
    void emitDcl(const DxbcShaderInstruction& ins);
    void emitDclGlobalFlags(const DxbcShaderInstruction& ins);
    void emitDclIndexRange(const DxbcShaderInstruction& ins);
    void emitDclTemps(const DxbcShaderInstruction& ins);
    void emitDclIndexableTemp(const DxbcShaderInstruction& ins);
    void emitDclInterfaceReg(const DxbcShaderInstruction& ins);
    void emitDclInput(uint32_t regIdx, uint32_t regDim, DxbcRegMask regMask, DxbcSystemValue sv, DxbcInterpolationMode im);
    void emitDclOutput(uint32_t regIdx, uint32_t regDim, DxbcRegMask regMask, DxbcSystemValue sv, DxbcInterpolationMode im);
    void emitDclConstantBuffer(const DxbcShaderInstruction& ins);
    void emitDclConstantBufferVar(uint32_t regIdx, uint32_t numConstants, bool asSsbo);
    void emitDclSampler(const DxbcShaderInstruction& ins);
    void emitDclStream(const DxbcShaderInstruction& ins);
    void emitDclResourceTyped(const DxbcShaderInstruction& ins);
    void emitDclResourceRawStructured(const DxbcShaderInstruction& ins);
    void emitDclThreadGroupSharedMemory(const DxbcShaderInstruction& ins);
    void emitDclGsInputPrimitive(const DxbcShaderInstruction& ins);
    void emitDclGsOutputTopology(const DxbcShaderInstruction& ins);
    void emitDclMaxOutputVertexCount(const DxbcShaderInstruction& ins);
    void emitDclInputControlPointCount(const DxbcShaderInstruction& ins);
    void emitDclOutputControlPointCount(const DxbcShaderInstruction& ins);
    void emitDclHsMaxTessFactor(const DxbcShaderInstruction& ins);
    void emitDclTessDomain(const DxbcShaderInstruction& ins);
    void emitDclTessPartitioning(const DxbcShaderInstruction& ins);
    void emitDclTessOutputPrimitive(const DxbcShaderInstruction& ins);
    void emitDclThreadGroup(const DxbcShaderInstruction& ins);
    void emitDclGsInstanceCount(const DxbcShaderInstruction& ins);
    void emitDclUavCounter(uint32_t regId);

    void emitDclImmediateConstantBuffer(const DxbcShaderInstruction& ins);
    void emitDclImmediateConstantBufferBaked(uint32_t dwordCount, const uint32_t* dwordArray);
    void emitDclImmediateConstantBufferUbo(uint32_t dwordCount, const uint32_t* dwordArray);
    void emitCustomData(const DxbcShaderInstruction& ins);

    ///////////////////////////////////////////////
    // Instructions
    void emitVectorAlu(const DxbcShaderInstruction& ins);
    void emitVectorCmov(const DxbcShaderInstruction& ins);
    void emitVectorCmp(const DxbcShaderInstruction& ins);
    void emitVectorDeriv(const DxbcShaderInstruction& ins);
    void emitVectorDot(const DxbcShaderInstruction& ins);
    void emitVectorIdiv(const DxbcShaderInstruction& ins);
    void emitVectorImul(const DxbcShaderInstruction& ins);
    void emitVectorMsad(const DxbcShaderInstruction& ins);
    void emitVectorShift(const DxbcShaderInstruction& ins);
    void emitVectorSinCos(const DxbcShaderInstruction& ins);
    std::array<std::string, 2> emitSinCos(const std::string& x);
    std::string select(const std::string& cond, uint32_t condCount, const DxbcGlslValue& t, const DxbcGlslValue& f);
    std::string compare(const char* op, const char* fn, const DxbcGlslValue& a, const DxbcGlslValue& b);
    void emitGeometryEmit(const DxbcShaderInstruction& ins);
    void emitAtomic(const DxbcShaderInstruction& ins);
    void emitAtomicCounter(const DxbcShaderInstruction& ins);
    void emitBarrier(const DxbcShaderInstruction& ins);
    void emitBitExtract(const DxbcShaderInstruction& ins);
    void emitBitInsert(const DxbcShaderInstruction& ins);
    void emitBitScan(const DxbcShaderInstruction& ins);
    void emitBufferQuery(const DxbcShaderInstruction& ins);
    void emitBufferLoad(const DxbcShaderInstruction& ins);
    void emitBufferStore(const DxbcShaderInstruction& ins);
    void emitConvertFloat16(const DxbcShaderInstruction& ins);
    void emitConvertFloat64(const DxbcShaderInstruction& ins);
    void emitHullShaderPhase(const DxbcShaderInstruction& ins);
    void emitHullShaderInstCnt(const DxbcShaderInstruction& ins);
    void emitInterpolate(const DxbcShaderInstruction& ins);
    void emitTextureQuery(const DxbcShaderInstruction& ins);
    void emitTextureQueryLod(const DxbcShaderInstruction& ins);
    void emitTextureQueryMs(const DxbcShaderInstruction& ins);
    void emitTextureQueryMsPos(const DxbcShaderInstruction& ins);
    void emitTextureFetch(const DxbcShaderInstruction& ins);
    void emitTextureGather(const DxbcShaderInstruction& ins);
    void emitTextureSample(const DxbcShaderInstruction& ins);
    void emitTypedUavLoad(const DxbcShaderInstruction& ins);
    void emitTypedUavStore(const DxbcShaderInstruction& ins);

    void emitControlFlowIf(const DxbcShaderInstruction& ins);
    void emitControlFlowElse(const DxbcShaderInstruction& ins);
    void emitControlFlowEndIf(const DxbcShaderInstruction& ins);
    void emitControlFlowSwitch(const DxbcShaderInstruction& ins);
    void emitControlFlowCase(const DxbcShaderInstruction& ins);
    void emitControlFlowDefault(const DxbcShaderInstruction& ins);
    void emitControlFlowEndSwitch(const DxbcShaderInstruction& ins);
    void emitControlFlowLoop(const DxbcShaderInstruction& ins);
    void emitControlFlowEndLoop(const DxbcShaderInstruction& ins);
    void emitControlFlowBreak(const DxbcShaderInstruction& ins);
    void emitControlFlowBreakc(const DxbcShaderInstruction& ins);
    void emitControlFlowRet(const DxbcShaderInstruction& ins);
    void emitControlFlowRetc(const DxbcShaderInstruction& ins);
    void emitControlFlowDiscard(const DxbcShaderInstruction& ins);
    void emitControlFlowLabel(const DxbcShaderInstruction& ins);
    void emitControlFlowCall(const DxbcShaderInstruction& ins);
    void emitControlFlowCallc(const DxbcShaderInstruction& ins);
    void emitControlFlow(const DxbcShaderInstruction& ins);

    ///////////////////////////////////////////////
    // Values
    DxbcGlslValue emitBuildConstVecf32(float x, float y, float z, float w, const DxbcRegMask& writeMask);
    DxbcGlslValue emitBuildConstVecu32(uint32_t x, uint32_t y, uint32_t z, uint32_t w, const DxbcRegMask& writeMask);
    DxbcGlslValue emitBuildConstVeci32(int32_t x, int32_t y, int32_t z, int32_t w, const DxbcRegMask& writeMask);
    DxbcGlslValue emitBuildConstVecf64(double xy, double zw, const DxbcRegMask& writeMask);
    DxbcGlslValue emitBuildVector(DxbcGlslValue scalar, uint32_t count);
    DxbcGlslValue emitBuildZeroVector(DxbcGlslType type);

    DxbcGlslValue emitRegisterBitcast(DxbcGlslValue srcValue, DxbcScalarType dstType);
    DxbcGlslValue emitRegisterSwizzle(DxbcGlslValue value, DxbcRegSwizzle swizzle, DxbcRegMask writeMask);
    DxbcGlslValue emitRegisterExtract(DxbcGlslValue value, DxbcRegMask mask);
    DxbcGlslValue emitRegisterInsert(DxbcGlslValue dstValue, DxbcGlslValue srcValue, DxbcRegMask srcMask);
    DxbcGlslValue emitRegisterConcat(DxbcGlslValue value1, DxbcGlslValue value2);
    DxbcGlslValue emitRegisterExtend(DxbcGlslValue value, uint32_t size);
    DxbcGlslValue emitRegisterAbsolute(DxbcGlslValue value);
    DxbcGlslValue emitRegisterNegate(DxbcGlslValue value);
    DxbcGlslValue emitRegisterZeroTest(DxbcGlslValue value, DxbcZeroTest test);
    DxbcGlslValue emitRegisterMaskBits(DxbcGlslValue value, uint32_t mask);
    DxbcGlslValue emitSrcOperandModifiers(DxbcGlslValue value, DxbcRegModifiers modifiers);
    DxbcGlslValue emitDstOperandModifiers(DxbcGlslValue value, DxbcOpModifiers modifiers);

    ///////////////////////////////////////////////
    // Registers
    DxbcGlslPointer emitGetTempPtr(const DxbcRegister& operand);
    DxbcGlslPointer emitGetIndexableTempPtr(const DxbcRegister& operand);
    DxbcGlslPointer emitGetInputPtr(const DxbcRegister& operand);
    DxbcGlslPointer emitGetOutputPtr(const DxbcRegister& operand);
    DxbcGlslPointer emitGetImmConstBufPtr(const DxbcRegister& operand);
    DxbcGlslPointer emitGetOperandPtr(const DxbcRegister& operand);
    DxbcGlslPointer getIndexableTempPtr(const DxbcRegister& operand, DxbcGlslValue vectorId);

    DxbcGlslValue emitIndexLoad(DxbcRegIndex index);
    DxbcGlslValue emitValueLoad(DxbcGlslPointer ptr);
    void emitValueStore(DxbcGlslPointer ptr, DxbcGlslValue value, DxbcRegMask writeMask);
    DxbcGlslValue emitRegisterLoadRaw(const DxbcRegister& reg);
    DxbcGlslValue emitConstantBufferLoad(const DxbcRegister& reg, DxbcRegMask writeMask);
    DxbcGlslValue emitRegisterLoad(const DxbcRegister& reg, DxbcRegMask writeMask);
    void emitRegisterStore(const DxbcRegister& reg, DxbcGlslValue value);

    ///////////////////////////////////////////////
    // Buffers and textures
    struct BufferInfo {
      DxbcImageInfo      image;
      DxbcScalarType     stype;
      DxbcResourceType   type;
      DxbcGlslBufferKind kind;
      std::string        name;
      uint32_t           slot;
      uint32_t           stride;
      uint32_t           align;
      bool               uav;
    };

    BufferInfo getBufferInfo(const DxbcRegister& reg);

    DxbcGlslValue emitRawBufferLoad(const DxbcRegister& operand, DxbcGlslValue elementIndex, DxbcRegMask writeMask);
    std::string rawBufferRead(const BufferInfo& info, const DxbcRegister& operand, const std::string& index);
    std::string constOffset(const DxbcShaderInstruction& ins, uint32_t imageLayerDim);
    std::string emitZeroTestCondition(const DxbcShaderInstruction& ins, const DxbcRegister& reg);
    void emitRawBufferStore(const DxbcRegister& operand, DxbcGlslValue elementIndex, DxbcGlslValue value);
    DxbcGlslValue emitQueryBufferSize(const DxbcRegister& resource);
    DxbcGlslValue emitQueryTexelBufferSize(const DxbcRegister& resource);
    DxbcGlslValue emitQueryTextureLods(const DxbcRegister& resource);
    DxbcGlslValue emitQueryTextureSamples(const DxbcRegister& resource);
    DxbcGlslValue emitQueryTextureSize(const DxbcRegister& resource, DxbcGlslValue lod);
    DxbcGlslValue emitCalcBufferIndexStructured(DxbcGlslValue structId, DxbcGlslValue structOffset, uint32_t structStride);
    DxbcGlslValue emitCalcBufferIndexRaw(DxbcGlslValue byteOffset);
    DxbcGlslValue emitCalcTexCoord(DxbcGlslValue coordVector, const DxbcImageInfo& imageInfo);
    DxbcGlslValue emitLoadTexCoord(const DxbcRegister& coordReg, const DxbcImageInfo& imageInfo);

    std::string textureObject(const DxbcRegister& texture);
    std::string sampledTexture(uint32_t textureId, uint32_t samplerId, bool depthCompare);
    std::string storageImage(uint32_t uavId);
    std::string bufferRange(const std::string& object) const;
    std::string pad1D(const DxbcImageInfo& image, const std::string& coord, uint32_t count, bool integer) const;
    std::string pad1DZero(const DxbcImageInfo& image, const std::string& value, bool integer) const;
    std::string imageVec4(DxbcScalarType type) const;
    std::string convertTexel(const std::string& value, const std::string& code, bool integer);
    std::string derivative(const char* fn, bool fine, bool coarse);
    std::string samplerTypeName(const DxbcImageInfo& image, DxbcScalarType stype, bool shadow, bool storage) const;
    GLenum imageTarget(const DxbcImageInfo& image) const;

    ///////////////////////////////////////////////
    // Shader setup and system values
    void emitInputSetup();
    void emitInputSetup(uint32_t vertexCount);
    void emitOutputSetup();
    void emitOutputMapping();
    void emitOutputDepthClamp();
    void emitInitWorkgroupMemory();

    DxbcGlslValue emitVsSystemValueLoad(DxbcSystemValue sv, DxbcRegMask mask);
    DxbcGlslValue emitGsSystemValueLoad(DxbcSystemValue sv, DxbcRegMask mask, uint32_t vertexId);
    DxbcGlslValue emitPsSystemValueLoad(DxbcSystemValue sv, DxbcRegMask mask);

    void emitVsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& value);
    void emitHsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& value);
    void emitGsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& value);
    void emitPsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& value);
    void emitDsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& value);

    void emitClipCullDecl(bool input, uint32_t numClip, uint32_t numCull);
    std::string clipDistanceArray();
    void emitClipCullStore(DxbcSystemValue sv);
    void emitClipCullLoad(DxbcSystemValue sv);

    std::string emitUavWriteTest(const BufferInfo& uav);

    void emitInit();
    void emitFunctionBegin(const std::string& name);
    void emitFunctionEnd();
    void emitMainFunctionBegin();

    void emitVsInit();
    void emitHsInit();
    void emitDsInit();
    void emitGsInit();
    void emitPsInit();
    void emitCsInit();

    void emitDeclareInputArray(uint32_t vertexCount);
    std::string emitInputValue(uint32_t regIdx, const std::string& vertex);
    void emitVaryingOutputs();
    void emitPsOutputs();
    void emitStageLayouts(std::stringstream& out);
    uint32_t glStream(uint32_t stream) const;

    void emitVsFinalize();
    void emitHsFinalize();
    void emitDsFinalize();
    void emitGsFinalize();
    void emitPsFinalize();
    void emitCsFinalize();

    void emitXfbOutputDeclarations();
    void emitXfbOutputLayouts();
    void emitXfbOutputSetup(uint32_t streamId, bool passthrough);

    void emitHsForkJoinPhase(const DxbcGlslHsForkJoinPhase& phase);
    void emitNewHullShaderControlPointPhase();
    void emitNewHullShaderPassthroughPhase();
    void emitNewHullShaderForkJoinPhase();
    void emitHsOutputSetup();

    void emitSamplePosArray();

    ///////////////////////////////////////////////
    // Utilities
    DxbcGlslCfgBlock* cfgFindBlock(const std::initializer_list<DxbcGlslCfgType>& types);

    uint32_t getTexSizeDim(const DxbcImageInfo& imageType) const;
    uint32_t getTexLayerDim(const DxbcImageInfo& imageType) const;
    uint32_t getTexCoordDim(const DxbcImageInfo& imageType) const;
    DxbcRegMask getTexCoordMask(const DxbcImageInfo& imageType) const;

    DxbcGlslType getInputRegType(uint32_t regIdx) const;
    DxbcGlslType getOutputRegType(uint32_t regIdx) const;
    DxbcImageInfo getResourceType(DxbcResourceDim resourceType, bool isUav) const;

    bool isDoubleType(DxbcScalarType type) const;
    bool caseBlockIsFallthrough() const;

    std::string getFunctionName(uint32_t functionNr);
    DxbcGlslHsForkJoinPhase* getCurrentHsForkJoinPhase();

    bool isVertex()   const { return m_programInfo.type() == DxbcProgramType::VertexShader; }
    bool isHull()     const { return m_programInfo.type() == DxbcProgramType::HullShader; }
    bool isDomain()   const { return m_programInfo.type() == DxbcProgramType::DomainShader; }
    bool isGeometry() const { return m_programInfo.type() == DxbcProgramType::GeometryShader; }
    bool isPixel()    const { return m_programInfo.type() == DxbcProgramType::PixelShader; }
    bool isCompute()  const { return m_programInfo.type() == DxbcProgramType::ComputeShader; }

  };

}
