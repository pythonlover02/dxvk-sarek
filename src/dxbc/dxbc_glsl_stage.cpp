#include "dxbc_glsl_compiler.h"

namespace dxvk {

  void DxbcGlslCompiler::processXfbPassthrough() {
    m_vArray = true;
    m_gs.inputPrimitive = DxbcPrimitive::Point;
    m_gs.outputTopology = DxbcPrimitiveTopology::PointList;
    m_gs.outputVertexCount = 1;
    m_gs.invocationCount = 1;

    for (auto e = m_isgn->begin(); e != m_isgn->end(); e++) {
      emitDclInput(e->registerId, 1,
        e->componentMask, DxbcSystemValue::None,
        DxbcInterpolationMode::Undefined);
    }

    uint32_t streamMask = 0;

    for (size_t i = 0; i < m_xfbVars.size(); i++)
      streamMask |= 1u << m_xfbVars[i].streamId;

    for (uint32_t streamId : bit::BitMask(streamMask)) {
      emitXfbOutputSetup(streamId, true);
      line(streamId ? "EmitStreamVertex(" + std::to_string(glStream(streamId)) + ");" : "EmitVertex();");

      if (streamId)
        m_writer.gpuShader5();
    }

    emitFunctionEnd();
  }


  void DxbcGlslCompiler::finalize() {
    // End whatever function is still open
    emitFunctionEnd();

    m_code = &m_finalCode;
    m_indent = 1;

    switch (m_programInfo.type()) {
      case DxbcProgramType::VertexShader:   this->emitVsFinalize(); break;
      case DxbcProgramType::HullShader:     this->emitHsFinalize(); break;
      case DxbcProgramType::DomainShader:   this->emitDsFinalize(); break;
      case DxbcProgramType::GeometryShader: this->emitGsFinalize(); break;
      case DxbcProgramType::PixelShader:    this->emitPsFinalize(); break;
      case DxbcProgramType::ComputeShader:  this->emitCsFinalize(); break;
      default: break;
    }

    if (!m_emit)
      return;

    std::stringstream& decls = m_writer.decls();

    emitStageLayouts(decls);

    if (m_moduleInfo.xfb != nullptr)
      emitXfbOutputLayouts();

    decls << m_decls.str();

    // Prototypes first, subroutines may call each other in any order
    for (const auto& f : m_functions)
      decls << f.first << ";\n";

    for (const auto& f : m_functions) {
      decls << f.first << " {\n";

      for (const auto& l : f.second)
        decls << l << "\n";

      decls << "}\n";
    }

    for (const auto& l : m_finalCode)
      m_writer.line(l.substr(2));

    m_writer.finish();
  }


  void DxbcGlslCompiler::emitStageLayouts(std::stringstream& out) {
    switch (m_programInfo.type()) {
      case DxbcProgramType::PixelShader:
        if (m_ps.earlyFragmentTests) {
          m_writer.require("GL_ARB_shader_image_load_store");
          out << "layout(early_fragment_tests) in;\n";
        }
        break;

      case DxbcProgramType::GeometryShader: {
        const char* input = "points";

        switch (m_gs.inputPrimitive) {
          case DxbcPrimitive::Line:        input = "lines"; break;
          case DxbcPrimitive::LineAdj:     input = "lines_adjacency"; break;
          case DxbcPrimitive::Triangle:    input = "triangles"; break;
          case DxbcPrimitive::TriangleAdj: input = "triangles_adjacency"; break;
          default: break;
        }

        const char* output = "points";
        m_result.outputPrimitive = GL_POINTS;

        if (m_gs.outputTopology == DxbcPrimitiveTopology::LineStrip) {
          output = "line_strip";
          m_result.outputPrimitive = GL_LINES;
        }

        if (m_gs.outputTopology == DxbcPrimitiveTopology::TriangleStrip) {
          output = "triangle_strip";
          m_result.outputPrimitive = GL_TRIANGLES;
        }

        uint32_t invocations = std::max(m_gs.invocationCount, 1u);

        out << "layout(" << input;
        if (invocations > 1 && m_writer.gpuShader5())
          out << ", invocations = " << invocations;
        out << ") in;\n";
        out << "layout(" << output << ", max_vertices = " << std::max(m_gs.outputVertexCount, 1u) << ") out;\n";
      } break;

      case DxbcProgramType::HullShader:
        out << "layout(vertices = " << std::max(m_hs.vertexCountOut, 1u) << ") out;\n";
        break;

      case DxbcProgramType::DomainShader: {
        const gl::GlslOptions& options = m_writer.options();

        const char* domain = "triangles";
        if (m_hs.domain == 3) domain = "quads";
        if (m_hs.domain == 1) domain = "isolines";

        out << "layout(" << domain;

        switch (options.tessSpacing) {
          case spv::ExecutionModeSpacingFractionalEven: out << ", fractional_even_spacing"; break;
          case spv::ExecutionModeSpacingFractionalOdd:  out << ", fractional_odd_spacing"; break;
          default:                                      out << ", equal_spacing"; break;
        }

        // Vulkan puts the domain origin in the upper left corner and
        // GL in the lower left, which turns the winding around.
        out << (options.tessVertexOrder == spv::ExecutionModeVertexOrderCw ? ", ccw" : ", cw");

        if (options.tessPointMode)
          out << ", point_mode";

        out << ") in;\n";
      } break;

      case DxbcProgramType::ComputeShader:
        out << "layout(local_size_x = " << std::max(m_cs.workgroupSizeX, 1u)
            << ", local_size_y = " << std::max(m_cs.workgroupSizeY, 1u)
            << ", local_size_z = " << std::max(m_cs.workgroupSizeZ, 1u) << ") in;\n";
        break;

      default:
        break;
    }
  }


