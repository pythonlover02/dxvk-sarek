#include "dxbc_glsl_compiler.h"

namespace dxvk {

  std::string DxbcGlslCompiler::select(const std::string& cond, uint32_t condCount,
      const DxbcGlslValue& t, const DxbcGlslValue& f) {
    uint32_t n = t.type.ccount;

    if (condCount == 1 || n == 1)
      return "(" + cond + " ? " + t.expr + " : " + f.expr + ")";

    if (t.type.ctype == DxbcScalarType::Float32 || t.type.ctype == DxbcScalarType::Float64)
      return "mix(" + f.expr + ", " + t.expr + ", " + cond + ")";

    std::string c = materialize(value({ DxbcScalarType::Bool, condCount }, cond)).expr;
    std::string a = materialize(t).expr;
    std::string b = materialize(f).expr;

    std::string r = typeName(t.type) + "(";

    for (uint32_t i = 0; i < n; i++) {
      std::string s(1, "xyzw"[i]);
      if (i) r += ", ";
      r += "(" + c + "." + s + " ? " + a + "." + s + " : " + b + "." + s + ")";
    }

    return r + ")";
  }


  std::string DxbcGlslCompiler::compare(const char* op, const char* fn,
      const DxbcGlslValue& a, const DxbcGlslValue& b) {
    if (a.type.ccount > 1)
      return std::string(fn) + "(" + a.expr + ", " + b.expr + ")";

    return "(" + a.expr + " " + op + " " + b.expr + ")";
  }


