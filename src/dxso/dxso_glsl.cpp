#include "dxso_glsl.h"

#include "dxso_code.h"
#include "dxso_compiler.h"

#include "../d3d9/d3d9_caps.h"
#include "../d3d9/d3d9_constant_set.h"
#include "../d3d9/d3d9_state.h"
#include "../d3d9/d3d9_spec_constants.h"
#include "../d3d9/d3d9_fixed_function.h"

#include "../dxvk/dxvk_spec_const.h"

#include <cctype>
#include <cfloat>
#include <limits>

namespace dxvk {

  namespace {

    /// GLSL source of a DXSO shader, translated when a program links
    class DxsoGlslSource : public DxvkGlslSource {

    public:

      DxsoGlslSource(
        const std::shared_ptr<const DxsoGlslInput>& input,
              bool                flatShade,
        const gl::GlslStageInfo&  stageInfo)
      : m_input(input), m_flatShade(flatShade), m_stageInfo(stageInfo) { }

      bool translate(const gl::GlslOptions& options, gl::GlslShader& result) const override {
        return DxsoGlslCompiler::translate(m_input, options, result, m_flatShade);
      }

      gl::GlslStageInfo stageInfo() const override {
        return m_stageInfo;
      }

    private:

      std::shared_ptr<const DxsoGlslInput> m_input;
      bool                                 m_flatShade;
      gl::GlslStageInfo                    m_stageInfo;

    };


    constexpr double sincosTaylorFactor(uint32_t power) {
      double r = 1.0;
      for (uint32_t i = 1; i <= power; i++)
        r *= pi * 0.25 / double(i);
      return r;
    }


    const char* swizzleChars = "xyzw";

  }


  DxsoGlslCompiler::DxsoGlslCompiler(
    const std::shared_ptr<const DxsoGlslInput>& input,
    const gl::GlslOptions*    options,
          gl::GlslShader*     result,
          bool                flatShade)
  : m_input       ( input ),
    m_moduleInfo  ( input->moduleInfo ),
    m_programInfo ( input->programInfo ),
    m_analysis    ( &input->analysis ),
    m_layout      ( &input->layout ),
    m_writer      ( input->programInfo.type() == DxsoProgramTypes::VertexShader ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER,
                    options ? *options : m_defaultOptions,
                    result ? *result : m_defaultResult ),
    m_emit        ( options != nullptr ),
    m_flatShade   ( flatShade ) {
    m_cFloat.resize(caps::MaxFloatConstantsSoftware);
    m_cInt.resize(caps::MaxOtherConstantsSoftware);
    m_cBool.resize(caps::MaxOtherConstantsSoftware);

    m_out = &m_body;

    if (isSwvp()) {
      m_cFloatBuffer = emitDclSwvpConstantBuffer(DxsoConstantBufferType::Float);
      m_cIntBuffer   = emitDclSwvpConstantBuffer(DxsoConstantBufferType::Int);
      m_cBoolBuffer  = emitDclSwvpConstantBuffer(DxsoConstantBufferType::Bool);
    } else {
      emitDclConstantBuffer();
    }

    if (isVertex()) {
      setupRenderStateInfo();
    } else {
      setupRenderStateInfo();

      // Shared constants of the pixel shader stages
      uint32_t bindingId = computeResourceSlotId(
        m_programInfo.type(), DxsoBindingType::ConstantBuffer,
        PSShared);

      addResourceSlot(bindingId, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_UNIFORM_READ_BIT);

      // Kills are deferred to the end of the shader when
      // derivatives are used later on
      if (m_analysis->usesKill && m_analysis->usesDerivatives
       && !m_moduleInfo.options.useDemoteToHelperInvocation) {
        m_killState = true;
        m_decls += "bool dxgl_kill = false;\n";
      }
    }
  }


  uint32_t DxsoGlslCompiler::spec(uint32_t id) const {
    return m_writer.specValue(id, 0u);
  }


  void DxsoGlslCompiler::line(const std::string& text) {
    std::string indent(2 * m_indent, ' ');
    m_out->push_back(indent + text);
  }


  void DxsoGlslCompiler::open(const std::string& header) {
    line(header + " {");
    m_indent += 1;
  }


  void DxsoGlslCompiler::close(const std::string& footer) {
    m_indent -= 1;
    line(footer);
  }


  std::string DxsoGlslCompiler::temp(const DxsoGlslVectorType& type, const std::string& expr) {
    std::string name = "_t" + std::to_string(m_tempCount++);
    line(typeName(type) + " " + name + " = " + expr + ";");
    return name;
  }


  DxsoGlslValue DxsoGlslCompiler::materialize(const DxsoGlslValue& v) {
    // Names and literals can be used as they are
    bool simple = !v.expr.empty();

    for (char c : v.expr)
      simple &= std::isalnum(uint8_t(c)) || c == '_' || c == '.';

    if (simple)
      return v;

    return value(v.type, temp(v.type, v.expr));
  }


  std::string DxsoGlslCompiler::typeName(const DxsoGlslVectorType& type) const {
    const char* scalar = "float";
    const char* vector = "vec";

    switch (type.ctype) {
      case DxsoGlslType::Uint32:  scalar = "uint";  vector = "uvec"; break;
      case DxsoGlslType::Sint32:  scalar = "int";   vector = "ivec"; break;
      case DxsoGlslType::Float32: scalar = "float"; vector = "vec";  break;
      case DxsoGlslType::Bool:    scalar = "bool";  vector = "bvec"; break;
    }

    if (type.ccount == 1)
      return scalar;

    return vector + std::to_string(type.ccount);
  }


  std::string DxsoGlslCompiler::fconst(float v) const {
    return m_writer.floatLiteral(v);
  }


  std::string DxsoGlslCompiler::freplicant(float v, uint32_t count) const {
    if (count == 1)
      return fconst(v);

    return "vec" + std::to_string(count) + "(" + fconst(v) + ")";
  }


  std::string DxsoGlslCompiler::ireplicant(int32_t v, uint32_t count) const {
    if (count == 1)
      return std::to_string(v);

    return "ivec" + std::to_string(count) + "(" + std::to_string(v) + ")";
  }


  std::string DxsoGlslCompiler::breplicant(bool v, uint32_t count) const {
    const char* s = v ? "true" : "false";

    if (count == 1)
      return s;

    return "bvec" + std::to_string(count) + "(" + s + ")";
  }


  std::string DxsoGlslCompiler::component(const std::string& expr, uint32_t index, uint32_t count) const {
    if (count == 1)
      return expr;

    return "(" + expr + ")." + swizzleChars[index];
  }


  void DxsoGlslCompiler::addResourceSlot(uint32_t slot, VkDescriptorType type, VkImageViewType view, VkAccessFlags access) {
    DxvkResourceSlot resource;
    resource.slot   = slot;
    resource.type   = type;
    resource.view   = view;
    resource.access = access;
    m_resourceSlots.push_back(resource);
  }


  void DxsoGlslCompiler::processInstruction(
    const DxsoInstructionContext& ctx,
          uint32_t                currentCoissueIdx) {
    const DxsoOpcode opcode = ctx.instruction.opcode;

    for (const auto& coissue : m_analysis->coissues) {
      if (coissue.instructionIdx == ctx.instructionIdx &&
          coissue.instructionIdx != currentCoissueIdx)
        return;

      if (coissue.instructionIdx == ctx.instructionIdx + 1)
        processInstruction(coissue, coissue.instructionIdx);
    }

    switch (opcode) {
    case DxsoOpcode::Nop:
      return;

    case DxsoOpcode::Dcl:
      return this->emitDcl(ctx);

    case DxsoOpcode::Def:
    case DxsoOpcode::DefI:
    case DxsoOpcode::DefB:
      return this->emitDef(ctx);

    case DxsoOpcode::Mov:
    case DxsoOpcode::Mova:
      return this->emitMov(ctx);

    case DxsoOpcode::Add:
    case DxsoOpcode::Sub:
    case DxsoOpcode::Mad:
    case DxsoOpcode::Mul:
    case DxsoOpcode::Rcp:
    case DxsoOpcode::Rsq:
    case DxsoOpcode::Dp3:
    case DxsoOpcode::Dp4:
    case DxsoOpcode::Slt:
    case DxsoOpcode::Sge:
    case DxsoOpcode::Min:
    case DxsoOpcode::ExpP:
    case DxsoOpcode::Exp:
    case DxsoOpcode::Max:
    case DxsoOpcode::Pow:
    case DxsoOpcode::Crs:
    case DxsoOpcode::Abs:
    case DxsoOpcode::Sgn:
    case DxsoOpcode::Nrm:
    case DxsoOpcode::SinCos:
    case DxsoOpcode::Lit:
    case DxsoOpcode::Dst:
    case DxsoOpcode::LogP:
    case DxsoOpcode::Log:
    case DxsoOpcode::Lrp:
    case DxsoOpcode::Frc:
    case DxsoOpcode::Cmp:
    case DxsoOpcode::Bem:
    case DxsoOpcode::Cnd:
    case DxsoOpcode::Dp2Add:
    case DxsoOpcode::DsX:
    case DxsoOpcode::DsY:
      return this->emitVectorAlu(ctx);

    case DxsoOpcode::SetP:
      return this->emitPredicateOp(ctx);

    case DxsoOpcode::M3x2:
    case DxsoOpcode::M3x3:
    case DxsoOpcode::M3x4:
    case DxsoOpcode::M4x3:
    case DxsoOpcode::M4x4:
      return this->emitMatrixAlu(ctx);

    case DxsoOpcode::Loop: {
      DxsoRegMask srcMask(true, true, true, false);
      DxsoGlslValue integerRegister = materialize(emitRegisterLoad(ctx.src[1], srcMask));

      return this->emitControlFlowGenericLoop(true,
        component(integerRegister.expr, 1, 3),
        component(integerRegister.expr, 2, 3),
        component(integerRegister.expr, 0, 3));
    }

    case DxsoOpcode::Rep: {
      DxsoRegMask srcMask(true, false, false, false);
      return this->emitControlFlowGenericLoop(false, std::string(), std::string(),
        emitRegisterLoad(ctx.src[0], srcMask).expr);
    }

    case DxsoOpcode::EndLoop:
    case DxsoOpcode::EndRep:
      return this->emitControlFlowGenericLoopEnd();

    case DxsoOpcode::Break:
      return this->emitControlFlowBreak(ctx);
    case DxsoOpcode::BreakC:
      return this->emitControlFlowBreakC(ctx);

    case DxsoOpcode::If:
    case DxsoOpcode::Ifc:
      return this->emitControlFlowIf(ctx);
    case DxsoOpcode::Else:
      return this->emitControlFlowElse(ctx);
    case DxsoOpcode::EndIf:
      return this->emitControlFlowEndIf(ctx);

    case DxsoOpcode::TexCoord:
      return this->emitTexCoord(ctx);

    case DxsoOpcode::Tex:
    case DxsoOpcode::TexLdl:
    case DxsoOpcode::TexLdd:
    case DxsoOpcode::TexDp3Tex:
    case DxsoOpcode::TexReg2Ar:
    case DxsoOpcode::TexReg2Gb:
    case DxsoOpcode::TexReg2Rgb:
    case DxsoOpcode::TexBem:
    case DxsoOpcode::TexBemL:
    case DxsoOpcode::TexM3x2Tex:
    case DxsoOpcode::TexM3x3Tex:
    case DxsoOpcode::TexM3x3Spec:
    case DxsoOpcode::TexM3x3VSpec:
      return this->emitTextureSample(ctx);
    case DxsoOpcode::TexKill:
      return this->emitTextureKill(ctx);
    case DxsoOpcode::TexDepth:
      return this->emitTextureDepth(ctx);

    case DxsoOpcode::TexM3x3Pad:
    case DxsoOpcode::TexM3x2Pad:
      // Padding instructions, nothing to do
      break;

    case DxsoOpcode::End:
    case DxsoOpcode::Comment:
    case DxsoOpcode::Phase:
      break;

    default:
      Logger::warn(str::format("DxsoGlslCompiler::processInstruction: unhandled opcode: ", opcode));
      break;
    }
  }


  void DxsoGlslCompiler::finalize() {
    // Unbalanced control flow would leave blocks open
    while (!m_loops.empty())
      emitControlFlowGenericLoopEnd();

    while (!m_ifs.empty()) {
      m_ifs.pop_back();
      close();
    }

    if (isVertex())
      this->emitVsFinalize();
    else
      this->emitPsFinalize();

    if (!m_emit)
      return;

    std::stringstream& decls = m_writer.decls();
    decls << m_decls;

    decls << "void dxgl_main() {\n";
    for (const auto& l : m_body)
      decls << l << "\n";
    decls << "}\n";

    flushMainBody();
    m_writer.finish();
  }


  void DxsoGlslCompiler::flushMainBody() {
    for (const auto& l : m_mainBody)
      m_writer.line(l.substr(2));

    m_mainBody.clear();
  }


  gl::GlslStageInfo DxsoGlslCompiler::stageInfo() const {
    gl::GlslStageInfo info;

    if (isVertex()) {
      info.inputMask = m_inputMask;
    } else {
      for (uint32_t i = 0; i < m_isgn.elemCount; i++) {
        const auto& elem = m_isgn.elems[i];

        if (elem.slot >= 32)
          continue;

        uint8_t bits = 0;

        if (elem.centroid)
          bits |= gl::GlslInterpolationCentroid;

        if (m_flatShade && elem.semantic.usage == DxsoUsage::Color && elem.semantic.usageIndex < 2)
          bits |= gl::GlslInterpolationFlat;

        info.inputInterpolation[elem.slot] = bits;
        info.inputMask |= 1u << elem.slot;
      }
    }

    return info;
  }


