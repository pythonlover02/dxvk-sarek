#include "dxbc_glsl_compiler.h"

#include <cstring>

namespace dxvk {

  constexpr uint32_t Icb_BindingSlotId   = 14;
  constexpr uint32_t Icb_MaxBakedDwords  = 16;

  DxbcGlslCompiler::DxbcGlslCompiler(
    const DxbcGlslInput&      input,
    const DxbcAnalysisInfo&   analysis,
    const gl::GlslOptions*    options,
          gl::GlslShader*     result)
  : m_input       (input),
    m_moduleInfo  (input.moduleInfo()),
    m_programInfo (input.passthrough ? DxbcProgramInfo(DxbcProgramType::GeometryShader) : input.programInfo),
    m_isgn        (input.passthrough ? input.osgn : input.isgn),
    m_osgn        (input.osgn),
    m_psgn        (input.psgn),
    m_analysis    (&analysis),
    m_writer      (GL_VERTEX_SHADER, options ? *options : m_defaultOptions, result ? *result : m_defaultResult),
    m_result      (result ? *result : m_defaultResult),
    m_emit        (options != nullptr) {
    // Working out the interface must not depend on what the driver
    // can do, so assume everything there
    if (!options) {
      m_defaultOptions.dialect = gl::GlslDialect::Glsl430;
      m_defaultOptions.storageBuffers = true;
    }

    // The writer needs the stage, set it up again with the right one
    GLenum stage = GL_VERTEX_SHADER;

    switch (m_programInfo.type()) {
      case DxbcProgramType::VertexShader:   stage = GL_VERTEX_SHADER;          break;
      case DxbcProgramType::HullShader:     stage = GL_TESS_CONTROL_SHADER;    break;
      case DxbcProgramType::DomainShader:   stage = GL_TESS_EVALUATION_SHADER; break;
      case DxbcProgramType::GeometryShader: stage = GL_GEOMETRY_SHADER;        break;
      case DxbcProgramType::PixelShader:    stage = GL_FRAGMENT_SHADER;        break;
      case DxbcProgramType::ComputeShader:  stage = GL_COMPUTE_SHADER;         break;
      default: break;
    }

    m_writer.setStage(stage);

    for (uint32_t i = 0; i < DxbcMaxInterfaceRegs; i++) {
      m_vRegs.at(i) = DxbcGlslPointer { };
      m_oRegs.at(i) = DxbcGlslPointer { };
    }

    m_code = &m_mainCode;

    this->emitInit();
  }


  void DxbcGlslCompiler::processInstruction(const DxbcShaderInstruction& ins) {
    m_lastOp = m_currOp;
    m_currOp = ins.op;

    switch (ins.opClass) {
      case DxbcInstClass::Declaration:        return this->emitDcl(ins);
      case DxbcInstClass::CustomData:         return this->emitCustomData(ins);
      case DxbcInstClass::Atomic:             return this->emitAtomic(ins);
      case DxbcInstClass::AtomicCounter:      return this->emitAtomicCounter(ins);
      case DxbcInstClass::Barrier:            return this->emitBarrier(ins);
      case DxbcInstClass::BitExtract:         return this->emitBitExtract(ins);
      case DxbcInstClass::BitInsert:          return this->emitBitInsert(ins);
      case DxbcInstClass::BitScan:            return this->emitBitScan(ins);
      case DxbcInstClass::BufferQuery:        return this->emitBufferQuery(ins);
      case DxbcInstClass::BufferLoad:         return this->emitBufferLoad(ins);
      case DxbcInstClass::BufferStore:        return this->emitBufferStore(ins);
      case DxbcInstClass::ConvertFloat16:     return this->emitConvertFloat16(ins);
      case DxbcInstClass::ConvertFloat64:     return this->emitConvertFloat64(ins);
      case DxbcInstClass::ControlFlow:        return this->emitControlFlow(ins);
      case DxbcInstClass::GeometryEmit:       return this->emitGeometryEmit(ins);
      case DxbcInstClass::HullShaderPhase:    return this->emitHullShaderPhase(ins);
      case DxbcInstClass::HullShaderInstCnt:  return this->emitHullShaderInstCnt(ins);
      case DxbcInstClass::Interpolate:        return this->emitInterpolate(ins);
      case DxbcInstClass::NoOperation:        return;
      case DxbcInstClass::TextureQuery:       return this->emitTextureQuery(ins);
      case DxbcInstClass::TextureQueryLod:    return this->emitTextureQueryLod(ins);
      case DxbcInstClass::TextureQueryMs:     return this->emitTextureQueryMs(ins);
      case DxbcInstClass::TextureQueryMsPos:  return this->emitTextureQueryMsPos(ins);
      case DxbcInstClass::TextureFetch:       return this->emitTextureFetch(ins);
      case DxbcInstClass::TextureGather:      return this->emitTextureGather(ins);
      case DxbcInstClass::TextureSample:      return this->emitTextureSample(ins);
      case DxbcInstClass::TypedUavLoad:       return this->emitTypedUavLoad(ins);
      case DxbcInstClass::TypedUavStore:      return this->emitTypedUavStore(ins);
      case DxbcInstClass::VectorAlu:          return this->emitVectorAlu(ins);
      case DxbcInstClass::VectorCmov:         return this->emitVectorCmov(ins);
      case DxbcInstClass::VectorCmp:          return this->emitVectorCmp(ins);
      case DxbcInstClass::VectorDeriv:        return this->emitVectorDeriv(ins);
      case DxbcInstClass::VectorDot:          return this->emitVectorDot(ins);
      case DxbcInstClass::VectorIdiv:         return this->emitVectorIdiv(ins);
      case DxbcInstClass::VectorImul:         return this->emitVectorImul(ins);
      case DxbcInstClass::VectorMsad:         return this->emitVectorMsad(ins);
      case DxbcInstClass::VectorShift:        return this->emitVectorShift(ins);
      case DxbcInstClass::VectorSinCos:       return this->emitVectorSinCos(ins);

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled opcode class: ", ins.op));
    }
  }


  DxvkShaderCreateInfo DxbcGlslCompiler::info() const {
    DxvkShaderCreateInfo info;
    info.stage = m_programInfo.shaderStage();
    info.resourceSlotCount = m_resourceSlots.size();
    info.resourceSlots = m_resourceSlots.data();
    info.inputMask = m_inputMask;
    info.outputMask = m_outputMask;
    info.uniformSize = m_immConstData.size();
    info.uniformData = m_immConstData.data();

    if (m_moduleInfo.xfb) {
      info.xfbRasterizedStream = m_moduleInfo.xfb->rasterizedStream;

      for (uint32_t i = 0; i < 4; i++)
        info.xfbStrides[i] = m_moduleInfo.xfb->strides[i];
    }

    return info;
  }


  gl::GlslStageInfo DxbcGlslCompiler::stageInfo() const {
    gl::GlslStageInfo info;

    if (isVertex()) {
      info.inputMask = m_inputMask;
    } else if (isPixel()) {
      for (uint32_t i = 0; i < DxbcMaxInterfaceRegs; i++) {
        if (m_inputMask & (1u << i))
          info.inputInterpolation[i] = m_vInterpolation[i];
      }

      info.inputMask = m_inputMask;
    } else if (isHull()) {
      switch (m_hs.partitioning) {
        case 1: info.tessSpacing = spv::ExecutionModeSpacingEqual;          break;
        case 2: info.tessSpacing = spv::ExecutionModeSpacingFractionalOdd;  break;
        case 3: info.tessSpacing = spv::ExecutionModeSpacingFractionalEven; break;
        default: break;
      }

      switch (m_hs.primitive) {
        case 1: info.tessPointMode = true; break;
        case 3: info.tessVertexOrder = spv::ExecutionModeVertexOrderCw;  break;
        case 4: info.tessVertexOrder = spv::ExecutionModeVertexOrderCcw; break;
        default: break;
      }
    }

    return info;
  }


  ///////////////////////////////////////////////////////////////
  // Code helpers

  void DxbcGlslCompiler::line(const std::string& text) {
    m_code->push_back(std::string(2 * m_indent, ' ') + text);
  }


  void DxbcGlslCompiler::open(const std::string& header) {
    line(header);
    m_indent += 1;
  }


  void DxbcGlslCompiler::close(const std::string& footer) {
    m_indent -= 1;
    line(footer);
  }


  void DxbcGlslCompiler::elseBranch(const std::string& header) {
    m_indent -= 1;
    line(header);
    m_indent += 1;
  }


  std::string DxbcGlslCompiler::temp(const DxbcGlslType& type, const std::string& expr) {
    std::string name = "_t" + std::to_string(m_tempCount++);
    line(typeName(type) + " " + name + " = " + expr + ";");
    return name;
  }


  DxbcGlslValue DxbcGlslCompiler::materialize(const DxbcGlslValue& v) {
    bool simple = !v.expr.empty();

    for (char c : v.expr)
      simple &= std::isalnum(uint8_t(c)) || c == '_' || c == '.';

    if (simple)
      return v;

    return value(v.type, temp(v.type, v.expr));
  }