  void DxbcGlslCompiler::emitVectorAlu(const DxbcShaderInstruction& ins) {
    std::array<DxbcGlslValue, DxbcMaxOperandCount> src;

    for (uint32_t i = 0; i < ins.srcCount; i++)
      src.at(i) = emitRegisterLoad(ins.src[i], ins.dst[0].mask);

    DxbcGlslValue dst;
    dst.type.ctype  = ins.dst[0].dataType;
    dst.type.ccount = ins.dst[0].mask.popCount();

    if (isDoubleType(ins.dst[0].dataType))
      dst.type.ccount /= 2;

    auto binary = [&] (const char* op) {
      return "(" + src.at(0).expr + " " + op + " " + src.at(1).expr + ")";
    };

    auto call1 = [&] (const char* fn) {
      return std::string(fn) + "(" + src.at(0).expr + ")";
    };

    auto call2 = [&] (const char* fn) {
      return std::string(fn) + "(" + src.at(0).expr + ", " + src.at(1).expr + ")";
    };

    switch (ins.op) {
      case DxbcOpcode::Mov:
      case DxbcOpcode::DMov:
        dst.expr = src.at(0).expr;
        break;

      case DxbcOpcode::Add:
      case DxbcOpcode::DAdd:
      case DxbcOpcode::IAdd:
        dst.expr = binary("+");
        break;

      case DxbcOpcode::Div:
      case DxbcOpcode::DDiv:
        dst.expr = binary("/");
        break;

      case DxbcOpcode::Exp:   dst.expr = call1("exp2");  break;
      case DxbcOpcode::Frc:   dst.expr = call1("fract"); break;
      case DxbcOpcode::Log:   dst.expr = call1("log2");  break;

      case DxbcOpcode::Mad:
      case DxbcOpcode::DFma:
      case DxbcOpcode::IMad:
      case DxbcOpcode::UMad:
        dst.expr = "(" + src.at(0).expr + " * " + src.at(1).expr + " + " + src.at(2).expr + ")";
        break;

      case DxbcOpcode::Max:
      case DxbcOpcode::DMax:
      case DxbcOpcode::IMax:
      case DxbcOpcode::UMax:
        dst.expr = call2("max");
        break;

      case DxbcOpcode::Min:
      case DxbcOpcode::DMin:
      case DxbcOpcode::IMin:
      case DxbcOpcode::UMin:
        dst.expr = call2("min");
        break;

      case DxbcOpcode::Mul:
      case DxbcOpcode::DMul:
        dst.expr = binary("*");
        break;

      case DxbcOpcode::Rcp:
        dst.expr = "(" + emitBuildConstVecf32(1.0f, 1.0f, 1.0f, 1.0f, ins.dst[0].mask).expr + " / " + src.at(0).expr + ")";
        break;

      case DxbcOpcode::DRcp:
        dst.expr = "(" + typeName(dst.type) + "(1.0lf) / " + src.at(0).expr + ")";
        break;

      case DxbcOpcode::RoundNe: dst.expr = call1("roundEven");   break;
      case DxbcOpcode::RoundNi: dst.expr = call1("floor");       break;
      case DxbcOpcode::RoundPi: dst.expr = call1("ceil");        break;
      case DxbcOpcode::RoundZ:  dst.expr = call1("trunc");       break;
      case DxbcOpcode::Rsq:     dst.expr = call1("inversesqrt"); break;
      case DxbcOpcode::Sqrt:    dst.expr = call1("sqrt");        break;

      case DxbcOpcode::INeg:
        dst.expr = "(-" + src.at(0).expr + ")";
        break;

      case DxbcOpcode::And: dst.expr = binary("&"); break;
      case DxbcOpcode::Or:  dst.expr = binary("|"); break;
      case DxbcOpcode::Xor: dst.expr = binary("^"); break;

      case DxbcOpcode::Not:
        dst.expr = "(~" + src.at(0).expr + ")";
        break;

      case DxbcOpcode::CountBits:
        if (!m_writer.gpuShader5())
          throw DxvkError("DxbcGlslCompiler: Bit count needs GLSL 4.00");
        dst.expr = typeName(dst.type) + "(bitCount(" + src.at(0).expr + "))";
        break;

      case DxbcOpcode::BfRev:
        if (!m_writer.gpuShader5())
          throw DxvkError("DxbcGlslCompiler: Bit reverse needs GLSL 4.00");
        dst.expr = call1("bitfieldReverse");
        break;

      case DxbcOpcode::ItoF:
      case DxbcOpcode::UtoF:
      case DxbcOpcode::FtoI:
      case DxbcOpcode::FtoU:
        dst.expr = typeName(dst.type) + "(" + src.at(0).expr + ")";
        break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
        return;
    }

    // Outside of conversions, the expression has the type of its operands
    bool conversion = ins.op == DxbcOpcode::ItoF || ins.op == DxbcOpcode::UtoF
                   || ins.op == DxbcOpcode::FtoI || ins.op == DxbcOpcode::FtoU
                   || ins.op == DxbcOpcode::CountBits;

    if (!conversion && ins.srcCount && src.at(0).type.ctype != dst.type.ctype) {
      DxbcGlslValue typed = value({ src.at(0).type.ctype, src.at(0).type.ccount }, dst.expr);
      dst = emitRegisterBitcast(typed, dst.type.ctype);
    }

    dst = emitDstOperandModifiers(dst, ins.modifiers);
    emitRegisterStore(ins.dst[0], dst);
  }


  void DxbcGlslCompiler::emitVectorCmov(const DxbcShaderInstruction& ins) {
    DxbcRegMask condMask = ins.dst[0].mask;

    if (ins.dst[0].dataType == DxbcScalarType::Float64) {
      condMask = DxbcRegMask(
        condMask[0] && condMask[1],
        condMask[2] && condMask[3],
        false, false);
    }

    const DxbcGlslValue condition   = emitRegisterLoad(ins.src[0], condMask);
    const DxbcGlslValue selectTrue  = materialize(emitRegisterLoad(ins.src[1], ins.dst[0].mask));
    const DxbcGlslValue selectFalse = materialize(emitRegisterLoad(ins.src[2], ins.dst[0].mask));

    uint32_t componentCount = condMask.popCount();

    DxbcGlslValue zero = emitBuildZeroVector({ condition.type.ctype, componentCount });
    std::string cond = materialize(value({ DxbcScalarType::Bool, componentCount },
      compare("!=", "notEqual", condition, zero))).expr;

    const uint32_t trueIndex = ins.op == DxbcOpcode::Swapc ? 1 : 0;

    std::vector<DxbcGlslValue> results;

    for (uint32_t i = 0; i < ins.dstCount; i++) {
      DxbcGlslValue t = i == trueIndex ? selectTrue : selectFalse;
      DxbcGlslValue f = i != trueIndex ? selectTrue : selectFalse;

      t = emitRegisterBitcast(t, ins.dst[i].dataType);
      f = emitRegisterBitcast(f, ins.dst[i].dataType);

      DxbcGlslValue result;
      result.type = { ins.dst[i].dataType, t.type.ccount };
      result.expr = select(cond, componentCount, t, f);

      result = emitDstOperandModifiers(result, ins.modifiers);
      results.push_back(materialize(result));
    }

    // Store after computing both results, swapc may overwrite its sources
    for (uint32_t i = 0; i < ins.dstCount; i++)
      emitRegisterStore(ins.dst[i], results[i]);
  }