  DxsoPermutations DxsoGlslCompiler::compile() {
    DxsoPermutations permutations = { };

    auto createShader = [this] (bool flatShade) {
      DxvkShaderCreateInfo info;
      info.stage = m_programInfo.shaderStage();
      info.resourceSlotCount = m_resourceSlots.size();
      info.resourceSlots = m_resourceSlots.data();
      info.inputMask = m_inputMask;
      info.outputMask = m_outputMask;
      info.pushConstOffset = m_pushConstOffset;
      info.pushConstSize = m_pushConstSize;

      bool flat = m_flatShade;
      m_flatShade = flatShade;
      gl::GlslStageInfo stage = stageInfo();
      m_flatShade = flat;

      Rc<DxvkShader> shader = new DxvkShader(info, SpirvCodeBuffer());
      shader->setGlslSource(new DxsoGlslSource(m_input, flatShade, stage));
      return shader;
    };

    permutations[D3D9ShaderPermutations::None] = createShader(false);

    // The flat shading permutation only changes how colors are interpolated
    if (isPixel())
      permutations[D3D9ShaderPermutations::FlatShade] = createShader(true);

    return permutations;
  }


  bool DxsoGlslCompiler::translate(
    const std::shared_ptr<const DxsoGlslInput>& input,
    const gl::GlslOptions&    options,
          gl::GlslShader&     result,
          bool                flatShade) {
    try {
      DxsoGlslCompiler compiler(input, &options, &result, flatShade);

      DxsoCodeIter iter(input->code.data());
      DxsoDecodeContext decoder(input->programInfo);

      while (decoder.decodeInstruction(iter))
        compiler.processInstruction(decoder.getInstructionContext());

      compiler.finalize();
      return result.error.empty();
    } catch (const DxvkError& e) {
      result.error = e.message();
      return false;
    }
  }


  void DxsoGlslCompiler::emitDclConstantBuffer() {
    const uint32_t bindingId = computeResourceSlotId(
      m_programInfo.type(), DxsoBindingType::ConstantBuffer, 0);

    m_cBuffer = bindingId;

    addResourceSlot(bindingId, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_UNIFORM_READ_BIT);
  }


  uint32_t DxsoGlslCompiler::emitDclSwvpConstantBuffer(DxsoConstantBufferType type) {
    bool asSsbo = type == DxsoConstantBufferType::Float
      && m_moduleInfo.options.vertexFloatConstantBufferAsSSBO;

    uint32_t bindingId = computeResourceSlotId(
      m_programInfo.type(), DxsoBindingType::ConstantBuffer,
      type == DxsoConstantBufferType::Float ? 0 : (type == DxsoConstantBufferType::Int ? 1 : 2));

    addResourceSlot(bindingId,
      asSsbo ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      VK_IMAGE_VIEW_TYPE_MAX_ENUM,
      asSsbo ? VK_ACCESS_MEMORY_READ_BIT : VK_ACCESS_UNIFORM_READ_BIT);

    return bindingId;
  }


  void DxsoGlslCompiler::emitDclInterface(
          bool         input,
          uint32_t     regNumber,
          DxsoSemantic semantic,
          DxsoRegMask  mask,
          bool         centroid) {
    auto& sgn = input ? m_isgn : m_osgn;

    const bool pixel  = isPixel();
    const bool vertex = !pixel;

    if (pixel && input && semantic.usage == DxsoUsage::Color)
      centroid = true;

    uint32_t slot = 0;

    uint32_t& slots = input ? m_inputMask : m_outputMask;
    uint16_t& explicits = input ? m_explicitInputs : m_explicitOutputs;

    // Some builtins could be packed in an output register
    bool builtin = !input
      && (semantic == DxsoSemantic{ DxsoUsage::Position, 0 }
       || semantic == DxsoSemantic{ DxsoUsage::PointSize, 0 });

    uint32_t i = sgn.elemCount++;

    if (input && vertex) {
      // Any slot will do, take the next one
      slot = i;
    } else if ((!input && vertex) || (input && pixel)) {
      // Builtins get no slot
      if (!builtin)
        slot = RegisterLinkerSlot(semantic);
    } else {
      // Pixel shader outputs go to the render target of their register
      slot = regNumber;
    }

    if (!builtin)
      slots |= 1u << slot;
    explicits |= 1u << regNumber;

    auto& elem = sgn.elems[i];
    elem.slot      = slot;
    elem.regNumber = regNumber;
    elem.semantic  = semantic;
    elem.mask      = mask;
    elem.centroid  = centroid;
  }


  void DxsoGlslCompiler::emitDclSampler(
          uint32_t        idx,
          DxsoTextureType type) {
    m_usedSamplers |= (1u << idx);

    const uint32_t binding = computeResourceSlotId(m_programInfo.type(),
      DxsoBindingType::Image, idx);

    const bool implicit = implicitSamplerTypes();

    VkImageViewType viewType = VK_IMAGE_VIEW_TYPE_2D;

    switch (SamplerTypeFromTextureType(type)) {
      default:
      case SamplerTypeTexture2D:   viewType = VK_IMAGE_VIEW_TYPE_2D;   break;
      case SamplerTypeTextureCube: viewType = VK_IMAGE_VIEW_TYPE_CUBE; break;
      case SamplerTypeTexture3D:   viewType = VK_IMAGE_VIEW_TYPE_3D;   break;
    }

    m_samplers[idx].declared = true;
    m_samplers[idx].type = type;

    addResourceSlot(binding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      implicit ? VK_IMAGE_VIEW_TYPE_MAX_ENUM : viewType,
      VK_ACCESS_SHADER_READ_BIT);
  }


  std::string DxsoGlslCompiler::emitArrayIndex(
          uint32_t          idx,
    const DxsoBaseRegister* relative) {
    std::string result = std::to_string(idx);

    if (relative != nullptr) {
      DxsoGlslValue offset = emitRegisterLoad(*relative, DxsoRegMask(true, false, false, false), nullptr);
      result = "(" + result + " + " + offset.expr + ")";
    }

    return result;
  }


  DxsoGlslPointer DxsoGlslCompiler::emitInputPtr(
          bool              texture,
    const DxsoBaseRegister& reg,
    const DxsoBaseRegister* relative) {
    uint32_t idx = reg.id.num;

    // Account for the two color regs.
    if (texture)
      idx += 2;

    DxsoGlslPointer input;
    input.type = DxsoGlslVectorType{ DxsoGlslType::Float32, 4 };
    input.name = "dxgl_v[" + emitArrayIndex(idx, relative) + "]";
    return input;
  }


  DxsoGlslPointer DxsoGlslCompiler::emitRegisterPtr(
    const std::string&      name,
          DxsoGlslType      ctype,
          uint32_t          ccount,
    const std::string&      defaultValue) {
    DxsoGlslPointer result;
    result.type = DxsoGlslVectorType{ ctype, ccount };
    result.name = name;

    std::string decl = typeName(result.type) + " " + name;

    if (!defaultValue.empty())
      decl += " = " + defaultValue;

    m_decls += decl + ";\n";
    return result;
  }


  DxsoGlslValue DxsoGlslCompiler::emitLoadConstant(
    const DxsoBaseRegister& reg,
    const DxsoBaseRegister* relative) {
    DxsoGlslValue result;

    switch (reg.id.type) {
      case DxsoRegisterType::Const:
        result.type = { DxsoGlslType::Float32, 4 };

        if (!relative)
          result.expr = m_cFloat.at(reg.id.num);
        break;

      case DxsoRegisterType::ConstInt:
        result.type = { DxsoGlslType::Sint32, 4 };
        result.expr = m_cInt.at(reg.id.num);
        break;

      case DxsoRegisterType::ConstBool:
        result.type = { DxsoGlslType::Bool, 1 };
        result.expr = m_cBool.at(reg.id.num);
        break;

      default: break;
    }

    if (!result.expr.empty())
      return result;

    switch (reg.id.type) {
      case DxsoRegisterType::Const:
        if (!relative) {
          m_meta.maxConstIndexF = std::max(m_meta.maxConstIndexF, reg.id.num + 1);
          m_meta.maxConstIndexF = std::min(m_meta.maxConstIndexF, m_layout->floatCount);
        } else {
          m_meta.maxConstIndexF = m_layout->floatCount;
          m_meta.needsConstantCopies |= m_moduleInfo.options.strictConstantCopies
                                     || !m_cFloat.at(reg.id.num).empty();
        }
        break;

      case DxsoRegisterType::ConstInt:
        m_meta.maxConstIndexI = std::max(m_meta.maxConstIndexI, reg.id.num + 1);
        m_meta.maxConstIndexI = std::min(m_meta.maxConstIndexI, m_layout->intCount);
        break;

      case DxsoRegisterType::ConstBool:
        m_meta.maxConstIndexB = std::max(m_meta.maxConstIndexB, reg.id.num + 1);
        m_meta.maxConstIndexB = std::min(m_meta.maxConstIndexB, m_layout->boolCount);
        m_meta.boolConstantMask |= 1 << reg.id.num;
        break;

      default: break;
    }

    std::string relativeIdx = emitArrayIndex(reg.id.num, relative);

    // Software vertex processing may keep its floats in a storage buffer
    auto loadFloat = [this] (uint32_t slot, uint32_t vec4Count, const std::string& index) {
      if (isSwvp() && m_moduleInfo.options.vertexFloatConstantBufferAsSSBO)
        return m_writer.storageFloat(slot, index);

      return m_writer.uniformFloat(slot, vec4Count, index);
    };

    if (reg.id.type != DxsoRegisterType::ConstBool) {
      bool isFloat = reg.id.type == DxsoRegisterType::Const;
      std::string index;
      uint32_t slot;
      uint32_t vec4Count;

      if (isSwvp()) {
        slot = isFloat ? m_cFloatBuffer : m_cIntBuffer;
        vec4Count = isFloat ? m_layout->floatCount : m_layout->intCount;
        index = relativeIdx;
      } else {
        slot = m_cBuffer;
        vec4Count = m_layout->intCount + m_layout->floatCount;
        uint32_t base = isFloat ? m_layout->floatOffset() / 16 : m_layout->intOffset() / 16;
        index = base ? "(" + std::to_string(base) + " + " + relativeIdx + ")" : relativeIdx;
      }

      if (relative && !m_moduleInfo.options.robustness2Supported) {
        // Keep the index in the buffer, out of range reads return zero
        uint32_t count = isFloat ? m_layout->floatCount : m_layout->intCount;
        std::string rel = temp({ DxsoGlslType::Sint32, 1 }, relativeIdx);
        std::string clamped = "clamp(" + rel + ", 0, " + std::to_string(count - 1) + ")";
        std::string base = isSwvp() ? std::string() : std::to_string(isFloat
          ? m_layout->floatOffset() / 16 : m_layout->intOffset() / 16) + " + ";

        index = base + clamped;
        std::string load = isFloat
          ? loadFloat(slot, vec4Count, index)
          : m_writer.uniformInt(slot, vec4Count, index);

        result.expr = "((" + rel + " >= 0 && " + rel + " < " + std::to_string(count) + ") ? "
          + load + " : " + (isFloat ? freplicant(0.0f, 4) : ireplicant(0, 4)) + ")";
      } else {
        result.expr = isFloat
          ? loadFloat(slot, vec4Count, index)
          : m_writer.uniformInt(slot, vec4Count, index);
      }
    } else {
      // Bool constants have no relative indexing, so the bit
      // of SWVP bools is known here.
      if (m_layout->bitmaskCount != 1) {
        if (m_writer.legacy())
          throw DxvkError("DxsoGlslCompiler: Software vertex processing bool constants need GLSL 1.30");

        std::string word = m_writer.uniformInt(m_cBoolBuffer, m_layout->bitmaskCount / 4,
          std::to_string(reg.id.num / 128));
        word = component(word, (reg.id.num % 128) / 32, 4);
        result.expr = "(((" + word + " >> " + std::to_string(reg.id.num % 32) + ") & 1) != 0)";
      } else {
        uint32_t bits = spec(getSpecId(isVertex()
          ? D3D9SpecConstantId::VertexShaderBools
          : D3D9SpecConstantId::PixelShaderBools));

        result.expr = ((bits >> (reg.id.num % 32)) & 1) ? "true" : "false";
      }
    }

    return result;
  }


  DxsoGlslPointer DxsoGlslCompiler::emitOutputPtr(
          bool              texcrdOut,
    const DxsoBaseRegister& reg,
    const DxsoBaseRegister* relative) {
    uint32_t idx = reg.id.num;

    // Account for the two color regs.
    if (texcrdOut)
      idx += 2;

    DxsoGlslPointer output;
    output.type = DxsoGlslVectorType{ DxsoGlslType::Float32, 4 };
    output.name = "dxgl_o[" + emitArrayIndex(idx, relative) + "]";
    return output;
  }