  std::string DxbcGlslCompiler::scalarTypeName(DxbcScalarType type) const {
    switch (type) {
      case DxbcScalarType::Uint32:  return "uint";
      case DxbcScalarType::Sint32:  return "int";
      case DxbcScalarType::Float32: return "float";
      case DxbcScalarType::Float64: return "double";
      case DxbcScalarType::Bool:    return "bool";
      default: throw DxvkError("DxbcGlslCompiler: Invalid scalar type");
    }
  }


  std::string DxbcGlslCompiler::vectorTypeName(DxbcScalarType type, uint32_t count) const {
    if (count == 1)
      return scalarTypeName(type);

    const char* prefix = "vec";

    switch (type) {
      case DxbcScalarType::Uint32:  prefix = "uvec"; break;
      case DxbcScalarType::Sint32:  prefix = "ivec"; break;
      case DxbcScalarType::Float32: prefix = "vec";  break;
      case DxbcScalarType::Float64: prefix = "dvec"; break;
      case DxbcScalarType::Bool:    prefix = "bvec"; break;
      default: throw DxvkError("DxbcGlslCompiler: Invalid vector type");
    }

    return prefix + std::to_string(count);
  }


  std::string DxbcGlslCompiler::typeName(const DxbcGlslType& type) const {
    return vectorTypeName(type.ctype, type.ccount);
  }


  std::string DxbcGlslCompiler::floatLiteral(float v) const {
    return m_writer.floatLiteral(v);
  }


  std::string DxbcGlslCompiler::literal(DxbcScalarType type, uint32_t bits) const {
    switch (type) {
      case DxbcScalarType::Uint32:  return std::to_string(bits) + "u";
      case DxbcScalarType::Sint32: {
        int32_t v = int32_t(bits);
        // The most negative value is not a literal
        if (v == std::numeric_limits<int32_t>::min())
          return "int(0x80000000u)";
        return v < 0 ? "(" + std::to_string(v) + ")" : std::to_string(v);
      }
      case DxbcScalarType::Float32: {
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return floatLiteral(f);
      }
      case DxbcScalarType::Bool:    return bits ? "true" : "false";
      default: throw DxvkError("DxbcGlslCompiler: Invalid literal type");
    }
  }


  std::string DxbcGlslCompiler::component(const std::string& expr, uint32_t index, uint32_t count) const {
    if (count == 1)
      return expr;

    return expr + "." + componentName(index);
  }


  void DxbcGlslCompiler::addResourceSlot(uint32_t slot, VkDescriptorType type, VkImageViewType view, VkAccessFlags access) {
    DxvkResourceSlot resource;
    resource.slot   = slot;
    resource.type   = type;
    resource.view   = view;
    resource.access = access;
    m_resourceSlots.push_back(resource);
  }


  ///////////////////////////////////////////////////////////////
  // Declarations

  void DxbcGlslCompiler::emitDcl(const DxbcShaderInstruction& ins) {
    switch (ins.op) {
      case DxbcOpcode::DclGlobalFlags:
        return this->emitDclGlobalFlags(ins);

      case DxbcOpcode::DclIndexRange:
        return this->emitDclIndexRange(ins);

      case DxbcOpcode::DclTemps:
        return this->emitDclTemps(ins);

      case DxbcOpcode::DclIndexableTemp:
        return this->emitDclIndexableTemp(ins);

      case DxbcOpcode::DclInput:
      case DxbcOpcode::DclInputSgv:
      case DxbcOpcode::DclInputSiv:
      case DxbcOpcode::DclInputPs:
      case DxbcOpcode::DclInputPsSgv:
      case DxbcOpcode::DclInputPsSiv:
      case DxbcOpcode::DclOutput:
      case DxbcOpcode::DclOutputSgv:
      case DxbcOpcode::DclOutputSiv:
        return this->emitDclInterfaceReg(ins);

      case DxbcOpcode::DclConstantBuffer:
        return this->emitDclConstantBuffer(ins);

      case DxbcOpcode::DclSampler:
        return this->emitDclSampler(ins);

      case DxbcOpcode::DclStream:
        return this->emitDclStream(ins);

      case DxbcOpcode::DclUavTyped:
      case DxbcOpcode::DclResource:
        return this->emitDclResourceTyped(ins);

      case DxbcOpcode::DclUavRaw:
      case DxbcOpcode::DclResourceRaw:
      case DxbcOpcode::DclUavStructured:
      case DxbcOpcode::DclResourceStructured:
        return this->emitDclResourceRawStructured(ins);

      case DxbcOpcode::DclThreadGroupSharedMemoryRaw:
      case DxbcOpcode::DclThreadGroupSharedMemoryStructured:
        return this->emitDclThreadGroupSharedMemory(ins);

      case DxbcOpcode::DclGsInputPrimitive:
        return this->emitDclGsInputPrimitive(ins);

      case DxbcOpcode::DclGsOutputPrimitiveTopology:
        return this->emitDclGsOutputTopology(ins);

      case DxbcOpcode::DclMaxOutputVertexCount:
        return this->emitDclMaxOutputVertexCount(ins);

      case DxbcOpcode::DclInputControlPointCount:
        return this->emitDclInputControlPointCount(ins);

      case DxbcOpcode::DclOutputControlPointCount:
        return this->emitDclOutputControlPointCount(ins);

      case DxbcOpcode::DclHsMaxTessFactor:
        return this->emitDclHsMaxTessFactor(ins);

      case DxbcOpcode::DclTessDomain:
        return this->emitDclTessDomain(ins);

      case DxbcOpcode::DclTessPartitioning:
        return this->emitDclTessPartitioning(ins);

      case DxbcOpcode::DclTessOutputPrimitive:
        return this->emitDclTessOutputPrimitive(ins);

      case DxbcOpcode::DclThreadGroup:
        return this->emitDclThreadGroup(ins);

      case DxbcOpcode::DclGsInstanceCount:
        return this->emitDclGsInstanceCount(ins);

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled opcode: ", ins.op));
    }
  }


  void DxbcGlslCompiler::emitDclGlobalFlags(const DxbcShaderInstruction& ins) {
    const DxbcGlobalFlags flags = ins.controls.globalFlags();

    if (flags.test(DxbcGlobalFlag::EarlyFragmentTests))
      m_ps.earlyFragmentTests = true;
  }


  void DxbcGlslCompiler::emitDclIndexRange(const DxbcShaderInstruction& ins) {
    uint32_t index = ins.dst[0].idxDim - 1u;

    DxbcGlslIndexRange range = { };
    range.type = ins.dst[0].type;
    range.start = ins.dst[0].idx[index].offset;
    range.length = ins.imm[0].u32;

    m_indexRanges.push_back(range);
  }


  void DxbcGlslCompiler::emitDclTemps(const DxbcShaderInstruction& ins) {
    // Temps are declared on demand
  }


  void DxbcGlslCompiler::emitDclIndexableTemp(const DxbcShaderInstruction& ins) {
    const uint32_t regId = ins.imm[0].u32;

    DxbcGlslType type = { DxbcScalarType::Float32, m_analysis->xRegMasks.at(regId).minComponents() };
    uint32_t length = ins.imm[1].u32;

    if (regId >= m_xRegs.size())
      m_xRegs.resize(regId + 1);

    m_xRegs.at(regId).ccount  = type.ccount;
    m_xRegs.at(regId).alength = length;

    m_decls << typeName(type) << " x" << regId << "[" << std::max(length, 1u) << "];\n";
  }