  void DxbcGlslCompiler::emitVectorCmp(const DxbcShaderInstruction& ins) {
    uint32_t componentCount = ins.dst[0].mask.popCount();

    DxbcRegMask srcMask = ins.dst[0].mask;

    if (isDoubleType(ins.src[0].dataType)) {
      srcMask = DxbcRegMask(
        componentCount > 0, componentCount > 0,
        componentCount > 1, componentCount > 1);
    }

    const std::array<DxbcGlslValue, 2> src = {
      emitRegisterLoad(ins.src[0], srcMask),
      emitRegisterLoad(ins.src[1], srcMask),
    };

    std::string condition;
    bool invert = false;

    switch (ins.op) {
      case DxbcOpcode::Ne:
      case DxbcOpcode::DNe:
        invert = true;
        [[fallthrough]];

      case DxbcOpcode::Eq:
      case DxbcOpcode::DEq:
      case DxbcOpcode::IEq:
        condition = compare("==", "equal", src[0], src[1]);
        break;

      case DxbcOpcode::Ge:
      case DxbcOpcode::DGe:
      case DxbcOpcode::IGe:
      case DxbcOpcode::UGe:
        condition = compare(">=", "greaterThanEqual", src[0], src[1]);
        break;

      case DxbcOpcode::Lt:
      case DxbcOpcode::DLt:
      case DxbcOpcode::ILt:
      case DxbcOpcode::ULt:
        condition = compare("<", "lessThan", src[0], src[1]);
        break;

      case DxbcOpcode::INe:
        condition = compare("!=", "notEqual", src[0], src[1]);
        break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
        return;
    }

    DxbcGlslValue sTrue  = emitBuildConstVecu32(~0u, ~0u, ~0u, ~0u, DxbcRegMask::firstN(componentCount));
    DxbcGlslValue sFalse = emitBuildConstVecu32( 0u,  0u,  0u,  0u, DxbcRegMask::firstN(componentCount));

    if (invert)
      std::swap(sTrue, sFalse);

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Uint32, componentCount };

    if (componentCount == 1)
      result.expr = "(" + condition + " ? " + sTrue.expr + " : " + sFalse.expr + ")";
    else
      result.expr = invert
        ? "(" + typeName(result.type) + "(not(" + condition + ")) * 0xffffffffu)"
        : "(" + typeName(result.type) + "(" + condition + ") * 0xffffffffu)";

    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitVectorDeriv(const DxbcShaderInstruction& ins) {
    DxbcGlslValue v = emitRegisterLoad(ins.src[0], ins.dst[0].mask);

    std::string fn;

    switch (ins.op) {
      case DxbcOpcode::DerivRtx:       fn = m_writer.derivative("dFdx", false, false); break;
      case DxbcOpcode::DerivRty:       fn = m_writer.derivative("dFdy", false, false); break;
      case DxbcOpcode::DerivRtxCoarse: fn = m_writer.derivative("dFdx", false, true);  break;
      case DxbcOpcode::DerivRtyCoarse: fn = m_writer.derivative("dFdy", false, true);  break;
      case DxbcOpcode::DerivRtxFine:   fn = m_writer.derivative("dFdx", true,  false); break;
      case DxbcOpcode::DerivRtyFine:   fn = m_writer.derivative("dFdy", true,  false); break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
        return;
    }

    v.expr = fn + "(" + v.expr + ")";
    v = emitDstOperandModifiers(v, ins.modifiers);
    emitRegisterStore(ins.dst[0], v);
  }