  uint32_t DxbcGlslCompiler::glStream(uint32_t stream) const {
    int32_t rasterized = m_writer.options().rasterizedStream;

    if (rasterized <= 0)
      return stream;

    if (stream == uint32_t(rasterized))
      return 0;

    return stream ? stream : uint32_t(rasterized);
  }


  ///////////////////////////////////////////////////////////////
  // Functions

  void DxbcGlslCompiler::emitFunctionBegin(const std::string& name) {
    this->emitFunctionEnd();

    m_functions.emplace_back(name, std::vector<std::string>());
    m_code = &m_functions.back().second;
    m_indent = 1;

    m_insideFunction = true;
  }


  void DxbcGlslCompiler::emitFunctionEnd() {
    // Blocks the bytecode left open
    while (m_indent > 1)
      close();

    m_controlFlowBlocks.clear();
    m_insideFunction = false;
    m_code = &m_mainCode;
  }


  void DxbcGlslCompiler::emitMainFunctionBegin() {
    this->emitFunctionBegin("void dxgl_main()");
  }


  ///////////////////////////////////////////////////////////////
  // Init

  void DxbcGlslCompiler::emitInit() {
    uint32_t patchCount = m_psgn != nullptr ? m_psgn->maxRegisterCount() : 0;

    m_tessVertexName = "dxgl_tcs_" + std::to_string(patchCount);
    m_tessPatchName  = "dxgl_patch_0";

    switch (m_programInfo.type()) {
      case DxbcProgramType::VertexShader:   emitVsInit(); break;
      case DxbcProgramType::HullShader:     emitHsInit(); break;
      case DxbcProgramType::DomainShader:   emitDsInit(); break;
      case DxbcProgramType::GeometryShader: emitGsInit(); break;
      case DxbcProgramType::PixelShader:    emitPsInit(); break;
      case DxbcProgramType::ComputeShader:  emitCsInit(); break;
      default: throw DxvkError("Invalid shader stage");
    }
  }


  void DxbcGlslCompiler::emitClipCullDecl(bool input, uint32_t numClip, uint32_t numCull) {
    if (m_moduleInfo.options.enableClipDistance && numClip) {
      m_clipDistances = true;
      m_clipDistanceCount = numClip;
    }

    if (m_moduleInfo.options.enableCullDistance && numCull) {
      m_cullDistances = true;
      m_cullDistanceCount = numCull;
    }

    m_clipCullInput = input;
  }


  std::string DxbcGlslCompiler::clipDistanceArray() {
    if (m_declaredClip.insert("clip").second)
      m_decls << (m_clipCullInput ? "in" : "out") << " float gl_ClipDistance[" << m_clipDistanceCount << "];\n";

    return "gl_ClipDistance";
  }


  void DxbcGlslCompiler::emitVsInit() {
    m_vArray = true;

    emitClipCullDecl(false,
      m_analysis->clipCullOut.numClipPlanes,
      m_analysis->clipCullOut.numCullPlanes);

    emitMainFunctionBegin();
  }


  void DxbcGlslCompiler::emitHsInit() {
    // Phases create the functions
  }


  void DxbcGlslCompiler::emitDsInit() {
    emitClipCullDecl(false,
      m_analysis->clipCullOut.numClipPlanes,
      m_analysis->clipCullOut.numCullPlanes);

    emitMainFunctionBegin();
  }


  void DxbcGlslCompiler::emitGsInit() {
    emitClipCullDecl(false,
      m_analysis->clipCullOut.numClipPlanes,
      m_analysis->clipCullOut.numCullPlanes);

    if (m_moduleInfo.xfb != nullptr)
      emitXfbOutputDeclarations();

    emitMainFunctionBegin();
  }


  void DxbcGlslCompiler::emitPsInit() {
    m_vArray = true;

    emitClipCullDecl(true,
      m_analysis->clipCullIn.numClipPlanes,
      m_analysis->clipCullIn.numCullPlanes);

    emitMainFunctionBegin();

    if (m_analysis->usesKill && m_moduleInfo.options.useDemoteToHelperInvocation) {
      // D3D-style discard
      m_ps.demote = true;
    } else if (m_analysis->usesKill && m_analysis->usesDerivatives) {
      // Kills are deferred to the end of the shader
      // in order to keep derivatives correct
      m_ps.killState = true;
      m_decls << "bool dxgl_kill = false;\n";
    }
  }


  void DxbcGlslCompiler::emitCsInit() {
    emitMainFunctionBegin();
  }


  ///////////////////////////////////////////////////////////////
  // Finalize

  void DxbcGlslCompiler::emitDeclareInputArray(uint32_t vertexCount) {
    if (!m_vArray)
      return;

    uint32_t length;

    length = m_isgn != nullptr ? std::max(1u, m_isgn->maxRegisterCount()) : 1;

    if (isVertex() || isPixel())
      length = std::max(m_vArrayLength, length);

    m_decls << "vec4 shader_in";

    if (vertexCount)
      m_decls << "[" << vertexCount << "]";

    m_decls << "[" << length << "];\n";
  }