  DxsoGlslPointer DxsoGlslCompiler::emitGetOperandPtr(
    const DxsoBaseRegister& reg,
    const DxsoBaseRegister* relative) {
    switch (reg.id.type) {
      case DxsoRegisterType::Temp: {
        if (reg.id.num >= m_rRegs.size())
          m_rRegs.resize(reg.id.num + 1, false);

        std::string name = "r" + std::to_string(reg.id.num);

        if (!m_rRegs.at(reg.id.num)) {
          m_rRegs.at(reg.id.num) = true;
          emitRegisterPtr(name, DxsoGlslType::Float32, 4, freplicant(0.0f, 4));
        }

        return DxsoGlslPointer { { DxsoGlslType::Float32, 4 }, name };
      }

      case DxsoRegisterType::Input: {
        if (!(m_explicitInputs & 1u << reg.id.num)) {
          this->emitDclInterface(
            true, reg.id.num,
            DxsoSemantic{ DxsoUsage::Color, reg.id.num },
            IdentityWriteMask, false);
        }

        return this->emitInputPtr(false, reg, relative);
      }

      case DxsoRegisterType::PixelTexcoord:
      case DxsoRegisterType::Texture: {
        if (isPixel()) {
          // SM2, or SM 1.4
          if (reg.id.type == DxsoRegisterType::PixelTexcoord
           || m_programInfo.majorVersion() >= 2
           || (m_programInfo.majorVersion() == 1
            && m_programInfo.minorVersion() == 4)) {
            uint32_t adjustedNumber = reg.id.num + 2;
            if (!(m_explicitInputs & 1u << adjustedNumber)) {
              this->emitDclInterface(
                true, adjustedNumber,
                DxsoSemantic{ DxsoUsage::Texcoord, reg.id.num },
                IdentityWriteMask, false);
            }

            return this->emitInputPtr(true, reg, relative);
          } else {
            // Written through tex and texcoord only
            std::string name = "t" + std::to_string(reg.id.num);

            if (!m_tRegs.at(reg.id.num)) {
              m_tRegs.at(reg.id.num) = true;
              emitRegisterPtr(name, DxsoGlslType::Float32, 4, freplicant(0.0f, 4));
            }

            return DxsoGlslPointer { { DxsoGlslType::Float32, 4 }, name };
          }
        } else {
          // Address register
          if (!m_addr) {
            m_addr = true;
            emitRegisterPtr("a0", DxsoGlslType::Sint32, 4, ireplicant(0, 4));
          }

          return DxsoGlslPointer { { DxsoGlslType::Sint32, 4 }, "a0" };
        }
      }

      case DxsoRegisterType::RasterizerOut:
        switch (reg.id.num) {
          case RasterOutPosition:
            if (!m_oPos) {
              m_oPos = true;
              emitRegisterPtr("oPos", DxsoGlslType::Float32, 4, freplicant(0.0f, 4));
            }
            return DxsoGlslPointer { { DxsoGlslType::Float32, 4 }, "oPos" };

          case RasterOutFog:
            if (!m_fog) {
              m_fog = true;

              bool input = isPixel();
              uint32_t slot = RegisterLinkerSlot(DxsoSemantic{ DxsoUsage::Fog, 0 });

              uint32_t& slots = input ? m_inputMask : m_outputMask;
              slots |= 1u << slot;

              if (input)
                emitRegisterPtr("vFog", DxsoGlslType::Float32, 1, std::string());
              else
                emitRegisterPtr("oFog", DxsoGlslType::Float32, 1, fconst(1.0f));
            }
            return DxsoGlslPointer { { DxsoGlslType::Float32, 1 }, isPixel() ? "vFog" : "oFog" };

          case RasterOutPointSize:
            if (!m_oPSize) {
              m_oPSize = true;
              emitRegisterPtr("oPSize", DxsoGlslType::Float32, 1, fconst(0.0f));
            }
            return DxsoGlslPointer { { DxsoGlslType::Float32, 1 }, "oPSize" };

          default:
            return DxsoGlslPointer { { DxsoGlslType::Float32, 4 }, std::string() };
        }

      case DxsoRegisterType::ColorOut: {
        uint32_t idx = std::min(reg.id.num, 4u);
        std::string name = "oC" + std::to_string(idx);

        if (idx < 4 && !m_oColor[idx]) {
          m_oColor[idx] = true;
          emitRegisterPtr(name, DxsoGlslType::Float32, 4, freplicant(0.0f, 4));

          m_outputMask |= 1u << idx;
          m_usedRTs |= (1u << idx);
        }

        return DxsoGlslPointer { { DxsoGlslType::Float32, 4 }, name };
      }

      case DxsoRegisterType::AttributeOut: {
        auto ptr = this->emitOutputPtr(false, reg, nullptr);

        if (!(m_explicitOutputs & 1u << reg.id.num)) {
          this->emitDclInterface(
            false, reg.id.num,
            DxsoSemantic{ DxsoUsage::Color, reg.id.num },
            IdentityWriteMask, false);

          line(ptr.name + " = " + freplicant(0.0f, 4) + ";");
        }

        return ptr;
      }

      case DxsoRegisterType::Output: {
        bool texcrdOut = isVertex() && m_programInfo.majorVersion() != 3;

        auto ptr = this->emitOutputPtr(texcrdOut, reg, !texcrdOut ? relative : nullptr);

        if (texcrdOut) {
          uint32_t adjustedNumber = reg.id.num + 2;
          if (!(m_explicitOutputs & 1u << adjustedNumber)) {
            this->emitDclInterface(
              false, adjustedNumber,
              DxsoSemantic{ DxsoUsage::Texcoord, reg.id.num },
              IdentityWriteMask, false);

            line(ptr.name + " = " + freplicant(0.0f, 4) + ";");
          }
        }

        return ptr;
      }

      case DxsoRegisterType::DepthOut:
        if (!m_oDepth) {
          m_oDepth = true;
          emitRegisterPtr("oDepth", DxsoGlslType::Float32, 1, fconst(0.0f));
        }
        return DxsoGlslPointer { { DxsoGlslType::Float32, 1 }, "oDepth" };

      case DxsoRegisterType::Loop:
        if (!m_loopCounter) {
          m_loopCounter = true;
          emitRegisterPtr("aL", DxsoGlslType::Sint32, 1, "0");
        }
        return DxsoGlslPointer { { DxsoGlslType::Sint32, 1 }, "aL" };

      case DxsoRegisterType::MiscType:
        if (reg.id.num == MiscTypePosition) {
          if (!m_vPos) {
            m_vPos = true;
            emitRegisterPtr("vPos", DxsoGlslType::Float32, 4, std::string());
          }
          return DxsoGlslPointer { { DxsoGlslType::Float32, 4 }, "vPos" };
        } else {
          if (!m_vFace) {
            m_vFace = true;
            emitRegisterPtr("vFace", DxsoGlslType::Float32, 4, std::string());
          }
          return DxsoGlslPointer { { DxsoGlslType::Float32, 4 }, "vFace" };
        }

      case DxsoRegisterType::Predicate: {
        if (!m_pReg) {
          m_pReg = true;
          emitRegisterPtr("p0", DxsoGlslType::Bool, 4, breplicant(false, 4));
        }
        return DxsoGlslPointer { { DxsoGlslType::Bool, 4 }, "p0" };
      }

      default:
        return DxsoGlslPointer { { DxsoGlslType::Float32, 4 }, std::string() };
    }
  }


  std::string DxsoGlslCompiler::emitBoolComparison(DxsoGlslVectorType type, DxsoComparison cmp, const std::string& a, const std::string& b) {
    const bool vec = type.ccount > 1;

    auto op = [&] (const char* scalar, const char* vector) {
      return vec
        ? std::string(vector) + "(" + a + ", " + b + ")"
        : "(" + a + " " + scalar + " " + b + ")";
    };

    switch (cmp) {
      default:
      case DxsoComparison::Never:        return breplicant(false, type.ccount);
      case DxsoComparison::GreaterThan:  return op(">",  "greaterThan");
      case DxsoComparison::Equal:        return op("==", "equal");
      case DxsoComparison::GreaterEqual: return op(">=", "greaterThanEqual");
      case DxsoComparison::LessThan:     return op("<",  "lessThan");
      case DxsoComparison::NotEqual:     return op("!=", "notEqual");
      case DxsoComparison::LessEqual:    return op("<=", "lessThanEqual");
      case DxsoComparison::Always:       return breplicant(true, type.ccount);
    }
  }


  DxsoGlslValue DxsoGlslCompiler::emitValueLoad(
    const DxsoGlslPointer&  ptr) {
    return value(ptr.type, ptr.name);
  }


  DxsoGlslValue DxsoGlslCompiler::applyPredicate(DxsoGlslValue pred, DxsoGlslValue dst, DxsoGlslValue src) {
    if (dst.type.ccount != pred.type.ccount) {
      DxsoRegMask mask = DxsoRegMask(
        dst.type.ccount > 0,
        dst.type.ccount > 1,
        dst.type.ccount > 2,
        dst.type.ccount > 3);

      pred = emitRegisterSwizzle(pred, IdentitySwizzle, mask);
    }

    uint32_t n = dst.type.ccount;

    if (n == 1) {
      dst.expr = "(" + pred.expr + " ? " + src.expr + " : " + dst.expr + ")";
      return dst;
    }

    pred = materialize(pred);
    src  = materialize(src);
    dst  = materialize(dst);

    std::string result = typeName(dst.type) + "(";

    for (uint32_t i = 0; i < n; i++) {
      if (i)
        result += ", ";
      result += pred.expr + "." + swizzleChars[i] + " ? " + src.expr + "." + swizzleChars[i] + " : " + dst.expr + "." + swizzleChars[i];
    }

    dst.expr = result + ")";
    return dst;
  }


  void DxsoGlslCompiler::emitDstStore(
          DxsoGlslPointer     ptr,
          DxsoGlslValue       value,
          DxsoRegMask         writeMask,
          bool                saturate,
          DxsoGlslValue       predicate,
          int8_t              shift,
          DxsoRegisterId      regId) {
    if (regId.type == DxsoRegisterType::RasterizerOut && regId.num == RasterOutFog)
      saturate = true;

    if (value.type.ctype == DxsoGlslType::Float32) {
      // No float shift, multiply instead
      if (shift != 0) {
        float shiftAmount = shift < 0
          ? 1.0f / (1 << -shift)
          : float(1 << shift);

        value.expr = "(" + value.expr + " * " + fconst(shiftAmount) + ")";
      }

      // Saturating only makes sense on floats
      if (saturate) {
        value.expr = "clamp(" + value.expr + ", "
          + freplicant(0.0f, value.type.ccount) + ", "
          + freplicant(1.0f, value.type.ccount) + ")";
      }
    }

    this->emitValueStore(ptr, value, writeMask, predicate);
  }


  void DxsoGlslCompiler::emitValueStore(
          DxsoGlslPointer     ptr,
          DxsoGlslValue       value,
          DxsoRegMask         writeMask,
          DxsoGlslValue       predicate) {
    if (ptr.name.empty())
      return;

    // If the source value consists of only one component,
    // it is stored in all components of the destination.
    if (value.type.ccount == 1)
      value = emitRegisterExtend(value, writeMask.popCount());

    if (ptr.type.ccount == writeMask.popCount()) {
      if (!predicate.expr.empty())
        value = applyPredicate(predicate, emitValueLoad(ptr), value);

      // Simple case, the whole register is written
      line(ptr.name + " = " + value.expr + ";");
    } else {
      // Only part of the register gets written, the predicate
      // does not apply here, like in the SPIR-V compiler
      DxsoGlslValue tmp = emitRegisterInsert(emitValueLoad(ptr), value, writeMask);
      line(ptr.name + " = " + tmp.expr + ";");
    }
  }


  DxsoGlslValue DxsoGlslCompiler::emitClampBoundReplicant(
          DxsoGlslValue       srcValue,
          float               lb,
          float               ub) {
    srcValue.expr = "clamp(" + srcValue.expr + ", "
      + freplicant(lb, srcValue.type.ccount) + ", "
      + freplicant(ub, srcValue.type.ccount) + ")";
    return srcValue;
  }


  DxsoGlslValue DxsoGlslCompiler::emitSaturate(
          DxsoGlslValue       srcValue) {
    return emitClampBoundReplicant(srcValue, 0.0f, 1.0f);
  }


  DxsoGlslValue DxsoGlslCompiler::emitMulOperand(
          DxsoGlslValue       operand,
          DxsoGlslValue       other) {
    if (m_moduleInfo.options.d3d9FloatEmulation != D3D9FloatEmulation::Strict || operand.expr == other.expr)
      return operand;

    uint32_t n = other.type.ccount;
    DxsoGlslValue cond = value({ DxsoGlslType::Bool, n },
      emitBoolComparison({ DxsoGlslType::Bool, n }, DxsoComparison::Equal, other.expr, freplicant(0.0f, n)));

    return applyPredicate(cond, operand, value(operand.type, freplicant(0.0f, n)));
  }


  DxsoGlslValue DxsoGlslCompiler::emitMul(
          DxsoGlslValue       a,
          DxsoGlslValue       b) {
    auto az = emitMulOperand(a, b);
    auto bz = emitMulOperand(b, a);
    return value(a.type, "(" + az.expr + " * " + bz.expr + ")");
  }


  DxsoGlslValue DxsoGlslCompiler::emitFma(
          DxsoGlslValue       a,
          DxsoGlslValue       b,
          DxsoGlslValue       c) {
    auto az = emitMulOperand(a, b);
    auto bz = emitMulOperand(b, a);
    return value(a.type, "(" + az.expr + " * " + bz.expr + " + " + c.expr + ")");
  }


  DxsoGlslValue DxsoGlslCompiler::emitDot(
          DxsoGlslValue       a,
          DxsoGlslValue       b) {
    auto az = emitMulOperand(a, b);
    auto bz = emitMulOperand(b, a);

    DxsoGlslVectorType type = a.type;
    type.ccount = 1;

    if (a.type.ccount == 1)
      return value(type, "(" + az.expr + " * " + bz.expr + ")");

    return value(type, "dot(" + az.expr + ", " + bz.expr + ")");
  }


  DxsoGlslValue DxsoGlslCompiler::emitMix(
          DxsoGlslValue       x,
          DxsoGlslValue       y,
          DxsoGlslValue       a) {
    if (m_moduleInfo.options.d3d9FloatEmulation != D3D9FloatEmulation::Strict)
      return value(x.type, "mix(" + x.expr + ", " + y.expr + ", " + a.expr + ")");

    x = materialize(x);
    DxsoGlslValue ySubx = value(x.type, "(" + y.expr + " - " + x.expr + ")");
    return emitFma(a, materialize(ySubx), x);
  }