  void DxbcGlslCompiler::emitVectorDot(const DxbcShaderInstruction& ins) {
    const DxbcRegMask srcMask(true,
      ins.op >= DxbcOpcode::Dp2,
      ins.op >= DxbcOpcode::Dp3,
      ins.op >= DxbcOpcode::Dp4);

    const std::array<DxbcGlslValue, 2> src = {
      materialize(emitRegisterLoad(ins.src[0], srcMask)),
      materialize(emitRegisterLoad(ins.src[1], srcMask)),
    };

    DxbcGlslValue dst;
    dst.type = { ins.dst[0].dataType, 1 };

    uint32_t componentCount = srcMask.popCount();

    // Same order of operations as the SPIR-V compiler, which matters
    // for some games: multiply, then multiply and add in order
    for (uint32_t i = 0; i < componentCount; i++) {
      std::string a = component(src[0].expr, i, src[0].type.ccount);
      std::string b = component(src[1].expr, i, src[1].type.ccount);

      dst.expr = dst.expr.empty()
        ? "(" + a + " * " + b + ")"
        : "(" + a + " * " + b + " + " + dst.expr + ")";
    }

    dst = emitDstOperandModifiers(dst, ins.modifiers);
    emitRegisterStore(ins.dst[0], dst);
  }


  void DxbcGlslCompiler::emitVectorIdiv(const DxbcShaderInstruction& ins) {
    if (ins.dst[0].type == DxbcOperandType::Null
     && ins.dst[1].type == DxbcOperandType::Null)
      return;

    if (ins.dst[0].type != DxbcOperandType::Null
     && ins.dst[1].type != DxbcOperandType::Null
     && ins.dst[0].mask != ins.dst[1].mask) {
      Logger::warn("DxbcGlslCompiler: Idiv with different destination masks not supported");
      return;
    }

    const DxbcRegMask srcMask = ins.dst[0].type != DxbcOperandType::Null
      ? ins.dst[0].mask
      : ins.dst[1].mask;

    const std::array<DxbcGlslValue, 2> src = {
      materialize(emitRegisterBitcast(emitRegisterLoad(ins.src[0], srcMask), DxbcScalarType::Uint32)),
      materialize(emitRegisterBitcast(emitRegisterLoad(ins.src[1], srcMask), DxbcScalarType::Uint32)),
    };

    uint32_t n = srcMask.popCount();

    DxbcGlslValue const0  = emitBuildConstVecu32( 0u,  0u,  0u,  0u, srcMask);
    DxbcGlslValue constff = emitBuildConstVecu32(~0u, ~0u, ~0u, ~0u, srcMask);

    std::string cmp = materialize(value({ DxbcScalarType::Bool, n },
      compare("!=", "notEqual", src[1], const0))).expr;

    // Division by zero is undefined in GLSL, divide by one there instead
    DxbcGlslValue divisor = materialize(value(src[1].type, "max(" + src[1].expr + ", "
      + emitBuildConstVecu32(1u, 1u, 1u, 1u, srcMask).expr + ")"));

    std::vector<std::pair<uint32_t, DxbcGlslValue>> results;

    for (uint32_t i = 0; i < 2; i++) {
      if (ins.dst[i].type == DxbcOperandType::Null)
        continue;

      DxbcGlslValue result;
      result.type = src[0].type;
      result.expr = "(" + src[0].expr + (i ? " % " : " / ") + divisor.expr + ")";
      result.expr = select(cmp, n, result, constff);

      result = emitDstOperandModifiers(result, ins.modifiers);
      results.emplace_back(i, materialize(result));
    }

    for (const auto& r : results)
      emitRegisterStore(ins.dst[r.first], r.second);
  }


