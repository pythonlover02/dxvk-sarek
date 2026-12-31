#include "dxbc_glsl_compiler.h"

namespace dxvk {

  std::string DxbcGlslCompiler::emitZeroTestCondition(const DxbcShaderInstruction& ins, const DxbcRegister& reg) {
    DxbcGlslValue condition = emitRegisterLoad(reg, DxbcRegMask(true, false, false, false));

    if (condition.type.ctype == DxbcScalarType::Float32)
      condition = emitRegisterBitcast(condition, DxbcScalarType::Uint32);

    return emitRegisterZeroTest(condition, ins.controls.zeroTest()).expr;
  }


  void DxbcGlslCompiler::emitControlFlowIf(const DxbcShaderInstruction& ins) {
    std::string cond = emitZeroTestCondition(ins, ins.src[0]);

    DxbcGlslCfgBlock block;
    block.type = DxbcGlslCfgType::If;
    m_controlFlowBlocks.push_back(block);

    open("if (" + cond + ") {");
  }


  void DxbcGlslCompiler::emitControlFlowElse(const DxbcShaderInstruction& ins) {
    if (m_controlFlowBlocks.size() == 0
     || m_controlFlowBlocks.back().type != DxbcGlslCfgType::If
     || m_controlFlowBlocks.back().hasElse)
      throw DxvkError("DxbcGlslCompiler: 'Else' without 'If' found");

    m_controlFlowBlocks.back().hasElse = true;
    elseBranch();
  }


  void DxbcGlslCompiler::emitControlFlowEndIf(const DxbcShaderInstruction& ins) {
    if (m_controlFlowBlocks.size() == 0
     || m_controlFlowBlocks.back().type != DxbcGlslCfgType::If)
      throw DxvkError("DxbcGlslCompiler: 'EndIf' without 'If' found");

    m_controlFlowBlocks.pop_back();
    close();
  }


  void DxbcGlslCompiler::emitControlFlowSwitch(const DxbcShaderInstruction& ins) {
    const DxbcGlslValue selector = emitRegisterBitcast(
      emitRegisterLoad(ins.src[0], DxbcRegMask(true, false, false, false)),
      DxbcScalarType::Uint32);

    DxbcGlslCfgBlock block;
    block.type = DxbcGlslCfgType::Switch;
    m_controlFlowBlocks.push_back(block);

    open("switch (" + selector.expr + ") {");
    m_indent += 1;
  }


  void DxbcGlslCompiler::emitControlFlowCase(const DxbcShaderInstruction& ins) {
    if (m_controlFlowBlocks.size() == 0
     || m_controlFlowBlocks.back().type != DxbcGlslCfgType::Switch)
      throw DxvkError("DxbcGlslCompiler: 'Case' without 'Switch' found");

    if (ins.src[0].type != DxbcOperandType::Imm32)
      throw DxvkError("DxbcGlslCompiler: Invalid operand type for 'Case'");

    m_indent -= 1;
    line("case " + std::to_string(ins.src[0].imm.u32_1) + "u:");
    m_indent += 1;

    m_controlFlowBlocks.back().hasCase = true;
  }


  void DxbcGlslCompiler::emitControlFlowDefault(const DxbcShaderInstruction& ins) {
    if (m_controlFlowBlocks.size() == 0
     || m_controlFlowBlocks.back().type != DxbcGlslCfgType::Switch)
      throw DxvkError("DxbcGlslCompiler: 'Default' without 'Switch' found");

    m_indent -= 1;
    line("default:");
    m_indent += 1;

    m_controlFlowBlocks.back().hasDefault = true;
  }


  void DxbcGlslCompiler::emitControlFlowEndSwitch(const DxbcShaderInstruction& ins) {
    if (m_controlFlowBlocks.size() == 0
     || m_controlFlowBlocks.back().type != DxbcGlslCfgType::Switch)
      throw DxvkError("DxbcGlslCompiler: 'EndSwitch' without 'Switch' found");

    m_controlFlowBlocks.pop_back();

    // A label needs a statement after it
    line("break;");

    m_indent -= 1;
    close();
  }


  void DxbcGlslCompiler::emitControlFlowLoop(const DxbcShaderInstruction& ins) {
    DxbcGlslCfgBlock block;
    block.type = DxbcGlslCfgType::Loop;
    m_controlFlowBlocks.push_back(block);

    open("for (;;) {");
  }


  void DxbcGlslCompiler::emitControlFlowEndLoop(const DxbcShaderInstruction& ins) {
    if (m_controlFlowBlocks.size() == 0
     || m_controlFlowBlocks.back().type != DxbcGlslCfgType::Loop)
      throw DxvkError("DxbcGlslCompiler: 'EndLoop' without 'Loop' found");

    m_controlFlowBlocks.pop_back();
    close();
  }