  void DxbcGlslCompiler::emitDclInterfaceReg(const DxbcShaderInstruction& ins) {
    switch (ins.dst[0].type) {
      case DxbcOperandType::InputControlPoint:
        if (!isHull())
          break;
        [[fallthrough]];

      case DxbcOperandType::Input:
      case DxbcOperandType::Output: {
        uint32_t regDim = 0;
        uint32_t regIdx = 0;

        if (ins.dst[0].idxDim == 2) {
          regDim = ins.dst[0].idx[0].offset;
          regIdx = ins.dst[0].idx[1].offset;
        } else if (ins.dst[0].idxDim == 1) {
          regIdx = ins.dst[0].idx[0].offset;
        } else {
          Logger::err(str::format("DxbcGlslCompiler: ", ins.op, ": Invalid index dimension"));
          return;
        }

        const bool hasSv =
            ins.op == DxbcOpcode::DclInputSgv
         || ins.op == DxbcOpcode::DclInputSiv
         || ins.op == DxbcOpcode::DclInputPsSgv
         || ins.op == DxbcOpcode::DclInputPsSiv
         || ins.op == DxbcOpcode::DclOutputSgv
         || ins.op == DxbcOpcode::DclOutputSiv;

        DxbcSystemValue sv = DxbcSystemValue::None;

        if (hasSv)
          sv = static_cast<DxbcSystemValue>(ins.imm[0].u32);

        const bool hasInterpolationMode =
            ins.op == DxbcOpcode::DclInputPs
         || ins.op == DxbcOpcode::DclInputPsSiv;

        DxbcInterpolationMode im = DxbcInterpolationMode::Undefined;

        if (hasInterpolationMode)
          im = ins.controls.interpolation();

        switch (ins.op) {
          case DxbcOpcode::DclInput:
          case DxbcOpcode::DclInputSgv:
          case DxbcOpcode::DclInputSiv:
          case DxbcOpcode::DclInputPs:
          case DxbcOpcode::DclInputPsSgv:
          case DxbcOpcode::DclInputPsSiv:
            this->emitDclInput(regIdx, regDim, ins.dst[0].mask, sv, im);
            break;

          case DxbcOpcode::DclOutput:
          case DxbcOpcode::DclOutputSgv:
          case DxbcOpcode::DclOutputSiv:
            this->emitDclOutput(regIdx, regDim, ins.dst[0].mask, sv, im);
            break;

          default:
            Logger::err(str::format("DxbcGlslCompiler: Unexpected opcode: ", ins.op));
        }
      } break;

      case DxbcOperandType::InputThreadId:
        m_cs.builtinGlobalInvocationId = true;
        break;

      case DxbcOperandType::InputThreadGroupId:
        m_cs.builtinWorkgroupId = true;
        break;

      case DxbcOperandType::InputThreadIdInGroup:
        m_cs.builtinLocalInvocationId = true;
        break;

      case DxbcOperandType::InputThreadIndexInGroup:
        m_cs.builtinLocalInvocationIndex = true;
        break;

      case DxbcOperandType::InputCoverageMask:
        m_ps.builtinSampleMaskIn = true;
        break;

      case DxbcOperandType::OutputCoverageMask:
        if (!m_ps.builtinSampleMaskOut) {
          m_ps.builtinSampleMaskOut = true;
          m_decls << "uint oMask = 0xffffffffu;\n";
        }
        break;

      case DxbcOperandType::OutputDepth:
      case DxbcOperandType::OutputDepthGe:
      case DxbcOperandType::OutputDepthLe:
        if (!m_ps.builtinDepth) {
          m_ps.builtinDepth = true;
          m_decls << "float oDepth = 0.0;\n";
        }

        if (ins.dst[0].type == DxbcOperandType::OutputDepthGe)
          m_ps.depthGreater = true;
        if (ins.dst[0].type == DxbcOperandType::OutputDepthLe)
          m_ps.depthLess = true;
        break;

      case DxbcOperandType::OutputStencilRef:
        if (!m_ps.builtinStencilRef) {
          m_ps.builtinStencilRef = true;
          m_decls << "int oStencilRef = 0;\n";
        }
        break;

      case DxbcOperandType::InputPrimitiveId:
        m_primitiveIdIn = true;
        break;

      case DxbcOperandType::InputDomainPoint:
        m_ds.builtinTessCoord = true;
        break;

      case DxbcOperandType::InputForkInstanceId:
      case DxbcOperandType::InputJoinInstanceId: {
        auto phase = this->getCurrentHsForkJoinPhase();

        if (phase)
          phase->usesInstanceId = true;
      } break;

      case DxbcOperandType::OutputControlPointId:
        // Maps to the invocation ID
        break;

      case DxbcOperandType::InputPatchConstant:
      case DxbcOperandType::OutputControlPoint:
        // Global input and output arrays
        break;

      case DxbcOperandType::InputGsInstanceId:
        m_gs.builtinInvocationId = true;
        break;

      default:
        Logger::err(str::format("DxbcGlslCompiler: Unsupported operand type declaration: ", ins.dst[0].type));
    }
  }


  void DxbcGlslCompiler::emitDclInput(
          uint32_t                regIdx,
          uint32_t                regDim,
          DxbcRegMask             regMask,
          DxbcSystemValue         sv,
          DxbcInterpolationMode   im) {
    if (m_vRegs.at(regIdx).name.empty() && sv == DxbcSystemValue::None) {
      const DxbcGlslType regType = getInputRegType(regIdx);

      std::string name = "v" + std::to_string(regIdx);
      m_vRegs.at(regIdx) = { regType, name };

      uint8_t bits = 0;

      if (im == DxbcInterpolationMode::Constant)
        bits |= gl::GlslInterpolationFlat;

      if (im == DxbcInterpolationMode::LinearCentroid
       || im == DxbcInterpolationMode::LinearNoPerspectiveCentroid)
        bits |= gl::GlslInterpolationCentroid;

      if (im == DxbcInterpolationMode::LinearNoPerspective
       || im == DxbcInterpolationMode::LinearNoPerspectiveCentroid
       || im == DxbcInterpolationMode::LinearNoPerspectiveSample)
        bits |= gl::GlslInterpolationNoPerspective;

      if (im == DxbcInterpolationMode::LinearSample
       || im == DxbcInterpolationMode::LinearNoPerspectiveSample) {
        bits |= gl::GlslInterpolationSample;
        m_ps.sampleRateShading = true;
      }

      // Integer inputs cannot be interpolated
      if (isPixel() && regType.ctype != DxbcScalarType::Float32)
        bits |= gl::GlslInterpolationFlat;

      m_vInterpolation.at(regIdx) = bits;

      // The stage input itself is read by the input setup code
      m_vRegDims.at(regIdx) = regDim;

      m_inputMask |= 1u << regIdx;
      m_vArrayLength = std::max(m_vArrayLength, regIdx + 1);
    } else if (sv != DxbcSystemValue::None) {
      bool skipSv = sv == DxbcSystemValue::ClipDistance
                 || sv == DxbcSystemValue::CullDistance;

      if (!skipSv)
        m_vMappings.push_back({ regIdx, regMask, sv });
    }
  }


  void DxbcGlslCompiler::emitDclOutput(
          uint32_t                regIdx,
          uint32_t                regDim,
          DxbcRegMask             regMask,
          DxbcSystemValue         sv,
          DxbcInterpolationMode   im) {
    if (sv != DxbcSystemValue::None
     && sv != DxbcSystemValue::ClipDistance
     && sv != DxbcSystemValue::CullDistance)
      m_oMappings.push_back({ regIdx, regMask, sv });

    if (sv == DxbcSystemValue::Position)
      m_oPosition = true;

    if (isHull()) {
      // Hull shaders do not use standard outputs
      if (getCurrentHsForkJoinPhase() != nullptr)
        m_hs.outputPerPatchMask |= 1 << regIdx;
    } else if (m_oRegs.at(regIdx).name.empty()) {
      const DxbcGlslType regType = getOutputRegType(regIdx);

      std::string name = "o" + std::to_string(regIdx);
      m_oRegs.at(regIdx) = { regType, name };

      // Outputs live in private registers, the output setup copies them
      // to the stage outputs. In xfb mode and for geometry shader system
      // values, they only feed what is set up when emitting a vertex.
      bool output = true;

      if (m_moduleInfo.xfb != nullptr)
        output = false;

      if (isGeometry() && sv != DxbcSystemValue::None)
        output = false;

      if (regDim)
        m_decls << typeName(regType) << " " << name << "[" << regDim << "];\n";
      else
        m_decls << typeName(regType) << " " << name << ";\n";

      if (output) {
        m_oOutputs |= 1u << regIdx;

        if (sv == DxbcSystemValue::Position && m_moduleInfo.options.invariantPosition)
          m_invariantPosition = true;
      }

      m_outputMask |= 1u << regIdx;
    }
  }


  void DxbcGlslCompiler::emitDclConstantBuffer(const DxbcShaderInstruction& ins) {
    uint32_t bufferId     = ins.dst[0].idx[0].offset;
    uint32_t elementCount = ins.dst[0].idx[1].offset;

    // With dynamic indexing, games will often index constant buffers
    // out of bounds. Declare an upper bound to stay within spec.
    if (ins.controls.accessType() == DxbcConstantBufferAccessType::DynamicallyIndexed)
      elementCount = 4096;

    bool asSsbo = m_moduleInfo.options.dynamicIndexedConstantBufferAsSsbo
      && ins.controls.accessType() == DxbcConstantBufferAccessType::DynamicallyIndexed;

    this->emitDclConstantBufferVar(bufferId, elementCount, asSsbo);
  }


  void DxbcGlslCompiler::emitDclConstantBufferVar(
          uint32_t                regIdx,
          uint32_t                numConstants,
          bool                    asSsbo) {
    uint32_t bindingId = computeConstantBufferBinding(m_programInfo.type(), regIdx);

    m_constantBuffers.at(regIdx) = std::max(numConstants, 1u);
    m_constantBufferSsbo.at(regIdx) = asSsbo;

    addResourceSlot(bindingId,
      asSsbo ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_UNIFORM_READ_BIT);
  }


  void DxbcGlslCompiler::emitDclSampler(const DxbcShaderInstruction& ins) {
    const uint32_t samplerId = ins.dst[0].idx[0].offset;

    uint32_t bindingId = computeSamplerBinding(m_programInfo.type(), samplerId);
    m_samplers.at(samplerId) = bindingId;

    addResourceSlot(bindingId, VK_DESCRIPTOR_TYPE_SAMPLER,
      VK_IMAGE_VIEW_TYPE_MAX_ENUM, 0);
  }


  void DxbcGlslCompiler::emitDclStream(const DxbcShaderInstruction& ins) {
    if (ins.dst[0].idx[0].offset != 0 && m_moduleInfo.xfb == nullptr)
      Logger::err("Dxbc: Multiple streams not supported");
  }