  DxsoGlslValue DxsoGlslCompiler::emitCross(
          DxsoGlslValue       a,
          DxsoGlslValue       b) {
    DxsoGlslVectorType type = { DxsoGlslType::Float32, 3 };

    if (m_moduleInfo.options.d3d9FloatEmulation != D3D9FloatEmulation::Strict)
      return value(type, "cross(" + a.expr + ", " + b.expr + ")");

    a = materialize(a);
    b = materialize(b);

    auto p0 = emitMul(materialize(value(type, a.expr + ".yzx")), materialize(value(type, b.expr + ".zxy")));
    auto p1 = emitMul(materialize(value(type, a.expr + ".zxy")), materialize(value(type, b.expr + ".yzx")));
    return value(type, "(" + p0.expr + " - " + p1.expr + ")");
  }


  DxsoGlslValue DxsoGlslCompiler::emitRegisterInsert(
          DxsoGlslValue       dstValue,
          DxsoGlslValue       srcValue,
          DxsoRegMask         srcMask) {
    if (srcMask.popCount() == 0)
      return dstValue;

    if (dstValue.type.ccount == 1)
      return srcMask[0] ? srcValue : dstValue;

    dstValue = materialize(dstValue);
    srcValue = materialize(srcValue);

    std::string result = typeName(dstValue.type) + "(";
    uint32_t srcComponent = 0;

    for (uint32_t i = 0; i < dstValue.type.ccount; i++) {
      if (i)
        result += ", ";

      if (srcMask[i]) {
        result += component(srcValue.expr, srcValue.type.ccount == 1 ? 0 : srcComponent, srcValue.type.ccount);
        srcComponent += 1;
      } else {
        result += component(dstValue.expr, i, dstValue.type.ccount);
      }
    }

    return value(dstValue.type, result + ")");
  }


  DxsoGlslValue DxsoGlslCompiler::emitRegisterLoadRaw(
    const DxsoBaseRegister& reg,
    const DxsoBaseRegister* relative) {
    switch (reg.id.type) {
      case DxsoRegisterType::Const:
      case DxsoRegisterType::ConstInt:
      case DxsoRegisterType::ConstBool:
        return emitLoadConstant(reg, relative);

      default:
        return emitValueLoad(emitGetOperandPtr(reg, relative));
    }
  }


  DxsoGlslValue DxsoGlslCompiler::emitRegisterExtend(
          DxsoGlslValue       v,
          uint32_t            size) {
    if (size == 1)
      return v;

    DxsoGlslVectorType type = { v.type.ctype, size };
    return value(type, typeName(type) + "(" + v.expr + ")");
  }


  DxsoGlslValue DxsoGlslCompiler::emitRegisterSwizzle(
          DxsoGlslValue       v,
          DxsoRegSwizzle      swizzle,
          DxsoRegMask         writeMask) {
    if (v.type.ccount == 1)
      return emitRegisterExtend(v, writeMask.popCount());

    std::array<uint32_t, 4> indices;
    uint32_t dstIndex = 0;

    for (uint32_t i = 0; i < 4; i++) {
      if (writeMask[i])
        indices[dstIndex++] = swizzle[i];
    }

    // If the swizzle combined with the mask can be reduced
    // to a no-op, the value stays as it is
    bool isIdentitySwizzle = dstIndex == v.type.ccount;

    for (uint32_t i = 0; i < dstIndex && isIdentitySwizzle; i++)
      isIdentitySwizzle &= indices[i] == i;

    if (isIdentitySwizzle)
      return v;

    std::string swz;
    for (uint32_t i = 0; i < dstIndex; i++)
      swz += swizzleChars[indices[i]];

    DxsoGlslVectorType type = { v.type.ctype, dstIndex };
    return value(type, "(" + v.expr + ")." + swz);
  }


  DxsoGlslValue DxsoGlslCompiler::emitSrcOperandPreSwizzleModifiers(
          DxsoGlslValue       v,
          DxsoRegModifier     modifier) {
    // r / r.z
    // r / r.w
    if (modifier == DxsoRegModifier::Dz
     || modifier == DxsoRegModifier::Dw) {
      uint32_t index = modifier == DxsoRegModifier::Dz ? 2 : 3;
      v = materialize(v);

      std::string divisor = component(v.expr, index, v.type.ccount);

      if (v.type.ccount > 1)
        divisor = typeName(v.type) + "(" + divisor + ")";

      v.expr = "(" + v.expr + " / " + divisor + ")";
    }

    return v;
  }


  DxsoGlslValue DxsoGlslCompiler::emitSrcOperandPostSwizzleModifiers(
          DxsoGlslValue       v,
          DxsoRegModifier     modifier) {
    uint32_t n = v.type.ccount;

    // r - 0.5
    if (modifier == DxsoRegModifier::Bias
     || modifier == DxsoRegModifier::BiasNeg)
      v.expr = "(" + v.expr + " - " + freplicant(0.5f, n) + ")";

    // fma(r, 2.0f, -1.0f)
    if (modifier == DxsoRegModifier::Sign
     || modifier == DxsoRegModifier::SignNeg)
      v.expr = "(" + v.expr + " * " + freplicant(2.0f, n) + " + " + freplicant(-1.0f, n) + ")";

    // 1 - r
    if (modifier == DxsoRegModifier::Comp)
      v.expr = "(" + freplicant(1.0f, n) + " - " + v.expr + ")";

    // r * 2
    if (modifier == DxsoRegModifier::X2
     || modifier == DxsoRegModifier::X2Neg)
      v.expr = "(" + v.expr + " * " + freplicant(2.0f, n) + ")";

    // abs( r )
    if (modifier == DxsoRegModifier::Abs
     || modifier == DxsoRegModifier::AbsNeg)
      v.expr = "abs(" + v.expr + ")";

    // !r
    if (modifier == DxsoRegModifier::Not)
      v.expr = n == 1 ? "(!" + v.expr + ")" : "not(" + v.expr + ")";

    // -r
    if (modifier == DxsoRegModifier::Neg
     || modifier == DxsoRegModifier::BiasNeg
     || modifier == DxsoRegModifier::SignNeg
     || modifier == DxsoRegModifier::X2Neg
     || modifier == DxsoRegModifier::AbsNeg)
      v.expr = "(-" + v.expr + ")";

    return v;
  }


  DxsoGlslValue DxsoGlslCompiler::emitRegisterLoad(
    const DxsoBaseRegister& reg,
          DxsoRegMask       writeMask,
    const DxsoBaseRegister* relative) {
    // Load operand from the operand pointer
    DxsoGlslValue result = emitRegisterLoadRaw(reg, relative);

    // PS 1.x clamps float constants
    if (isPixel() && m_programInfo.majorVersion() == 1
     && reg.id.type == DxsoRegisterType::Const)
      result = emitClampBoundReplicant(result, -1.0f, 1.0f);

    // Apply operand modifiers
    result = emitSrcOperandPreSwizzleModifiers(result, reg.modifier);

    // Apply operand swizzle to the operand value
    result = emitRegisterSwizzle(result, reg.swizzle, writeMask);

    // Apply operand modifiers
    result = emitSrcOperandPostSwizzleModifiers(result, reg.modifier);
    return materialize(result);
  }


  std::string DxsoGlslCompiler::sharedPs(uint32_t stage, uint32_t member) {
    // Each stage is a vec4 constant, the two rows of the bump
    // matrix in one vec4, then the luminance scale and offset
    uint32_t slot = computeResourceSlotId(m_programInfo.type(),
      DxsoBindingType::ConstantBuffer, PSShared);

    uint32_t vec4Count = caps::TextureStageCount * 3;

    switch (member) {
      case D3D9SharedPSStages_Constant:
        return m_writer.uniformFloat(slot, vec4Count, std::to_string(stage * 3));
      case D3D9SharedPSStages_BumpEnvMat0:
        return m_writer.uniformFloat(slot, vec4Count, std::to_string(stage * 3 + 1)) + ".xy";
      case D3D9SharedPSStages_BumpEnvMat1:
        return m_writer.uniformFloat(slot, vec4Count, std::to_string(stage * 3 + 1)) + ".zw";
      case D3D9SharedPSStages_BumpEnvLScale:
        return m_writer.uniformFloat(slot, vec4Count, std::to_string(stage * 3 + 2)) + ".x";
      case D3D9SharedPSStages_BumpEnvLOffset:
        return m_writer.uniformFloat(slot, vec4Count, std::to_string(stage * 3 + 2)) + ".y";
      default:
        return fconst(0.0f);
    }
  }


  std::string DxsoGlslCompiler::renderState(uint32_t byteOffset, uint32_t components) {
    return m_writer.pushFloat(byteOffset, components);
  }


  void DxsoGlslCompiler::emitDcl(const DxsoInstructionContext& ctx) {
    auto id = ctx.dst.id;

    if (id.type == DxsoRegisterType::Sampler) {
      this->emitDclSampler(
        ctx.dst.id.num,
        ctx.dcl.textureType);
    } else if (id.type == DxsoRegisterType::Input
            || id.type == DxsoRegisterType::Texture
            || id.type == DxsoRegisterType::Output) {
      DxsoSemantic semantic = ctx.dcl.semantic;

      uint32_t vIndex = id.num;

      if (isPixel()) {
        // Semantic in PS < 3 is based upon id.
        if (m_programInfo.majorVersion() < 3) {
          // Account for the two color registers.
          if (id.type == DxsoRegisterType::Texture)
            vIndex += 2;

          semantic = DxsoSemantic{
            id.type == DxsoRegisterType::Texture ? DxsoUsage::Texcoord : DxsoUsage::Color,
            id.num };
        }
      }

      this->emitDclInterface(
        id.type != DxsoRegisterType::Output,
        vIndex,
        semantic,
        ctx.dst.mask,
        ctx.dst.centroid);
    }
  }


  void DxsoGlslCompiler::emitDef(const DxsoInstructionContext& ctx) {
    switch (ctx.instruction.opcode) {
      case DxsoOpcode::Def: {
        const float* data = ctx.def.float32;

        m_cFloat.at(ctx.dst.id.num) = "vec4(" + fconst(data[0]) + ", " + fconst(data[1]) + ", "
          + fconst(data[2]) + ", " + fconst(data[3]) + ")";

        DxsoDefinedConstant constant;
        constant.uboIdx = ctx.dst.id.num;
        for (uint32_t i = 0; i < 4; i++)
          constant.float32[i] = data[i];
        m_constants.push_back(constant);
        m_maxDefinedConstant = std::max(constant.uboIdx, m_maxDefinedConstant);
      } break;

      case DxsoOpcode::DefI: {
        const int32_t* data = ctx.def.int32;

        m_cInt.at(ctx.dst.id.num) = "ivec4(" + std::to_string(data[0]) + ", " + std::to_string(data[1]) + ", "
          + std::to_string(data[2]) + ", " + std::to_string(data[3]) + ")";
      } break;

      case DxsoOpcode::DefB: {
        const int32_t* data = ctx.def.int32;
        m_cBool.at(ctx.dst.id.num) = data[0] != 0 ? "true" : "false";
      } break;

      default:
        throw DxvkError("DxsoGlslCompiler::emitDef: Invalid definition opcode");
    }
  }


  bool DxsoGlslCompiler::isScalarRegister(DxsoRegisterId id) {
    return id == DxsoRegisterId{DxsoRegisterType::DepthOut, 0}
        || id == DxsoRegisterId{DxsoRegisterType::RasterizerOut, RasterOutPointSize}
        || id == DxsoRegisterId{DxsoRegisterType::RasterizerOut, RasterOutFog};
  }


  void DxsoGlslCompiler::emitMov(const DxsoInstructionContext& ctx) {
    DxsoGlslPointer dst = emitGetOperandPtr(ctx.dst);

    DxsoRegMask mask = ctx.dst.mask;

    if (isScalarRegister(ctx.dst.id))
      mask = DxsoRegMask(true, false, false, false);

    DxsoGlslValue src0 = emitRegisterLoad(ctx.src[0], mask);

    DxsoGlslValue result;
    result.type.ctype  = dst.type.ctype;
    result.type.ccount = mask.popCount();

    if (dst.type.ctype != src0.type.ctype) {
      // Mova behaves like Mov here, both convert
      if (dst.type.ctype == DxsoGlslType::Sint32) {
        // VS 1.1 and below floor instead of rounding
        std::string rounded = m_programInfo.majorVersion() < 2 && m_programInfo.minorVersion() < 2
          ? "floor(" + src0.expr + ")"
          : (m_writer.legacy()
            ? "floor(" + src0.expr + " + " + freplicant(0.5f, src0.type.ccount) + ")"
            : "round(" + src0.expr + ")");

        result.expr = typeName(result.type) + "(" + rounded + ")";
      } else {
        result.expr = typeName(result.type) + "(" + src0.expr + ")";
      }
    } else {
      result.expr = src0.expr;
    }

    this->emitDstStore(dst, result, mask, ctx.dst.saturate, emitPredicateLoad(ctx), ctx.dst.shift, ctx.dst.id);
  }


  std::array<std::string, 2> DxsoGlslCompiler::emitBem(
    const DxsoInstructionContext& ctx,
    const DxsoGlslValue&      src0,
    const DxsoGlslValue&      src1) {
    // dst.x = src0.x + dot(bm0, src1.xy)
    // dst.y = src0.y + dot(bm1, src1.xy)
    std::array<std::string, 2> values;

    for (uint32_t i = 0; i < 2; i++) {
      std::string bm = sharedPs(ctx.dst.id.num, D3D9SharedPSStages_BumpEnvMat0 + i);
      std::string t = "(" + src1.expr + ").xy";
      values[i] = "(" + component(src0.expr, i, src0.type.ccount) + " + dot(" + bm + ", " + t + "))";
    }

    return values;
  }