  void DxbcGlslCompiler::emitVectorImul(const DxbcShaderInstruction& ins) {
    if (ins.dst[0].type == DxbcOperandType::Null) {
      if (ins.dst[1].type == DxbcOperandType::Null)
        return;

      const std::array<DxbcGlslValue, 2> src = {
        emitRegisterLoad(ins.src[0], ins.dst[1].mask),
        emitRegisterLoad(ins.src[1], ins.dst[1].mask),
      };

      DxbcGlslValue result;
      result.type = { ins.dst[1].dataType, ins.dst[1].mask.popCount() };
      result.expr = "(" + src[0].expr + " * " + emitRegisterBitcast(src[1], src[0].type.ctype).expr + ")";
      result = emitRegisterBitcast(value(src[0].type, result.expr), ins.dst[1].dataType);

      result = emitDstOperandModifiers(result, ins.modifiers);
      emitRegisterStore(ins.dst[1], result);
    } else {
      Logger::warn("DxbcGlslCompiler: Extended Imul not yet supported");
    }
  }


  void DxbcGlslCompiler::emitVectorMsad(const DxbcShaderInstruction& ins) {
    DxbcGlslValue refReg = materialize(emitRegisterLoad(ins.src[0], ins.dst[0].mask));
    DxbcGlslValue srcReg = materialize(emitRegisterLoad(ins.src[1], ins.dst[0].mask));
    DxbcGlslValue result = emitRegisterLoad(ins.src[2], ins.dst[0].mask);

    std::string acc = temp(result.type, result.expr);
    uint32_t n = result.type.ccount;

    for (uint32_t i = 0; i < 4; i++) {
      std::string shift = std::to_string(8 * i) + "u";

      std::string ref = temp(result.type, "((" + refReg.expr + " >> " + shift + ") & 0xffu)");
      std::string src = temp(result.type, "((" + srcReg.expr + " >> " + shift + ") & 0xffu)");

      DxbcGlslValue zero = emitBuildConstVecu32(0, 0, 0, 0, ins.dst[0].mask);
      std::string mask = compare("!=", "notEqual", value(result.type, ref), zero);

      std::string ivec = vectorTypeName(DxbcScalarType::Sint32, n);
      DxbcGlslValue sum = value(result.type, "(" + acc + " + " + typeName(result.type)
        + "(abs(" + ivec + "(" + ref + ") - " + ivec + "(" + src + "))))");

      line(acc + " = " + select(mask, n, sum, value(result.type, acc)) + ";");
    }

    result = emitDstOperandModifiers(value(result.type, acc), ins.modifiers);
    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitVectorShift(const DxbcShaderInstruction& ins) {
    DxbcGlslValue shiftReg = emitRegisterLoad(ins.src[0], ins.dst[0].mask);
    DxbcGlslValue countReg = emitRegisterLoad(ins.src[1], ins.dst[0].mask);

    if (ins.src[1].type != DxbcOperandType::Imm32)
      countReg = emitRegisterMaskBits(countReg, 0x1F);

    if (countReg.type.ccount == 1)
      countReg = emitRegisterExtend(countReg, shiftReg.type.ccount);

    DxbcGlslValue result;
    result.type = { ins.dst[0].dataType, ins.dst[0].mask.popCount() };

    DxbcScalarType shiftType;

    switch (ins.op) {
      case DxbcOpcode::IShl: shiftType = shiftReg.type.ctype;   break;
      case DxbcOpcode::IShr: shiftType = DxbcScalarType::Sint32; break;
      case DxbcOpcode::UShr: shiftType = DxbcScalarType::Uint32; break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
        return;
    }

    DxbcGlslValue base = emitRegisterBitcast(shiftReg, shiftType);

    result.expr = "(" + base.expr + (ins.op == DxbcOpcode::IShl ? " << " : " >> ") + countReg.expr + ")";
    result = emitRegisterBitcast(value(base.type, result.expr), ins.dst[0].dataType);

    result = emitDstOperandModifiers(result, ins.modifiers);
    emitRegisterStore(ins.dst[0], result);
  }


  std::array<std::string, 2> DxbcGlslCompiler::emitSinCos(const std::string& x) {
    if (!m_moduleInfo.options.sincosEmulation)
      return { "sin(" + x + ")", "cos(" + x + ")" };

    // Same approximation as SpirvModule::opSinCos, with float math for the octant bits
    auto factor = [] (uint32_t power) {
      double r = 1.0;
      for (uint32_t i = 1; i <= power; i++)
        r *= pi * 0.25 / double(i);
      return float(r);
    };

    DxbcGlslType f = { DxbcScalarType::Float32, 1 };
    DxbcGlslType b = { DxbcScalarType::Bool, 1 };

    std::string xNorm  = temp(f, "abs(" + x + ") * " + floatLiteral(float(4.0 / pi)));
    std::string xTrunc = temp(f, "floor(" + xNorm + ")");
    std::string xFract = temp(f, xNorm + " - " + xTrunc);

    xFract = temp(f, "(mod(" + xTrunc + ", 2.0) != 0.0) ? (1.0 - " + xFract + ") : " + xFract);

    std::string x2 = temp(f, xFract + " * " + xFract);
    std::string x4 = temp(f, x2 + " * " + x2);
    std::string x6 = temp(f, x4 + " * " + x2);

    std::string taylor = temp(f, x6 + " * " + floatLiteral(-factor(7)));
    taylor = temp(f, x4 + " * " + floatLiteral(factor(5)) + " + " + taylor);
    taylor = temp(f, x2 + " * " + floatLiteral(-factor(3)) + " + " + taylor);
    taylor = temp(f, floatLiteral(factor(1)) + " + " + taylor);
    taylor = temp(f, taylor + " * " + xFract);

    std::string coFunc = temp(f, "sqrt(1.0 - " + taylor + " * " + taylor + ")");

    std::string funcIsSin = temp(b, "mod(floor((" + xTrunc + " + 1.0) * 0.5), 2.0) == 0.0");
    std::string sinNeg = temp(b, "(mod(floor(" + xTrunc + " * 0.25), 2.0) != 0.0) != (" + x + " < 0.0)");
    std::string cosNeg = temp(b, "mod(floor((" + xTrunc + " + 2.0) * 0.25), 2.0) != 0.0");

    std::string s = temp(f, funcIsSin + " ? " + taylor + " : " + coFunc);
    std::string c = temp(f, funcIsSin + " ? " + coFunc + " : " + taylor);

    return { "(" + sinNeg + " ? -" + s + " : " + s + ")",
             "(" + cosNeg + " ? -" + c + " : " + c + ")" };
  }


  void DxbcGlslCompiler::emitVectorSinCos(const DxbcShaderInstruction& ins) {
    const DxbcGlslValue srcValue = materialize(emitRegisterLoad(
      ins.src[0], DxbcRegMask(true, true, true, true)));

    std::vector<std::string> sinParts;
    std::vector<std::string> cosParts;

    for (uint32_t i = 0; i < 4; i++) {
      if (!ins.dst[0].mask[i] && !ins.dst[1].mask[i])
        continue;

      auto sincos = emitSinCos(srcValue.expr + "." + componentName(i));

      if (ins.dst[0].type != DxbcOperandType::Null && ins.dst[0].mask[i])
        sinParts.push_back(temp({ DxbcScalarType::Float32, 1 }, sincos[0]));

      if (ins.dst[1].type != DxbcOperandType::Null && ins.dst[1].mask[i])
        cosParts.push_back(temp({ DxbcScalarType::Float32, 1 }, sincos[1]));
    }

    auto build = [this] (const std::vector<std::string>& parts) {
      DxbcGlslValue v;
      v.type = { DxbcScalarType::Float32, uint32_t(parts.size()) };

      if (parts.size() == 1) {
        v.expr = parts[0];
      } else {
        v.expr = typeName(v.type) + "(";
        for (size_t i = 0; i < parts.size(); i++)
          v.expr += (i ? ", " : "") + parts[i];
        v.expr += ")";
      }

      return v;
    };

    if (!sinParts.empty())
      emitRegisterStore(ins.dst[0], build(sinParts));

    if (!cosParts.empty())
      emitRegisterStore(ins.dst[1], build(cosParts));
  }

}