  void DxbcGlslCompiler::emitVsFinalize() {
    emitDeclareInputArray(0);

    this->emitInputSetup();
    line("dxgl_main();");
    this->emitOutputSetup();
    this->emitClipCullStore(DxbcSystemValue::ClipDistance);
    this->emitClipCullStore(DxbcSystemValue::CullDistance);
  }


  void DxbcGlslCompiler::emitHsFinalize() {
    emitDeclareInputArray(m_hs.vertexCountIn);

    uint32_t patchCount = m_psgn != nullptr ? m_psgn->maxRegisterCount() : 0;

    if (patchCount)
      m_decls << "vec4 rPatch[" << patchCount << "];\n";

    uint32_t vertexRegs = m_osgn != nullptr ? m_osgn->maxRegisterCount() : 0;

    if (vertexRegs) {
      m_writer.require("GL_ARB_arrays_of_arrays");
      m_decls << "out vec4 " << m_tessVertexName << "[" << std::max(m_hs.vertexCountOut, 1u)
              << "][" << vertexRegs << "];\n";

      if (patchCount < 32)
        m_result.outputMask |= 1u << patchCount;
    }

    if (!m_hs.hasControlPointPhase)
      emitNewHullShaderPassthroughPhase();

    m_code = &m_finalCode;
    m_indent = 1;

    this->emitInputSetup(m_hs.vertexCountIn);
    line("dxgl_hs_cp();");
    line("barrier();");

    open("if (gl_InvocationID == 0) {");

    for (const auto& phase : m_hs.forkPhases)
      this->emitHsForkJoinPhase(phase);

    for (const auto& phase : m_hs.joinPhases)
      this->emitHsForkJoinPhase(phase);

    this->emitOutputSetup();
    this->emitHsOutputSetup();
    close();
  }


  void DxbcGlslCompiler::emitDsFinalize() {
    uint32_t inputRegs = m_isgn != nullptr ? m_isgn->maxRegisterCount() : 0;
    uint32_t patchCount = m_psgn != nullptr ? m_psgn->maxRegisterCount() : 0;

    if (patchCount)
      m_decls << "patch in vec4 " << m_tessPatchName << "[" << patchCount << "];\n";

    if (inputRegs) {
      m_writer.require("GL_ARB_arrays_of_arrays");
      m_decls << "in vec4 " << m_tessVertexName << "[][" << inputRegs << "];\n";
    }

    line("dxgl_main();");
    this->emitOutputSetup();
    this->emitClipCullStore(DxbcSystemValue::ClipDistance);
    this->emitClipCullStore(DxbcSystemValue::CullDistance);
  }


  void DxbcGlslCompiler::emitGsFinalize() {
    uint32_t vertexCount = primitiveVertexCount(m_gs.inputPrimitive);

    emitDeclareInputArray(vertexCount);

    this->emitInputSetup(vertexCount);
    line("dxgl_main();");
  }


  void DxbcGlslCompiler::emitPsFinalize() {
    emitDeclareInputArray(0);

    this->emitInputSetup();
    this->emitClipCullLoad(DxbcSystemValue::ClipDistance);
    this->emitClipCullLoad(DxbcSystemValue::CullDistance);

    line("dxgl_main();");

    if (m_ps.killState)
      line("if (dxgl_kill) discard;");

    this->emitOutputSetup();
    this->emitOutputMapping();

    if (m_moduleInfo.options.useDepthClipWorkaround)
      this->emitOutputDepthClamp();

    this->emitPsOutputs();
  }


  void DxbcGlslCompiler::emitCsFinalize() {
    if (m_moduleInfo.options.zeroInitWorkgroupMemory)
      this->emitInitWorkgroupMemory();

    line("dxgl_main();");
  }


  ///////////////////////////////////////////////////////////////
  // Inputs

  std::string DxbcGlslCompiler::emitInputValue(uint32_t regIdx, const std::string& vertex) {
    const DxbcGlslType type = m_vRegs.at(regIdx).type;

    if (isVertex()) {
      // Vertex inputs come in typed, keep their bits as floats
      std::string input = m_writer.vertexInput(regIdx, typeName(type));
      return emitRegisterBitcast(value(type, input), DxbcScalarType::Float32).expr;
    }

    std::string swz = type.ccount < 4 ? "." + std::string("xyzw").substr(0, type.ccount) : "";

    if (isPixel()) {
      // Varyings carry the bits of every type as floats
      std::string input = m_writer.varyingIn(regIdx, m_vInterpolation.at(regIdx));
      return input == "vec4(0)" ? typeName({ DxbcScalarType::Float32, type.ccount }) + "(0.0)" : input + swz;
    }

    std::string input = m_writer.varyingInArray(regIdx);

    if (input.empty())
      return typeName({ DxbcScalarType::Float32, type.ccount }) + "(0.0)";

    return input + "[" + vertex + "]" + swz;
  }