  void DxsoGlslCompiler::emitVectorAlu(const DxsoInstructionContext& ctx) {
    const auto& src = ctx.src;

    DxsoRegMask mask = ctx.dst.mask;

    DxsoGlslPointer dst = emitGetOperandPtr(ctx.dst);

    if (isScalarRegister(ctx.dst.id))
      mask = DxsoRegMask(true, false, false, false);

    DxsoGlslValue result;
    result.type.ctype  = dst.type.ctype;
    result.type.ccount = mask.popCount();

    DxsoGlslVectorType scalarType = result.type;
    scalarType.ccount = 1;

    const uint32_t n = result.type.ccount;
    const std::string typeStr = typeName(result.type);

    auto fltMax = [&] (const std::string& v, bool negative) {
      return std::string(negative ? "max(" : "min(") + v + ", " + freplicant(negative ? -FLT_MAX : FLT_MAX, n) + ")";
    };

    const bool floatEmulation = m_moduleInfo.options.d3d9FloatEmulation == D3D9FloatEmulation::Enabled;

    auto construct = [&] (const std::array<std::string, 4>& parts) {
      if (n == 1)
        return parts[0];

      std::string r = typeStr + "(";
      for (uint32_t i = 0; i < n; i++) {
        if (i) r += ", ";
        r += parts[i];
      }
      return r + ")";
    };

    const DxsoOpcode opcode = ctx.instruction.opcode;
    switch (opcode) {
      case DxsoOpcode::Add:
        result.expr = "(" + emitRegisterLoad(src[0], mask).expr + " + " + emitRegisterLoad(src[1], mask).expr + ")";
        break;
      case DxsoOpcode::Sub:
        result.expr = "(" + emitRegisterLoad(src[0], mask).expr + " - " + emitRegisterLoad(src[1], mask).expr + ")";
        break;
      case DxsoOpcode::Mad:
        if (!m_moduleInfo.options.longMad) {
          result.expr = emitFma(
            emitRegisterLoad(src[0], mask),
            emitRegisterLoad(src[1], mask),
            emitRegisterLoad(src[2], mask)).expr;
        } else {
          result.expr = emitMul(
            emitRegisterLoad(src[0], mask),
            emitRegisterLoad(src[1], mask)).expr;

          result.expr = "(" + result.expr + " + " + emitRegisterLoad(src[2], mask).expr + ")";
        }
        break;
      case DxsoOpcode::Mul:
        result.expr = emitMul(
          emitRegisterLoad(src[0], mask),
          emitRegisterLoad(src[1], mask)).expr;
        break;
      case DxsoOpcode::Rcp:
        result.expr = "(" + freplicant(1.0f, n) + " / " + emitRegisterLoad(src[0], mask).expr + ")";

        if (floatEmulation)
          result.expr = fltMax(result.expr, false);
        break;
      case DxsoOpcode::Rsq:
        result.expr = "inversesqrt(abs(" + emitRegisterLoad(src[0], mask).expr + "))";

        if (floatEmulation)
          result.expr = fltMax(result.expr, false);
        break;
      case DxsoOpcode::Dp3: {
        DxsoRegMask srcMask(true, true, true, false);
        result = emitDot(
          emitRegisterLoad(src[0], srcMask),
          emitRegisterLoad(src[1], srcMask));
        break;
      }
      case DxsoOpcode::Dp4:
        result = emitDot(
          emitRegisterLoad(src[0], IdentityWriteMask),
          emitRegisterLoad(src[1], IdentityWriteMask));
        break;
      case DxsoOpcode::Slt:
      case DxsoOpcode::Sge: {
        DxsoGlslVectorType boolType = { DxsoGlslType::Bool, n };
        std::string a = emitRegisterLoad(src[0], mask).expr;
        std::string b = emitRegisterLoad(src[1], mask).expr;

        std::string cmp = emitBoolComparison(boolType,
          opcode == DxsoOpcode::Slt ? DxsoComparison::LessThan : DxsoComparison::GreaterEqual, a, b);

        result.expr = n == 1
          ? "(" + cmp + " ? 1.0 : 0.0)"
          : typeStr + "(" + cmp + ")";
        break;
      }
      case DxsoOpcode::Min:
        result.expr = "min(" + emitRegisterLoad(src[0], mask).expr + ", " + emitRegisterLoad(src[1], mask).expr + ")";
        break;
      case DxsoOpcode::Max:
        result.expr = "max(" + emitRegisterLoad(src[0], mask).expr + ", " + emitRegisterLoad(src[1], mask).expr + ")";
        break;
      case DxsoOpcode::ExpP:
        if (m_programInfo.majorVersion() < 2) {
          DxsoRegMask srcMask(true, false, false, false);
          std::string src0 = emitRegisterLoad(src[0], srcMask).expr;

          std::array<std::string, 4> parts;
          uint32_t index = 0;

          if (mask[0]) parts[index++] = "exp2(floor(" + src0 + "))";
          if (mask[1]) parts[index++] = "(" + src0 + " - floor(" + src0 + "))";
          if (mask[2]) parts[index++] = "exp2(" + src0 + ")";
          if (mask[3]) parts[index++] = fconst(1.0f);

          result.expr = construct(parts);

          if (floatEmulation)
            result.expr = fltMax(result.expr, false);
          break;
        }
        [[fallthrough]];
      case DxsoOpcode::Exp:
        result.expr = "exp2(" + emitRegisterLoad(src[0], mask).expr + ")";

        if (floatEmulation)
          result.expr = fltMax(result.expr, false);
        break;
      case DxsoOpcode::Pow: {
        std::string base = "abs(" + emitRegisterLoad(src[0], mask).expr + ")";
        std::string exponent = emitRegisterLoad(src[1], mask).expr;

        result.expr = "pow(" + base + ", " + exponent + ")";

        if (m_moduleInfo.options.strictPow && m_moduleInfo.options.d3d9FloatEmulation != D3D9FloatEmulation::Disabled) {
          DxsoGlslValue cmp = value({ DxsoGlslType::Bool, n },
            emitBoolComparison({ DxsoGlslType::Bool, n }, DxsoComparison::Equal, exponent, freplicant(0.0f, n)));

          result = applyPredicate(cmp, value(result.type, result.expr), value(result.type, freplicant(1.0f, n)));
        }
        break;
      }
      case DxsoOpcode::Crs: {
        DxsoRegMask vec3Mask(true, true, true, false);

        DxsoGlslValue crossValue = materialize(emitCross(
          emitRegisterLoad(src[0], vec3Mask),
          emitRegisterLoad(src[1], vec3Mask)));

        std::array<std::string, 4> parts;
        uint32_t index = 0;

        for (uint32_t i = 0; i < 3; i++) {
          if (mask[i])
            parts[index++] = component(crossValue.expr, i, 3);
        }

        result.expr = construct(parts);
        break;
      }
      case DxsoOpcode::Abs:
        result.expr = "abs(" + emitRegisterLoad(src[0], mask).expr + ")";
        break;
      case DxsoOpcode::Sgn:
        result.expr = "sign(" + emitRegisterLoad(src[0], mask).expr + ")";
        break;
      case DxsoOpcode::Nrm: {
        // Nrm is 3D...
        DxsoRegMask srcMask(true, true, true, false);
        auto vec3 = emitRegisterLoad(src[0], srcMask);

        // Either both arguments or none are zero, no emitDot needed
        DxsoGlslValue rcpLength = value(scalarType, "inversesqrt(dot(" + vec3.expr + ", " + vec3.expr + "))");

        if (floatEmulation)
          rcpLength.expr = "min(" + rcpLength.expr + ", " + fconst(FLT_MAX) + ")";

        rcpLength = materialize(rcpLength);

        // r * rsq(r . r)
        result.expr = emitMul(emitRegisterLoad(src[0], mask), emitRegisterExtend(rcpLength, n)).expr;
        break;
      }
      case DxsoOpcode::SinCos: {
        DxsoRegMask srcMask(true, false, false, false);
        std::string x = emitRegisterLoad(src[0], srcMask).expr;

        std::string sinValue;
        std::string cosValue;

        if (!m_moduleInfo.options.sincosEmulation) {
          sinValue = "sin(" + x + ")";
          cosValue = "cos(" + x + ")";
        } else {
          // Same approximation as the SPIR-V compiler, with float
          // arithmetic for the octant bits
          DxsoGlslVectorType f = scalarType;
          std::string xNorm  = temp(f, "abs(" + x + ") * " + fconst(float(4.0 / pi)));
          std::string xTrunc = temp(f, "floor(" + xNorm + ")");
          std::string xFract = temp(f, xNorm + " - " + xTrunc);

          xFract = temp(f, "(mod(" + xTrunc + ", 2.0) != 0.0) ? (1.0 - " + xFract + ") : " + xFract);

          std::string x2 = temp(f, xFract + " * " + xFract);
          std::string x4 = temp(f, x2 + " * " + x2);
          std::string x6 = temp(f, x4 + " * " + x2);

          std::string taylor = temp(f, x6 + " * " + fconst(float(-sincosTaylorFactor(7))));
          taylor = temp(f, x4 + " * " + fconst(float(sincosTaylorFactor(5))) + " + " + taylor);
          taylor = temp(f, x2 + " * " + fconst(float(-sincosTaylorFactor(3))) + " + " + taylor);
          taylor = temp(f, fconst(float(sincosTaylorFactor(1))) + " + " + taylor);
          taylor = temp(f, taylor + " * " + xFract);

          std::string coFunc = temp(f, "sqrt(1.0 - " + taylor + " * " + taylor + ")");

          std::string funcIsSin = temp({ DxsoGlslType::Bool, 1 }, "mod(floor((" + xTrunc + " + 1.0) * 0.5), 2.0) == 0.0");
          std::string sinNeg = temp({ DxsoGlslType::Bool, 1 }, "(mod(floor(" + xTrunc + " * 0.25), 2.0) != 0.0) != (" + x + " < 0.0)");
          std::string cosNeg = temp({ DxsoGlslType::Bool, 1 }, "mod(floor((" + xTrunc + " + 2.0) * 0.25), 2.0) != 0.0");

          std::string s = temp(f, funcIsSin + " ? " + taylor + " : " + coFunc);
          std::string c = temp(f, funcIsSin + " ? " + coFunc + " : " + taylor);

          sinValue = "(" + sinNeg + " ? -" + s + " : " + s + ")";
          cosValue = "(" + cosNeg + " ? -" + c + " : " + c + ")";
        }

        // Original order: mask[0] = cos, mask[1] = sin
        std::array<std::string, 4> parts;
        uint32_t index = 0;

        if (mask[0]) parts[index++] = cosValue;
        if (mask[1]) parts[index++] = sinValue;

        for (; index < n; index++)
          parts[index] = fconst(0.0f);

        result.expr = construct(parts);
        break;
      }
      case DxsoOpcode::Lit: {
        DxsoRegMask srcMask(true, true, true, true);
        std::string srcOp = emitRegisterLoad(src[0], srcMask).expr;

        std::string srcX = srcOp + ".x";
        std::string srcY = srcOp + ".y";
        std::string srcW = srcOp + ".w";

        std::string power = "clamp(" + srcW + ", " + fconst(-127.9961f) + ", " + fconst(127.9961f) + ")";

        std::array<std::string, 4> parts;
        uint32_t index = 0;

        std::string zTest = "(" + srcX + " >= 0.0 && " + srcY + " >= 0.0)";

        if (mask[0]) parts[index++] = fconst(1.0f);
        if (mask[1]) parts[index++] = "max(" + srcX + ", 0.0)";
        if (mask[2]) parts[index++] = "pow(max(" + srcY + ", 0.0), " + power + ")";
        if (mask[3]) parts[index++] = fconst(1.0f);

        // The SPIR-V compiler applies the test to the third
        // component of the result, whichever that is
        if (n > 2)
          parts[2] = "(" + zTest + " ? " + parts[2] + " : 0.0)";

        result.expr = construct(parts);
        break;
      }
      case DxsoOpcode::Dst: {
        DxsoRegMask srcMask(true, true, true, true);

        std::string src0 = emitRegisterLoad(src[0], srcMask).expr;
        std::string src1 = emitRegisterLoad(src[1], srcMask).expr;

        std::array<std::string, 4> parts;
        parts[0] = fconst(1.0f);
        parts[1] = emitMul(value(scalarType, src0 + ".y"), value(scalarType, src1 + ".y")).expr;
        parts[2] = src0 + ".z";
        parts[3] = src1 + ".w";

        result.expr = construct(parts);
        break;
      }
      case DxsoOpcode::LogP:
      case DxsoOpcode::Log:
        result.expr = "log2(abs(" + emitRegisterLoad(src[0], mask).expr + "))";

        if (floatEmulation)
          result.expr = fltMax(result.expr, true);
        break;
      case DxsoOpcode::Lrp:
        result.expr = emitMix(
          emitRegisterLoad(src[2], mask),
          emitRegisterLoad(src[1], mask),
          emitRegisterLoad(src[0], mask)).expr;
        break;
      case DxsoOpcode::Frc:
        result.expr = "fract(" + emitRegisterLoad(src[0], mask).expr + ")";
        break;
      case DxsoOpcode::Cmp: {
        DxsoGlslVectorType boolType = { DxsoGlslType::Bool, n };
        DxsoGlslValue cmp = value(boolType, emitBoolComparison(boolType, DxsoComparison::GreaterEqual,
          emitRegisterLoad(src[0], mask).expr, freplicant(0.0f, n)));

        DxsoGlslValue a = emitRegisterLoad(src[1], mask);
        DxsoGlslValue b = emitRegisterLoad(src[2], mask);

        result = applyPredicate(cmp, value(result.type, b.expr), value(result.type, a.expr));
        break;
      }
      case DxsoOpcode::Bem: {
        DxsoGlslValue src0 = emitRegisterLoad(src[0], mask);
        DxsoGlslValue src1 = emitRegisterLoad(src[1], mask);

        auto values = emitBem(ctx, src0, src1);
        result.expr = typeStr + "(" + values[0] + ", " + values[1] + ")";
        break;
      }
      case DxsoOpcode::Cnd: {
        DxsoGlslVectorType boolType = { DxsoGlslType::Bool, n };
        DxsoGlslValue cmp = value(boolType, emitBoolComparison(boolType, DxsoComparison::GreaterThan,
          emitRegisterLoad(src[0], mask).expr, freplicant(0.5f, n)));

        DxsoGlslValue a = emitRegisterLoad(src[1], mask);
        DxsoGlslValue b = emitRegisterLoad(src[2], mask);

        result = applyPredicate(cmp, value(result.type, b.expr), value(result.type, a.expr));
        break;
      }
      case DxsoOpcode::Dp2Add: {
        DxsoRegMask dotSrcMask(true, true, false, false);
        DxsoRegMask addSrcMask(true, false, false, false);

        DxsoGlslValue dot = emitDot(
          emitRegisterLoad(src[0], dotSrcMask),
          emitRegisterLoad(src[1], dotSrcMask));

        result.expr = "(" + dot.expr + " + " + emitRegisterLoad(src[2], addSrcMask).expr + ")";
        result.type = scalarType;
        break;
      }
      case DxsoOpcode::DsX:
        result.expr = "dFdx(" + emitRegisterLoad(src[0], mask).expr + ")";
        break;
      case DxsoOpcode::DsY:
        result.expr = "dFdy(" + emitRegisterLoad(src[0], mask).expr + ")";
        break;
      default:
        Logger::warn(str::format("DxsoGlslCompiler::emitVectorAlu: unimplemented op ", opcode));
        return;
    }

    this->emitDstStore(dst, result, mask, ctx.dst.saturate, emitPredicateLoad(ctx), ctx.dst.shift, ctx.dst.id);
  }