  void DxbcGlslCompiler::emitDclResourceTyped(const DxbcShaderInstruction& ins) {
    const uint32_t registerId = ins.dst[0].idx[0].offset;
    const bool isUav = ins.op == DxbcOpcode::DclUavTyped;

    const DxbcResourceDim resourceType = ins.controls.resourceDim();

    auto xType = static_cast<DxbcResourceReturnType>(bit::extract(ins.imm[0].u32, 0, 3));
    auto yType = static_cast<DxbcResourceReturnType>(bit::extract(ins.imm[0].u32, 4, 7));
    auto zType = static_cast<DxbcResourceReturnType>(bit::extract(ins.imm[0].u32, 8, 11));
    auto wType = static_cast<DxbcResourceReturnType>(bit::extract(ins.imm[0].u32, 12, 15));

    if ((xType != yType) || (xType != zType) || (xType != wType))
      Logger::warn("DxbcGlslCompiler: dcl_resource: Ignoring resource return types");

    const DxbcScalarType sampledType = [xType] {
      switch (xType) {
        case DxbcResourceReturnType::Mixed: return DxbcScalarType::Uint32;
        case DxbcResourceReturnType::Snorm: return DxbcScalarType::Float32;
        case DxbcResourceReturnType::Unorm: return DxbcScalarType::Float32;
        case DxbcResourceReturnType::Float: return DxbcScalarType::Float32;
        case DxbcResourceReturnType::Sint:  return DxbcScalarType::Sint32;
        case DxbcResourceReturnType::Uint:  return DxbcScalarType::Uint32;
        default: throw DxvkError(str::format("DxbcGlslCompiler: Invalid sampled type: ", xType));
      }
    }();

    const DxbcImageInfo typeInfo = getResourceType(resourceType, isUav);

    uint32_t bindingId = isUav
      ? computeUavBinding(m_programInfo.type(), registerId)
      : computeSrvBinding(m_programInfo.type(), registerId);

    DxbcGlslResource& res = isUav
      ? static_cast<DxbcGlslResource&>(m_uavs.at(registerId))
      : m_textures.at(registerId);

    res.declared    = true;
    res.type        = DxbcResourceType::Typed;
    res.imageInfo   = typeInfo;
    res.sampledType = sampledType;
    res.slot        = bindingId;
    res.coherent    = ins.controls.uavFlags().test(DxbcUavFlag::GloballyCoherent);

    VkDescriptorType descriptorType;

    if (isUav) {
      descriptorType = resourceType == DxbcResourceDim::Buffer
        ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER
        : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
      res.access = m_analysis->uavInfos[registerId].accessFlags;
    } else {
      descriptorType = resourceType == DxbcResourceDim::Buffer
        ? VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER
        : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
      res.access = VK_ACCESS_SHADER_READ_BIT;
    }

    addResourceSlot(bindingId, descriptorType, typeInfo.vtype, res.access);
  }


  void DxbcGlslCompiler::emitDclResourceRawStructured(const DxbcShaderInstruction& ins) {
    const uint32_t registerId = ins.dst[0].idx[0].offset;

    const bool isUav = ins.op == DxbcOpcode::DclUavRaw
                    || ins.op == DxbcOpcode::DclUavStructured;

    const bool isStructured = ins.op == DxbcOpcode::DclUavStructured
                           || ins.op == DxbcOpcode::DclResourceStructured;

    const DxbcImageInfo typeInfo = { spv::DimBuffer, 0, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_MAX_ENUM };

    DxbcResourceType resType = isStructured
      ? DxbcResourceType::Structured
      : DxbcResourceType::Raw;

    uint32_t resStride = isStructured ? ins.imm[0].u32 : 0;
    uint32_t resAlign  = isStructured ? (resStride & -resStride) : 16;

    uint32_t bindingId = isUav
      ? computeUavBinding(m_programInfo.type(), registerId)
      : computeSrvBinding(m_programInfo.type(), registerId);

    bool useRawSsbo = m_moduleInfo.options.minSsboAlignment <= resAlign;

    DxbcGlslResource& res = isUav
      ? static_cast<DxbcGlslResource&>(m_uavs.at(registerId))
      : m_textures.at(registerId);

    res.declared     = true;
    res.type         = resType;
    res.imageInfo    = typeInfo;
    res.sampledType  = DxbcScalarType::Uint32;
    res.slot         = bindingId;
    res.structStride = resStride;
    res.structAlign  = resAlign;
    res.bufferKind   = useRawSsbo ? DxbcGlslBufferKind::Storage : DxbcGlslBufferKind::Texel;
    res.coherent     = ins.controls.uavFlags().test(DxbcUavFlag::GloballyCoherent);
    res.access       = isUav
      ? m_analysis->uavInfos[registerId].accessFlags
      : VK_ACCESS_SHADER_READ_BIT;

    VkDescriptorType descriptorType = useRawSsbo
      ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
      : (isUav
        ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER
        : VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER);

    addResourceSlot(bindingId, descriptorType, VK_IMAGE_VIEW_TYPE_MAX_ENUM, res.access);
  }


  void DxbcGlslCompiler::emitDclThreadGroupSharedMemory(const DxbcShaderInstruction& ins) {
    const bool isStructured = ins.op == DxbcOpcode::DclThreadGroupSharedMemoryStructured;

    const uint32_t regId = ins.dst[0].idx[0].offset;

    if (regId >= m_gRegs.size())
      m_gRegs.resize(regId + 1);

    const uint32_t elementStride = isStructured ? ins.imm[0].u32 : 0;
    const uint32_t elementCount  = isStructured ? ins.imm[1].u32 : ins.imm[0].u32;

    uint32_t length = isStructured
      ? elementCount * elementStride / 4
      : elementCount / 4;

    m_gRegs[regId].type = isStructured
      ? DxbcResourceType::Structured
      : DxbcResourceType::Raw;
    m_gRegs[regId].elementStride = elementStride;
    m_gRegs[regId].elementCount  = elementCount;
    m_gRegs[regId].name = "g" + std::to_string(regId);

    m_decls << "shared uint " << m_gRegs[regId].name << "[" << std::max(length, 1u) << "];\n";
  }


  void DxbcGlslCompiler::emitDclGsInputPrimitive(const DxbcShaderInstruction& ins) {
    switch (ins.controls.primitive()) {
      case DxbcPrimitive::Point:
      case DxbcPrimitive::Line:
      case DxbcPrimitive::Triangle:
      case DxbcPrimitive::LineAdj:
      case DxbcPrimitive::TriangleAdj:
        break;
      default: throw DxvkError("DxbcGlslCompiler: Unsupported primitive type");
    }

    m_gs.inputPrimitive = ins.controls.primitive();
    m_vArray = true;
  }


  void DxbcGlslCompiler::emitDclGsOutputTopology(const DxbcShaderInstruction& ins) {
    switch (ins.controls.primitiveTopology()) {
      case DxbcPrimitiveTopology::PointList:
      case DxbcPrimitiveTopology::LineStrip:
      case DxbcPrimitiveTopology::TriangleStrip:
        break;
      default: throw DxvkError("DxbcGlslCompiler: Unsupported primitive topology");
    }

    m_gs.outputTopology = ins.controls.primitiveTopology();
  }


  void DxbcGlslCompiler::emitDclMaxOutputVertexCount(const DxbcShaderInstruction& ins) {
    m_gs.outputVertexCount = ins.imm[0].u32;
  }


  void DxbcGlslCompiler::emitDclInputControlPointCount(const DxbcShaderInstruction& ins) {
    if (isHull()) {
      m_hs.vertexCountIn = ins.controls.controlPointCount();
      m_vArray = true;
    } else {
      m_ds.vertexCountIn = ins.controls.controlPointCount();
    }
  }


  void DxbcGlslCompiler::emitDclOutputControlPointCount(const DxbcShaderInstruction& ins) {
    m_hs.vertexCountOut = ins.controls.controlPointCount();
  }


  void DxbcGlslCompiler::emitDclHsMaxTessFactor(const DxbcShaderInstruction& ins) {
    m_hs.maxTessFactor = ins.imm[0].f32;
  }


  void DxbcGlslCompiler::emitDclTessDomain(const DxbcShaderInstruction& ins) {
    switch (ins.controls.tessDomain()) {
      case DxbcTessDomain::Isolines:  m_hs.domain = 1; break;
      case DxbcTessDomain::Triangles: m_hs.domain = 2; break;
      case DxbcTessDomain::Quads:     m_hs.domain = 3; break;
      default: throw DxvkError("Dxbc: Invalid tess domain");
    }
  }


  void DxbcGlslCompiler::emitDclTessPartitioning(const DxbcShaderInstruction& ins) {
    switch (ins.controls.tessPartitioning()) {
      case DxbcTessPartitioning::Pow2:
      case DxbcTessPartitioning::Integer:   m_hs.partitioning = 1; break;
      case DxbcTessPartitioning::FractOdd:  m_hs.partitioning = 2; break;
      case DxbcTessPartitioning::FractEven: m_hs.partitioning = 3; break;
      default: throw DxvkError("Dxbc: Invalid tess partitioning");
    }
  }


  void DxbcGlslCompiler::emitDclTessOutputPrimitive(const DxbcShaderInstruction& ins) {
    switch (ins.controls.tessOutputPrimitive()) {
      case DxbcTessOutputPrimitive::Point:       m_hs.primitive = 1; break;
      case DxbcTessOutputPrimitive::Line:        m_hs.primitive = 2; break;
      case DxbcTessOutputPrimitive::TriangleCw:  m_hs.primitive = 3; break;
      case DxbcTessOutputPrimitive::TriangleCcw: m_hs.primitive = 4; break;
      default: throw DxvkError("Dxbc: Invalid tess output primitive");
    }
  }