  void DxbcGlslCompiler::emitInputSetup() {
    for (uint32_t i = 0; i < m_vRegs.size(); i++) {
      if (m_vRegs.at(i).name.empty())
        continue;

      const DxbcGlslType type = m_vRegs.at(i).type;

      DxbcGlslPointer dst;
      dst.type = { DxbcScalarType::Float32, 4 };
      dst.name = "shader_in[" + std::to_string(i) + "]";

      emitValueStore(dst, value({ DxbcScalarType::Float32, type.ccount }, emitInputValue(i, "0")),
        DxbcRegMask::firstN(type.ccount));
    }

    for (const DxbcSvMapping& map : m_vMappings) {
      DxbcGlslValue v = isVertex()
        ? emitVsSystemValueLoad(map.sv, map.regMask)
        : emitPsSystemValueLoad(map.sv, map.regMask);

      DxbcGlslPointer dst;
      dst.type = { DxbcScalarType::Float32, 4 };
      dst.name = "shader_in[" + std::to_string(map.regId) + "]";

      emitValueStore(dst, v, map.regMask);
    }
  }


  void DxbcGlslCompiler::emitInputSetup(uint32_t vertexCount) {
    for (uint32_t i = 0; i < m_vRegs.size(); i++) {
      if (m_vRegs.at(i).name.empty())
        continue;

      const DxbcGlslType type = m_vRegs.at(i).type;

      for (uint32_t v = 0; v < vertexCount; v++) {
        DxbcGlslPointer dst;
        dst.type = { DxbcScalarType::Float32, 4 };
        dst.name = "shader_in[" + std::to_string(v) + "][" + std::to_string(i) + "]";

        emitValueStore(dst, value({ DxbcScalarType::Float32, type.ccount }, emitInputValue(i, std::to_string(v))),
          DxbcRegMask::firstN(type.ccount));
      }
    }

    for (const DxbcSvMapping& map : m_vMappings) {
      for (uint32_t v = 0; v < vertexCount; v++) {
        if (!isGeometry())
          throw DxvkError(str::format("DxbcGlslCompiler: Unexpected stage: ", m_programInfo.type()));

        DxbcGlslValue val = emitGsSystemValueLoad(map.sv, map.regMask, v);

        DxbcGlslPointer dst;
        dst.type = { DxbcScalarType::Float32, 4 };
        dst.name = "shader_in[" + std::to_string(v) + "][" + std::to_string(map.regId) + "]";

        emitValueStore(dst, val, map.regMask);
      }
    }
  }


  DxbcGlslValue DxbcGlslCompiler::emitVsSystemValueLoad(DxbcSystemValue sv, DxbcRegMask mask) {
    switch (sv) {
      case DxbcSystemValue::VertexId:
        return value({ DxbcScalarType::Uint32, 1 }, "uint(gl_VertexID - " + m_writer.baseVertex() + ")");

      case DxbcSystemValue::InstanceId:
        // gl_InstanceID never includes the base instance
        return value({ DxbcScalarType::Uint32, 1 }, "uint(gl_InstanceID)");

      default:
        throw DxvkError(str::format("DxbcGlslCompiler: Unhandled VS SV input: ", sv));
    }
  }


  DxbcGlslValue DxbcGlslCompiler::emitGsSystemValueLoad(DxbcSystemValue sv, DxbcRegMask mask, uint32_t vertexId) {
    switch (sv) {
      case DxbcSystemValue::Position:
        return emitRegisterExtract(value({ DxbcScalarType::Float32, 4 },
          "gl_in[" + std::to_string(vertexId) + "].gl_Position"), mask);

      default:
        throw DxvkError(str::format("DxbcGlslCompiler: Unhandled GS SV input: ", sv));
    }
  }


  DxbcGlslValue DxbcGlslCompiler::emitPsSystemValueLoad(DxbcSystemValue sv, DxbcRegMask mask) {
    switch (sv) {
      case DxbcSystemValue::Position:
        // The W component of SV_POSITION is the reciprocal of FragCoord.w
        return emitRegisterExtract(value({ DxbcScalarType::Float32, 4 },
          "vec4(gl_FragCoord.xyz, 1.0 / gl_FragCoord.w)"), mask);

      case DxbcSystemValue::IsFrontFace:
        return value({ DxbcScalarType::Uint32, 1 }, "(gl_FrontFacing ? 0xffffffffu : 0u)");

      case DxbcSystemValue::PrimitiveId:
        return value({ DxbcScalarType::Uint32, 1 }, "uint(gl_PrimitiveID)");

      case DxbcSystemValue::SampleIndex:
        m_ps.sampleRateShading = true;
        return value({ DxbcScalarType::Uint32, 1 }, "uint(" + m_writer.sampleId() + ")");

      case DxbcSystemValue::RenderTargetId:
        return value({ DxbcScalarType::Uint32, 1 }, "uint(" + m_writer.layerViewport(true, true) + ")");

      case DxbcSystemValue::ViewportId:
        return value({ DxbcScalarType::Uint32, 1 }, "uint(" + m_writer.layerViewport(false, true) + ")");

      default:
        throw DxvkError(str::format("DxbcGlslCompiler: Unhandled PS SV input: ", sv));
    }
  }