  void DxbcGlslCompiler::emitControlFlowBreak(const DxbcShaderInstruction& ins) {
    const bool isBreak = ins.op == DxbcOpcode::Break;

    DxbcGlslCfgBlock* cfgBlock = isBreak
      ? cfgFindBlock({ DxbcGlslCfgType::Loop, DxbcGlslCfgType::Switch })
      : cfgFindBlock({ DxbcGlslCfgType::Loop });

    if (cfgBlock == nullptr)
      throw DxvkError("DxbcGlslCompiler: 'Break' or 'Continue' outside 'Loop' or 'Switch' found");

    line(isBreak ? "break;" : "continue;");
  }


  void DxbcGlslCompiler::emitControlFlowBreakc(const DxbcShaderInstruction& ins) {
    const bool isBreak = ins.op == DxbcOpcode::Breakc;

    DxbcGlslCfgBlock* cfgBlock = isBreak
      ? cfgFindBlock({ DxbcGlslCfgType::Loop, DxbcGlslCfgType::Switch })
      : cfgFindBlock({ DxbcGlslCfgType::Loop });

    if (cfgBlock == nullptr)
      throw DxvkError("DxbcGlslCompiler: 'Breakc' or 'Continuec' outside 'Loop' or 'Switch' found");

    std::string cond = emitZeroTestCondition(ins, ins.src[0]);
    line("if (" + cond + ") " + (isBreak ? "break;" : "continue;"));
  }


  void DxbcGlslCompiler::emitControlFlowRet(const DxbcShaderInstruction& ins) {
    if (m_controlFlowBlocks.size() != 0)
      line("return;");
    else
      this->emitFunctionEnd();
  }


  void DxbcGlslCompiler::emitControlFlowRetc(const DxbcShaderInstruction& ins) {
    std::string cond = emitZeroTestCondition(ins, ins.src[0]);
    line("if (" + cond + ") return;");
  }


  void DxbcGlslCompiler::emitControlFlowDiscard(const DxbcShaderInstruction& ins) {
    std::string cond = emitZeroTestCondition(ins, ins.src[0]);

    if (!m_ps.killState) {
      if (m_ps.demote) {
        m_writer.enable("GL_EXT_demote_to_helper_invocation");
        line("if (" + cond + ") demote;");
      } else {
        line("if (" + cond + ") discard;");
      }
    } else {
      line("dxgl_kill = dxgl_kill || " + cond + ";");
    }
  }


  void DxbcGlslCompiler::emitControlFlowLabel(const DxbcShaderInstruction& ins) {
    uint32_t functionNr = ins.dst[0].idx[0].offset;

    this->emitFunctionBegin("void " + getFunctionName(functionNr) + "()");
  }


  void DxbcGlslCompiler::emitControlFlowCall(const DxbcShaderInstruction& ins) {
    uint32_t functionNr = ins.src[0].idx[0].offset;
    line(getFunctionName(functionNr) + "();");
  }


  void DxbcGlslCompiler::emitControlFlowCallc(const DxbcShaderInstruction& ins) {
    uint32_t functionNr = ins.src[1].idx[0].offset;

    std::string cond = emitZeroTestCondition(ins, ins.src[0]);
    line("if (" + cond + ") " + getFunctionName(functionNr) + "();");
  }


  void DxbcGlslCompiler::emitControlFlow(const DxbcShaderInstruction& ins) {
    switch (ins.op) {
      case DxbcOpcode::If:        return this->emitControlFlowIf(ins);
      case DxbcOpcode::Else:      return this->emitControlFlowElse(ins);
      case DxbcOpcode::EndIf:     return this->emitControlFlowEndIf(ins);
      case DxbcOpcode::Switch:    return this->emitControlFlowSwitch(ins);
      case DxbcOpcode::Case:      return this->emitControlFlowCase(ins);
      case DxbcOpcode::Default:   return this->emitControlFlowDefault(ins);
      case DxbcOpcode::EndSwitch: return this->emitControlFlowEndSwitch(ins);
      case DxbcOpcode::Loop:      return this->emitControlFlowLoop(ins);
      case DxbcOpcode::EndLoop:   return this->emitControlFlowEndLoop(ins);

      case DxbcOpcode::Break:
      case DxbcOpcode::Continue:
        return this->emitControlFlowBreak(ins);

      case DxbcOpcode::Breakc:
      case DxbcOpcode::Continuec:
        return this->emitControlFlowBreakc(ins);

      case DxbcOpcode::Ret:       return this->emitControlFlowRet(ins);
      case DxbcOpcode::Retc:      return this->emitControlFlowRetc(ins);
      case DxbcOpcode::Discard:   return this->emitControlFlowDiscard(ins);
      case DxbcOpcode::Label:     return this->emitControlFlowLabel(ins);
      case DxbcOpcode::Call:      return this->emitControlFlowCall(ins);
      case DxbcOpcode::Callc:     return this->emitControlFlowCallc(ins);

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
    }
  }

}