  void DxbcGlslCompiler::emitDclThreadGroup(const DxbcShaderInstruction& ins) {
    m_cs.workgroupSizeX = ins.imm[0].u32;
    m_cs.workgroupSizeY = ins.imm[1].u32;
    m_cs.workgroupSizeZ = ins.imm[2].u32;
  }


  void DxbcGlslCompiler::emitDclGsInstanceCount(const DxbcShaderInstruction& ins) {
    m_gs.invocationCount = ins.imm[0].u32;
  }


  void DxbcGlslCompiler::emitDclUavCounter(uint32_t regId) {
    uint32_t bindingId = computeUavCounterBinding(m_programInfo.type(), regId);

    m_uavs.at(regId).hasCounter = true;
    m_uavs.at(regId).ctrSlot = bindingId;

    addResourceSlot(bindingId, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
  }


  void DxbcGlslCompiler::emitDclImmediateConstantBuffer(const DxbcShaderInstruction& ins) {
    if (m_immConstBufLength != 0)
      throw DxvkError("DxbcGlslCompiler: Immediate constant buffer already declared");

    if ((ins.customDataSize & 0x3) != 0)
      throw DxvkError("DxbcGlslCompiler: Immediate constant buffer size not a multiple of four DWORDs");

    if (ins.customDataSize <= Icb_MaxBakedDwords) {
      this->emitDclImmediateConstantBufferBaked(
        ins.customDataSize, ins.customData);
    } else {
      this->emitDclImmediateConstantBufferUbo(
        ins.customDataSize, ins.customData);
    }
  }


  void DxbcGlslCompiler::emitDclImmediateConstantBufferBaked(
          uint32_t                dwordCount,
    const uint32_t*               dwordArray) {
    const uint32_t vectorCount = dwordCount / 4;

    m_immConstBufLength = std::max(vectorCount, 1u);
    m_immConstBufBaked = true;

    m_decls << "const uvec4 dxgl_icb[" << m_immConstBufLength << "] = uvec4[" << m_immConstBufLength << "](";

    for (uint32_t i = 0; i < vectorCount; i++) {
      if (i)
        m_decls << ", ";

      m_decls << "uvec4(" << dwordArray[4 * i + 0] << "u, " << dwordArray[4 * i + 1] << "u, "
              << dwordArray[4 * i + 2] << "u, " << dwordArray[4 * i + 3] << "u)";
    }

    if (!vectorCount)
      m_decls << "uvec4(0u)";

    m_decls << ");\n";
  }


  void DxbcGlslCompiler::emitDclImmediateConstantBufferUbo(
          uint32_t                dwordCount,
    const uint32_t*               dwordArray) {
    this->emitDclConstantBufferVar(Icb_BindingSlotId, dwordCount / 4,
      m_moduleInfo.options.dynamicIndexedConstantBufferAsSsbo);

    m_immConstBufLength = dwordCount / 4;
    m_immConstData.resize(dwordCount * sizeof(uint32_t));
    std::memcpy(m_immConstData.data(), dwordArray, m_immConstData.size());
  }


  void DxbcGlslCompiler::emitCustomData(const DxbcShaderInstruction& ins) {
    switch (ins.customDataType) {
      case DxbcCustomDataClass::ImmConstBuf:
        return emitDclImmediateConstantBuffer(ins);

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unsupported custom data block: ", ins.customDataType));
    }
  }


  ///////////////////////////////////////////////////////////////
  // Values

  DxbcGlslValue DxbcGlslCompiler::emitBuildConstVecf32(float x, float y, float z, float w, const DxbcRegMask& writeMask) {
    std::array<float, 4> values = { x, y, z, w };
    std::vector<std::string> parts;

    for (uint32_t i = 0; i < 4; i++) {
      if (writeMask[i])
        parts.push_back(floatLiteral(values[i]));
    }

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Float32, uint32_t(parts.size()) };

    if (parts.size() == 1) {
      result.expr = parts[0];
    } else {
      result.expr = typeName(result.type) + "(";
      for (size_t i = 0; i < parts.size(); i++)
        result.expr += (i ? ", " : "") + parts[i];
      result.expr += ")";
    }

    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitBuildConstVecu32(uint32_t x, uint32_t y, uint32_t z, uint32_t w, const DxbcRegMask& writeMask) {
    std::array<uint32_t, 4> values = { x, y, z, w };
    std::vector<std::string> parts;

    for (uint32_t i = 0; i < 4; i++) {
      if (writeMask[i])
        parts.push_back(literal(DxbcScalarType::Uint32, values[i]));
    }

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Uint32, uint32_t(parts.size()) };

    if (parts.size() == 1) {
      result.expr = parts[0];
    } else {
      result.expr = typeName(result.type) + "(";
      for (size_t i = 0; i < parts.size(); i++)
        result.expr += (i ? ", " : "") + parts[i];
      result.expr += ")";
    }

    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitBuildConstVeci32(int32_t x, int32_t y, int32_t z, int32_t w, const DxbcRegMask& writeMask) {
    std::array<int32_t, 4> values = { x, y, z, w };
    std::vector<std::string> parts;

    for (uint32_t i = 0; i < 4; i++) {
      if (writeMask[i])
        parts.push_back(literal(DxbcScalarType::Sint32, uint32_t(values[i])));
    }

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Sint32, uint32_t(parts.size()) };

    if (parts.size() == 1) {
      result.expr = parts[0];
    } else {
      result.expr = typeName(result.type) + "(";
      for (size_t i = 0; i < parts.size(); i++)
        result.expr += (i ? ", " : "") + parts[i];
      result.expr += ")";
    }

    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitBuildConstVecf64(double xy, double zw, const DxbcRegMask& writeMask) {
    std::array<double, 2> values = { xy, zw };
    std::vector<std::string> parts;

    for (uint32_t i = 0; i < 2; i++) {
      if (writeMask[2 * i]) {
        uint64_t bits;
        std::memcpy(&bits, &values[i], sizeof(bits));
        parts.push_back("packDouble2x32(uvec2(" + std::to_string(uint32_t(bits)) + "u, "
          + std::to_string(uint32_t(bits >> 32)) + "u))");
      }
    }

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Float64, uint32_t(parts.size()) };

    if (parts.size() == 1)
      result.expr = parts[0];
    else
      result.expr = "dvec2(" + parts[0] + ", " + parts[1] + ")";

    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitBuildVector(DxbcGlslValue scalar, uint32_t count) {
    if (count == 1)
      return scalar;

    DxbcGlslValue result;
    result.type = { scalar.type.ctype, count };
    result.expr = typeName(result.type) + "(" + scalar.expr + ")";
    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitBuildZeroVector(DxbcGlslType type) {
    DxbcGlslValue result;
    result.type = { type.ctype, 1 };

    switch (type.ctype) {
      case DxbcScalarType::Float32: result.expr = "0.0"; break;
      case DxbcScalarType::Uint32:  result.expr = "0u"; break;
      case DxbcScalarType::Sint32:  result.expr = "0"; break;
      default: throw DxvkError("DxbcGlslCompiler: Invalid scalar type");
    }

    return emitBuildVector(result, type.ccount);
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterBitcast(DxbcGlslValue srcValue, DxbcScalarType dstType) {
    DxbcScalarType srcType = srcValue.type.ctype;

    if (srcType == dstType)
      return srcValue;

    DxbcGlslValue result;
    result.type.ctype  = dstType;
    result.type.ccount = srcValue.type.ccount;

    if (isDoubleType(srcType)) result.type.ccount *= 2;
    if (isDoubleType(dstType)) result.type.ccount /= 2;

    // Doubles go through pairs of 32-bit words
    if (isDoubleType(srcType) || isDoubleType(dstType)) {
      m_writer.require("GL_ARB_gpu_shader_fp64");

      if (isDoubleType(dstType)) {
        DxbcGlslValue words = materialize(emitRegisterBitcast(srcValue, DxbcScalarType::Uint32));
        std::vector<std::string> parts;

        for (uint32_t i = 0; i < result.type.ccount; i++) {
          parts.push_back("packDouble2x32(uvec2(" + component(words.expr, 2 * i, words.type.ccount)
            + ", " + component(words.expr, 2 * i + 1, words.type.ccount) + "))");
        }

        result.expr = result.type.ccount == 1 ? parts[0]
          : typeName(result.type) + "(" + parts[0] + ", " + parts[1] + ")";
        return result;
      } else {
        DxbcGlslValue src = materialize(srcValue);
        DxbcGlslType wordType = { DxbcScalarType::Uint32, src.type.ccount * 2 };
        std::string words;

        if (src.type.ccount == 1)
          words = "unpackDouble2x32(" + src.expr + ")";
        else
          words = "uvec4(unpackDouble2x32(" + src.expr + ".x), unpackDouble2x32(" + src.expr + ".y))";

        return emitRegisterBitcast(value(wordType, words), dstType);
      }
    }

    std::string fn;

    if (dstType == DxbcScalarType::Float32)
      fn = srcType == DxbcScalarType::Sint32 ? "intBitsToFloat" : "uintBitsToFloat";
    else if (srcType == DxbcScalarType::Float32)
      fn = dstType == DxbcScalarType::Sint32 ? "floatBitsToInt" : "floatBitsToUint";
    else
      fn = typeName(result.type);

    result.expr = fn + "(" + srcValue.expr + ")";
    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterSwizzle(DxbcGlslValue v, DxbcRegSwizzle swizzle, DxbcRegMask writeMask) {
    if (v.type.ccount == 1)
      return emitRegisterExtend(v, writeMask.popCount());

    std::array<uint32_t, 4> indices;
    uint32_t dstIndex = 0;

    for (uint32_t i = 0; i < 4; i++) {
      if (writeMask[i])
        indices[dstIndex++] = swizzle[i];
    }

    bool isIdentitySwizzle = dstIndex == v.type.ccount;

    for (uint32_t i = 0; i < dstIndex && isIdentitySwizzle; i++)
      isIdentitySwizzle &= indices[i] == i;

    if (isIdentitySwizzle)
      return v;

    std::string swz;

    for (uint32_t i = 0; i < dstIndex; i++)
      swz += "xyzw"[indices[i]];

    DxbcGlslValue result;
    result.type = { v.type.ctype, dstIndex };
    result.expr = materialize(v).expr + "." + swz;
    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterExtract(DxbcGlslValue v, DxbcRegMask mask) {
    return emitRegisterSwizzle(v, DxbcRegSwizzle(0, 1, 2, 3), mask);
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterInsert(DxbcGlslValue dstValue, DxbcGlslValue srcValue, DxbcRegMask srcMask) {
    DxbcGlslValue result;
    result.type = dstValue.type;

    if (srcMask.popCount() == 0) {
      result.expr = dstValue.expr;
    } else if (dstValue.type.ccount == 1) {
      result.expr = srcMask[0] ? srcValue.expr : dstValue.expr;
    } else {
      DxbcGlslValue dst = materialize(dstValue);
      DxbcGlslValue src = materialize(srcValue);

      std::string expr = typeName(result.type) + "(";
      uint32_t srcComponent = 0;

      for (uint32_t i = 0; i < dst.type.ccount; i++) {
        if (i)
          expr += ", ";

        if (srcMask[i]) {
          expr += component(src.expr, src.type.ccount == 1 ? 0 : srcComponent, src.type.ccount);
          srcComponent += 1;
        } else {
          expr += dst.expr + "." + componentName(i);
        }
      }

      result.expr = expr + ")";
    }

    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterConcat(DxbcGlslValue value1, DxbcGlslValue value2) {
    DxbcGlslValue result;
    result.type = { value1.type.ctype, value1.type.ccount + value2.type.ccount };
    result.expr = typeName(result.type) + "(" + value1.expr + ", " + value2.expr + ")";
    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterExtend(DxbcGlslValue v, uint32_t size) {
    if (size == 1)
      return v;

    DxbcGlslValue result;
    result.type = { v.type.ctype, size };
    result.expr = typeName(result.type) + "(" + v.expr + ")";
    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterAbsolute(DxbcGlslValue v) {
    switch (v.type.ctype) {
      case DxbcScalarType::Float32:
      case DxbcScalarType::Float64:
      case DxbcScalarType::Sint32:
        v.expr = "abs(" + v.expr + ")";
        break;
      default: Logger::warn("DxbcGlslCompiler: Cannot get absolute value for given type");
    }

    return v;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterNegate(DxbcGlslValue v) {
    switch (v.type.ctype) {
      case DxbcScalarType::Float32:
      case DxbcScalarType::Float64:
      case DxbcScalarType::Sint32:
        v.expr = "(-" + v.expr + ")";
        break;
      default: Logger::warn("DxbcGlslCompiler: Cannot negate given type");
    }

    return v;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterZeroTest(DxbcGlslValue v, DxbcZeroTest test) {
    DxbcGlslValue result;
    result.type = { DxbcScalarType::Bool, 1 };

    std::string zero = v.type.ctype == DxbcScalarType::Sint32 ? "0" : "0u";
    result.expr = "(" + v.expr + (test == DxbcZeroTest::TestZ ? " == " : " != ") + zero + ")";
    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterMaskBits(DxbcGlslValue v, uint32_t mask) {
    DxbcGlslValue maskVector = emitBuildConstVecu32(
      mask, mask, mask, mask, DxbcRegMask::firstN(v.type.ccount));

    if (v.type.ctype == DxbcScalarType::Sint32)
      maskVector = emitRegisterBitcast(maskVector, DxbcScalarType::Sint32);

    DxbcGlslValue result;
    result.type = v.type;
    result.expr = "(" + v.expr + " & " + maskVector.expr + ")";
    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitSrcOperandModifiers(DxbcGlslValue v, DxbcRegModifiers modifiers) {
    if (modifiers.test(DxbcRegModifier::Abs))
      v = emitRegisterAbsolute(v);

    if (modifiers.test(DxbcRegModifier::Neg))
      v = emitRegisterNegate(v);
    return v;
  }


  DxbcGlslValue DxbcGlslCompiler::emitDstOperandModifiers(DxbcGlslValue v, DxbcOpModifiers modifiers) {
    if (modifiers.saturate) {
      if (v.type.ctype == DxbcScalarType::Float32) {
        DxbcRegMask mask = DxbcRegMask::firstN(v.type.ccount);
        v.expr = "clamp(" + v.expr + ", " + emitBuildConstVecf32(0.0f, 0.0f, 0.0f, 0.0f, mask).expr
          + ", " + emitBuildConstVecf32(1.0f, 1.0f, 1.0f, 1.0f, mask).expr + ")";
      } else if (v.type.ctype == DxbcScalarType::Float64) {
        std::string t = typeName(v.type);
        v.expr = "clamp(" + v.expr + ", " + t + "(0.0lf), " + t + "(1.0lf))";
      }
    }

    return v;
  }


  ///////////////////////////////////////////////////////////////
  // Registers

  DxbcGlslPointer DxbcGlslCompiler::emitGetTempPtr(const DxbcRegister& operand) {
    uint32_t regIdx = operand.idx[0].offset;

    if (regIdx >= m_rRegs.size())
      m_rRegs.resize(regIdx + 1, false);

    if (!m_rRegs.at(regIdx)) {
      m_rRegs.at(regIdx) = true;
      m_decls << "vec4 r" << regIdx << ";\n";
    }

    DxbcGlslPointer result;
    result.type = { DxbcScalarType::Float32, 4 };
    result.name = "r" + std::to_string(regIdx);
    return result;
  }


  DxbcGlslPointer DxbcGlslCompiler::emitGetIndexableTempPtr(const DxbcRegister& operand) {
    return getIndexableTempPtr(operand, emitIndexLoad(operand.idx[1]));
  }


  DxbcGlslPointer DxbcGlslCompiler::getIndexableTempPtr(const DxbcRegister& operand, DxbcGlslValue vectorId) {
    const uint32_t regId = operand.idx[0].offset;

    DxbcGlslPointer result;
    result.type = { DxbcScalarType::Float32, m_xRegs.at(regId).ccount };
    result.name = "x" + std::to_string(regId) + "[" + vectorId.expr + "]";
    return result;
  }


  DxbcGlslPointer DxbcGlslCompiler::emitGetInputPtr(const DxbcRegister& operand) {
    DxbcGlslPointer result;
    result.type = { DxbcScalarType::Float32, 4 };

    std::array<std::string, 2> indices;

    for (uint32_t i = 0; i < operand.idxDim; i++)
      indices.at(i) = emitIndexLoad(operand.idx[i]).expr;

    std::string array;

    switch (operand.type) {
      case DxbcOperandType::InputControlPoint:
        array = isHull() ? "shader_in" : m_tessVertexName;
        break;
      case DxbcOperandType::InputPatchConstant:
        array = isHull() ? "rPatch" : m_tessPatchName;
        break;
      case DxbcOperandType::OutputControlPoint:
        array = m_tessVertexName;
        break;
      default:
        array = "shader_in";
        break;
    }

    result.name = array;

    for (uint32_t i = 0; i < operand.idxDim; i++)
      result.name += "[" + indices[i] + "]";

    return result;
  }


  DxbcGlslPointer DxbcGlslCompiler::emitGetOutputPtr(const DxbcRegister& operand) {
    if (isHull()) {
      DxbcGlslPointer result;
      result.type = { DxbcScalarType::Float32, 4 };

      std::string registerId = emitIndexLoad(operand.idx[0]).expr;

      if (m_hs.currPhaseType == DxbcGlslHsPhase::ControlPoint)
        result.name = m_tessVertexName + "[gl_InvocationID][" + registerId + "]";
      else
        result.name = "rPatch[" + registerId + "]";

      return result;
    } else {
      return m_oRegs.at(operand.idx[0].offset);
    }
  }


  DxbcGlslPointer DxbcGlslCompiler::emitGetImmConstBufPtr(const DxbcRegister& operand) {
    const DxbcGlslValue constId = emitIndexLoad(operand.idx[0]);

    if (m_immConstBufBaked) {
      DxbcGlslPointer result;
      result.type = { DxbcScalarType::Uint32, 4 };
      result.name = "dxgl_icb[" + constId.expr + "]";
      return result;
    } else if (m_constantBuffers.at(Icb_BindingSlotId)) {
      uint32_t slot = computeConstantBufferBinding(m_programInfo.type(), Icb_BindingSlotId);

      DxbcGlslPointer result;
      result.type = { DxbcScalarType::Float32, 4 };
      result.name = m_constantBufferSsbo.at(Icb_BindingSlotId)
        ? m_writer.storageFloat(slot, constId.expr)
        : m_writer.uniformFloat(slot, m_constantBuffers.at(Icb_BindingSlotId), constId.expr);
      return result;
    } else {
      throw DxvkError("DxbcGlslCompiler: Immediate constant buffer not defined");
    }
  }


  DxbcGlslPointer DxbcGlslCompiler::emitGetOperandPtr(const DxbcRegister& operand) {
    switch (operand.type) {
      case DxbcOperandType::Temp:
        return emitGetTempPtr(operand);

      case DxbcOperandType::IndexableTemp:
        return emitGetIndexableTempPtr(operand);

      case DxbcOperandType::Input:
      case DxbcOperandType::InputControlPoint:
      case DxbcOperandType::InputPatchConstant:
      case DxbcOperandType::OutputControlPoint:
        return emitGetInputPtr(operand);

      case DxbcOperandType::Output:
        return emitGetOutputPtr(operand);

      case DxbcOperandType::ImmediateConstantBuffer:
        return emitGetImmConstBufPtr(operand);

      case DxbcOperandType::InputThreadId:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 3 }, "gl_GlobalInvocationID" };

      case DxbcOperandType::InputThreadGroupId:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 3 }, "gl_WorkGroupID" };

      case DxbcOperandType::InputThreadIdInGroup:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 3 }, "gl_LocalInvocationID" };

      case DxbcOperandType::InputThreadIndexInGroup:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 1 }, "gl_LocalInvocationIndex" };

      case DxbcOperandType::InputCoverageMask:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 1 }, "uint(" + m_writer.sampleMask(true) + "[0])" };

      case DxbcOperandType::OutputCoverageMask:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 1 }, "oMask" };

      case DxbcOperandType::OutputDepth:
      case DxbcOperandType::OutputDepthGe:
      case DxbcOperandType::OutputDepthLe:
        return DxbcGlslPointer { { DxbcScalarType::Float32, 1 }, "oDepth" };

      case DxbcOperandType::OutputStencilRef:
        return DxbcGlslPointer { { DxbcScalarType::Sint32, 1 }, "oStencilRef" };

      case DxbcOperandType::InputPrimitiveId:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 1 },
          isGeometry() ? "uint(gl_PrimitiveIDIn)" : "uint(gl_PrimitiveID)" };

      case DxbcOperandType::InputDomainPoint:
        return DxbcGlslPointer { { DxbcScalarType::Float32, 3 }, "gl_TessCoord" };

      case DxbcOperandType::OutputControlPointId:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 1 }, "uint(gl_InvocationID)" };

      case DxbcOperandType::InputForkInstanceId:
      case DxbcOperandType::InputJoinInstanceId:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 1 }, "instanceId" };

      case DxbcOperandType::InputGsInstanceId:
        return DxbcGlslPointer { { DxbcScalarType::Uint32, 1 }, "uint(gl_InvocationID)" };

      default:
        throw DxvkError(str::format("DxbcGlslCompiler: Unhandled operand type: ", operand.type));
    }
  }


  DxbcGlslValue DxbcGlslCompiler::emitIndexLoad(DxbcRegIndex index) {
    if (index.relReg != nullptr) {
      DxbcGlslValue result = emitRegisterLoad(*index.relReg, DxbcRegMask(true, false, false, false));

      // Indices are signed in GLSL either way
      if (result.type.ctype != DxbcScalarType::Sint32)
        result = value({ DxbcScalarType::Sint32, 1 }, "int(" + result.expr + ")");

      if (index.offset != 0)
        result.expr = "(" + result.expr + " + " + literal(DxbcScalarType::Sint32, uint32_t(index.offset)) + ")";

      return materialize(result);
    } else {
      return value({ DxbcScalarType::Sint32, 1 }, std::to_string(index.offset));
    }
  }


  DxbcGlslValue DxbcGlslCompiler::emitValueLoad(DxbcGlslPointer ptr) {
    return value(ptr.type, ptr.name);
  }


  void DxbcGlslCompiler::emitValueStore(DxbcGlslPointer ptr, DxbcGlslValue v, DxbcRegMask writeMask) {
    if (v.type.ctype != ptr.type.ctype)
      v = emitRegisterBitcast(v, ptr.type.ctype);

    if (v.type.ccount == 1)
      v = emitRegisterExtend(v, writeMask.popCount());

    if (ptr.type.ccount == writeMask.popCount()) {
      line(ptr.name + " = " + v.expr + ";");
    } else {
      v = materialize(v);
      uint32_t srcComponent = 0;

      for (uint32_t i = 0; i < ptr.type.ccount; i++) {
        if (writeMask[i]) {
          line(component(ptr.name, i, ptr.type.ccount) + " = "
            + component(v.expr, srcComponent, v.type.ccount) + ";");
          srcComponent += 1;
        }
      }
    }
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterLoadRaw(const DxbcRegister& reg) {
    const DxbcGlslIndexRange* indexRange = nullptr;

    if (reg.idxDim && reg.idx[reg.idxDim - 1u].relReg) {
      uint32_t offset = reg.idx[reg.idxDim - 1u].offset;

      for (const auto& range : m_indexRanges) {
        if (reg.type == range.type && offset >= range.start && offset < range.start + range.length)
          indexRange = &range;
      }
    }

    if (reg.type == DxbcOperandType::IndexableTemp || indexRange) {
      bool doBoundsCheck = reg.idx[reg.idxDim - 1u].relReg != nullptr;

      if (doBoundsCheck) {
        DxbcGlslValue indexId = emitIndexLoad(reg.idx[reg.idxDim - 1u]);
        std::string boundsCheck;

        if (reg.type == DxbcOperandType::IndexableTemp) {
          boundsCheck = "uint(" + indexId.expr + ") < " + std::to_string(m_xRegs.at(reg.idx[0].offset).alength) + "u";
        } else {
          boundsCheck = "uint(" + indexId.expr + " - " + std::to_string(indexRange->start) + ") < "
            + std::to_string(indexRange->length) + "u";
        }

        DxbcGlslPointer ptr = emitGetOperandPtr(reg);
        std::string result = "_t" + std::to_string(m_tempCount++);

        line(typeName(ptr.type) + " " + result + " = " + emitBuildZeroVector(ptr.type).expr + ";");
        line("if (" + boundsCheck + ") " + result + " = " + ptr.name + ";");
        return value(ptr.type, result);
      }
    }

    return emitValueLoad(emitGetOperandPtr(reg));
  }


  DxbcGlslValue DxbcGlslCompiler::emitConstantBufferLoad(const DxbcRegister& reg, DxbcRegMask writeMask) {
    uint32_t regId = reg.idx[0].offset;
    DxbcGlslValue constId = emitIndexLoad(reg.idx[1]);

    uint32_t slot = computeConstantBufferBinding(m_programInfo.type(), regId);

    std::string vector = m_constantBufferSsbo.at(regId)
      ? m_writer.storageFloat(slot, constId.expr)
      : m_writer.uniformFloat(slot, m_constantBuffers.at(regId), constId.expr);

    vector = materialize(value({ DxbcScalarType::Float32, 4 }, vector)).expr;

    std::string swz;

    for (uint32_t i = 0; i < 4; i++) {
      if (writeMask[i])
        swz += "xyzw"[reg.swizzle[i]];
    }

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Float32, uint32_t(swz.size()) };
    result.expr = swz == "xyzw" ? vector : vector + "." + swz;

    result = emitRegisterBitcast(result, reg.dataType);
    result = emitSrcOperandModifiers(result, reg.modifiers);
    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitRegisterLoad(const DxbcRegister& reg, DxbcRegMask writeMask) {
    if (reg.type == DxbcOperandType::Imm32
     || reg.type == DxbcOperandType::Imm64) {
      DxbcGlslValue result;

      if (reg.componentCount == DxbcComponentCount::Component1) {
        result.type = { DxbcScalarType::Uint32, 1 };
        result.expr = literal(DxbcScalarType::Uint32, reg.imm.u32_1);

        result = emitRegisterExtend(result, writeMask.popCount());
      } else if (reg.componentCount == DxbcComponentCount::Component4) {
        result = emitBuildConstVecu32(reg.imm.u32_4[0], reg.imm.u32_4[1],
          reg.imm.u32_4[2], reg.imm.u32_4[3], writeMask);
      } else {
        throw DxvkError("DxbcGlslCompiler: Invalid component count for immediate operand");
      }

      // Constant floats are written as literals, which keeps NaN and denormal bits
      if (reg.dataType == DxbcScalarType::Float32) {
        std::vector<uint32_t> bits;

        for (uint32_t i = 0; i < 4; i++) {
          if (writeMask[i])
            bits.push_back(reg.componentCount == DxbcComponentCount::Component1 ? reg.imm.u32_1 : reg.imm.u32_4[i]);
        }

        if (bits.size() == 1)
          return value({ DxbcScalarType::Float32, 1 }, literal(DxbcScalarType::Float32, bits[0]));

        std::string expr = vectorTypeName(DxbcScalarType::Float32, uint32_t(bits.size())) + "(";
        for (size_t i = 0; i < bits.size(); i++)
          expr += (i ? ", " : "") + literal(DxbcScalarType::Float32, bits[i]);
        return value({ DxbcScalarType::Float32, uint32_t(bits.size()) }, expr + ")");
      }

      if (reg.dataType == DxbcScalarType::Sint32) {
        std::vector<uint32_t> bits;

        for (uint32_t i = 0; i < 4; i++) {
          if (writeMask[i])
            bits.push_back(reg.componentCount == DxbcComponentCount::Component1 ? reg.imm.u32_1 : reg.imm.u32_4[i]);
        }

        if (bits.size() == 1)
          return value({ DxbcScalarType::Sint32, 1 }, literal(DxbcScalarType::Sint32, bits[0]));

        std::string expr = vectorTypeName(DxbcScalarType::Sint32, uint32_t(bits.size())) + "(";
        for (size_t i = 0; i < bits.size(); i++)
          expr += (i ? ", " : "") + literal(DxbcScalarType::Sint32, bits[i]);
        return value({ DxbcScalarType::Sint32, uint32_t(bits.size()) }, expr + ")");
      }

      return emitRegisterBitcast(result, reg.dataType);
    } else if (reg.type == DxbcOperandType::ConstantBuffer) {
      return emitConstantBufferLoad(reg, writeMask);
    } else {
      DxbcGlslValue result = emitRegisterLoadRaw(reg);
      result = emitRegisterSwizzle(result, reg.swizzle, writeMask);
      result = emitRegisterBitcast(result, reg.dataType);
      result = emitSrcOperandModifiers(result, reg.modifiers);
      return result;
    }
  }


  void DxbcGlslCompiler::emitRegisterStore(const DxbcRegister& reg, DxbcGlslValue v) {
    if (reg.type == DxbcOperandType::IndexableTemp) {
      bool doBoundsCheck = reg.idx[1].relReg != nullptr;
      DxbcGlslValue vectorId = emitIndexLoad(reg.idx[1]);

      if (doBoundsCheck) {
        v = materialize(v);

        open("if (uint(" + vectorId.expr + ") < " + std::to_string(m_xRegs.at(reg.idx[0].offset).alength) + "u) {");
        emitValueStore(getIndexableTempPtr(reg, vectorId), v, reg.mask);
        close();
      } else {
        emitValueStore(getIndexableTempPtr(reg, vectorId), v, reg.mask);
      }
    } else {
      emitValueStore(emitGetOperandPtr(reg), v, reg.mask);
    }
  }


  ///////////////////////////////////////////////////////////////
  // Utilities

  DxbcGlslCfgBlock* DxbcGlslCompiler::cfgFindBlock(const std::initializer_list<DxbcGlslCfgType>& types) {
    for (auto cur = m_controlFlowBlocks.rbegin(); cur != m_controlFlowBlocks.rend(); cur++) {
      for (auto type : types) {
        if (cur->type == type)
          return &(*cur);
      }
    }

    return nullptr;
  }


  uint32_t DxbcGlslCompiler::getTexSizeDim(const DxbcImageInfo& imageType) const {
    switch (imageType.dim) {
      case spv::DimBuffer:  return 1 + imageType.array;
      case spv::Dim1D:      return 1 + imageType.array;
      case spv::Dim2D:      return 2 + imageType.array;
      case spv::Dim3D:      return 3 + imageType.array;
      case spv::DimCube:    return 2 + imageType.array;
      default: throw DxvkError("DxbcGlslCompiler: getTexLayerDim: Unsupported image dimension");
    }
  }


  uint32_t DxbcGlslCompiler::getTexLayerDim(const DxbcImageInfo& imageType) const {
    switch (imageType.dim) {
      case spv::DimBuffer:  return 1;
      case spv::Dim1D:      return 1;
      case spv::Dim2D:      return 2;
      case spv::Dim3D:      return 3;
      case spv::DimCube:    return 3;
      default: throw DxvkError("DxbcGlslCompiler: getTexLayerDim: Unsupported image dimension");
    }
  }


  uint32_t DxbcGlslCompiler::getTexCoordDim(const DxbcImageInfo& imageType) const {
    return getTexLayerDim(imageType) + imageType.array;
  }


  DxbcRegMask DxbcGlslCompiler::getTexCoordMask(const DxbcImageInfo& imageType) const {
    return DxbcRegMask::firstN(getTexCoordDim(imageType));
  }


  DxbcGlslType DxbcGlslCompiler::getInputRegType(uint32_t regIdx) const {
    switch (m_programInfo.type()) {
      case DxbcProgramType::VertexShader: {
        const DxbcSgnEntry* entry = m_isgn->findByRegister(regIdx);

        DxbcGlslType result = { DxbcScalarType::Float32, 4 };

        if (entry != nullptr) {
          result.ctype  = entry->componentType;
          result.ccount = entry->componentMask.popCount();
        }

        return result;
      }

      case DxbcProgramType::DomainShader:
        return { DxbcScalarType::Float32, 4 };

      default: {
        DxbcGlslType result = { DxbcScalarType::Float32, 4 };

        if (m_isgn->findByRegister(regIdx))
          result.ccount = m_isgn->regMask(regIdx).minComponents();
        return result;
      }
    }
  }


  DxbcGlslType DxbcGlslCompiler::getOutputRegType(uint32_t regIdx) const {
    switch (m_programInfo.type()) {
      case DxbcProgramType::PixelShader: {
        const DxbcSgnEntry* entry = m_osgn->findByRegister(regIdx);

        DxbcGlslType result = { DxbcScalarType::Float32, 4 };

        if (entry != nullptr) {
          result.ctype  = entry->componentType;
          result.ccount = entry->componentMask.popCount();
        }

        return result;
      }

      case DxbcProgramType::HullShader:
        return { DxbcScalarType::Float32, 4 };

      default: {
        DxbcGlslType result = { DxbcScalarType::Float32, 4 };

        if (m_osgn->findByRegister(regIdx))
          result.ccount = m_osgn->regMask(regIdx).minComponents();
        return result;
      }
    }
  }


  DxbcImageInfo DxbcGlslCompiler::getResourceType(DxbcResourceDim resourceType, bool isUav) const {
    uint32_t ms = m_moduleInfo.options.disableMsaa ? 0 : 1;

    switch (resourceType) {
      case DxbcResourceDim::Buffer:         return { spv::DimBuffer, 0, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_MAX_ENUM   };
      case DxbcResourceDim::Texture1D:      return { spv::Dim1D,     0, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_1D         };
      case DxbcResourceDim::Texture1DArr:   return { spv::Dim1D,     1, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_1D_ARRAY   };
      case DxbcResourceDim::Texture2D:      return { spv::Dim2D,     0, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_2D         };
      case DxbcResourceDim::Texture2DArr:   return { spv::Dim2D,     1, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_2D_ARRAY   };
      case DxbcResourceDim::Texture2DMs:    return { spv::Dim2D,     0, ms,isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_2D         };
      case DxbcResourceDim::Texture2DMsArr: return { spv::Dim2D,     1, ms,isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_2D_ARRAY   };
      case DxbcResourceDim::Texture3D:      return { spv::Dim3D,     0, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_3D         };
      case DxbcResourceDim::TextureCube:    return { spv::DimCube,   0, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_CUBE       };
      case DxbcResourceDim::TextureCubeArr: return { spv::DimCube,   1, 0, isUav ? 2u : 1u, VK_IMAGE_VIEW_TYPE_CUBE_ARRAY };
      default: throw DxvkError(str::format("DxbcGlslCompiler: Unsupported resource type: ", resourceType));
    }
  }


  bool DxbcGlslCompiler::isDoubleType(DxbcScalarType type) const {
    return type == DxbcScalarType::Sint64
        || type == DxbcScalarType::Uint64
        || type == DxbcScalarType::Float64;
  }


  bool DxbcGlslCompiler::caseBlockIsFallthrough() const {
    return m_lastOp != DxbcOpcode::Case
        && m_lastOp != DxbcOpcode::Default
        && m_lastOp != DxbcOpcode::Break
        && m_lastOp != DxbcOpcode::Ret;
  }


  std::string DxbcGlslCompiler::getFunctionName(uint32_t functionNr) {
    auto entry = m_subroutines.find(functionNr);
    if (entry != m_subroutines.end())
      return entry->second;

    std::string name = "dxgl_label" + std::to_string(functionNr);
    m_subroutines.insert({ functionNr, name });
    return name;
  }


  DxbcGlslHsForkJoinPhase* DxbcGlslCompiler::getCurrentHsForkJoinPhase() {
    switch (m_hs.currPhaseType) {
      case DxbcGlslHsPhase::Fork: return &m_hs.forkPhases.at(m_hs.currPhaseId);
      case DxbcGlslHsPhase::Join: return &m_hs.joinPhases.at(m_hs.currPhaseId);
      default:                    return nullptr;
    }
  }

}