  void DxbcGlslCompiler::emitClipCullLoad(DxbcSystemValue sv) {
    bool clip = sv == DxbcSystemValue::ClipDistance;

    if (clip ? !m_clipDistances : !m_cullDistances)
      return;

    std::string array = clip
      ? clipDistanceArray()
      : m_writer.cullDistance(true, m_cullDistanceCount);

    uint32_t offset = 0;

    for (auto e = m_isgn->begin(); e != m_isgn->end(); e++) {
      if (e->systemValue != sv)
        continue;

      std::vector<std::string> components;

      for (uint32_t i = 0; i < 4; i++) {
        if (e->componentMask[i])
          components.push_back(array + "[" + std::to_string(offset++) + "]");
      }

      DxbcGlslValue v;
      v.type = { DxbcScalarType::Float32, uint32_t(components.size()) };

      if (components.size() == 1) {
        v.expr = components[0];
      } else {
        v.expr = typeName(v.type) + "(";
        for (size_t i = 0; i < components.size(); i++)
          v.expr += (i ? ", " : "") + components[i];
        v.expr += ")";
      }

      DxbcGlslPointer dst;
      dst.type = { DxbcScalarType::Float32, 4 };
      dst.name = "shader_in[" + std::to_string(e->registerId) + "]";

      emitValueStore(dst, v, e->componentMask);
    }
  }


  ///////////////////////////////////////////////////////////////
  // Outputs

  void DxbcGlslCompiler::emitVaryingOutputs() {
    for (uint32_t i = 0; i < DxbcMaxInterfaceRegs; i++) {
      if (!(m_oOutputs & (1u << i)))
        continue;

      const DxbcGlslPointer& reg = m_oRegs.at(i);

      static const char* pad[] = { "", ", 0.0, 0.0, 0.0", ", 0.0, 0.0", ", 0.0", "" };
      std::string v = reg.type.ccount == 4 ? reg.name : "vec4(" + reg.name + pad[reg.type.ccount] + ")";

      line(m_writer.varyingOut(i) + " = " + v + ";");
    }
  }


  void DxbcGlslCompiler::emitOutputSetup() {
    if (isVertex() || isDomain())
      emitVaryingOutputs();

    for (const DxbcSvMapping& svMapping : m_oMappings) {
      DxbcGlslPointer outputReg = m_oRegs.at(svMapping.regId);

      if (isHull()) {
        outputReg.type = { DxbcScalarType::Float32, 4 };
        outputReg.name = "rPatch[" + std::to_string(svMapping.regId) + "]";
      }

      auto sv    = svMapping.sv;
      auto mask  = svMapping.regMask;
      auto val   = emitValueLoad(outputReg);

      switch (m_programInfo.type()) {
        case DxbcProgramType::VertexShader:   emitVsSystemValueStore(sv, mask, val); break;
        case DxbcProgramType::GeometryShader: emitGsSystemValueStore(sv, mask, val); break;
        case DxbcProgramType::HullShader:     emitHsSystemValueStore(sv, mask, val); break;
        case DxbcProgramType::DomainShader:   emitDsSystemValueStore(sv, mask, val); break;
        case DxbcProgramType::PixelShader:    emitPsSystemValueStore(sv, mask, val); break;
        default: break;
      }
    }
  }


  void DxbcGlslCompiler::emitOutputMapping() {
    for (uint32_t i = 0; i < m_oRegs.size(); i++) {
      if (m_oRegs[i].name.empty() || m_oRegs[i].type.ccount < 2)
        continue;

      DxbcGlslValue vector = emitValueLoad(m_oRegs[i]);

      uint32_t mapping = spec(uint32_t(DxvkSpecConstantId::ColorComponentMappings) + i, 0x3210);
      std::string swz;
      bool identity = true;

      for (uint32_t c = 0; c < vector.type.ccount; c++) {
        uint32_t index = (mapping >> (4 * c)) & 0xf;
        identity &= index == c;
        swz += "xyzw"[std::min(index, 3u)];
      }

      if (!identity)
        vector.expr = vector.expr + "." + swz;

      // Replace NaN by zero if requested
      if (m_moduleInfo.options.enableRtOutputNanFixup && vector.type.ctype == DxbcScalarType::Float32) {
        vector = materialize(vector);
        vector.expr = "mix(" + vector.expr + ", " + typeName(vector.type) + "(0.0), isnan(" + vector.expr + "))";
      } else if (identity) {
        continue;
      }

      emitValueStore(m_oRegs[i], vector, DxbcRegMask::firstN(vector.type.ccount));
    }
  }


  void DxbcGlslCompiler::emitOutputDepthClamp() {
    // Some drivers do not clamp FragDepth to the depth range before
    // writing it, clamp to [0..1] instead
    if (m_ps.builtinDepth)
      line("oDepth = clamp(oDepth, 0.0, 1.0);");
  }


  void DxbcGlslCompiler::emitPsOutputs() {
    for (uint32_t i = 0; i < DxbcMaxInterfaceRegs; i++) {
      if (!(m_oOutputs & (1u << i)))
        continue;

      const DxbcGlslPointer& reg = m_oRegs.at(i);
      line(m_writer.fragmentOutput(i, typeName(reg.type)) + " = " + reg.name + ";");
    }

    if (m_ps.builtinDepth)
      line("gl_FragDepth = oDepth;");

    if (m_ps.builtinSampleMaskOut)
      line(m_writer.sampleMask(false) + "[0] = int(oMask);");

    if (m_ps.builtinStencilRef)
      line(m_writer.stencilRef() + " = oStencilRef;");
  }