  void DxsoGlslCompiler::emitPredicateOp(const DxsoInstructionContext& ctx) {
    const auto& src = ctx.src;

    DxsoRegMask mask = ctx.dst.mask;

    DxsoGlslPointer dst = emitGetOperandPtr(ctx.dst);

    DxsoGlslValue result;
    result.type.ctype  = dst.type.ctype;
    result.type.ccount = mask.popCount();

    result.expr = emitBoolComparison(
      result.type, ctx.instruction.specificData.comparison,
      emitRegisterLoad(src[0], mask).expr, emitRegisterLoad(src[1], mask).expr);

    this->emitValueStore(dst, result, mask, emitPredicateLoad(ctx));
  }


  void DxsoGlslCompiler::emitMatrixAlu(const DxsoInstructionContext& ctx) {
    const DxsoOpcode opcode = ctx.instruction.opcode;

    uint32_t dotCount;
    uint32_t componentCount;

    switch (opcode) {
      case DxsoOpcode::M3x2: dotCount = 3; componentCount = 2; break;
      case DxsoOpcode::M3x3: dotCount = 3; componentCount = 3; break;
      case DxsoOpcode::M3x4: dotCount = 3; componentCount = 4; break;
      case DxsoOpcode::M4x3: dotCount = 4; componentCount = 3; break;
      case DxsoOpcode::M4x4: dotCount = 4; componentCount = 4; break;
      default:
        Logger::warn(str::format("DxsoGlslCompiler::emitMatrixAlu: unimplemented op ", opcode));
        return;
    }

    DxsoGlslPointer dst = emitGetOperandPtr(ctx.dst);

    // Fix the dst mask if componentCount != maskCount
    // ie. M4x3 on .xyzw.
    uint32_t maskCnt = 0;
    uint8_t mask = 0;
    for (uint32_t i = 0; i < 4 && maskCnt < componentCount; i++) {
      if (ctx.dst.mask[i]) {
        mask |= 1 << i;
        maskCnt++;
      }
    }
    DxsoRegMask dstMask = DxsoRegMask(mask);

    DxsoGlslValue result;
    result.type.ctype  = dst.type.ctype;
    result.type.ccount = componentCount;

    DxsoRegMask srcMask(true, true, true, dotCount == 4);

    DxsoRegister src0 = ctx.src[0];
    DxsoRegister src1 = ctx.src[1];

    std::string expr = typeName(result.type) + "(";

    for (uint32_t i = 0; i < componentCount; i++) {
      if (i)
        expr += ", ";

      expr += materialize(emitDot(
        emitRegisterLoad(src0, srcMask),
        emitRegisterLoad(src1, srcMask))).expr;

      src1.id.num++;
    }

    result.expr = expr + ")";

    this->emitDstStore(dst, result, dstMask, ctx.dst.saturate, emitPredicateLoad(ctx), ctx.dst.shift, ctx.dst.id);
  }


  void DxsoGlslCompiler::emitControlFlowGenericLoop(
          bool                count,
    const std::string&        initial,
    const std::string&        stride,
    const std::string&        iterationCount) {
    LoopBlock block;

    if (count) {
      DxsoBaseRegister loop;
      loop.id = { DxsoRegisterType::Loop, 0 };

      DxsoGlslPointer loopPtr = emitGetOperandPtr(loop, nullptr);

      std::string strideValue = temp({ DxsoGlslType::Sint32, 1 }, stride);
      block.countBackup = value(loopPtr.type, temp(loopPtr.type, loopPtr.name));
      block.stride = strideValue;

      line(loopPtr.name + " = " + initial + ";");
    }

    std::string iterator = temp({ DxsoGlslType::Sint32, 1 }, iterationCount);

    open("while (true)");
    line("if (" + iterator + " == 0) break;");
    line(iterator + " = " + iterator + " - 1;");

    m_loops.push_back(block);
  }


  void DxsoGlslCompiler::emitControlFlowGenericLoopEnd() {
    if (m_loops.empty())
      throw DxvkError("DxsoGlslCompiler: 'EndRep' without 'Rep' or 'Loop' found");

    LoopBlock block = m_loops.back();
    m_loops.pop_back();

    if (!block.stride.empty())
      line("aL = aL + " + block.stride + ";");

    close();

    if (!block.countBackup.expr.empty())
      line("aL = " + block.countBackup.expr + ";");
  }


  void DxsoGlslCompiler::emitControlFlowBreak(const DxsoInstructionContext& ctx) {
    if (m_loops.empty())
      throw DxvkError("DxsoGlslCompiler: 'Break' outside 'Rep' or 'Loop' found");

    line("break;");
  }


  void DxsoGlslCompiler::emitControlFlowBreakC(const DxsoInstructionContext& ctx) {
    if (m_loops.empty())
      throw DxvkError("DxsoGlslCompiler: 'BreakC' outside 'Rep' or 'Loop' found");

    DxsoRegMask srcMask(true, false, false, false);
    auto a = emitRegisterLoad(ctx.src[0], srcMask);
    auto b = emitRegisterLoad(ctx.src[1], srcMask);

    std::string result = emitBoolComparison(
      { DxsoGlslType::Bool, a.type.ccount },
      ctx.instruction.specificData.comparison,
      a.expr, b.expr);

    line("if (" + result + ") break;");
  }


  void DxsoGlslCompiler::emitControlFlowIf(const DxsoInstructionContext& ctx) {
    const auto opcode = ctx.instruction.opcode;

    std::string result;

    DxsoRegMask srcMask(true, false, false, false);
    if (opcode == DxsoOpcode::Ifc) {
      auto a = emitRegisterLoad(ctx.src[0], srcMask);
      auto b = emitRegisterLoad(ctx.src[1], srcMask);

      result = emitBoolComparison(
        { DxsoGlslType::Bool, a.type.ccount },
        ctx.instruction.specificData.comparison,
        a.expr, b.expr);
    } else {
      result = emitRegisterLoad(ctx.src[0], srcMask).expr;
    }

    open("if (" + result + ")");
    m_ifs.push_back(false);
  }


  void DxsoGlslCompiler::emitControlFlowElse(const DxsoInstructionContext& ctx) {
    if (m_ifs.empty() || m_ifs.back())
      throw DxvkError("DxsoGlslCompiler: 'Else' without 'If' found");

    m_ifs.back() = true;

    m_indent -= 1;
    open("} else");
  }


  void DxsoGlslCompiler::emitControlFlowEndIf(const DxsoInstructionContext& ctx) {
    if (m_ifs.empty())
      throw DxvkError("DxsoGlslCompiler: 'EndIf' without 'If' found");

    m_ifs.pop_back();
    close();
  }


  void DxsoGlslCompiler::emitTexCoord(const DxsoInstructionContext& ctx) {
    DxsoGlslValue result;

    if (m_programInfo.majorVersion() == 1 && m_programInfo.minorVersion() == 4) {
      // TexCrd Op (PS 1.4)
      result = emitRegisterLoad(ctx.src[0], ctx.dst.mask);
    } else {
      // TexCoord Op (PS 1.0 - PS 1.3)
      DxsoRegister texcoord;
      texcoord.id.type = DxsoRegisterType::PixelTexcoord;
      texcoord.id.num  = ctx.dst.id.num;

      result = emitRegisterLoadRaw(texcoord, nullptr);
      // Saturate, w = 1.0f
      result.expr = "vec4(clamp(" + result.expr + ", vec4(0.0), vec4(1.0)).xyz, 1.0)";
    }

    DxsoGlslPointer dst = emitGetOperandPtr(ctx.dst);

    this->emitDstStore(dst, result, ctx.dst.mask, ctx.dst.saturate, emitPredicateLoad(ctx), ctx.dst.shift, ctx.dst.id);
  }