  void DxbcGlslCompiler::emitVsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& v) {
    switch (sv) {
      case DxbcSystemValue::Position: {
        if (m_invariantPosition && m_declaredClip.insert("invariant").second)
          m_decls << "invariant gl_Position;\n";

        DxbcGlslPointer ptr;
        ptr.type = { DxbcScalarType::Float32, 4 };
        ptr.name = "gl_Position";

        emitValueStore(ptr, v, mask);

        if (isGeometry())
          m_writer.positionFixupCode("");
        else
          m_writer.writesPosition();
      } break;

      case DxbcSystemValue::RenderTargetId:
      case DxbcSystemValue::ViewportId: {
        bool layer = sv == DxbcSystemValue::RenderTargetId;

        if (!isGeometry())
          m_viewportLayerFromVertex = true;

        line(m_writer.layerViewport(layer, false) + " = int("
          + emitRegisterBitcast(emitRegisterExtract(v, mask), DxbcScalarType::Uint32).expr + ");");
      } break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled VS SV output: ", sv));
    }
  }


  void DxbcGlslCompiler::emitHsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& v) {
    if (sv >= DxbcSystemValue::FinalQuadUeq0EdgeTessFactor
     && sv <= DxbcSystemValue::FinalLineDensityTessFactor) {
      struct TessFactor {
        bool     outer;
        uint32_t index;
      };

      static const std::array<TessFactor, 12> s_tessFactors = {{
        { true,  0 },  // FinalQuadUeq0EdgeTessFactor
        { true,  1 },  // FinalQuadVeq0EdgeTessFactor
        { true,  2 },  // FinalQuadUeq1EdgeTessFactor
        { true,  3 },  // FinalQuadVeq1EdgeTessFactor
        { false, 0 },  // FinalQuadUInsideTessFactor
        { false, 1 },  // FinalQuadVInsideTessFactor
        { true,  0 },  // FinalTriUeq0EdgeTessFactor
        { true,  1 },  // FinalTriVeq0EdgeTessFactor
        { true,  2 },  // FinalTriWeq0EdgeTessFactor
        { false, 0 },  // FinalTriInsideTessFactor
        { true,  1 },  // FinalLineDetailTessFactor
        { true,  0 },  // FinalLineDensityTessFactor
      }};

      const TessFactor tessFactor = s_tessFactors.at(uint32_t(sv)
        - uint32_t(DxbcSystemValue::FinalQuadUeq0EdgeTessFactor));

      // Apply global tess factor limit
      float maxTessFactor = m_hs.maxTessFactor;

      if (m_moduleInfo.tess != nullptr) {
        if (m_moduleInfo.tess->maxTessFactor < maxTessFactor)
          maxTessFactor = m_moduleInfo.tess->maxTessFactor;
      }

      DxbcGlslValue tessValue = emitRegisterExtract(v, mask);

      line(std::string(tessFactor.outer ? "gl_TessLevelOuter[" : "gl_TessLevelInner[")
        + std::to_string(tessFactor.index) + "] = clamp(" + tessValue.expr + ", 0.0, "
        + floatLiteral(maxTessFactor) + ");");
    } else {
      Logger::warn(str::format("DxbcGlslCompiler: Unhandled HS SV output: ", sv));
    }
  }


  void DxbcGlslCompiler::emitGsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& v) {
    switch (sv) {
      case DxbcSystemValue::Position:
      case DxbcSystemValue::CullDistance:
      case DxbcSystemValue::ClipDistance:
      case DxbcSystemValue::RenderTargetId:
      case DxbcSystemValue::ViewportId:
        emitVsSystemValueStore(sv, mask, v);
        break;

      case DxbcSystemValue::PrimitiveId:
        line("gl_PrimitiveID = int(" + emitRegisterBitcast(emitRegisterExtract(v, mask), DxbcScalarType::Uint32).expr + ");");
        break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled GS SV output: ", sv));
    }
  }


  void DxbcGlslCompiler::emitPsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& v) {
    Logger::warn(str::format("DxbcGlslCompiler: Unhandled PS SV output: ", sv));
  }


  void DxbcGlslCompiler::emitDsSystemValueStore(DxbcSystemValue sv, DxbcRegMask mask, const DxbcGlslValue& v) {
    switch (sv) {
      case DxbcSystemValue::Position:
      case DxbcSystemValue::CullDistance:
      case DxbcSystemValue::ClipDistance:
      case DxbcSystemValue::RenderTargetId:
      case DxbcSystemValue::ViewportId:
        emitVsSystemValueStore(sv, mask, v);
        break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled DS SV output: ", sv));
    }
  }


  void DxbcGlslCompiler::emitClipCullStore(DxbcSystemValue sv) {
    bool clip = sv == DxbcSystemValue::ClipDistance;

    if (clip ? !m_clipDistances : !m_cullDistances)
      return;

    std::string array = clip
      ? clipDistanceArray()
      : m_writer.cullDistance(false, m_cullDistanceCount);

    uint32_t offset = 0;

    for (auto e = m_osgn->begin(); e != m_osgn->end(); e++) {
      if (e->systemValue != sv)
        continue;

      const DxbcGlslPointer& src = m_oRegs.at(e->registerId);

      for (uint32_t i = 0; i < 4; i++) {
        if (e->componentMask[i]) {
          line(array + "[" + std::to_string(offset++) + "] = "
            + component(src.name, i, src.type.ccount) + ";");
        }
      }
    }
  }


  void DxbcGlslCompiler::emitInitWorkgroupMemory() {
    bool hasTgsm = false;

    for (uint32_t i = 0; i < m_gRegs.size(); i++) {
      if (m_gRegs[i].name.empty())
        continue;

      uint32_t numElements = m_gRegs[i].type == DxbcResourceType::Structured
        ? m_gRegs[i].elementCount * m_gRegs[i].elementStride / 4
        : m_gRegs[i].elementCount / 4;

      uint32_t numThreads = std::max(m_cs.workgroupSizeX * m_cs.workgroupSizeY * m_cs.workgroupSizeZ, 1u);

      uint32_t numElementsPerThread = numElements / numThreads;
      uint32_t numElementsRemaining = numElements % numThreads;

      for (uint32_t e = 0; e < numElementsPerThread; e++) {
        line(m_gRegs[i].name + "[gl_LocalInvocationIndex + " + std::to_string(numThreads * e) + "u] = 0u;");
      }

      if (numElementsRemaining) {
        line("if (gl_LocalInvocationIndex < " + std::to_string(numElementsRemaining) + "u) "
          + m_gRegs[i].name + "[gl_LocalInvocationIndex + " + std::to_string(numThreads * numElementsPerThread) + "u] = 0u;");
      }

      hasTgsm = true;
    }

    if (hasTgsm)
      line("barrier();");
  }


  std::string DxbcGlslCompiler::emitUavWriteTest(const BufferInfo& uav) {
    std::string test = isBound(uav.slot) ? "true" : "false";

    if (m_ps.killState)
      test = "(" + test + " && !dxgl_kill)";

    return test;
  }


  ///////////////////////////////////////////////////////////////
  // Geometry shaders

  void DxbcGlslCompiler::emitGeometryEmit(const DxbcShaderInstruction& ins) {
    uint32_t streamId = 0;

    if (m_moduleInfo.xfb != nullptr)
      streamId = ins.dstCount > 0 ? ins.dst[0].idx[0].offset : 0;

    bool doEmit = ins.op != DxbcOpcode::Cut && ins.op != DxbcOpcode::CutStream;
    bool doCut = ins.op != DxbcOpcode::Emit && ins.op != DxbcOpcode::EmitStream;

    uint32_t glStreamId = glStream(streamId);

    if (doEmit) {
      bool rasterized = !m_moduleInfo.xfb || m_moduleInfo.xfb->rasterizedStream >= 0;

      if (rasterized) {
        if (!m_moduleInfo.xfb)
          emitVaryingOutputs();

        emitOutputSetup();
      }

      emitClipCullStore(DxbcSystemValue::ClipDistance);
      emitClipCullStore(DxbcSystemValue::CullDistance);
      emitXfbOutputSetup(streamId, false);

      if (rasterized && m_writer.options().lastStage && m_oPosition) {
        std::string code = m_writer.positionFixupCode(std::string(2 * m_indent, ' '));

        size_t start = 0;

        for (size_t end = code.find('\n'); end != std::string::npos; end = code.find('\n', start)) {
          m_code->push_back(code.substr(start, end - start));
          start = end + 1;
        }
      }

      if (glStreamId) {
        m_writer.gpuShader5();
        line("EmitStreamVertex(" + std::to_string(glStreamId) + ");");
      } else {
        line("EmitVertex();");
      }
    }

    if (doCut) {
      if (glStreamId) {
        m_writer.gpuShader5();
        line("EndStreamPrimitive(" + std::to_string(glStreamId) + ");");
      } else {
        line("EndPrimitive();");
      }
    }
  }


  void DxbcGlslCompiler::emitXfbOutputDeclarations() {
    for (uint32_t i = 0; i < m_moduleInfo.xfb->entryCount; i++) {
      const DxbcXfbEntry* xfbEntry = m_moduleInfo.xfb->entries + i;
      const DxbcSgnEntry* sigEntry = m_osgn->find(
        xfbEntry->semanticName,
        xfbEntry->semanticIndex,
        xfbEntry->streamId);

      if (sigEntry == nullptr)
        continue;

      uint32_t dstComponentMask = (1 << xfbEntry->componentCount) - 1;
      uint32_t srcComponentMask = dstComponentMask
        << sigEntry->componentMask.firstSet()
        << xfbEntry->componentIndex;

      DxbcGlslXfbVar xfbVar;
      xfbVar.name = "dxgl_xfb_" + std::to_string(xfbEntry->bufferId) + "_" + std::to_string(xfbEntry->offset);
      xfbVar.streamId = xfbEntry->streamId;
      xfbVar.outputId = sigEntry->registerId;
      xfbVar.srcMask = DxbcRegMask(srcComponentMask);
      xfbVar.dstMask = DxbcRegMask(dstComponentMask);
      xfbVar.buffer = xfbEntry->bufferId;
      xfbVar.offset = xfbEntry->offset;
      xfbVar.components = xfbEntry->componentCount;
      m_xfbVars.push_back(xfbVar);
    }
  }


  void DxbcGlslCompiler::emitXfbOutputLayouts() {
    for (const auto& var : m_xfbVars) {
      uint32_t stream = glStream(var.streamId);

      if (stream) {
        m_writer.gpuShader5();
        m_decls << "layout(stream = " << stream << ") ";
      }

      m_decls << "out " << vectorTypeName(DxbcScalarType::Float32, var.components) << " " << var.name << ";\n";

      gl::GlslShader::XfbOutput out;
      out.buffer     = var.buffer;
      out.offset     = var.offset;
      out.components = var.components;
      out.stream     = stream;
      out.name       = var.name;
      m_result.xfbOutputs.push_back(out);

      if (var.buffer < 4)
        m_result.xfbStrides[var.buffer] = m_moduleInfo.xfb->strides[var.buffer];
    }
  }


  void DxbcGlslCompiler::emitXfbOutputSetup(uint32_t streamId, bool passthrough) {
    for (size_t i = 0; i < m_xfbVars.size(); i++) {
      if (m_xfbVars[i].streamId != streamId)
        continue;

      DxbcGlslValue src;

      if (passthrough) {
        uint32_t reg = m_xfbVars[i].outputId;
        src = value({ DxbcScalarType::Float32, 4 }, "shader_in[0][" + std::to_string(reg) + "]");
      } else {
        src = emitValueLoad(m_oRegs[m_xfbVars[i].outputId]);
      }

      DxbcGlslPointer dst;
      dst.type = { DxbcScalarType::Float32, m_xfbVars[i].dstMask.popCount() };
      dst.name = m_xfbVars[i].name;

      emitValueStore(dst, emitRegisterExtract(src, m_xfbVars[i].srcMask), m_xfbVars[i].dstMask);
    }
  }


  ///////////////////////////////////////////////////////////////
  // Hull shaders

  void DxbcGlslCompiler::emitHullShaderInstCnt(const DxbcShaderInstruction& ins) {
    this->getCurrentHsForkJoinPhase()->instanceCount = ins.imm[0].u32;
  }


  void DxbcGlslCompiler::emitHullShaderPhase(const DxbcShaderInstruction& ins) {
    switch (ins.op) {
      case DxbcOpcode::HsDecls: {
        if (m_hs.currPhaseType != DxbcGlslHsPhase::None)
          Logger::err("DXBC: HsDecls not the first phase in hull shader");

        m_hs.currPhaseType = DxbcGlslHsPhase::Decl;
      } break;

      case DxbcOpcode::HsControlPointPhase: {
        emitNewHullShaderControlPointPhase();

        m_hs.currPhaseType = DxbcGlslHsPhase::ControlPoint;
        m_hs.currPhaseId   = 0;
      } break;

      case DxbcOpcode::HsForkPhase: {
        emitNewHullShaderForkJoinPhase();

        DxbcGlslHsForkJoinPhase phase;
        phase.functionName = "dxgl_hs_fork" + std::to_string(m_hs.forkPhases.size());
        m_hs.forkPhases.push_back(phase);
        m_functions.back().first = "void " + phase.functionName + "(uint instanceId)";

        m_hs.currPhaseType = DxbcGlslHsPhase::Fork;
        m_hs.currPhaseId   = m_hs.forkPhases.size() - 1;
      } break;

      case DxbcOpcode::HsJoinPhase: {
        emitNewHullShaderForkJoinPhase();

        DxbcGlslHsForkJoinPhase phase;
        phase.functionName = "dxgl_hs_join" + std::to_string(m_hs.joinPhases.size());
        m_hs.joinPhases.push_back(phase);
        m_functions.back().first = "void " + phase.functionName + "(uint instanceId)";

        m_hs.currPhaseType = DxbcGlslHsPhase::Join;
        m_hs.currPhaseId   = m_hs.joinPhases.size() - 1;
      } break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
    }
  }


  void DxbcGlslCompiler::emitNewHullShaderControlPointPhase() {
    emitFunctionBegin("void dxgl_hs_cp()");
    m_hs.hasControlPointPhase = true;
  }


  void DxbcGlslCompiler::emitNewHullShaderForkJoinPhase() {
    emitFunctionBegin("void dxgl_hs_phase()");
  }


  void DxbcGlslCompiler::emitNewHullShaderPassthroughPhase() {
    emitFunctionBegin("void dxgl_hs_cp()");

    // Copy each input to the output of the same
    // control point, the invocation ID is the index
    for (auto i = m_isgn->begin(); i != m_isgn->end(); i++) {
      this->emitDclInput(
        i->registerId, m_hs.vertexCountIn,
        i->componentMask,
        DxbcSystemValue::None,
        DxbcInterpolationMode::Undefined);

      const DxbcGlslType type = m_vRegs.at(i->registerId).type;

      DxbcGlslPointer dst;
      dst.type = { DxbcScalarType::Float32, 4 };
      dst.name = m_tessVertexName + "[gl_InvocationID][" + std::to_string(i->registerId) + "]";

      emitValueStore(dst, value({ DxbcScalarType::Float32, type.ccount },
        emitInputValue(i->registerId, "gl_InvocationID")),
        DxbcRegMask::firstN(type.ccount));
    }

    emitFunctionEnd();
  }


  void DxbcGlslCompiler::emitHsForkJoinPhase(const DxbcGlslHsForkJoinPhase& phase) {
    for (uint32_t i = 0; i < phase.instanceCount; i++)
      line(phase.functionName + "(" + std::to_string(i) + "u);");
  }


  void DxbcGlslCompiler::emitHsOutputSetup() {
    uint32_t patchCount = m_psgn != nullptr ? m_psgn->maxRegisterCount() : 0;

    if (!patchCount)
      return;

    bool declared = false;

    for (uint32_t i = 0; i < 32; i++) {
      if (!(m_hs.outputPerPatchMask & (1 << i)))
        continue;

      if (!declared) {
        m_decls << "patch out vec4 " << m_tessPatchName << "[" << patchCount << "];\n";
        declared = true;
      }

      line(m_tessPatchName + "[" + std::to_string(i) + "] = rPatch[" + std::to_string(i) + "];");
    }
  }

}