  void DxsoGlslCompiler::emitTextureSample(const DxsoInstructionContext& ctx) {
    DxsoGlslPointer dst = emitGetOperandPtr(ctx.dst);

    const DxsoOpcode opcode = ctx.instruction.opcode;

    DxsoGlslValue texcoordVar;
    uint32_t samplerIdx;

    DxsoRegMask vec3Mask(true, true, true,  false);
    DxsoRegMask srcMask (true, true, true,  true);

    auto DoProjection = [&](DxsoGlslValue coord, bool switchProjRes) {
      coord = materialize(coord);
      std::string projResult = "(" + coord.expr + " * (1.0 / " + coord.expr + ".w))";

      if (switchProjRes) {
        uint32_t projections = spec(getSpecId(D3D9SpecConstantId::ProjectionType));

        if (!((projections >> samplerIdx) & 1))
          return coord.expr;
      }

      return projResult;
    };

    if (opcode == DxsoOpcode::TexM3x2Tex || opcode == DxsoOpcode::TexM3x3Tex || opcode == DxsoOpcode::TexM3x3Spec || opcode == DxsoOpcode::TexM3x3VSpec) {
      const uint32_t count = opcode == DxsoOpcode::TexM3x2Tex ? 2 : 3;

      auto n = emitRegisterLoad(ctx.src[0], vec3Mask);

      std::array<std::string, 4> indices = { fconst(0.0f), fconst(0.0f), fconst(0.0f), fconst(0.0f) };
      for (uint32_t i = 0; i < count; i++) {
        auto reg = ctx.dst;
        reg.id.num -= (count - 1) - i;
        auto m = emitRegisterLoadTexcoord(reg, vec3Mask);

        indices[i] = materialize(emitDot(m, n)).expr;
      }

      if (opcode == DxsoOpcode::TexM3x3Spec || opcode == DxsoOpcode::TexM3x3VSpec) {
        DxsoGlslVectorType vec3Type = { DxsoGlslType::Float32, 3 };
        std::string normal = "vec3(" + indices[0] + ", " + indices[1] + ", " + indices[2] + ")";

        std::string eyeRay;
        // VSpec: Create eye ray from .w of last 3 tex coords (m, m-1, m-2)
        // Spec: Get eye ray from src[1]
        if (opcode == DxsoOpcode::TexM3x3VSpec) {
          DxsoRegMask wMask(false, false, false, true);

          std::array<std::string, 3> eyeRayIndices;
          for (uint32_t i = 0; i < 3; i++) {
            auto reg = ctx.dst;
            reg.id.num -= (count - 1) - i;
            eyeRayIndices[i] = emitRegisterLoadTexcoord(reg, wMask).expr;
          }

          eyeRay = "vec3(" + eyeRayIndices[0] + ", " + eyeRayIndices[1] + ", " + eyeRayIndices[2] + ")";
        } else {
          eyeRay = emitRegisterLoad(ctx.src[1], vec3Mask).expr;
        }

        std::string reflection = temp(vec3Type, "-reflect(normalize(" + eyeRay + "), normalize(" + normal + "))");

        for (uint32_t i = 0; i < 3; i++)
          indices[i] = reflection + "." + swizzleChars[i];
      }

      texcoordVar.type = { DxsoGlslType::Float32, 4 };
      texcoordVar.expr = "vec4(" + indices[0] + ", " + indices[1] + ", " + indices[2] + ", " + indices[3] + ")";

      samplerIdx = ctx.dst.id.num;
    } else if (opcode == DxsoOpcode::TexBem || opcode == DxsoOpcode::TexBemL) {
      auto m = emitRegisterLoadTexcoord(ctx.dst, srcMask);
      auto n = emitRegisterLoad(ctx.src[0], srcMask);

      samplerIdx = ctx.dst.id.num;

      // The projection happens before the bump mapping
      texcoordVar = materialize(value(m.type, DoProjection(m, true)));
      auto values = emitBem(ctx, texcoordVar, n);
      texcoordVar.expr = "vec4(" + values[0] + ", " + values[1] + ", " + texcoordVar.expr + ".zw)";
    } else if (opcode == DxsoOpcode::TexReg2Ar) {
      texcoordVar = emitRegisterLoad(ctx.src[0], srcMask);
      texcoordVar = emitRegisterSwizzle(texcoordVar, DxsoRegSwizzle(3, 0, 0, 0), srcMask);

      samplerIdx = ctx.dst.id.num;
    } else if (opcode == DxsoOpcode::TexReg2Gb) {
      texcoordVar = emitRegisterLoad(ctx.src[0], srcMask);
      texcoordVar = emitRegisterSwizzle(texcoordVar, DxsoRegSwizzle(1, 2, 2, 2), srcMask);

      samplerIdx = ctx.dst.id.num;
    } else if (opcode == DxsoOpcode::TexReg2Rgb) {
      texcoordVar = emitRegisterLoad(ctx.src[0], srcMask);
      texcoordVar = emitRegisterSwizzle(texcoordVar, DxsoRegSwizzle(0, 1, 2, 2), srcMask);

      samplerIdx = ctx.dst.id.num;
    } else if (opcode == DxsoOpcode::TexDp3Tex) {
      auto m = emitRegisterLoadTexcoord(ctx.dst, vec3Mask);
      auto n = emitRegisterLoad(ctx.src[0], vec3Mask);

      auto dot = emitDot(m, n);

      texcoordVar.type = { DxsoGlslType::Float32, 4 };
      texcoordVar.expr = "vec4(" + dot.expr + ", 0.0, 0.0, 0.0)";

      samplerIdx = ctx.dst.id.num;
    } else {
      if (m_programInfo.majorVersion() >= 2) { // SM 2.0+
        texcoordVar = emitRegisterLoad(ctx.src[0], srcMask);
        samplerIdx  = ctx.src[1].id.num;
      } else if (
        m_programInfo.majorVersion() == 1
     && m_programInfo.minorVersion() == 4) { // SM 1.4
        texcoordVar = emitRegisterLoad(ctx.src[0], srcMask);
        samplerIdx  = ctx.dst.id.num;
      } else { // SM 1.0-1.3
        texcoordVar = emitRegisterLoadTexcoord(ctx.dst, srcMask);
        samplerIdx  = ctx.dst.id.num;
      }
    }

    // SM < 1.x does not have dcl sampler type.
    if (m_programInfo.majorVersion() < 2 && !m_samplers[samplerIdx].declared)
      emitDclSampler(samplerIdx, DxsoTextureType::Texture2D);

    texcoordVar = materialize(texcoordVar);

    // The spec constants pick one sampler type, and whether it is depth compared
    DxsoSamplerType samplerType = SamplerTypeFromTextureType(m_samplers[samplerIdx].type);

    if (implicitSamplerTypes()) {
      uint32_t types = spec(getSpecId(D3D9SpecConstantId::SamplerType));
      uint32_t type = (types >> (samplerIdx * 2)) & 0x3;
      samplerType = type < SamplerTypeCount ? DxsoSamplerType(type) : SamplerTypeTexture2D;
    }

    DxsoTextureType textureType = DxsoTextureType::Texture2D;

    switch (samplerType) {
      case SamplerTypeTexture2D:   textureType = DxsoTextureType::Texture2D;   break;
      case SamplerTypeTexture3D:   textureType = DxsoTextureType::Texture3D;   break;
      case SamplerTypeTextureCube: textureType = DxsoTextureType::TextureCube; break;
      default: break;
    }

    uint32_t depthBit = isVertex() ? samplerIdx + 17 : samplerIdx;
    bool depth = samplerType != SamplerTypeTexture3D
      && ((spec(getSpecId(D3D9SpecConstantId::SamplerDepthMode)) >> depthBit) & 1);

    uint32_t binding = computeResourceSlotId(m_programInfo.type(), DxsoBindingType::Image, samplerIdx);
    bool bound = m_writer.specValue(binding, 1u) != 0;

    uint32_t dimensions = samplerType == SamplerTypeTexture2D ? 2 : 3;

    DxsoGlslValue result;
    result.type.ctype  = dst.type.ctype;
    result.type.ccount = depth ? 1 : 4;

    gl::GlslLod lod = gl::GlslLod::Implicit;
    std::string lodValue;
    std::string gradX;
    std::string gradY;

    if (isVertex()) {
      lod = gl::GlslLod::Explicit;
      lodValue = fconst(0.0f);
    }

    if (opcode == DxsoOpcode::TexLdl) {
      lod = gl::GlslLod::Explicit;
      lodValue = texcoordVar.expr + ".w";
    }

    if (opcode == DxsoOpcode::TexLdd) {
      DxsoRegMask gradMask(true, true, dimensions == 3, false);
      lod = gl::GlslLod::Grad;
      gradX = emitRegisterLoad(ctx.src[2], gradMask).expr;
      gradY = emitRegisterLoad(ctx.src[3], gradMask).expr;
    }

    DxsoGlslValue coord = texcoordVar;

    if (opcode == DxsoOpcode::Tex && m_programInfo.majorVersion() >= 2) {
      if (ctx.instruction.specificData.texld == DxsoTexLdMode::Project) {
        coord = value(coord.type, DoProjection(coord, false));
      } else if (ctx.instruction.specificData.texld == DxsoTexLdMode::Bias) {
        lod = gl::GlslLod::Bias;
        lodValue = coord.expr + ".w";
      }
    }

    // Already handled for TexBem(L)
    if (m_programInfo.majorVersion() < 2 && samplerType != SamplerTypeTextureCube
     && opcode != DxsoOpcode::TexBem && opcode != DxsoOpcode::TexBemL)
      coord = value(coord.type, DoProjection(coord, true));

    coord = materialize(coord);

    std::string reference;

    if (depth) {
      reference = coord.expr + "." + swizzleChars[dimensions];

      // [D3D8] Scale Dref from [0..(2^N - 1)] for D24S8 and D16 if Dref scaling is enabled
      if (m_moduleInfo.options.drefScaling)
        reference = "(" + reference + " * " + fconst(GetDrefScaleFactor(m_moduleInfo.options.drefScaling)) + ")";

      // Clamp Dref to [0..1] for D32F emulating UNORM textures. Vertex shader
      // samplers come after the pixel shader ones in the clamp mask.
      uint32_t clampBit = isVertex() ? samplerIdx + 17 : samplerIdx;

      if ((spec(getSpecId(D3D9SpecConstantId::DrefClamp)) >> clampBit) & 1)
        reference = "clamp(" + reference + ", 0.0, 1.0)";
    }

    bool fetch4 = isPixel() && samplerType != SamplerTypeTexture3D
      && ((spec(getSpecId(D3D9SpecConstantId::Fetch4)) >> samplerIdx) & 1);

    if (!depth && !bound) {
      // Unbound samplers read (0, 0, 0, 1)
      result.expr = "vec4(0.0, 0.0, 0.0, 1.0)";
    } else {
      result.expr = emitSample(samplerIdx, textureType, depth, coord, reference,
        fetch4 && !depth, lod, lodValue, gradX, gradY);
    }

    result = materialize(result);

    // Apply operand swizzle to the operand value
    if (m_programInfo.majorVersion() >= 2) // SM 2.0+
      result = emitRegisterSwizzle(result, ctx.src[1].swizzle, ctx.dst.mask);
    else
      result = emitRegisterSwizzle(result, IdentitySwizzle, ctx.dst.mask);

    if (opcode == DxsoOpcode::TexBemL) {
      std::string lScale = sharedPs(ctx.dst.id.num, D3D9SharedPSStages_BumpEnvLScale);
      std::string lOffset = sharedPs(ctx.dst.id.num, D3D9SharedPSStages_BumpEnvLOffset);

      std::string scale = "clamp(" + component(result.expr, 2, result.type.ccount) + " * " + lScale + " + " + lOffset + ", 0.0, 1.0)";
      result.expr = "(" + result.expr + " * " + scale + ")";
    }

    this->emitDstStore(dst, result, ctx.dst.mask, ctx.dst.saturate, emitPredicateLoad(ctx), ctx.dst.shift, ctx.dst.id);
  }


  std::string DxsoGlslCompiler::emitSample(
          uint32_t            samplerIdx,
          DxsoTextureType     type,
          bool                depth,
    const DxsoGlslValue&      coordinates,
    const std::string&        reference,
          bool                fetch4,
          gl::GlslLod         lod,
    const std::string&        lodValue,
    const std::string&        gradX,
    const std::string&        gradY) {
    GLenum target = GL_TEXTURE_2D;

    switch (type) {
      case DxsoTextureType::Texture3D:   target = GL_TEXTURE_3D;       break;
      case DxsoTextureType::TextureCube: target = GL_TEXTURE_CUBE_MAP; break;
      default:                           target = GL_TEXTURE_2D;       break;
    }

    uint32_t binding = computeResourceSlotId(m_programInfo.type(), DxsoBindingType::Image, samplerIdx);
    uint32_t dimensions = target == GL_TEXTURE_2D ? 2 : 3;

    gl::GlslSample s;
    s.sampler   = m_writer.sampler(binding, target, depth);
    s.target    = target;
    s.shadow    = depth;
    s.coord     = coordinates.expr + "." + std::string(swizzleChars).substr(0, dimensions);
    s.reference = reference;
    s.lod       = lod;
    s.lodValue  = lodValue;
    s.gradX     = gradX;
    s.gradY     = gradY;

    std::string val = m_writer.sample(s);

    if (!fetch4)
      return val;

    // Fetch4 on cubes gathers without the texel offset, which
    // does not really work, but nothing relies on it
    if (target == GL_TEXTURE_CUBE_MAP) {
      if (m_writer.legacy())
        return val;

      m_writer.require("GL_ARB_texture_gather");
      std::string gathered = temp({ DxsoGlslType::Float32, 4 }, "textureGather(" + s.sampler + ", " + s.coord + ", 0)");
      return gathered + ".zxyw";
    }

    // Account for the half texel offset, biased to avoid a grid effect
    float numerator = 1.0f - 1.0f / 256.0f;
    std::string coord = "(" + coordinates.expr + ".xy + " + fconst(numerator) + " / (2.0 * "
      + m_writer.textureSize(s.sampler, target) + "))";

    // B R G A swizzle, the order of D3D9
    std::string gathered = temp({ DxsoGlslType::Float32, 4 }, m_writer.gather(s.sampler, coord));
    return gathered + ".zxyw";
  }


  void DxsoGlslCompiler::emitTextureKill(const DxsoInstructionContext& ctx) {
    DxsoGlslValue texReg;

    if (m_programInfo.majorVersion() >= 2 ||
       (m_programInfo.majorVersion() == 1
     && m_programInfo.minorVersion() == 4)) // SM 2.0+ or 1.4
      texReg = emitRegisterLoadRaw(ctx.dst, ctx.dst.hasRelative ? &ctx.dst.relative : nullptr);
    else { // SM 1.0-1.3
      DxsoRegister texcoord;
      texcoord.id = { DxsoRegisterType::PixelTexcoord, ctx.dst.id.num };

      texReg = emitRegisterLoadRaw(texcoord, nullptr);
    }

    // On SM1 it only works on the first three components
    if (m_programInfo.majorVersion() < 2) {
      texReg.type.ccount = 3;
      texReg.expr = "(" + texReg.expr + ").xyz";
    } else {
      // The write mask applies here as well
      texReg = emitRegisterSwizzle(texReg, IdentitySwizzle, ctx.dst.mask);
    }

    std::string result = emitBoolComparison(
      { DxsoGlslType::Bool, texReg.type.ccount }, DxsoComparison::LessThan,
      texReg.expr, freplicant(0.0f, texReg.type.ccount));

    if (texReg.type.ccount != 1)
      result = "any(" + result + ")";

    if (!m_killState)
      line("if (" + result + ") discard;");
    else
      line("dxgl_kill = dxgl_kill || " + result + ";");
  }


  void DxsoGlslCompiler::emitTextureDepth(const DxsoInstructionContext& ctx) {
    DxsoRegMask srcMask(true, true, false, false);
    std::string r5 = emitRegisterLoad(ctx.src[0], srcMask).expr;

    // Native drivers return 0 for x <= 0, -INF and NAN get
    // clamped to 0 at the end of the shader
    DxsoBaseRegister depth;
    depth.id = { DxsoRegisterType::DepthOut, 0 };

    DxsoGlslPointer depthPtr = emitGetOperandPtr(depth, nullptr);

    line(depthPtr.name + " = " + r5 + ".x / " + r5 + ".y;");
  }


  void DxsoGlslCompiler::emitInputSetup() {
    std::string pointCoord;
    bool isSprite = false;

    if (isPixel()) {
      pointCoord = "vec4(gl_PointCoord, 0.0, 0.0)";
      isSprite = (spec(getSpecId(D3D9SpecConstantId::PointMode)) >> 1) & 1;
    }

    for (uint32_t i = 0; i < m_isgn.elemCount; i++) {
      const auto& elem = m_isgn.elems[i];
      const uint32_t slot = elem.slot;

      std::string input;

      if (isVertex()) {
        input = m_writer.vertexInput(slot);
      } else {
        uint8_t bits = 0;

        if (elem.centroid)
          bits |= gl::GlslInterpolationCentroid;

        if (m_flatShade && elem.semantic.usage == DxsoUsage::Color && elem.semantic.usageIndex < 2)
          bits |= gl::GlslInterpolationFlat;

        input = m_writer.varyingIn(slot, bits);
      }

      DxsoRegMask mask = elem.mask;
      if (mask.popCount() == 0)
        mask = DxsoRegMask(true, true, true, true);

      // Pixel shaders load every element regardless of the mask
      // in the DCL, which games rely on
      if (isPixel())
        mask = DxsoRegMask(true, true, true, true);

      std::string working;

      if (mask.popCount() == 4) {
        working = input;
      } else {
        working = "vec4(";
        for (uint32_t c = 0; c < 4; c++) {
          if (c) working += ", ";
          working += mask[c] ? input + "." + swizzleChars[c] : "0.0";
        }
        working += ")";
      }

      // Point sprites replace texture coordinates with gl_PointCoord
      if (isSprite && elem.semantic.usage == DxsoUsage::Texcoord)
        working = pointCoord;

      line("dxgl_v[" + std::to_string(elem.regNumber) + "] = " + working + ";");
    }
  }


  void DxsoGlslCompiler::emitLinkerOutputSetup() {
    bool outputtedColor0 = false;
    bool outputtedColor1 = false;

    for (uint32_t i = 0; i < m_osgn.elemCount; i++) {
      const auto& elem = m_osgn.elems[i];
      const uint32_t slot = elem.slot;

      if (elem.semantic.usage == DxsoUsage::Color) {
        if (elem.semantic.usageIndex == 0)
          outputtedColor0 = true;
        else
          outputtedColor1 = true;
      }

      bool position = elem.semantic == DxsoSemantic{ DxsoUsage::Position, 0 };
      bool pointSize = elem.semantic == DxsoSemantic{ DxsoUsage::PointSize, 0 };

      std::string reg = "dxgl_o[" + std::to_string(elem.regNumber) + "]";
      DxsoRegMask mask = elem.mask;

      if (pointSize) {
        if (!m_oPSize) {
          m_oPSize = true;
          emitRegisterPtr("oPSize", DxsoGlslType::Float32, 1, fconst(0.0f));
        }

        uint32_t c = elem.mask.firstSet();
        line("oPSize = " + reg + "." + swizzleChars[c < 4 ? c : 0] + ";");
        continue;
      }

      if (mask.popCount() == 0)
        mask = DxsoRegMask(true, true, true, true);

      std::string working;

      if (mask.popCount() == 4) {
        working = reg;
      } else {
        working = "vec4(";
        for (uint32_t c = 0; c < 4; c++) {
          if (c) working += ", ";
          working += mask[c] ? reg + "." + swizzleChars[c] : "0.0";
        }
        working += ")";
      }

      // Diffuse and specular color of shader model 1 and 2 saturate,
      // they have dedicated color registers there
      if (elem.semantic.usage == DxsoUsage::Color
       && elem.semantic.usageIndex < 2
       && m_programInfo.majorVersion() < 3)
        working = "clamp(" + working + ", vec4(0.0), vec4(1.0))";

      if (position) {
        if (!m_oPos) {
          m_oPos = true;
          emitRegisterPtr("oPos", DxsoGlslType::Float32, 4, freplicant(0.0f, 4));
        }

        line("oPos = " + working + ";");
      } else {
        line(m_writer.varyingOut(slot) + " = " + working + ";");
      }
    }

    auto OutputDefault = [&](DxsoSemantic semantic) {
      uint32_t slot = RegisterLinkerSlot(semantic);

      std::string value = semantic == DxsoSemantic{ DxsoUsage::Color, 0 }
        ? freplicant(1.0f, 4)
        : freplicant(0.0f, 4);

      m_outputMask |= 1u << slot;
      line(m_writer.varyingOut(slot) + " = " + value + ";");
    };

    if (!outputtedColor0)
      OutputDefault(DxsoSemantic{ DxsoUsage::Color, 0 });

    if (!outputtedColor1)
      OutputDefault(DxsoSemantic{ DxsoUsage::Color, 1 });

    // Programmable shaders never scale points
    std::string pointMin = renderState(offsetof(D3D9RenderStateInfo, pointSizeMin));
    std::string pointMax = renderState(offsetof(D3D9RenderStateInfo, pointSizeMax));

    if (!m_oPSize) {
      std::string pointSize = renderState(offsetof(D3D9RenderStateInfo, pointSize));
      line("gl_PointSize = clamp(" + pointSize + ", " + pointMin + ", " + pointMax + ");");
    } else {
      line("gl_PointSize = clamp(oPSize, " + pointMin + ", " + pointMax + ");");
    }

    if (m_fog)
      line(m_writer.varyingOut(RegisterLinkerSlot(DxsoSemantic{ DxsoUsage::Fog, 0 })) + " = vec4(oFog, 0.0, 0.0, 0.0);");

    if (m_oPos) {
      line("gl_Position = oPos;");
      m_writer.writesPosition();
    }
  }


  void DxsoGlslCompiler::emitVsClipping() {
    uint32_t bindingId = computeResourceSlotId(
      m_programInfo.type(), DxsoBindingType::ConstantBuffer,
      DxsoConstantBuffers::VSClipPlanes);

    addResourceSlot(bindingId, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_UNIFORM_READ_BIT);

    // A shader without a position output is broken, keep it at that
    if (!m_oPos) {
      Logger::warn("Shader without Position output. Something is likely wrong here.");
      return;
    }

    if (m_writer.legacy()) {
      // The writer adds this to main right away, after what came before
      flushMainBody();
      m_writer.legacyClipVertex("oPos", bindingId, caps::MaxClipPlanes);
      return;
    }

    m_writer.decls() << "out float gl_ClipDistance[" << caps::MaxClipPlanes << "];\n";

    for (uint32_t i = 0; i < caps::MaxClipPlanes; i++) {
      DxsoGlslValue plane = value({ DxsoGlslType::Float32, 4 },
        m_writer.uniformFloat(bindingId, caps::MaxClipPlanes, std::to_string(i)));

      DxsoGlslValue position = value({ DxsoGlslType::Float32, 4 }, "oPos");
      line("gl_ClipDistance[" + std::to_string(i) + "] = " + emitDot(position, materialize(plane)).expr + ";");
    }
  }


  void DxsoGlslCompiler::setupRenderStateInfo() {
    // Only need alpha ref for PS 3.
    // No FF fog component.
    if (isPixel()) {
      if (m_programInfo.majorVersion() == 3) {
        m_pushConstOffset = offsetof(D3D9RenderStateInfo, alphaRef);
        m_pushConstSize   = sizeof(float);
      } else {
        m_pushConstOffset = 0;
        m_pushConstSize   = offsetof(D3D9RenderStateInfo, pointSize);
      }
    } else {
      m_pushConstOffset = offsetof(D3D9RenderStateInfo, pointSize);
      // Point scale never triggers on programmable
      m_pushConstSize   = sizeof(float) * 3;
    }
  }


  void DxsoGlslCompiler::emitFog() {
    bool fogEnabled = spec(getSpecId(D3D9SpecConstantId::FogEnabled)) != 0;

    if (!fogEnabled)
      return;

    DxsoRegister color0;
    color0.id = DxsoRegisterId{ DxsoRegisterType::ColorOut, 0 };
    auto oColor0Ptr = this->emitGetOperandPtr(color0);

    DxsoRegister vFog;
    vFog.id = DxsoRegisterId{ DxsoRegisterType::RasterizerOut, RasterOutFog };
    auto vFogPtr = this->emitGetOperandPtr(vFog);

    DxsoRegister vPos;
    vPos.id = DxsoRegisterId{ DxsoRegisterType::MiscType, DxsoMiscTypeIndices::MiscTypePosition };
    auto vPosPtr = this->emitGetOperandPtr(vPos);

    std::string fogColor = renderState(offsetof(D3D9RenderStateInfo, fogColor), 3);
    std::string fogScale = renderState(offsetof(D3D9RenderStateInfo, fogScale));
    std::string fogEnd = renderState(offsetof(D3D9RenderStateInfo, fogEnd));
    std::string fogDensity = renderState(offsetof(D3D9RenderStateInfo, fogDensity));

    std::string depth = temp({ DxsoGlslType::Float32, 1 }, vPosPtr.name + ".z * (1.0 / " + vPosPtr.name + ".w)");
    std::string fogFactor;

    switch (spec(getSpecId(D3D9SpecConstantId::PixelFogMode))) {
      default:
      case D3DFOG_NONE:
        fogFactor = vFogPtr.name;
        break;

      // (end - d) / (end - start)
      case D3DFOG_LINEAR:
        fogFactor = "clamp((" + fogEnd + " - " + depth + ") * " + fogScale + ", 0.0, 1.0)";
        break;

      // 1 / (e^[d * density])
      case D3DFOG_EXP:
        fogFactor = "exp(-(" + depth + " * " + fogDensity + "))";
        break;

      // 1 / (e^[d * density])^2
      case D3DFOG_EXP2: {
        std::string d = temp({ DxsoGlslType::Float32, 1 }, depth + " * " + fogDensity);
        fogFactor = "exp(-(" + d + " * " + d + "))";
      } break;
    }

    std::string factor = temp({ DxsoGlslType::Float32, 1 }, fogFactor);
    line(oColor0Ptr.name + " = vec4(mix(" + fogColor + ", " + oColor0Ptr.name + ".xyz, vec3(" + factor + ")), " + oColor0Ptr.name + ".w);");
  }


  void DxsoGlslCompiler::emitPsProcessing() {
    uint32_t alphaFunc = spec(getSpecId(D3D9SpecConstantId::AlphaCompareOp));

    // Implement alpha test and fog
    DxsoRegister color0;
    color0.id = DxsoRegisterId{ DxsoRegisterType::ColorOut, 0 };
    auto oC0 = this->emitGetOperandPtr(color0);

    if (!m_oColor[0])
      return;

    if (m_programInfo.majorVersion() < 3)
      emitFog();

    if (alphaFunc == VK_COMPARE_OP_ALWAYS)
      return;

    std::string alpha = oC0.name + ".w";

    if (m_moduleInfo.options.alphaTestWiggleRoom) {
      // Alpha test precision of about 1 / 4096, which matches what
      // hardware does closely enough for games comparing against 1.0
      std::string rounded = m_writer.legacy()
        ? "floor(" + alpha + " * 4096.0 + 0.5)"
        : "round(" + alpha + " * 4096.0)";
      alpha = temp({ DxsoGlslType::Float32, 1 }, rounded + " / 4096.0");
    }

    std::string alphaRef = renderState(offsetof(D3D9RenderStateInfo, alphaRef));
    std::string result;

    switch (VkCompareOp(alphaFunc)) {
      case VK_COMPARE_OP_NEVER:            result = "false"; break;
      case VK_COMPARE_OP_LESS:             result = alpha + " < "  + alphaRef; break;
      case VK_COMPARE_OP_EQUAL:            result = alpha + " == " + alphaRef; break;
      case VK_COMPARE_OP_LESS_OR_EQUAL:    result = alpha + " <= " + alphaRef; break;
      case VK_COMPARE_OP_GREATER:          result = alpha + " > "  + alphaRef; break;
      case VK_COMPARE_OP_NOT_EQUAL:        result = alpha + " != " + alphaRef; break;
      case VK_COMPARE_OP_GREATER_OR_EQUAL: result = alpha + " >= " + alphaRef; break;
      default:                             result = "true"; break;
    }

    line("if (!(" + result + ")) discard;");
  }


  void DxsoGlslCompiler::emitOutputDepthClamp() {
    // Some drivers do not clamp FragDepth to [minDepth..maxDepth]
    // before writing to the depth attachment, clamp to [0..1].
    if (m_oDepth)
      line("oDepth = clamp(oDepth, 0.0, 1.0);");
  }


  void DxsoGlslCompiler::emitVsFinalize() {
    m_decls = "vec4 dxgl_v[" + std::to_string(DxsoMaxInterfaceRegs) + "];\n"
            + "vec4 dxgl_o[" + std::to_string(DxsoMaxInterfaceRegs) + "];\n"
            + m_decls;

    m_out = &m_mainBody;
    m_indent = 1;

    this->emitInputSetup();
    line("dxgl_main();");
    this->emitLinkerOutputSetup();

    if (m_moduleInfo.options.invariantPosition && m_oPos)
      m_writer.decls() << "invariant gl_Position;\n";

    if (m_moduleInfo.options.enableClipDistance)
      this->emitVsClipping();
  }


  void DxsoGlslCompiler::emitPsFinalize() {
    m_decls = "vec4 dxgl_v[" + std::to_string(DxsoMaxInterfaceRegs) + "];\n" + m_decls;

    m_out = &m_mainBody;
    m_indent = 1;

    this->emitInputSetup();

    bool canUsePixelFog = m_programInfo.majorVersion() < 3;

    if (canUsePixelFog) {
      // Look up vPos so it gets initted.
      DxsoRegister vPos;
      vPos.id = DxsoRegisterId{ DxsoRegisterType::MiscType, DxsoMiscTypeIndices::MiscTypePosition };
      this->emitGetOperandPtr(vPos);
    }

    if (canUsePixelFog) {
      // Fog reads vFog after the shader, it has to be set up before
      DxsoRegister vFog;
      vFog.id = DxsoRegisterId{ DxsoRegisterType::RasterizerOut, RasterOutFog };
      this->emitGetOperandPtr(vFog);
    }

    if (m_vPos)
      line("vPos = gl_FragCoord - vec4(0.5, 0.5, 0.0, 0.0);");

    if (m_vFace)
      line("vFace = gl_FrontFacing ? vec4(1.0) : vec4(-1.0);");

    if (m_fog)
      line("vFog = " + m_writer.varyingIn(RegisterLinkerSlot(DxsoSemantic{ DxsoUsage::Fog, 0 }), 0) + ".x;");

    line("dxgl_main();");

    if (m_killState)
      line("if (dxgl_kill) discard;");

    // r0 in PS1 is the colour output register. Move r0 -> cO0 here.
    if (m_programInfo.majorVersion() == 1) {
      DxsoRegister r0;
      r0.id = { DxsoRegisterType::Temp, 0 };

      DxsoRegister c0;
      c0.id = { DxsoRegisterType::ColorOut, 0 };

      DxsoGlslValue val = emitRegisterLoadRaw(r0, nullptr);
      DxsoGlslPointer out = emitGetOperandPtr(c0);
      line(out.name + " = " + val.expr + ";");
    }

    this->emitPsProcessing();
    this->emitOutputDepthClamp();

    for (uint32_t i = 0; i < 4; i++) {
      if (m_oColor[i])
        line(m_writer.fragmentOutput(i) + " = oC" + std::to_string(i) + ";");
    }

    if (m_oDepth)
      line("gl_FragDepth = oDepth;");
  }

}
