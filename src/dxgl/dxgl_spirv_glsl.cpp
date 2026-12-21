#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#define SPV_ENABLE_UTILITY_CODE
#include <spirv/unified1/spirv.hpp>
#include <spirv/unified1/GLSL.std.450.h>

#include "dxgl_spirv_glsl.h"

#include <cctype>

namespace dxvk::gl {

  namespace {

    constexpr uint32_t InvalidId = 0u;

    struct SpvInstruction {
      uint32_t        op    = 0;
      uint32_t        count = 0;
      const uint32_t* words = nullptr;

      uint32_t arg(uint32_t idx) const {
        return idx < count ? words[idx] : 0u;
      }

      std::string str(uint32_t idx) const {
        if (idx >= count)
          return std::string();
        return std::string(reinterpret_cast<const char*>(&words[idx]));
      }

      uint32_t strWords(uint32_t idx) const {
        return uint32_t(str(idx).size() / 4 + 1);
      }
    };


    struct SpvType {
      spv::Op     op        = spv::OpNop;
      uint32_t    width     = 0;
      bool        sign      = false;
      uint32_t    component = 0;
      uint32_t    count     = 0;
      uint32_t    lengthId  = 0;
      spv::StorageClass storage = spv::StorageClassMax;
      std::vector<uint32_t> members;
      spv::Dim    dim       = spv::Dim2D;
      bool        depth     = false;
      bool        arrayed   = false;
      bool        ms        = false;
      uint32_t    sampled   = 0;
      spv::ImageFormat format = spv::ImageFormatUnknown;
    };


    struct SpvConstant {
      uint32_t typeId = 0;
      std::vector<uint32_t> values;
    };


    struct SpvDecoration {
      int32_t   location = -1;
      int32_t   binding  = -1;
      int32_t   builtin  = -1;
      int32_t   specId   = -1;
      int32_t   offset   = -1;
      int32_t   index    = -1;
      uint32_t  arrayStride  = 0;
      uint32_t  matrixStride = 0;
      bool      block       = false;
      bool      bufferBlock = false;
      bool      flat        = false;
      bool      noperspective = false;
      bool      centroid    = false;
      bool      invariant   = false;
      bool      rowMajor    = false;
      bool      patch       = false;
      bool      sample      = false;
      int32_t   xfbBuffer   = -1;
      int32_t   xfbStride   = -1;
      int32_t   stream      = -1;
    };


    struct SpvBlock {
      uint32_t  label = 0;
      size_t    first = 0;
      size_t    last  = 0;
      uint32_t  mergeOp      = 0;
      uint32_t  mergeBlock   = 0;
      uint32_t  continueBlock = 0;
    };


    struct SpvFunction {
      uint32_t  id = 0;
      uint32_t  resultType = 0;
      std::vector<uint32_t> params;
      std::vector<SpvBlock> blocks;
      std::unordered_map<uint32_t, size_t> blockIndex;
      std::vector<size_t> variables;
    };


    struct FlatPointer {
      uint32_t    slot      = 0;
      bool        push      = false;
      uint32_t    typeId    = 0;
      uint32_t    offset    = 0;
      std::string dynamic;
      uint32_t    matrixStride = 16;
      bool        rowMajor  = false;
    };


    struct FlowContext {
      uint32_t stop          = 0;
      uint32_t loopHeader    = 0;
      uint32_t loopMerge     = 0;
      uint32_t loopContinue  = 0;
      uint32_t switchMerge   = 0;
    };


    class Translator {

    public:

      Translator(const uint32_t* code, size_t wordCount, const GlslOptions& options, GlslShader& result)
      : m_code(code), m_wordCount(wordCount), m_options(options), m_result(result) {
        for (const auto& s : options.specValues)
          m_specValues[s.first] = s.second;
      }

      bool run() {
        if (m_wordCount < 5 || m_code[0] != spv::MagicNumber)
          return fail("Invalid SPIR-V header");

        if (!parse())
          return false;

        if (!analyze())
          return false;

        emit();
        return m_error.empty();
      }

      const std::string& error() const {
        return m_error;
      }

    private:

      const uint32_t*     m_code;
      size_t              m_wordCount;
      const GlslOptions&  m_options;
      GlslShader&         m_result;
      std::string         m_error;
      /// First fragment output, for alpha to coverage
      std::string         m_fragOut0;

      std::vector<SpvInstruction> m_insns;

      spv::ExecutionModel m_model = spv::ExecutionModelVertex;
      uint32_t            m_entryPoint = 0;
      std::vector<uint32_t> m_interface;
      uint32_t            m_localSize[3] = { 1, 1, 1 };
      std::vector<std::pair<uint32_t, uint32_t>> m_execModes;

      // User varyings that cross a stage boundary as vec4
      struct Varying {
        uint32_t    varId;
        uint32_t    typeId;
        uint32_t    length;
        std::string name;
        bool        defined;
      };

      std::vector<Varying>                          m_varyingIns;
      std::vector<Varying>                          m_varyingOuts;
      std::vector<Varying>                          m_xfbBitcasts;
      std::unordered_map<uint32_t, uint32_t>        m_inBlockVars;
      std::unordered_map<uint32_t, uint32_t>        m_inBuiltinArrays;
      std::unordered_map<uint32_t, uint32_t>        m_outBlockArrays;
      std::unordered_set<uint32_t>                  m_invocationIdVars;
      std::unordered_set<uint32_t>                  m_invocationIdValues;
      uint32_t            m_glslExt = 0;

      std::unordered_map<uint32_t, std::string>     m_names;
      std::unordered_map<uint64_t, SpvDecoration>   m_memberDecorations;
      std::unordered_map<uint32_t, SpvDecoration>   m_decorations;
      std::unordered_map<uint32_t, SpvType>         m_types;
      std::unordered_map<uint32_t, SpvConstant>     m_constants;
      std::unordered_map<uint32_t, uint32_t>        m_resultTypes;
      std::unordered_map<uint32_t, uint32_t>        m_specValues;

      std::vector<size_t>                           m_globalVars;
      std::vector<SpvFunction>                      m_functions;

      std::unordered_map<uint32_t, std::string>     m_exprs;
      std::unordered_map<uint32_t, FlatPointer>     m_flatPointers;
      std::unordered_map<uint32_t, size_t>          m_defIndex;
      std::unordered_map<uint32_t, uint32_t>        m_varSlots;
      std::unordered_set<uint32_t>                  m_flatVars;
      std::unordered_set<uint32_t>                  m_blockVars;
      std::unordered_map<uint32_t, std::string>     m_builtinMembers;
      std::unordered_set<uint32_t>                  m_emittedStructs;
      std::vector<std::pair<std::string, uint32_t>> m_outputInits;
      std::unordered_set<uint32_t>                  m_live;
      std::unordered_set<uint32_t>                  m_shadowVars;
      std::unordered_map<std::string, uint32_t>     m_samplerSlots;

      // D3D11 style separate images and samplers. GLSL only has
      // combined samplers, so each pair a shader uses becomes one.
      struct ImageVar { uint32_t slot; uint32_t typeId; };
      struct Combo { uint32_t imageVar; uint32_t samplerVar; bool shadow; };

      std::unordered_map<uint32_t, ImageVar>        m_imageVars;
      std::unordered_map<uint32_t, uint32_t>        m_samplerVars;
      std::unordered_map<uint32_t, uint32_t>        m_imageOf;
      std::unordered_map<uint32_t, uint32_t>        m_samplerOf;
      std::map<std::string, Combo>                  m_combos;
      std::map<std::string, uint32_t>               m_bareImages;

      struct TexelPointer {
        std::string image;
        std::string coord;
        uint32_t    imageType;
        std::string range;
        std::string check;
      };

      std::unordered_set<uint32_t>                  m_readImageVars;
      std::unordered_set<uint32_t>                  m_writtenImageVars;
      std::unordered_set<uint32_t>                  m_storageVars;
      std::unordered_map<uint32_t, TexelPointer>    m_texelPointers;
      std::unordered_set<std::string>               m_sizeUniforms;
      std::unordered_set<std::string>               m_bufferRanges;
      std::unordered_set<std::string>               m_bgraImages;
      bool                                          m_texelHelper = false;
      bool                                          m_texelHelperU = false;

      std::stringstream   m_decls;
      std::stringstream   m_body;
      uint32_t            m_indent = 1;
      uint32_t            m_tempCounter = 0;

      SpvFunction*        m_function = nullptr;

      std::unordered_set<std::string> m_extensions;

      bool hasGpuShader5() {
        return require("GL_ARB_gpu_shader5");
      }

      // Core in 4.30, an extension in Main mode before that
      bool require(const char* ext) {
        if (isLegacy())
          return false;

        if (m_options.dialect != GlslDialect::Glsl430)
          m_extensions.insert(ext);

        return true;
      }

      bool hasGlsl450() const {
        return false;
      }

      std::string dummyBuiltin(const std::string& what, const std::string& type) {
        // Builtins the driver lacks become plain variables, writes are dropped
        std::string name = "dxgl_unused_" + what;
        std::string base = type.substr(0, type.find('['));
        std::string suffix = type.find('[') != std::string::npos ? type.substr(type.find('[')) : "";

        if (m_dummies.insert(name).second)
          m_decls << base << " " << name << suffix << ";\n";

        return name;
      }

      std::unordered_set<std::string> m_dummies;

      bool isLegacy() const {
        return m_options.dialect == GlslDialect::Glsl120;
      }

      bool fail(const std::string& message) {
        if (m_error.empty())
          m_error = message;
        return false;
      }


      bool parse() {
        size_t pos = 5;

        while (pos < m_wordCount) {
          uint32_t word = m_code[pos];

          SpvInstruction insn;
          insn.op    = word & spv::OpCodeMask;
          insn.count = word >> spv::WordCountShift;
          insn.words = &m_code[pos];

          if (!insn.count || pos + insn.count > m_wordCount)
            return fail("Truncated SPIR-V instruction");

          m_insns.push_back(insn);
          pos += insn.count;
        }

        SpvFunction* function = nullptr;
        SpvBlock*    block    = nullptr;

        for (size_t i = 0; i < m_insns.size(); i++) {
          const SpvInstruction& ins = m_insns[i];

          if (hasResult(ins.op))
            m_defIndex[ins.arg(2)] = i;

          switch (ins.op) {
            case spv::OpExtInstImport:
              if (ins.str(2) == "GLSL.std.450")
                m_glslExt = ins.arg(1);
              break;

            case spv::OpEntryPoint: {
              m_model = spv::ExecutionModel(ins.arg(1));
              m_entryPoint = ins.arg(2);
              uint32_t first = 3 + ins.strWords(3);
              for (uint32_t j = first; j < ins.count; j++)
                m_interface.push_back(ins.arg(j));
            } break;

            case spv::OpExecutionMode:
              if (ins.arg(2) == spv::ExecutionModeLocalSize) {
                m_localSize[0] = ins.arg(3);
                m_localSize[1] = ins.arg(4);
                m_localSize[2] = ins.arg(5);
              } else {
                m_execModes.emplace_back(ins.arg(2), ins.count > 3 ? ins.arg(3) : 0u);
              }
              break;

            case spv::OpName:
              m_names[ins.arg(1)] = ins.str(2);
              break;

            case spv::OpDecorate:
              parseDecoration(m_decorations[ins.arg(1)], ins, 2);
              break;

            case spv::OpMemberDecorate:
              parseDecoration(m_memberDecorations[memberKey(ins.arg(1), ins.arg(2))], ins, 3);
              break;

            case spv::OpTypeVoid:
            case spv::OpTypeBool:
            case spv::OpTypeSampler: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::Op(ins.op);
            } break;

            case spv::OpTypeInt: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypeInt;
              t.width = ins.arg(2);
              t.sign = ins.arg(3) != 0;
            } break;

            case spv::OpTypeFloat: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypeFloat;
              t.width = ins.arg(2);
            } break;

            case spv::OpTypeVector:
            case spv::OpTypeMatrix: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::Op(ins.op);
              t.component = ins.arg(2);
              t.count = ins.arg(3);
            } break;

            case spv::OpTypeArray: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypeArray;
              t.component = ins.arg(2);
              t.lengthId = ins.arg(3);
            } break;

            case spv::OpTypeRuntimeArray: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypeRuntimeArray;
              t.component = ins.arg(2);
            } break;

            case spv::OpTypeStruct: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypeStruct;
              for (uint32_t j = 2; j < ins.count; j++)
                t.members.push_back(ins.arg(j));
            } break;

            case spv::OpTypePointer: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypePointer;
              t.storage = spv::StorageClass(ins.arg(2));
              t.component = ins.arg(3);
            } break;

            case spv::OpTypeFunction: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypeFunction;
              t.component = ins.arg(2);
            } break;

            case spv::OpTypeImage: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypeImage;
              t.component = ins.arg(2);
              t.dim = spv::Dim(ins.arg(3));
              t.depth = ins.arg(4) == 1;
              t.arrayed = ins.arg(5) != 0;
              t.ms = ins.arg(6) != 0;
              t.sampled = ins.arg(7);
              t.format = spv::ImageFormat(ins.arg(8));
            } break;

            case spv::OpTypeSampledImage: {
              SpvType& t = m_types[ins.arg(1)];
              t.op = spv::OpTypeSampledImage;
              t.component = ins.arg(2);
            } break;

            case spv::OpConstant:
            case spv::OpSpecConstant: {
              SpvConstant c;
              c.typeId = ins.arg(1);

              uint32_t value = ins.arg(3);
              uint32_t id = ins.arg(2);

              if (ins.op == spv::OpSpecConstant)
                value = getSpecValue(id, value);

              c.values.push_back(value);
              m_constants[id] = c;
              m_resultTypes[id] = c.typeId;
            } break;

            case spv::OpConstantTrue:
            case spv::OpConstantFalse:
            case spv::OpSpecConstantTrue:
            case spv::OpSpecConstantFalse: {
              SpvConstant c;
              c.typeId = ins.arg(1);
              uint32_t id = ins.arg(2);
              uint32_t value = (ins.op == spv::OpConstantTrue || ins.op == spv::OpSpecConstantTrue) ? 1u : 0u;

              if (ins.op == spv::OpSpecConstantTrue || ins.op == spv::OpSpecConstantFalse)
                value = getSpecValue(id, value) ? 1u : 0u;

              c.values.push_back(value);
              m_constants[id] = c;
              m_resultTypes[id] = c.typeId;
            } break;

            case spv::OpConstantComposite:
            case spv::OpSpecConstantComposite: {
              SpvConstant c;
              c.typeId = ins.arg(1);
              uint32_t id = ins.arg(2);

              for (uint32_t j = 3; j < ins.count; j++) {
                auto e = m_constants.find(ins.arg(j));

                if (e == m_constants.end())
                  return fail("Composite constant references unknown constant");

                c.values.insert(c.values.end(), e->second.values.begin(), e->second.values.end());
              }

              m_constants[id] = c;
              m_resultTypes[id] = c.typeId;
            } break;

            case spv::OpConstantNull: {
              SpvConstant c;
              c.typeId = ins.arg(1);
              c.values.resize(scalarCount(c.typeId), 0u);
              m_constants[ins.arg(2)] = c;
              m_resultTypes[ins.arg(2)] = c.typeId;
            } break;

            case spv::OpSpecConstantOp:
              if (!foldSpecConstantOp(ins))
                return false;
              break;

            case spv::OpVariable:
              m_resultTypes[ins.arg(2)] = ins.arg(1);

              if (function)
                function->variables.push_back(i);
              else
                m_globalVars.push_back(i);
              break;

            case spv::OpFunction:
              m_functions.emplace_back();
              function = &m_functions.back();
              function->id = ins.arg(2);
              function->resultType = ins.arg(1);
              m_resultTypes[ins.arg(2)] = ins.arg(1);
              break;

            case spv::OpFunctionParameter:
              if (function)
                function->params.push_back(ins.arg(2));
              m_resultTypes[ins.arg(2)] = ins.arg(1);
              break;

            case spv::OpFunctionEnd:
              function = nullptr;
              block = nullptr;
              break;

            case spv::OpLabel:
              if (!function)
                return fail("Label outside of function");

              function->blocks.emplace_back();
              block = &function->blocks.back();
              block->label = ins.arg(1);
              block->first = i + 1;
              function->blockIndex[block->label] = function->blocks.size() - 1;
              break;

            case spv::OpSelectionMerge:
              if (block) {
                block->mergeOp = spv::OpSelectionMerge;
                block->mergeBlock = ins.arg(1);
              }
              break;

            case spv::OpLoopMerge:
              if (block) {
                block->mergeOp = spv::OpLoopMerge;
                block->mergeBlock = ins.arg(1);
                block->continueBlock = ins.arg(2);
              }
              break;

            case spv::OpBranch:
            case spv::OpBranchConditional:
            case spv::OpSwitch:
            case spv::OpReturn:
            case spv::OpReturnValue:
            case spv::OpKill:
            case spv::OpUnreachable:
              if (block)
                block->last = i;
              break;

            default:
              if (function && hasResult(ins.op))
                m_resultTypes[ins.arg(2)] = ins.arg(1);
              break;
          }
        }

        if (!m_entryPoint)
          return fail("No entry point");

        return true;
      }


      static uint64_t memberKey(uint32_t id, uint32_t member) {
        return (uint64_t(id) << 32) | member;
      }


      void parseDecoration(SpvDecoration& d, const SpvInstruction& ins, uint32_t idx) {
        switch (spv::Decoration(ins.arg(idx))) {
          case spv::DecorationLocation:       d.location = int32_t(ins.arg(idx + 1)); break;
          case spv::DecorationBinding:        d.binding  = int32_t(ins.arg(idx + 1)); break;
          case spv::DecorationBuiltIn:        d.builtin  = int32_t(ins.arg(idx + 1)); break;
          case spv::DecorationSpecId:         d.specId   = int32_t(ins.arg(idx + 1)); break;
          case spv::DecorationOffset:         d.offset   = int32_t(ins.arg(idx + 1)); break;
          case spv::DecorationIndex:          d.index    = int32_t(ins.arg(idx + 1)); break;
          case spv::DecorationArrayStride:    d.arrayStride  = ins.arg(idx + 1); break;
          case spv::DecorationMatrixStride:   d.matrixStride = ins.arg(idx + 1); break;
          case spv::DecorationBlock:          d.block = true; break;
          case spv::DecorationBufferBlock:    d.bufferBlock = true; break;
          case spv::DecorationFlat:           d.flat = true; break;
          case spv::DecorationNoPerspective:  d.noperspective = true; break;
          case spv::DecorationCentroid:       d.centroid = true; break;
          case spv::DecorationInvariant:      d.invariant = true; break;
          case spv::DecorationRowMajor:       d.rowMajor = true; break;
          case spv::DecorationPatch:          d.patch = true; break;
          case spv::DecorationSample:         d.sample = true; break;
          case spv::DecorationXfbBuffer:      d.xfbBuffer = int32_t(ins.arg(idx + 1)); break;
          case spv::DecorationXfbStride:      d.xfbStride = int32_t(ins.arg(idx + 1)); break;
          case spv::DecorationStream:         d.stream = int32_t(ins.arg(idx + 1)); break;
          default: break;
        }
      }


      uint32_t getSpecValue(uint32_t id, uint32_t defaultValue) {
        auto d = m_decorations.find(id);

        if (d == m_decorations.end() || d->second.specId < 0)
          return defaultValue;

        auto v = m_specValues.find(uint32_t(d->second.specId));
        return v != m_specValues.end() ? v->second : defaultValue;
      }


      static bool hasResult(uint32_t op) {
        bool hasResult = false, hasType = false;
        spv::HasResultAndType(spv::Op(op), &hasResult, &hasType);
        return hasResult && hasType;
      }


      bool foldSpecConstantOp(const SpvInstruction& ins) {
        // Fake instruction without the opcode operand, so the
        // regular folding code handles it.
        uint32_t typeId = ins.arg(1);
        uint32_t id = ins.arg(2);
        uint32_t op = ins.arg(3);

        std::vector<uint32_t> words;
        words.push_back(0);
        words.push_back(typeId);
        words.push_back(id);

        for (uint32_t i = 4; i < ins.count; i++)
          words.push_back(ins.arg(i));

        words[0] = (uint32_t(words.size()) << spv::WordCountShift) | op;

        SpvInstruction fake;
        fake.op = op;
        fake.count = uint32_t(words.size());
        fake.words = words.data();

        m_resultTypes[id] = typeId;

        SpvConstant result;

        if (!tryFold(fake, result))
          return fail(str("Cannot fold spec constant op ", op));

        m_constants[id] = result;
        return true;
      }


      const SpvType& type(uint32_t id) const {
        static const SpvType empty;
        auto t = m_types.find(id);
        return t != m_types.end() ? t->second : empty;
      }

      uint32_t resultType(uint32_t id) const {
        auto t = m_resultTypes.find(id);
        return t != m_resultTypes.end() ? t->second : 0u;
      }

      uint32_t scalarType(uint32_t typeId) const {
        const SpvType& t = type(typeId);

        if (t.op == spv::OpTypeVector || t.op == spv::OpTypeMatrix || t.op == spv::OpTypeArray)
          return scalarType(t.component);

        return typeId;
      }

      uint32_t componentCount(uint32_t typeId) const {
        const SpvType& t = type(typeId);
        return t.op == spv::OpTypeVector ? t.count : 1u;
      }

      uint32_t scalarCount(uint32_t typeId) const {
        const SpvType& t = type(typeId);

        switch (t.op) {
          case spv::OpTypeVector:
            return t.count;

          case spv::OpTypeMatrix:
            return t.count * scalarCount(t.component);

          case spv::OpTypeArray:
            return arrayLength(typeId) * scalarCount(t.component);

          case spv::OpTypeStruct: {
            uint32_t count = 0;
            for (uint32_t m : t.members)
              count += scalarCount(m);
            return count;
          }

          default:
            return 1;
        }
      }

      uint32_t arrayLength(uint32_t typeId) const {
        const SpvType& t = type(typeId);
        auto c = m_constants.find(t.lengthId);
        return c != m_constants.end() && !c->second.values.empty() ? c->second.values[0] : 0u;
      }

      bool isFloat(uint32_t typeId) const { return type(scalarType(typeId)).op == spv::OpTypeFloat; }
      bool isInt(uint32_t typeId) const { return type(scalarType(typeId)).op == spv::OpTypeInt; }
      bool isBool(uint32_t typeId) const { return type(scalarType(typeId)).op == spv::OpTypeBool; }
      bool isSigned(uint32_t typeId) const { return type(scalarType(typeId)).sign; }

      bool isUnsigned(uint32_t typeId) const {
        const SpvType& t = type(scalarType(typeId));
        return t.op == spv::OpTypeInt && !t.sign;
      }

      std::string typeName(uint32_t typeId) {
        const SpvType& t = type(typeId);

        switch (t.op) {
          case spv::OpTypeVoid:  return "void";
          case spv::OpTypeBool:  return "bool";
          case spv::OpTypeFloat: return "float";

          case spv::OpTypeInt:
            return (t.sign || isLegacy()) ? "int" : "uint";

          case spv::OpTypeVector: {
            const SpvType& c = type(t.component);
            std::string prefix = "";

            if (c.op == spv::OpTypeBool)
              prefix = "b";
            else if (c.op == spv::OpTypeInt)
              prefix = (c.sign || isLegacy()) ? "i" : "u";

            return prefix + "vec" + std::to_string(t.count);
          }

          case spv::OpTypeMatrix: {
            uint32_t rows = type(t.component).count;
            if (rows == t.count)
              return "mat" + std::to_string(t.count);
            return "mat" + std::to_string(t.count) + "x" + std::to_string(rows);
          }

          case spv::OpTypeStruct:
            emitStruct(typeId);
            return "S" + std::to_string(typeId);

          case spv::OpTypeImage:
          case spv::OpTypeSampledImage:
            return samplerTypeName(typeId);

          case spv::OpTypePointer:
            return typeName(t.component);

          default:
            fail(str("Unsupported type ", uint32_t(t.op)));
            return "float";
        }
      }

      std::string arraySuffix(uint32_t typeId) {
        std::string suffix;
        const SpvType* t = &type(typeId);

        while (t->op == spv::OpTypeArray) {
          if (!suffix.empty())
            require("GL_ARB_arrays_of_arrays");

          suffix += "[" + std::to_string(arrayLength(typeId)) + "]";
          typeId = t->component;
          t = &type(typeId);
        }

        return suffix;
      }

      uint32_t baseType(uint32_t typeId) {
        while (type(typeId).op == spv::OpTypeArray || type(typeId).op == spv::OpTypeRuntimeArray)
          typeId = type(typeId).component;
        return typeId;
      }

      std::string samplerTypeName(uint32_t typeId) {
        const SpvType* t = &type(typeId);

        if (t->op == spv::OpTypeSampledImage)
          t = &type(t->component);

        std::string prefix = "";
        const SpvType& sampled = type(t->component);

        if (sampled.op == spv::OpTypeInt)
          prefix = sampled.sign ? "i" : "u";

        bool storage = t->sampled == 2;
        std::string base = storage ? "image" : "sampler";

        switch (t->dim) {
          case spv::Dim1D:     base += "2D"; break;
          case spv::Dim2D:     base += t->ms ? "2DMS" : "2D"; break;
          case spv::Dim3D:     base += "3D"; break;
          case spv::DimCube:   base += "Cube"; break;
          case spv::DimBuffer: base += "Buffer"; break;
          default:             base += "2D"; break;
        }

        if (t->arrayed)
          base += "Array";

        if (storage)
          require("GL_ARB_shader_image_load_store");

        if (t->dim == spv::DimCube && t->arrayed)
          require("GL_ARB_texture_cube_map_array");

        // No cube shadow samplers in GLSL 1.20. DXSO declares every
        // variant anyway, the dead ones are gone after folding.
        bool cubeShadowLegacy = isLegacy() && t->dim == spv::DimCube;

        if (t->depth && !storage && !cubeShadowLegacy)
          base += "Shadow";

        return prefix + base;
      }

      void emitStruct(uint32_t typeId) {
        if (m_emittedStructs.count(typeId))
          return;

        m_emittedStructs.insert(typeId);
        const SpvType& t = type(typeId);

        std::stringstream s;
        s << "struct S" << typeId << " {\n";

        for (uint32_t i = 0; i < t.members.size(); i++) {
          uint32_t member = t.members[i];
          std::string name = typeName(baseType(member));
          s << "  " << name << " m" << i << arraySuffix(member) << ";\n";
        }

        s << "};\n";
        m_decls << s.str();
      }


      static std::string floatLiteral(uint32_t bits, bool legacy) {
        float f;
        std::memcpy(&f, &bits, sizeof(f));

        if (std::isinf(f)) {
          if (legacy)
            return f > 0.0f ? "3.402823466e+38" : "-3.402823466e+38";
          return f > 0.0f ? "uintBitsToFloat(0x7f800000u)" : "uintBitsToFloat(0xff800000u)";
        }

        // NaN payloads and denormals carry integer values in DXBC
        // shaders, -1 or 1 stored in a float register, so keep their
        // exact bits. Compilers may flush denormal literals to zero.
        bool denormal = !(bits & 0x7f800000u) && (bits & 0x007fffffu);

        if (std::isnan(f) || denormal) {
          if (legacy)
            return "0.0";

          char hex[32];
          std::snprintf(hex, sizeof(hex), "uintBitsToFloat(0x%08xu)", bits);
          return hex;
        }

        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.9g", f);
        std::string result = buffer;

        if (result.find_first_of(".eE") == std::string::npos)
          result += ".0";

        return result;
      }

      std::string scalarLiteral(uint32_t typeId, uint32_t bits) {
        const SpvType& t = type(scalarType(typeId));

        switch (t.op) {
          case spv::OpTypeBool:
            return bits ? "true" : "false";

          case spv::OpTypeFloat:
            return floatLiteral(bits, isLegacy());

          case spv::OpTypeInt:
            if (t.sign || isLegacy()) {
              int32_t value = int32_t(bits);

              // INT_MIN has no literal form.
              if (value == INT32_MIN)
                return "(-2147483647 - 1)";

              return std::to_string(value);
            }

            return std::to_string(bits) + "u";

          default:
            return "0";
        }
      }

      std::string constantExpr(uint32_t typeId, const uint32_t* values) {
        const SpvType& t = type(typeId);

        switch (t.op) {
          case spv::OpTypeVector: {
            std::string r = typeName(typeId) + "(";
            for (uint32_t i = 0; i < t.count; i++) {
              if (i) r += ", ";
              r += scalarLiteral(t.component, values[i]);
            }
            return r + ")";
          }

          case spv::OpTypeMatrix:
          case spv::OpTypeArray:
          case spv::OpTypeStruct: {
            std::string r = typeName(baseType(typeId));
            if (t.op == spv::OpTypeArray)
              r += arraySuffix(typeId);
            r += "(";

            uint32_t offset = 0;
            uint32_t count = t.op == spv::OpTypeStruct ? uint32_t(t.members.size())
              : (t.op == spv::OpTypeMatrix ? t.count : arrayLength(typeId));

            for (uint32_t i = 0; i < count; i++) {
              uint32_t memberType = t.op == spv::OpTypeStruct ? t.members[i] : t.component;
              if (i) r += ", ";
              r += constantExpr(memberType, values + offset);
              offset += scalarCount(memberType);
            }

            return r + ")";
          }

          default:
            return scalarLiteral(typeId, values[0]);
        }
      }

      bool isConstant(uint32_t id) const {
        return m_constants.find(id) != m_constants.end();
      }

      const SpvConstant* constant(uint32_t id) const {
        auto c = m_constants.find(id);
        return c != m_constants.end() ? &c->second : nullptr;
      }


      static float asFloat(uint32_t bits) {
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
      }

      static uint32_t asBits(float f) {
        uint32_t bits;
        std::memcpy(&bits, &f, sizeof(bits));
        return bits;
      }

      bool tryFold(const SpvInstruction& ins, SpvConstant& result) {
        uint32_t typeId = ins.arg(1);
        result.typeId = typeId;

        auto operand = [this, &ins] (uint32_t idx) -> const SpvConstant* {
          return constant(ins.arg(idx));
        };

        uint32_t n = scalarCount(typeId);

        auto unary = [&] (auto fn) -> bool {
          const SpvConstant* a = operand(3);
          if (!a || a->values.size() < n) return false;
          result.values.resize(n);
          for (uint32_t i = 0; i < n; i++)
            result.values[i] = fn(a->values[i]);
          return true;
        };

        auto binary = [&] (auto fn) -> bool {
          const SpvConstant* a = operand(3);
          const SpvConstant* b = operand(4);
          if (!a || !b) return false;
          uint32_t na = uint32_t(a->values.size());
          uint32_t nb = uint32_t(b->values.size());
          result.values.resize(n);
          for (uint32_t i = 0; i < n; i++)
            result.values[i] = fn(a->values[na == 1 ? 0 : i], b->values[nb == 1 ? 0 : i]);
          return true;
        };

        switch (ins.op) {
          case spv::OpIAdd:   return binary([] (uint32_t a, uint32_t b) { return a + b; });
          case spv::OpISub:   return binary([] (uint32_t a, uint32_t b) { return a - b; });
          case spv::OpIMul:   return binary([] (uint32_t a, uint32_t b) { return a * b; });
          case spv::OpUDiv:   return binary([] (uint32_t a, uint32_t b) { return b ? a / b : 0u; });
          case spv::OpSDiv:   return binary([] (uint32_t a, uint32_t b) { return b ? uint32_t(int32_t(a) / int32_t(b)) : 0u; });
          case spv::OpUMod:   return binary([] (uint32_t a, uint32_t b) { return b ? a % b : 0u; });
          case spv::OpSRem:   return binary([] (uint32_t a, uint32_t b) { return b ? uint32_t(int32_t(a) % int32_t(b)) : 0u; });
          case spv::OpSNegate: return unary([] (uint32_t a) { return uint32_t(-int32_t(a)); });
          case spv::OpNot:    return unary([] (uint32_t a) { return ~a; });
          case spv::OpBitwiseAnd: return binary([] (uint32_t a, uint32_t b) { return a & b; });
          case spv::OpBitwiseOr:  return binary([] (uint32_t a, uint32_t b) { return a | b; });
          case spv::OpBitwiseXor: return binary([] (uint32_t a, uint32_t b) { return a ^ b; });
          case spv::OpShiftLeftLogical:     return binary([] (uint32_t a, uint32_t b) { return b < 32 ? a << b : 0u; });
          case spv::OpShiftRightLogical:    return binary([] (uint32_t a, uint32_t b) { return b < 32 ? a >> b : 0u; });
          case spv::OpShiftRightArithmetic: return binary([] (uint32_t a, uint32_t b) { return uint32_t(int32_t(a) >> std::min(b, 31u)); });
          case spv::OpLogicalAnd:      return binary([] (uint32_t a, uint32_t b) { return uint32_t(a && b); });
          case spv::OpLogicalOr:       return binary([] (uint32_t a, uint32_t b) { return uint32_t(a || b); });
          case spv::OpLogicalEqual:    return binary([] (uint32_t a, uint32_t b) { return uint32_t(!a == !b); });
          case spv::OpLogicalNotEqual: return binary([] (uint32_t a, uint32_t b) { return uint32_t(!a != !b); });
          case spv::OpLogicalNot:      return unary([] (uint32_t a) { return uint32_t(!a); });
          case spv::OpIEqual:          return binary([] (uint32_t a, uint32_t b) { return uint32_t(a == b); });
          case spv::OpINotEqual:       return binary([] (uint32_t a, uint32_t b) { return uint32_t(a != b); });
          case spv::OpULessThan:       return binary([] (uint32_t a, uint32_t b) { return uint32_t(a < b); });
          case spv::OpULessThanEqual:  return binary([] (uint32_t a, uint32_t b) { return uint32_t(a <= b); });
          case spv::OpUGreaterThan:    return binary([] (uint32_t a, uint32_t b) { return uint32_t(a > b); });
          case spv::OpUGreaterThanEqual: return binary([] (uint32_t a, uint32_t b) { return uint32_t(a >= b); });
          case spv::OpSLessThan:       return binary([] (uint32_t a, uint32_t b) { return uint32_t(int32_t(a) < int32_t(b)); });
          case spv::OpSLessThanEqual:  return binary([] (uint32_t a, uint32_t b) { return uint32_t(int32_t(a) <= int32_t(b)); });
          case spv::OpSGreaterThan:    return binary([] (uint32_t a, uint32_t b) { return uint32_t(int32_t(a) > int32_t(b)); });
          case spv::OpSGreaterThanEqual: return binary([] (uint32_t a, uint32_t b) { return uint32_t(int32_t(a) >= int32_t(b)); });
          case spv::OpFOrdEqual:       return binary([] (uint32_t a, uint32_t b) { return uint32_t(asFloat(a) == asFloat(b)); });
          case spv::OpFOrdLessThan:    return binary([] (uint32_t a, uint32_t b) { return uint32_t(asFloat(a) < asFloat(b)); });
          case spv::OpFOrdGreaterThan: return binary([] (uint32_t a, uint32_t b) { return uint32_t(asFloat(a) > asFloat(b)); });
          case spv::OpConvertSToF:     return unary([] (uint32_t a) { return asBits(float(int32_t(a))); });
          case spv::OpConvertUToF:     return unary([] (uint32_t a) { return asBits(float(a)); });
          case spv::OpConvertFToS:     return unary([] (uint32_t a) { return uint32_t(int32_t(asFloat(a))); });
          case spv::OpConvertFToU:     return unary([] (uint32_t a) { return uint32_t(asFloat(a)); });
          case spv::OpBitcast:
          case spv::OpCopyObject:      return unary([] (uint32_t a) { return a; });

          case spv::OpFNegate:
            return unary([] (uint32_t a) { return a ^ 0x80000000u; });

          case spv::OpBitFieldUExtract: {
            const SpvConstant* base = operand(3);
            const SpvConstant* offset = operand(4);
            const SpvConstant* count = operand(5);
            if (!base || !offset || !count) return false;
            result.values.resize(n);
            for (uint32_t i = 0; i < n; i++) {
              uint32_t o = offset->values[0], c = count->values[0];
              uint32_t v = o < 32 ? base->values[i] >> o : 0u;
              result.values[i] = c >= 32 ? v : (v & ((1u << c) - 1u));
            }
            return true;
          }

          case spv::OpSelect: {
            const SpvConstant* cond = operand(3);
            if (!cond) return false;
            const SpvConstant* a = operand(4);
            const SpvConstant* b = operand(5);
            if (!a || !b) return false;
            result.values.resize(n);
            for (uint32_t i = 0; i < n; i++) {
              uint32_t c = cond->values[cond->values.size() == 1 ? 0 : i];
              result.values[i] = c ? a->values[i] : b->values[i];
            }
            return true;
          }

          case spv::OpCompositeConstruct: {
            for (uint32_t i = 3; i < ins.count; i++) {
              const SpvConstant* c = constant(ins.arg(i));
              if (!c) return false;
              result.values.insert(result.values.end(), c->values.begin(), c->values.end());
            }
            return result.values.size() == n;
          }

          case spv::OpCompositeExtract: {
            const SpvConstant* c = operand(3);
            if (!c) return false;
            uint32_t typeOfComposite = c->typeId;
            uint32_t offset = 0;
            for (uint32_t i = 4; i < ins.count; i++) {
              uint32_t idx = ins.arg(i);
              const SpvType& t = type(typeOfComposite);
              if (t.op == spv::OpTypeStruct) {
                for (uint32_t m = 0; m < idx; m++)
                  offset += scalarCount(t.members[m]);
                typeOfComposite = t.members[idx];
              } else {
                offset += idx * scalarCount(t.component);
                typeOfComposite = t.component;
              }
            }
            result.values.assign(c->values.begin() + offset, c->values.begin() + offset + n);
            return true;
          }

          case spv::OpVectorShuffle: {
            const SpvConstant* a = operand(3);
            const SpvConstant* b = operand(4);
            if (!a || !b) return false;
            uint32_t na = uint32_t(a->values.size());
            for (uint32_t i = 5; i < ins.count; i++) {
              uint32_t idx = ins.arg(i);
              if (idx == 0xFFFFFFFFu) result.values.push_back(0);
              else result.values.push_back(idx < na ? a->values[idx] : b->values[idx - na]);
            }
            return true;
          }

          default:
            return false;
        }
      }


      void findShadowSamplers() {
        std::unordered_map<uint32_t, const SpvInstruction*> defs;

        for (const auto& ins : m_insns) {
          if (hasResult(ins.op))
            defs[ins.arg(2)] = &ins;
        }

        for (const auto& ins : m_insns) {
          bool dref = ins.op == spv::OpImageSampleDrefImplicitLod
                   || ins.op == spv::OpImageSampleDrefExplicitLod
                   || ins.op == spv::OpImageSampleProjDrefImplicitLod
                   || ins.op == spv::OpImageSampleProjDrefExplicitLod
                   || ins.op == spv::OpImageDrefGather;

          if (!dref)
            continue;

          uint32_t value = ins.arg(3);

          for (uint32_t depth = 0; depth < 8; depth++) {
            auto d = defs.find(value);

            if (d == defs.end()) {
              m_shadowVars.insert(value);
              break;
            }

            const SpvInstruction* def = d->second;

            if (def->op == spv::OpLoad || def->op == spv::OpSampledImage || def->op == spv::OpCopyObject) {
              value = def->arg(3);
            } else if (def->op == spv::OpAccessChain || def->op == spv::OpInBoundsAccessChain) {
              value = def->arg(3);
            } else if (def->op == spv::OpVariable) {
              m_shadowVars.insert(value);
              break;
            } else {
              break;
            }
          }
        }
      }


      void findStorageImageUsage() {
        std::unordered_map<uint32_t, uint32_t> loads;

        for (const auto& ins : m_insns) {
          if (ins.op == spv::OpLoad || ins.op == spv::OpCopyObject)
            loads[ins.arg(2)] = loads.count(ins.arg(3)) ? loads[ins.arg(3)] : ins.arg(3);
        }

        auto varOf = [&] (uint32_t id) {
          auto l = loads.find(id);
          return l != loads.end() ? l->second : id;
        };

        for (const auto& ins : m_insns) {
          switch (ins.op) {
            case spv::OpImageRead:
              m_readImageVars.insert(varOf(ins.arg(3)));
              break;

            case spv::OpImageWrite:
              m_writtenImageVars.insert(varOf(ins.arg(1)));
              break;

            case spv::OpImageTexelPointer:
              m_readImageVars.insert(ins.arg(3));
              m_writtenImageVars.insert(ins.arg(3));
              break;

            default:
              break;
          }
        }
      }


      bool analyze() {
        findShadowSamplers();
        findStorageImageUsage();

        // Buffers and push constants are flattened into uniform arrays
        // in Legacy mode. Storage buffers and blocks std140 cannot
        // reproduce get flattened everywhere.
        for (size_t idx : m_globalVars) {
          const SpvInstruction& ins = m_insns[idx];
          uint32_t id = ins.arg(2);
          spv::StorageClass storage = spv::StorageClass(ins.arg(3));
          uint32_t pointee = type(ins.arg(1)).component;

          if (storage == spv::StorageClassPushConstant) {
            m_flatVars.insert(id);
          } else if (storage == spv::StorageClassUniform || storage == spv::StorageClassStorageBuffer) {
            const SpvDecoration& decor = m_decorations[baseType(pointee)];
            bool ssbo = storage == spv::StorageClassStorageBuffer || decor.bufferBlock;

            if (ssbo && m_options.storageBuffers && hasGpuShader5())
              m_storageVars.insert(id);
            else if (isLegacy() || ssbo || !isStd140Compatible(baseType(pointee)))
              m_flatVars.insert(id);
            else
              m_blockVars.insert(id);
          }
        }

        return true;
      }


      uint32_t std140Alignment(uint32_t typeId) {
        const SpvType& t = type(typeId);

        switch (t.op) {
          case spv::OpTypeVector:
            return t.count == 2 ? 8u : 16u;

          case spv::OpTypeArray:
          case spv::OpTypeRuntimeArray:
          case spv::OpTypeMatrix:
          case spv::OpTypeStruct:
            return 16u;

          default:
            return 4u;
        }
      }


      bool isStd140Compatible(uint32_t structId) {
        const SpvType& t = type(structId);

        if (t.op != spv::OpTypeStruct)
          return false;

        for (uint32_t i = 0; i < t.members.size(); i++) {
          const SpvDecoration& d = m_memberDecorations[memberKey(structId, i)];
          uint32_t member = t.members[i];
          const SpvType& m = type(member);

          if (d.offset < 0 || uint32_t(d.offset) % std140Alignment(member))
            return false;

          if (m.op == spv::OpTypeArray || m.op == spv::OpTypeRuntimeArray) {
            uint32_t stride = m_decorations[member].arrayStride;
            const SpvType& e = type(m.component);

            if (stride % 16 || e.op == spv::OpTypeStruct)
              return false;

            if (e.op != spv::OpTypeVector && e.op != spv::OpTypeMatrix && stride != 16)
              return false;
          }

          if (m.op == spv::OpTypeStruct)
            return false;

          if (m.op == spv::OpTypeMatrix && (d.matrixStride != 16 || d.rowMajor))
            return false;
        }

        uint32_t expected = 0;

        for (uint32_t i = 0; i < t.members.size(); i++) {
          const SpvDecoration& d = m_memberDecorations[memberKey(structId, i)];
          uint32_t member = t.members[i];
          uint32_t alignment = std140Alignment(member);

          expected = (expected + alignment - 1) & ~(alignment - 1);

          if (uint32_t(d.offset) != expected)
            return false;

          const SpvType& m = type(member);

          if (m.op == spv::OpTypeArray)
            expected += arrayLength(member) * m_decorations[member].arrayStride;
          else if (m.op == spv::OpTypeRuntimeArray)
            expected = ~0u;
          else if (m.op == spv::OpTypeMatrix)
            expected += 16 * m.count;
          else
            expected += 4 * componentCount(member);
        }

        return true;
      }


      uint32_t blockSize(uint32_t structId) {
        const SpvType& t = type(structId);
        uint32_t size = 0;

        for (uint32_t i = 0; i < t.members.size(); i++) {
          const SpvDecoration& d = m_memberDecorations[memberKey(structId, i)];
          uint32_t member = t.members[i];
          const SpvType& m = type(member);
          uint32_t end = uint32_t(std::max(d.offset, 0));

          if (m.op == spv::OpTypeArray)
            end += arrayLength(member) * m_decorations[member].arrayStride;
          else if (m.op == spv::OpTypeRuntimeArray)
            end = std::max(end, m_options.maxUniformBlockSize);
          else if (m.op == spv::OpTypeMatrix)
            end += 16 * m.count;
          else
            end += 4 * scalarCount(member);

          size = std::max(size, end);
        }

        return size;
      }


      std::string id(uint32_t id) {
        return "_" + std::to_string(id);
      }

      std::string expr(uint32_t valueId) {
        auto c = m_constants.find(valueId);

        if (c != m_constants.end())
          return constantExpr(c->second.typeId, c->second.values.data());

        auto e = m_exprs.find(valueId);

        if (e != m_exprs.end())
          return e->second;

        return id(valueId);
      }

      template<typename... Args>
      static std::string str(const Args&... args) {
        std::stringstream s;
        ((s << args), ...);
        return s.str();
      }

      void line(const std::string& text) {
        for (uint32_t i = 0; i < m_indent; i++)
          m_body << "  ";
        m_body << text << "\n";
      }

      void emit() {
        std::stringstream header;

        switch (m_options.dialect) {
          case GlslDialect::Glsl120:
            header << "#version 120\n";
            header << "#extension GL_ARB_shader_texture_lod : enable\n";
            break;

          case GlslDialect::Glsl330:
            header << "#version 330\n";
            break;

          case GlslDialect::Glsl430:
            header << "#version 430\n";
            break;
        }

        switch (m_model) {
          case spv::ExecutionModelVertex:                 m_result.stage = GL_VERTEX_SHADER;          break;
          case spv::ExecutionModelFragment:               m_result.stage = GL_FRAGMENT_SHADER;        break;
          case spv::ExecutionModelGLCompute:              m_result.stage = GL_COMPUTE_SHADER;         break;
          case spv::ExecutionModelGeometry:               m_result.stage = GL_GEOMETRY_SHADER;        break;
          case spv::ExecutionModelTessellationControl:    m_result.stage = GL_TESS_CONTROL_SHADER;    break;
          case spv::ExecutionModelTessellationEvaluation: m_result.stage = GL_TESS_EVALUATION_SHADER; break;
          default: fail("Unsupported execution model"); return;
        }

        std::stringstream layouts;
        emitStageLayouts(layouts);

        emitGlobals();

        for (auto& f : m_functions) {
          if (f.id != m_entryPoint)
            emitFunction(f);
        }

        for (auto& f : m_functions) {
          if (f.id == m_entryPoint)
            emitFunction(f);
        }

        emitMain();
        declareSeparateImages();

        bool bindless = useBindlessSamplers();

        for (const auto& ext : m_extensions)
          header << "#extension " << ext << " : enable\n";

        // Extensions have to come before any declaration
        if (m_model == spv::ExecutionModelGLCompute) {
          header << "layout(local_size_x = " << m_localSize[0]
                 << ", local_size_y = " << m_localSize[1]
                 << ", local_size_z = " << m_localSize[2] << ") in;\n";
        }

        header << layouts.str();

        if (m_result.usesDrawParams)
          m_decls << "uniform ivec4 dxgl_draw_params;\n";

        std::string decls = m_decls.str();

        if (bindless)
          markBindlessSamplers(decls);

        std::stringstream source;
        source << header.str() << decls << m_body.str();
        m_result.source = source.str();
      }


      bool useBindlessSamplers() {
        uint32_t units = 0;

        for (const auto& res : m_result.resources) {
          if (res.kind == GlslResourceKind::Sampler || res.kind == GlslResourceKind::TexelBuffer)
            units += 1;
        }

        m_result.samplerUnits = units;

        if (units <= m_options.maxSamplers || !m_options.bindlessTextures)
          return false;

        // Buffer textures stay on units, GL does not let a texture
        // with a handle point at another buffer
        for (auto& res : m_result.resources) {
          if (res.kind == GlslResourceKind::Sampler) {
            res.bindless = true;
            units -= 1;
          }
        }

        m_result.samplerUnits = units;
        m_extensions.insert("GL_ARB_bindless_texture");
        return true;
      }


      void markBindlessSamplers(std::string& decls) {
        for (const auto& res : m_result.resources) {
          if (!res.bindless)
            continue;

          // Declarations are "uniform <type> <name>;" or with an array size
          for (const char* end : { ";", "[" }) {
            size_t pos = decls.find(" " + res.name + end);

            if (pos == std::string::npos)
              continue;

            size_t start = decls.rfind('\n', pos);
            start = start == std::string::npos ? 0 : start + 1;

            if (decls.compare(start, 8, "uniform ") == 0)
              decls.insert(start, "layout(bindless_sampler) ");

            break;
          }
        }
      }


      std::string builtinName(uint32_t builtin, bool input = false) {
        switch (spv::BuiltIn(builtin)) {
          case spv::BuiltInPosition:
            return "gl_Position";

          case spv::BuiltInSampleMask:
            require(input ? "GL_ARB_gpu_shader5" : "GL_ARB_sample_shading");
            return input ? "gl_SampleMaskIn" : "gl_SampleMask";

          case spv::BuiltInPrimitiveId:
            return input && m_model == spv::ExecutionModelGeometry ? "gl_PrimitiveIDIn" : "gl_PrimitiveID";

          case spv::BuiltInBaseVertex:
            // Vulkan gives the first vertex of non-indexed draws here, while
            // gl_BaseVertexARB is zero for them. The uniform holds the right
            // value for direct draws, indexed indirect draws use the builtin.
            m_result.usesDrawParams = true;

            if (m_options.drawParameters) {
              m_extensions.insert("GL_ARB_shader_draw_parameters");
              return "(dxgl_draw_params.y != 0 ? gl_BaseVertexARB : dxgl_draw_params.x)";
            }

            return "dxgl_draw_params.x";

          case spv::BuiltInBaseInstance:
            // gl_InstanceID never includes the base instance
            return "0";

          case spv::BuiltInLayer:
          case spv::BuiltInViewportIndex: {
            bool layer = builtin == spv::BuiltInLayer;
            bool core = input ? m_model == spv::ExecutionModelFragment
                              : m_model == spv::ExecutionModelGeometry;

            if (!core) {
              if (!m_options.viewportLayerArray)
                return dummyBuiltin(layer ? "layer" : "viewport", "int");

              m_extensions.insert("GL_ARB_shader_viewport_layer_array");
            } else if (input) {
              require("GL_ARB_fragment_layer_viewport");
            }

            if (!layer)
              require("GL_ARB_viewport_array");

            return layer ? "gl_Layer" : "gl_ViewportIndex";
          }

          case spv::BuiltInCullDistance:
            if (!m_options.cullDistance)
              return dummyBuiltin("cull", "float[8]");

            if (!hasGlsl450())
              m_extensions.insert("GL_ARB_cull_distance");

            return "gl_CullDistance";

          case spv::BuiltInFragStencilRefEXT:
            if (!m_options.stencilExport)
              return dummyBuiltin("stencil_ref", "int");

            m_extensions.insert("GL_ARB_shader_stencil_export");
            return "gl_FragStencilRefARB";

          case spv::BuiltInHelperInvocation:
            return hasGlsl450() ? "gl_HelperInvocation" : "false";

          case spv::BuiltInInvocationId:
            if (m_model == spv::ExecutionModelGeometry)
              require("GL_ARB_gpu_shader5");
            return "gl_InvocationID";

          case spv::BuiltInSamplePosition:
            require("GL_ARB_sample_shading");
            return "gl_SamplePosition";
          case spv::BuiltInNumWorkgroups: return "gl_NumWorkGroups";
          case spv::BuiltInTessLevelOuter: return "gl_TessLevelOuter";
          case spv::BuiltInTessLevelInner: return "gl_TessLevelInner";
          case spv::BuiltInTessCoord:     return "gl_TessCoord";
          case spv::BuiltInPatchVertices: return "gl_PatchVerticesIn";
          case spv::BuiltInPointSize:     return "gl_PointSize";
          case spv::BuiltInClipDistance:  return "gl_ClipDistance";
          case spv::BuiltInFragCoord:     return "gl_FragCoord";
          case spv::BuiltInFrontFacing:   return "gl_FrontFacing";
          case spv::BuiltInFragDepth:     return "gl_FragDepth";
          case spv::BuiltInPointCoord:    return "gl_PointCoord";
          case spv::BuiltInVertexIndex:   return "gl_VertexID";
          case spv::BuiltInInstanceIndex: return "gl_InstanceID";
          case spv::BuiltInGlobalInvocationId:  return "gl_GlobalInvocationID";
          case spv::BuiltInLocalInvocationId:   return "gl_LocalInvocationID";
          case spv::BuiltInWorkgroupId:         return "gl_WorkGroupID";
          case spv::BuiltInLocalInvocationIndex: return "gl_LocalInvocationIndex";
          case spv::BuiltInSampleId:
            require("GL_ARB_sample_shading");
            return "gl_SampleID";
          default:
            fail(str("Unsupported builtin ", builtin));
            return "gl_Position";
        }
      }


      std::string legacyFlatColor(uint32_t location, bool input) {
        // Without flat qualifiers, glShadeModel still flattens the
        // built-in colors, which D3D9 flat shading is limited to
        if (!isLegacy() || m_options.gpuShader4 || location >= 32)
          return std::string();

        uint32_t mask = 0;

        if (m_model == spv::ExecutionModelFragment) {
          for (uint32_t var : m_interface) {
            auto d = m_decorations.find(var);

            if (d != m_decorations.end() && d->second.flat && d->second.location >= 0 && d->second.location < 32
             && type(resultType(var)).storage == spv::StorageClassInput)
              mask |= 1u << d->second.location;
          }
        } else if (m_options.lastStage) {
          for (uint32_t i = 0; i < 32; i++) {
            if (m_options.outputInterpolation[i] & GlslInterpolationFlat)
              mask |= 1u << i;
          }
        }

        if (!(mask & (1u << location)))
          return std::string();

        uint32_t rank = bit::popcnt(mask & ((1u << location) - 1u));

        if (rank >= 2)
          return std::string();

        m_result.flatColors = true;

        if (input)
          return rank ? "gl_SecondaryColor" : "gl_Color";

        return rank ? "gl_FrontSecondaryColor" : "gl_FrontColor";
      }


      static std::string interpolationQualifiers(uint8_t bits) {
        std::string q;
        if (bits & GlslInterpolationFlat)          q += "flat ";
        if (bits & GlslInterpolationNoPerspective) q += "noperspective ";
        if (bits & GlslInterpolationCentroid)      q += "centroid ";
        if (bits & GlslInterpolationSample)        q += "sample ";
        return q;
      }


      static uint8_t interpolationBits(const SpvDecoration& d) {
        uint8_t bits = 0;
        if (d.flat)          bits |= GlslInterpolationFlat;
        if (d.noperspective) bits |= GlslInterpolationNoPerspective;
        if (d.centroid)      bits |= GlslInterpolationCentroid;
        if (d.sample)        bits |= GlslInterpolationSample;
        return bits;
      }


      std::string qualifiers(const SpvDecoration& d, bool input, uint32_t location) {
        // Interpolation qualifiers need GLSL 1.30. They only go on fragment
        // inputs and the outputs that feed them, which have to match up to
        // GLSL 4.40. Legacy mode gets flat from EXT_gpu_shader4, else see
        // legacyFlatColor.
        if (isLegacy()) {
          bool flat = false;

          if (input && m_model == spv::ExecutionModelFragment)
            flat = d.flat;
          else if (!input && m_options.lastStage && location < 32)
            flat = m_options.outputInterpolation[location] & GlslInterpolationFlat;

          if (!flat || !m_options.gpuShader4)
            return std::string();

          m_extensions.insert("GL_EXT_gpu_shader4");
          return "flat ";
        }

        uint8_t bits = 0;

        if (input && m_model == spv::ExecutionModelFragment)
          bits = interpolationBits(d);
        else if (!input && m_options.lastStage && location < 32)
          bits = m_options.outputInterpolation[location];
        else
          return std::string();

        if ((bits & GlslInterpolationSample) && !hasGpuShader5())
          m_extensions.insert("GL_ARB_sample_shading");

        return interpolationQualifiers(bits);
      }


      bool isPerVertexInput() const {
        return m_model == spv::ExecutionModelGeometry
            || m_model == spv::ExecutionModelTessellationControl
            || m_model == spv::ExecutionModelTessellationEvaluation;
      }


      std::string unpackVarying(uint32_t typeId, const std::string& src) {
        uint32_t n = componentCount(typeId);
        std::string v = n == 4 ? src : src + "." + std::string("xyzw").substr(0, n);

        if (isFloat(typeId) || isLegacy())
          return isFloat(typeId) ? v : castTo(typeId, v);

        if (isBool(typeId))
          return castTo(typeId, "floatBitsToInt(" + v + ")");

        return castTo(typeId, std::string(isSigned(typeId) ? "floatBitsToInt(" : "floatBitsToUint(") + v + ")");
      }


      std::string packVarying(uint32_t typeId, const std::string& src) {
        uint32_t n = componentCount(typeId);
        static const char* pad[] = { "", ", 0, 0, 0", ", 0, 0", ", 0", "" };

        if (isFloat(typeId) || isLegacy()) {
          if (n == 4 && isFloat(typeId))
            return src;
          return "vec4(" + std::string(isFloat(typeId) ? src : "vec" + std::to_string(n) + "(" + src + ")") + pad[n] + ")";
        }

        std::string vec = n == 1 ? "" : std::to_string(n);

        if (isSigned(typeId) || isBool(typeId))
          return "intBitsToFloat(ivec4(" + (isBool(typeId) ? "ivec" + vec + "(" + src + ")" : src) + pad[n] + "))";

        return "uintBitsToFloat(uvec4(" + src + pad[n] + "))";
      }


      std::string varyingCopyIn(const Varying& v) {
        std::stringstream s;

        if (v.length) {
          s << "  for (int i = 0; i < " << v.length << "; i++)\n";
          s << "    " << id(v.varId) << "[i] = " << (v.defined
            ? unpackVarying(v.typeId, v.name + "[i]")
            : castTo(v.typeId, "0")) << ";\n";
        } else {
          s << "  " << id(v.varId) << " = " << (v.defined
            ? unpackVarying(v.typeId, v.name)
            : castTo(v.typeId, "0")) << ";\n";
        }

        return s.str();
      }


      std::string varyingCopyOut(const std::string& indent) {
        std::stringstream s;

        for (const auto& v : m_varyingOuts)
          s << indent << v.name << " = " << packVarying(v.typeId, id(v.varId)) << ";\n";

        for (const auto& v : m_xfbBitcasts) {
          std::string fn = isSigned(v.typeId) ? "intBitsToFloat(" : "uintBitsToFloat(";
          s << indent << v.name << " = " << fn << id(v.varId) << ");\n";
        }

        return s.str();
      }


      std::string positionFixup(const std::string& indent) {
        std::stringstream s;
        s << indent << "gl_Position.xy += dxgl_pos_fixup.xy * gl_Position.w;\n";

        if (!m_options.clipControl) {
          s << indent << "gl_Position.y = -gl_Position.y;\n";
          s << indent << "gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;\n";
        }

        return s.str();
      }


      void emitGlobals() {
        for (size_t idx : m_globalVars) {
          const SpvInstruction& ins = m_insns[idx];
          uint32_t varId = ins.arg(2);
          uint32_t pointerType = ins.arg(1);
          uint32_t pointee = type(pointerType).component;
          spv::StorageClass storage = spv::StorageClass(ins.arg(3));
          const SpvDecoration& decor = m_decorations[varId];

          switch (storage) {
            case spv::StorageClassInput:
              emitInput(varId, pointee, decor);
              break;

            case spv::StorageClassOutput:
              emitOutput(varId, pointee, decor, ins.count > 4 ? ins.arg(4) : 0u);
              break;

            case spv::StorageClassPrivate:
            case spv::StorageClassWorkgroup: {
              std::string decl = (storage == spv::StorageClassWorkgroup ? "shared " : "")
                + typeName(baseType(pointee)) + " " + id(varId) + arraySuffix(pointee);

              if (ins.count > 4)
                decl += " = " + expr(ins.arg(4));

              m_decls << decl << ";\n";
            } break;

            case spv::StorageClassUniformConstant:
              emitUniformConstant(varId, pointee, decor);
              break;

            case spv::StorageClassUniform:
            case spv::StorageClassStorageBuffer:
              if (m_storageVars.count(varId))
                emitStorageBlock(varId, pointee, decor);
              else if (m_flatVars.count(varId))
                emitFlatBuffer(varId, pointee, decor, false);
              else
                emitUniformBlock(varId, pointee, decor);
              break;

            case spv::StorageClassPushConstant:
              emitFlatBuffer(varId, pointee, decor, true);
              break;

            default:
              fail(str("Unsupported storage class ", uint32_t(storage)));
              break;
          }
        }
      }


      void emitInput(uint32_t varId, uint32_t pointee, const SpvDecoration& decor) {
        // Per vertex builtins declared as arrays outside of a block
        // still live in gl_in in GLSL
        if (decor.builtin >= 0 && isPerVertexInput() && type(pointee).op == spv::OpTypeArray
         && (decor.builtin == spv::BuiltInPosition || decor.builtin == spv::BuiltInPointSize
          || decor.builtin == spv::BuiltInClipDistance || decor.builtin == spv::BuiltInCullDistance)) {
          m_inBuiltinArrays[varId] = uint32_t(decor.builtin);
          m_exprs[varId] = "gl_in";
          return;
        }

        if (decor.builtin >= 0) {
          std::string name = builtinName(uint32_t(decor.builtin), true);

          if (decor.builtin == spv::BuiltInInvocationId)
            m_invocationIdVars.insert(varId);

          // GL declares most integer builtins as int, SPIR-V often as uint
          if (isInt(pointee) && type(pointee).op != spv::OpTypeArray && !isLegacy())
            name = castTo(pointee, name);

          m_exprs[varId] = name;
          return;
        }

        // Builtins of earlier stages come in as an array of blocks
        if (type(baseType(pointee)).op == spv::OpTypeStruct) {
          if (!isPerVertexInput() || type(pointee).op != spv::OpTypeArray)
            return void(fail("Unsupported input block"));

          m_inBlockVars[varId] = baseType(pointee);
          m_exprs[varId] = "gl_in";
          return;
        }

        uint32_t location = uint32_t(std::max(decor.location, 0));
        std::string tname = typeName(baseType(pointee));
        std::string suffix = arraySuffix(pointee);

        if (m_model == spv::ExecutionModelVertex) {
          std::string name = "dxgl_in_" + std::to_string(location);
          m_exprs[varId] = name;

          // Missing inputs read zero, like on Vulkan.
          bool defined = location < 32 && (m_options.definedInputs & (1u << location));
          uint32_t attribIndex = 0;

          if (defined) {
            attribIndex = getAttribIndex(m_options.definedInputs, location);
            defined = attribIndex < m_options.maxVertexAttribs;
          }

          if (!defined) {
            m_decls << tname << " " << name << suffix << " = " << tname << suffix << "(0);\n";
            return;
          }

          if (isLegacy())
            m_decls << "attribute " << tname << " " << name << suffix << ";\n";
          else
            m_decls << "layout(location = " << attribIndex << ") in " << tname << " " << name << suffix << ";\n";

          m_result.inputs.emplace_back(attribIndex, name);
          return;
        }

        // Hull shader outputs reach the domain shader as they are, both
        // sides come from the same packed signature.
        if (m_model == spv::ExecutionModelTessellationEvaluation) {
          std::string name = (decor.patch ? "dxgl_patch_" : "dxgl_tcs_") + std::to_string(location);
          m_exprs[varId] = name;

          if (decor.patch) {
            m_decls << "patch in " << tname << " " << name << suffix << ";\n";
          } else {
            uint32_t element = type(pointee).component;
            m_decls << "in " << typeName(baseType(element)) << " " << name << "[]" << arraySuffix(element) << ";\n";
          }
          return;
        }

        // Everything else crosses the boundary as vec4, which keeps both
        // sides compatible whatever component count each one declares.
        Varying v;
        v.varId   = varId;
        v.typeId  = pointee;
        v.length  = 0;
        v.name    = m_options.inputPrefix + std::to_string(location);
        v.defined = location < 32 && (m_options.definedInputs & (1u << location));

        if (isPerVertexInput()) {
          v.typeId = type(pointee).component;
          v.length = arrayLength(pointee);
        }

        if (type(v.typeId).op == spv::OpTypeArray)
          return void(fail("Unsupported input array"));

        // Plain vec4 fragment inputs can be used as they are, which
        // keeps D3D9 shaders as simple as they were.
        bool direct = m_model == spv::ExecutionModelFragment && v.defined
          && componentCount(v.typeId) == 4 && isFloat(v.typeId);

        std::string builtin = m_model == spv::ExecutionModelFragment && v.defined && !v.length
          ? legacyFlatColor(location, true) : std::string();

        if (!builtin.empty())
          v.name = builtin;

        if (direct) {
          m_exprs[varId] = v.name;

          if (builtin.empty())
            m_decls << qualifiers(decor, true, location) << (isLegacy() ? "varying " : "in ") << "vec4 " << v.name << ";\n";
          return;
        }

        if (v.defined && builtin.empty()) {
          m_decls << qualifiers(decor, true, location) << (isLegacy() ? "varying " : "in ") << "vec4 " << v.name
                  << (v.length ? "[]" : "") << ";\n";
        }

        m_decls << typeName(baseType(v.typeId)) << " " << id(varId);
        if (v.length)
          m_decls << "[" << v.length << "]";
        m_decls << ";\n";

        m_exprs[varId] = id(varId);
        m_varyingIns.push_back(v);
      }


      void emitOutput(uint32_t varId, uint32_t pointee, const SpvDecoration& decor, uint32_t initializer) {
        if (decor.builtin >= 0) {
          std::string name = builtinName(uint32_t(decor.builtin));
          m_exprs[varId] = name;

          if (decor.invariant && name == "gl_Position")
            m_decls << "invariant gl_Position;\n";

          if (decor.builtin == spv::BuiltInPosition)
            m_result.usesPosFixup = true;

          if (decor.builtin == spv::BuiltInClipDistance && !isLegacy())
            m_decls << "out float gl_ClipDistance" << arraySuffix(pointee) << ";\n";

          if (decor.builtin == spv::BuiltInCullDistance && m_options.cullDistance)
            m_decls << "out float gl_CullDistance" << arraySuffix(pointee) << ";\n";

          if (initializer)
            m_outputInits.emplace_back(name, initializer);
          return;
        }

        if (type(baseType(pointee)).op == spv::OpTypeStruct) {
          uint32_t structId = baseType(pointee);
          const SpvType& t = type(structId);

          if (type(pointee).op == spv::OpTypeArray)
            m_outBlockArrays[varId] = structId;
          else
            m_blockVars.insert(varId);

          for (uint32_t i = 0; i < t.members.size(); i++) {
            const SpvDecoration& md = m_memberDecorations[memberKey(structId, i)];

            if (md.builtin >= 0) {
              m_builtinMembers[uint32_t(memberKey(varId, i))] = builtinName(uint32_t(md.builtin));

              if (md.builtin == spv::BuiltInPosition)
                m_result.usesPosFixup = true;

              if (md.builtin == spv::BuiltInClipDistance && !isLegacy() && !m_outBlockArrays.count(varId))
                m_decls << "out float gl_ClipDistance" << arraySuffix(t.members[i]) << ";\n";
            }
          }

          m_exprs[varId] = m_outBlockArrays.count(varId) ? "gl_out" : "";
          return;
        }

        uint32_t location = uint32_t(std::max(decor.location, 0));
        std::string tname = typeName(baseType(pointee));
        std::string suffix = arraySuffix(pointee);

        if (decor.xfbBuffer >= 0 && decor.offset >= 0) {
          emitXfbOutput(varId, pointee, decor);
          return;
        }

        if (m_model == spv::ExecutionModelFragment) {
          uint32_t index = uint32_t(std::max(decor.index, 0));

          // Second dual source output goes to index 1 of location 0.
          if (m_options.dualSource && location == 1) {
            location = 0;
            index = 1;
            m_result.dualSource = true;
          }

          if (location == 0 && !index && tname == "vec4" && suffix.empty())
            m_fragOut0 = isLegacy() ? "gl_FragData[0]" : "dxgl_out_0";

          if (isLegacy()) {
            m_exprs[varId] = "gl_FragData[" + std::to_string(location) + "]";
          } else {
            std::string name = "dxgl_out_" + std::to_string(location) + (index ? "_1" : "");
            m_exprs[varId] = name;

            m_decls << "layout(location = " << location;
            if (index)
              m_decls << ", index = " << index;
            m_decls << ") out " << tname << " " << name << suffix << ";\n";

            m_result.outputs.emplace_back(location, name);
          }
        } else if (m_model == spv::ExecutionModelTessellationControl) {
          std::string name = (decor.patch ? "dxgl_patch_" : "dxgl_tcs_") + std::to_string(location);
          m_exprs[varId] = name;
          m_decls << (decor.patch ? "patch out " : "out ") << tname << " " << name << suffix << ";\n";

          if (!decor.patch && location < 32)
            m_result.outputMask |= 1u << location;
        } else if (m_model != spv::ExecutionModelGLCompute) {
          if (type(pointee).op == spv::OpTypeArray)
            return void(fail("Unsupported output array"));

          Varying v;
          v.varId   = varId;
          v.typeId  = pointee;
          v.length  = 0;
          v.name    = m_options.outputPrefix + std::to_string(location);
          v.defined = true;

          if (location < 32)
            m_result.outputMask |= 1u << location;

          std::string builtin = legacyFlatColor(location, false);

          if (!builtin.empty())
            v.name = builtin;
          else
            m_decls << qualifiers(decor, false, location) << (isLegacy() ? "varying " : "out ") << "vec4 " << v.name << ";\n";

          bool direct = componentCount(pointee) == 4 && isFloat(pointee);

          if (direct) {
            m_exprs[varId] = v.name;
          } else {
            m_decls << tname << " " << id(varId) << ";\n";
            m_exprs[varId] = id(varId);
            m_varyingOuts.push_back(v);
          }
        } else {
          fail("Outputs in compute shader");
        }

        // No output initializers in GLSL, assign them up front.
        if (initializer)
          m_outputInits.emplace_back(m_exprs[varId], initializer);
      }


      uint32_t glStream(uint32_t stream) const {
        int32_t rasterized = m_options.rasterizedStream;

        if (rasterized <= 0)
          return stream;

        if (stream == uint32_t(rasterized))
          return 0;

        return stream ? stream : uint32_t(rasterized);
      }


      uint32_t streamIndex(uint32_t id) {
        // GLSL wants a constant stream, SPIR-V has one as well
        auto c = m_constants.find(id);

        if (c == m_constants.end() || c->second.values.empty()) {
          fail("Vertex stream is not a constant");
          return 0u;
        }

        return glStream(c->second.values[0]);
      }


      void emitXfbOutput(uint32_t varId, uint32_t pointee, const SpvDecoration& decor) {
        // Separate copies of the outputs that go to transform feedback
        std::string name = "dxgl_xfb_" + std::to_string(decor.xfbBuffer) + "_" + std::to_string(decor.offset);
        m_exprs[varId] = name;

        uint32_t stream = glStream(uint32_t(std::max(decor.stream, 0)));
        std::string layout;

        if (stream) {
          hasGpuShader5();
          layout = "layout(stream = " + std::to_string(stream) + ") ";
        }

        if (!isFloat(pointee) && !isLegacy()) {
          // Captured as raw bits, transform feedback only stores 32-bit words
          uint32_t n = componentCount(pointee);
          m_decls << layout << "out " << (n == 1 ? std::string("float") : "vec" + std::to_string(n)) << " " << name << ";\n";
          m_decls << typeName(pointee) << " " << id(varId) << ";\n";
          m_exprs[varId] = id(varId);

          Varying v = { varId, pointee, 0, name, true };
          m_xfbBitcasts.push_back(v);
        } else {
          m_decls << layout << "out " << typeName(pointee) << " " << name << ";\n";
        }

        GlslShader::XfbOutput out;
        out.buffer     = uint32_t(decor.xfbBuffer);
        out.offset     = uint32_t(decor.offset);
        out.components = componentCount(pointee);
        out.stream     = stream;
        out.name       = name;
        m_result.xfbOutputs.push_back(out);

        if (decor.xfbStride > 0 && decor.xfbBuffer < 4)
          m_result.xfbStrides[decor.xfbBuffer] = uint32_t(decor.xfbStride);
      }


      void emitUniformConstant(uint32_t varId, uint32_t pointee, const SpvDecoration& decor) {
        const SpvType& t = type(baseType(pointee));
        uint32_t slot = uint32_t(std::max(decor.binding, 0));

        if (t.op == spv::OpTypeSampler) {
          m_samplerVars[varId] = slot;
          m_exprs[varId] = "";
          return;
        }

        if (t.op == spv::OpTypeImage && t.sampled == 1 && t.dim != spv::DimBuffer) {
          m_imageVars[varId] = { slot, baseType(pointee) };
          m_exprs[varId] = bareImageName(varId);
          return;
        }

        if (t.op != spv::OpTypeSampledImage && t.op != spv::OpTypeImage)
          return void(fail("Unsupported uniform constant"));

        // Combined samplers come from D3D9, where several of them share a
        // slot. Everything else has one variable per slot, and slots are
        // unique across stages, unlike SPIR-V ids.
        std::string name = t.op == spv::OpTypeSampledImage
          ? "dxgl_s" + std::to_string(varId)
          : "dxgl_r" + std::to_string(slot);
        m_exprs[varId] = name;
        m_samplerSlots[name] = slot;

        GlslResource res;
        res.slot = slot;
        res.name = name;

        if (t.op == spv::OpTypeSampledImage)
          res.samplerSlot = slot;

        const SpvType& image = t.op == spv::OpTypeSampledImage ? type(t.component) : t;

        if (image.dim == spv::DimBuffer)
          res.kind = GlslResourceKind::TexelBuffer;
        else if (image.sampled == 2)
          res.kind = GlslResourceKind::StorageImage;
        else
          res.kind = GlslResourceKind::Sampler;

        // Element offset into the bound buffer and element count of the
        // view. GL buffer textures cannot start at any offset, and reads
        // past the end are undefined, while Vulkan with robust buffer
        // access returns zero.
        if (image.dim == spv::DimBuffer && !isLegacy()) {
          res.range = true;
          m_decls << "uniform ivec3 " << name << "_range;\n";
          m_bufferRanges.insert(name);
        }

        if (res.kind == GlslResourceKind::StorageImage || (res.kind == GlslResourceKind::TexelBuffer && image.sampled == 2)) {
          res.kind = GlslResourceKind::StorageImage;
          res.buffer = image.dim == spv::DimBuffer;

          bool read = m_readImageVars.count(varId) != 0;
          bool written = m_writtenImageVars.count(varId) != 0;
          const char* format = imageFormatName(image.format);

          // GL reads need a format, Vulkan takes it from the view. The
          // program key carries the format of the bound view, so reads
          // see the same data as on Vulkan.
          uint32_t unitFormat = 0;

          for (const auto& entry : m_options.imageFormats) {
            if (entry.first == slot)
              unitFormat = entry.second;
          }

          if (unitFormat == GL_BGRA && res.buffer) {
            m_bgraImages.insert(name);
            unitFormat = GL_RGBA8;
          }

          if (read && !format) {
            const SpvType& sampled = type(image.component);
            format = storageImageQualifier(unitFormat, sampled);

            if (!format)
              format = sampled.op == spv::OpTypeFloat ? "r32f" : (sampled.sign ? "r32i" : "r32ui");
          }

          // Without a format, the format of the image unit decides how values are stored
          if (format)
            m_decls << "layout(" << format << ") ";

          if (!read)
            m_decls << "writeonly ";
          else if (!written)
            m_decls << "readonly ";

          m_decls << "uniform " << samplerTypeName(baseType(pointee)) << " " << name << ";\n";
        } else {
          std::string samplerType = samplerTypeName(baseType(pointee));

          // Dref lookups need a shadow sampler, whatever the image type says.
          if (m_shadowVars.count(varId) && samplerType.find("Shadow") == std::string::npos) {
            bool cubeLegacy = isLegacy() && image.dim == spv::DimCube;
            if (!cubeLegacy)
              samplerType += "Shadow";
          }

          m_decls << "uniform " << samplerType << " " << name << arraySuffix(pointee) << ";\n";
        }

        res.target = imageTarget(baseType(pointee));
        m_result.resources.push_back(res);
      }


      std::string bareImageName(uint32_t imageVar) {
        std::string name = "dxgl_t" + std::to_string(m_imageVars[imageVar].slot) + "_";
        m_bareImages[name] = imageVar;
        return name;
      }


      std::string comboName(uint32_t imageVar, uint32_t samplerVar) {
        std::string name = "dxgl_t" + std::to_string(m_imageVars[imageVar].slot)
                         + "_s" + std::to_string(m_samplerVars[samplerVar]);
        m_combos.emplace(name, Combo { imageVar, samplerVar, false });
        return name;
      }


      static bool usesName(const std::string& body, const std::string& name) {
        // Bare image names are a prefix of the combined ones
        for (size_t pos = body.find(name); pos != std::string::npos; pos = body.find(name, pos + 1)) {
          char next = pos + name.size() < body.size() ? body[pos + name.size()] : '\0';

          if (!std::isalnum(uint8_t(next)) && next != '_')
            return true;
        }

        return false;
      }


      /// Texture target the image variable needs bound, 1D images are 2D
      GLenum imageTarget(uint32_t typeId) {
        const SpvType* t = &type(typeId);

        if (t->op == spv::OpTypeSampledImage)
          t = &type(t->component);

        switch (t->dim) {
          case spv::Dim1D:
          case spv::Dim2D:
            if (t->ms)
              return t->arrayed ? GL_TEXTURE_2D_MULTISAMPLE_ARRAY : GL_TEXTURE_2D_MULTISAMPLE;
            return t->arrayed ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;

          case spv::DimCube:
            return t->arrayed ? GL_TEXTURE_CUBE_MAP_ARRAY : GL_TEXTURE_CUBE_MAP;

          case spv::Dim3D:
            return GL_TEXTURE_3D;

          default:
            return 0;
        }
      }


      void declareSeparateImages() {
        // Only declare images the code actually ended up using
        std::string body = m_body.str();

        for (const auto& bare : m_bareImages) {
          if (!usesName(body, bare.first))
            continue;

          const ImageVar& image = m_imageVars[bare.second];
          m_decls << "uniform " << samplerTypeName(image.typeId) << " " << bare.first << ";\n";

          GlslResource res;
          res.slot = image.slot;
          res.kind = GlslResourceKind::Sampler;
          res.name = bare.first;
          res.target = imageTarget(image.typeId);
          m_result.resources.push_back(res);
        }

        for (const auto& combo : m_combos) {
          if (!usesName(body, combo.first))
            continue;

          const ImageVar& image = m_imageVars[combo.second.imageVar];
          std::string typeName = samplerTypeName(image.typeId);

          if (combo.second.shadow && typeName.find("Shadow") == std::string::npos)
            typeName += "Shadow";

          m_decls << "uniform " << typeName << " " << combo.first << ";\n";

          GlslResource res;
          res.slot = image.slot;
          res.samplerSlot = m_samplerVars[combo.second.samplerVar];
          res.kind = GlslResourceKind::Sampler;
          res.name = combo.first;
          res.target = imageTarget(image.typeId);
          m_result.resources.push_back(res);
        }
      }


      void markShadow(uint32_t sampledImage) {
        auto combo = m_combos.find(expr(sampledImage));

        if (combo != m_combos.end())
          combo->second.shadow = true;
      }


      void emitUniformBlock(uint32_t varId, uint32_t pointee, const SpvDecoration& decor) {
        uint32_t structId = baseType(pointee);
        const SpvType& t = type(structId);

        uint32_t slot = uint32_t(std::max(decor.binding, 0));
        std::string blockName = "dxgl_ub" + std::to_string(slot);
        std::string instName = "dxgl_ubi" + std::to_string(slot);

        m_decls << "layout(std140) uniform " << blockName << " {\n";

        for (uint32_t i = 0; i < t.members.size(); i++) {
          uint32_t member = t.members[i];
          const SpvType& m = type(member);
          std::string suffix;

          if (m.op == spv::OpTypeRuntimeArray) {
            uint32_t stride = m_decorations[member].arrayStride;
            uint32_t offset = uint32_t(m_memberDecorations[memberKey(structId, i)].offset);
            suffix = "[" + std::to_string(std::max(1u, (m_options.maxUniformBlockSize - offset) / std::max(stride, 1u))) + "]";
          } else {
            suffix = arraySuffix(member);
          }

          m_decls << "  " << typeName(baseType(member)) << " m" << i << suffix << ";\n";
        }

        m_decls << "} " << instName << ";\n";

        m_exprs[varId] = instName;
        m_varSlots[varId] = slot;

        GlslResource res;
        res.slot = slot;
        res.kind = GlslResourceKind::UniformBlock;
        res.name = blockName;
        m_result.resources.push_back(res);
      }


      void emitStorageBlock(uint32_t varId, uint32_t pointee, const SpvDecoration& decor) {
        uint32_t structId = baseType(pointee);
        const SpvType& t = type(structId);

        uint32_t slot = uint32_t(std::max(decor.binding, 0));
        std::string blockName = "dxgl_sb" + std::to_string(slot);
        std::string instName = "dxgl_sbi" + std::to_string(slot);

        m_decls << "layout(std430) buffer " << blockName << " {\n";

        for (uint32_t i = 0; i < t.members.size(); i++) {
          uint32_t member = t.members[i];
          const SpvType& m = type(member);
          const SpvDecoration& d = m_memberDecorations[memberKey(structId, i)];
          std::string suffix = m.op == spv::OpTypeRuntimeArray ? "[]" : arraySuffix(member);

          // Matrix layout is a member decoration in SPIR-V, D3D9 vertex
          // blending stores its matrices row major
          const SpvType& element = (m.op == spv::OpTypeArray || m.op == spv::OpTypeRuntimeArray) ? type(m.component) : m;
          std::string layout = element.op == spv::OpTypeMatrix && d.rowMajor ? "layout(row_major) " : "";

          if (element.op == spv::OpTypeMatrix && d.matrixStride && d.matrixStride != 16)
            fail(str("Unsupported matrix stride ", d.matrixStride, " in storage block"));

          m_decls << "  " << layout << typeName(baseType(member)) << " m" << i << suffix << ";\n";
        }

        m_decls << "} " << instName << ";\n";

        m_exprs[varId] = instName;
        m_varSlots[varId] = slot;

        GlslResource res;
        res.slot = slot;
        res.kind = GlslResourceKind::StorageBuffer;
        res.name = blockName;
        m_result.resources.push_back(res);
      }


      /// Format qualifier for an image unit format, null if there is
      /// none or it does not fit the component type of the image
      const char* storageImageQualifier(uint32_t unitFormat, const SpvType& sampled) const {
        struct Entry { GLenum format; const char* name; int kind; };

        // Kind 0 is float or normalized, 1 signed and 2 unsigned integer
        static const Entry s_entries[] = {
          { GL_RGBA32F, "rgba32f", 0 }, { GL_RGBA16F, "rgba16f", 0 }, { GL_RG32F, "rg32f", 0 },
          { GL_RG16F, "rg16f", 0 }, { GL_R11F_G11F_B10F, "r11f_g11f_b10f", 0 }, { GL_R32F, "r32f", 0 },
          { GL_R16F, "r16f", 0 }, { GL_RGBA16, "rgba16", 0 }, { GL_RGB10_A2, "rgb10_a2", 0 },
          { GL_RGBA8, "rgba8", 0 }, { GL_RG16, "rg16", 0 }, { GL_RG8, "rg8", 0 }, { GL_R16, "r16", 0 },
          { GL_R8, "r8", 0 }, { GL_RGBA16_SNORM, "rgba16_snorm", 0 }, { GL_RGBA8_SNORM, "rgba8_snorm", 0 },
          { GL_RG16_SNORM, "rg16_snorm", 0 }, { GL_RG8_SNORM, "rg8_snorm", 0 }, { GL_R16_SNORM, "r16_snorm", 0 },
          { GL_R8_SNORM, "r8_snorm", 0 },
          { GL_RGBA32I, "rgba32i", 1 }, { GL_RGBA16I, "rgba16i", 1 }, { GL_RGBA8I, "rgba8i", 1 },
          { GL_RG32I, "rg32i", 1 }, { GL_RG16I, "rg16i", 1 }, { GL_RG8I, "rg8i", 1 }, { GL_R32I, "r32i", 1 },
          { GL_R16I, "r16i", 1 }, { GL_R8I, "r8i", 1 },
          { GL_RGBA32UI, "rgba32ui", 2 }, { GL_RGBA16UI, "rgba16ui", 2 }, { GL_RGB10_A2UI, "rgb10_a2ui", 2 },
          { GL_RGBA8UI, "rgba8ui", 2 }, { GL_RG32UI, "rg32ui", 2 }, { GL_RG16UI, "rg16ui", 2 },
          { GL_RG8UI, "rg8ui", 2 }, { GL_R32UI, "r32ui", 2 }, { GL_R16UI, "r16ui", 2 }, { GL_R8UI, "r8ui", 2 },
        };

        int kind = sampled.op == spv::OpTypeFloat ? 0 : (sampled.sign ? 1 : 2);

        for (const auto& e : s_entries) {
          if (e.format == unitFormat)
            return e.kind == kind ? e.name : nullptr;
        }

        return nullptr;
      }


      static const char* imageFormatName(spv::ImageFormat format) {
        switch (format) {
          case spv::ImageFormatRgba32f:      return "rgba32f";
          case spv::ImageFormatRgba16f:      return "rgba16f";
          case spv::ImageFormatR32f:         return "r32f";
          case spv::ImageFormatRgba8:        return "rgba8";
          case spv::ImageFormatRgba8Snorm:   return "rgba8_snorm";
          case spv::ImageFormatRg32f:        return "rg32f";
          case spv::ImageFormatRg16f:        return "rg16f";
          case spv::ImageFormatR11fG11fB10f: return "r11f_g11f_b10f";
          case spv::ImageFormatR16f:         return "r16f";
          case spv::ImageFormatRgba16:       return "rgba16";
          case spv::ImageFormatRgb10A2:      return "rgb10_a2";
          case spv::ImageFormatRg16:         return "rg16";
          case spv::ImageFormatRg8:          return "rg8";
          case spv::ImageFormatR16:          return "r16";
          case spv::ImageFormatR8:           return "r8";
          case spv::ImageFormatRgba16Snorm:  return "rgba16_snorm";
          case spv::ImageFormatRg16Snorm:    return "rg16_snorm";
          case spv::ImageFormatRg8Snorm:     return "rg8_snorm";
          case spv::ImageFormatR16Snorm:     return "r16_snorm";
          case spv::ImageFormatR8Snorm:      return "r8_snorm";
          case spv::ImageFormatRgba32i:      return "rgba32i";
          case spv::ImageFormatRgba16i:      return "rgba16i";
          case spv::ImageFormatRgba8i:       return "rgba8i";
          case spv::ImageFormatR32i:         return "r32i";
          case spv::ImageFormatRg32i:        return "rg32i";
          case spv::ImageFormatRg16i:        return "rg16i";
          case spv::ImageFormatRg8i:         return "rg8i";
          case spv::ImageFormatR16i:         return "r16i";
          case spv::ImageFormatR8i:          return "r8i";
          case spv::ImageFormatRgba32ui:     return "rgba32ui";
          case spv::ImageFormatRgba16ui:     return "rgba16ui";
          case spv::ImageFormatRgba8ui:      return "rgba8ui";
          case spv::ImageFormatR32ui:        return "r32ui";
          case spv::ImageFormatRgb10a2ui:    return "rgb10_a2ui";
          case spv::ImageFormatRg32ui:       return "rg32ui";
          case spv::ImageFormatRg16ui:       return "rg16ui";
          case spv::ImageFormatRg8ui:        return "rg8ui";
          case spv::ImageFormatR16ui:        return "r16ui";
          case spv::ImageFormatR8ui:         return "r8ui";
          default:                           return nullptr;
        }
      }


      void emitFlatBuffer(uint32_t varId, uint32_t pointee, const SpvDecoration& decor, bool push) {
        uint32_t structId = baseType(pointee);
        uint32_t size = blockSize(structId);
        uint32_t vec4Count = std::max(1u, (size + 15) / 16);

        uint32_t slot = uint32_t(std::max(decor.binding, 0));

        m_varSlots[varId] = slot;
        m_exprs[varId] = "";

        if (push) {
          // Both stages declare this array and GL wants them to match,
          // so always cover the whole push constant range.
          m_result.pushVec4Count = std::max(8u, vec4Count);
        } else {
          GlslResource res;
          res.slot = slot;
          res.kind = GlslResourceKind::UniformArray;
          res.name = "dxgl_ua" + std::to_string(slot);
          res.vec4Count = vec4Count;
          m_result.resources.push_back(res);
        }
      }


      void declareFlatArrays(std::stringstream& out) {
        if (m_result.pushVec4Count) {
          if (m_result.pushUsesFloat)
            out << "uniform vec4 dxgl_pc_f[" << m_result.pushVec4Count << "];\n";
          if (m_result.pushUsesInt)
            out << "uniform ivec4 dxgl_pc_i[" << m_result.pushVec4Count << "];\n";
        }

        for (const auto& res : m_result.resources) {
          if (res.kind != GlslResourceKind::UniformArray)
            continue;

          if (res.usesFloat)
            out << "uniform vec4 " << res.name << "_f[" << res.vec4Count << "];\n";
          if (res.usesInt)
            out << "uniform ivec4 " << res.name << "_i[" << res.vec4Count << "];\n";
        }
      }


      bool appliesPosFixup() const {
        return m_options.lastStage && m_result.usesPosFixup
            && (m_model == spv::ExecutionModelVertex
             || m_model == spv::ExecutionModelGeometry
             || m_model == spv::ExecutionModelTessellationEvaluation);
      }


      void emitStageLayouts(std::stringstream& out) {
        auto hasMode = [this] (spv::ExecutionMode mode, uint32_t* arg = nullptr) {
          for (const auto& m : m_execModes) {
            if (m.first == uint32_t(mode)) {
              if (arg) *arg = m.second;
              return true;
            }
          }
          return false;
        };

        // Early depth and stencil tests, D3D11 [earlydepthstencil]
        if (m_model == spv::ExecutionModelFragment && hasMode(spv::ExecutionModeEarlyFragmentTests)) {
          require("GL_ARB_shader_image_load_store");
          out << "layout(early_fragment_tests) in;\n";
        }

        if (m_model == spv::ExecutionModelGeometry) {
          uint32_t invocations = 1;
          uint32_t vertices = 1;
          hasMode(spv::ExecutionModeInvocations, &invocations);
          hasMode(spv::ExecutionModeOutputVertices, &vertices);

          const char* input = "points";
          if (hasMode(spv::ExecutionModeInputLines))              input = "lines";
          if (hasMode(spv::ExecutionModeInputLinesAdjacency))     input = "lines_adjacency";
          if (hasMode(spv::ExecutionModeTriangles))               input = "triangles";
          if (hasMode(spv::ExecutionModeInputTrianglesAdjacency)) input = "triangles_adjacency";

          const char* output = "points";
          m_result.outputPrimitive = GL_POINTS;

          if (hasMode(spv::ExecutionModeOutputLineStrip)) {
            output = "line_strip";
            m_result.outputPrimitive = GL_LINES;
          }

          if (hasMode(spv::ExecutionModeOutputTriangleStrip)) {
            output = "triangle_strip";
            m_result.outputPrimitive = GL_TRIANGLES;
          }

          out << "layout(" << input;
          if (invocations > 1 && hasGpuShader5())
            out << ", invocations = " << invocations;
          out << ") in;\n";
          out << "layout(" << output << ", max_vertices = " << std::max(vertices, 1u) << ") out;\n";
        }

        if (m_model == spv::ExecutionModelTessellationControl) {
          uint32_t vertices = 1;
          hasMode(spv::ExecutionModeOutputVertices, &vertices);
          out << "layout(vertices = " << vertices << ") out;\n";
        }

        if (m_model == spv::ExecutionModelTessellationEvaluation) {
          const char* domain = "triangles";
          if (hasMode(spv::ExecutionModeQuads))    domain = "quads";
          if (hasMode(spv::ExecutionModeIsolines)) domain = "isolines";

          // Spacing and winding usually come from the hull shader
          uint32_t spacing = m_options.tessSpacing;
          uint32_t order = m_options.tessVertexOrder;
          bool pointMode = m_options.tessPointMode || hasMode(spv::ExecutionModePointMode);

          if (hasMode(spv::ExecutionModeSpacingEqual))          spacing = spv::ExecutionModeSpacingEqual;
          if (hasMode(spv::ExecutionModeSpacingFractionalEven)) spacing = spv::ExecutionModeSpacingFractionalEven;
          if (hasMode(spv::ExecutionModeSpacingFractionalOdd))  spacing = spv::ExecutionModeSpacingFractionalOdd;
          if (hasMode(spv::ExecutionModeVertexOrderCw))         order = spv::ExecutionModeVertexOrderCw;
          if (hasMode(spv::ExecutionModeVertexOrderCcw))        order = spv::ExecutionModeVertexOrderCcw;

          out << "layout(" << domain;

          switch (spacing) {
            case spv::ExecutionModeSpacingFractionalEven: out << ", fractional_even_spacing"; break;
            case spv::ExecutionModeSpacingFractionalOdd:  out << ", fractional_odd_spacing"; break;
            default:                                      out << ", equal_spacing"; break;
          }

          // Vulkan puts the domain origin in the upper left corner and
          // GL in the lower left, which turns the winding around.
          out << (order == spv::ExecutionModeVertexOrderCw ? ", ccw" : ", cw");

          if (pointMode)
            out << ", point_mode";

          out << ") in;\n";
        }
      }


      void emitMain() {
        if (m_model == spv::ExecutionModelTessellationControl) {
          std::stringstream decls;
          declareFlatArrays(decls);
          m_decls << decls.str();
          return;
        }

        // Wrap the entry point so the position fixup runs on every return.
        std::stringstream main;
        main << "void main() {\n";

        for (const auto& v : m_varyingIns)
          main << varyingCopyIn(v);

        main << "  " << functionName(m_entryPoint) << "();\n";

        if (m_model == spv::ExecutionModelFragment && m_options.alphaToCoverage && !m_fragOut0.empty())
          main << "  if (" << m_fragOut0 << ".a < 0.5) discard;\n";

        if (m_model != spv::ExecutionModelGeometry) {
          main << varyingCopyOut("  ");

          if (appliesPosFixup())
            main << positionFixup("  ");
        }

        main << "}\n";

        std::stringstream decls;
        declareFlatArrays(decls);

        if (appliesPosFixup())
          decls << "uniform vec4 dxgl_pos_fixup;\n";

        m_decls << decls.str();
        m_body << main.str();
      }


      std::string functionName(uint32_t functionId) {
        // barrier() only works in main() itself, so hull shaders get no wrapper
        if (functionId == m_entryPoint)
          return m_model == spv::ExecutionModelTessellationControl ? "main" : "dxgl_main";
        return "dxgl_fn" + std::to_string(functionId);
      }


      void emitFunction(SpvFunction& f) {
        m_function = &f;

        std::stringstream sig;
        sig << typeName(f.resultType) << " " << functionName(f.id) << "(";

        for (size_t i = 0; i < f.params.size(); i++) {
          uint32_t param = f.params[i];
          uint32_t ptype = resultType(param);
          bool pointer = type(ptype).op == spv::OpTypePointer;

          // Samplers and images cannot be inout, pass them by value
          bool opaque = pointer && type(ptype).storage == spv::StorageClassUniformConstant;

          if (i) sig << ", ";
          sig << (pointer && !opaque ? "inout " : "") << typeName(pointer ? type(ptype).component : ptype) << " " << id(param);
        }

        sig << ")";

        m_body << sig.str() << " {\n";
        m_indent = 1;

        // Declare every SSA value at function scope, GLSL scoping would
        // hide values defined in loops from uses after them.
        std::stringstream locals;

        for (size_t varIdx : f.variables) {
          const SpvInstruction& ins = m_insns[varIdx];
          uint32_t pointee = type(ins.arg(1)).component;
          locals << "  " << typeName(baseType(pointee)) << " " << id(ins.arg(2)) << arraySuffix(pointee);

          if (ins.count > 4)
            locals << " = " << expr(ins.arg(4));

          locals << ";\n";
        }

        for (const auto& block : f.blocks) {
          for (size_t i = block.first; i <= block.last; i++) {
            const SpvInstruction& ins = m_insns[i];

            if (!hasResult(ins.op) || ins.op == spv::OpVariable)
              continue;

            uint32_t rtype = ins.arg(1);
            const SpvType& t = type(rtype);

            if (t.op == spv::OpTypeVoid || t.op == spv::OpTypePointer
             || t.op == spv::OpTypeSampledImage || t.op == spv::OpTypeImage
             || t.op == spv::OpTypeSampler)
              continue;

            SpvConstant folded;
            if (tryFold(ins, folded)) {
              m_constants[ins.arg(2)] = folded;
              continue;
            }

            locals << "  " << typeName(baseType(rtype)) << " " << id(ins.arg(2)) << arraySuffix(rtype) << ";\n";
          }
        }

        computeLiveness(f);

        m_body << locals.str();

        if (f.id == m_entryPoint) {
          if (m_model == spv::ExecutionModelTessellationControl) {
            for (const auto& v : m_varyingIns)
              m_body << varyingCopyIn(v);
          }

          for (const auto& init : m_outputInits)
            m_body << "  " << init.first << " = " << expr(init.second) << ";\n";
        }

        if (!f.blocks.empty()) {
          FlowContext ctx;
          emitBlocks(f.blocks[0].label, ctx);
        }

        m_body << "}\n\n";
        m_function = nullptr;
      }


      bool uniformCondition(uint32_t cond, bool& value) const {
        const SpvConstant* c = constant(cond);

        if (!c || c->values.empty())
          return false;

        for (uint32_t v : c->values) {
          if (!v != !c->values[0])
            return false;
        }

        value = c->values[0] != 0;
        return true;
      }


      void computeLiveness(const SpvFunction& f) {
        m_live.clear();

        std::unordered_map<uint32_t, size_t> defs;

        for (const auto& block : f.blocks) {
          for (size_t i = block.first; i <= block.last; i++) {
            const SpvInstruction& ins = m_insns[i];
            if (hasResult(ins.op))
              defs[ins.arg(2)] = i;
          }
        }

        std::vector<uint32_t> worklist;

        auto use = [&] (uint32_t id) {
          if (id && !m_live.count(id) && defs.count(id)) {
            m_live.insert(id);
            worklist.push_back(id);
          }
        };

        for (const auto& block : f.blocks) {
          for (size_t i = block.first; i <= block.last; i++) {
            const SpvInstruction& ins = m_insns[i];

            switch (ins.op) {
              case spv::OpStore:
                use(ins.arg(1));
                use(ins.arg(2));
                break;

              case spv::OpBranchConditional:
              case spv::OpReturnValue:
              case spv::OpSwitch:
                if (!isConstant(ins.arg(1)))
                  use(ins.arg(1));
                break;

              case spv::OpImageWrite:
                use(ins.arg(1));
                use(ins.arg(2));
                use(ins.arg(3));
                break;

              case spv::OpAtomicStore:
                use(ins.arg(1));
                use(ins.arg(4));
                break;

              case spv::OpAtomicLoad:
              case spv::OpAtomicExchange:
              case spv::OpAtomicCompareExchange:
              case spv::OpAtomicIIncrement:
              case spv::OpAtomicIDecrement:
              case spv::OpAtomicIAdd:
              case spv::OpAtomicISub:
              case spv::OpAtomicSMin:
              case spv::OpAtomicUMin:
              case spv::OpAtomicSMax:
              case spv::OpAtomicUMax:
              case spv::OpAtomicAnd:
              case spv::OpAtomicOr:
              case spv::OpAtomicXor:
                // Side effects, keep them even if nobody reads the result
                use(ins.arg(2));
                break;

              case spv::OpFunctionCall:
                use(ins.arg(2));
                break;

              default:
                break;
            }
          }
        }

        while (!worklist.empty()) {
          uint32_t id = worklist.back();
          worklist.pop_back();

          const SpvInstruction& ins = m_insns[defs[id]];

          if (ins.op == spv::OpSelect) {
            bool value;

            if (uniformCondition(ins.arg(3), value)) {
              use(value ? ins.arg(4) : ins.arg(5));
              continue;
            }
          }

          if (ins.op == spv::OpPhi) {
            for (uint32_t j = 3; j + 1 < ins.count; j += 2)
              use(ins.arg(j));
            continue;
          }

          // Literal operands never collide with result ids, so just
          // treat every operand as a use.
          uint32_t first = hasResult(ins.op) ? 3 : 1;

          for (uint32_t j = first; j < ins.count; j++)
            use(ins.arg(j));
        }
      }


      const SpvBlock* findBlock(uint32_t label) const {
        auto b = m_function->blockIndex.find(label);
        return b != m_function->blockIndex.end() ? &m_function->blocks[b->second] : nullptr;
      }


      void emitPhiCopies(uint32_t from, uint32_t to) {
        const SpvBlock* target = findBlock(to);

        if (!target)
          return;

        std::vector<std::pair<std::string, std::string>> copies;

        for (size_t i = target->first; i <= target->last; i++) {
          const SpvInstruction& ins = m_insns[i];

          if (ins.op != spv::OpPhi)
            break;

          for (uint32_t j = 3; j + 1 < ins.count; j += 2) {
            if (ins.arg(j + 1) == from)
              copies.emplace_back(id(ins.arg(2)), expr(ins.arg(j)));
          }
        }

        // Phi copies are parallel, go through temporaries.
        if (copies.size() == 1) {
          line(copies[0].first + " = " + copies[0].second + ";");
        } else if (copies.size() > 1) {
          std::vector<std::string> temps;

          for (const auto& c : copies) {
            std::string temp = "dxgl_phi" + std::to_string(m_tempCounter++);
            uint32_t phiId = uint32_t(std::stoul(c.first.substr(1)));
            line(typeName(resultType(phiId)) + " " + temp + " = " + c.second + ";");
            temps.push_back(temp);
          }

          for (size_t i = 0; i < copies.size(); i++)
            line(copies[i].first + " = " + temps[i] + ";");
        }
      }


      uint32_t emitBranch(uint32_t from, uint32_t to, const FlowContext& ctx, bool copyPhis = true) {
        if (copyPhis)
          emitPhiCopies(from, to);

        if (to == ctx.stop)
          return 0;

        if (ctx.loopMerge && to == ctx.loopMerge) {
          line("break;");
          return 0;
        }

        if (ctx.loopContinue && to == ctx.loopContinue) {
          FlowContext cont = ctx;
          cont.stop = ctx.loopHeader;
          emitBlocks(to, cont);
          line("continue;");
          return 0;
        }

        if (ctx.switchMerge && to == ctx.switchMerge) {
          line("break;");
          return 0;
        }

        if (ctx.loopHeader && to == ctx.loopHeader)
          return 0;

        return to;
      }


      void emitBlocks(uint32_t label, const FlowContext& outer) {
        FlowContext ctx = outer;

        while (label && label != ctx.stop) {
          const SpvBlock* block = findBlock(label);

          if (!block)
            return void(fail(str("Unknown block ", label)));

          bool isLoop = block->mergeOp == spv::OpLoopMerge;
          FlowContext loopCtx = ctx;

          if (isLoop) {
            line("for (;;) {");
            m_indent += 1;

            loopCtx.loopHeader   = label;
            loopCtx.loopMerge    = block->mergeBlock;
            loopCtx.loopContinue = block->continueBlock;
            loopCtx.switchMerge  = 0;
            loopCtx.stop         = block->continueBlock;
          }

          for (size_t i = block->first; i < block->last; i++)
            emitInstruction(m_insns[i]);

          const SpvInstruction& term = m_insns[block->last];
          const FlowContext& tctx = isLoop ? loopCtx : ctx;
          uint32_t next = 0;

          switch (term.op) {
            case spv::OpBranch:
              next = emitBranch(label, term.arg(1), tctx);
              break;

            case spv::OpBranchConditional: {
              uint32_t cond = term.arg(1);
              uint32_t t = term.arg(2);
              uint32_t f = term.arg(3);
              uint32_t merge = block->mergeOp == spv::OpSelectionMerge ? block->mergeBlock : 0u;

              FlowContext branchCtx = tctx;
              if (merge)
                branchCtx.stop = merge;

              const SpvConstant* c = constant(cond);

              if (c) {
                // Only emit the taken path, so resources on the dead one stay
                // inactive in GL.
                uint32_t taken = c->values[0] ? t : f;
                uint32_t cont = emitBranch(label, taken, branchCtx);

                if (cont)
                  emitBlocks(cont, branchCtx);
              } else {
                line("if (" + expr(cond) + ") {");
                m_indent += 1;
                uint32_t cont = emitBranch(label, t, branchCtx);
                if (cont) emitBlocks(cont, branchCtx);
                m_indent -= 1;
                line("} else {");
                m_indent += 1;
                cont = emitBranch(label, f, branchCtx);
                if (cont) emitBlocks(cont, branchCtx);
                m_indent -= 1;
                line("}");
              }

              // The branches already did the phi copies.
              next = merge ? emitBranch(label, merge, tctx, false) : 0u;
            } break;

            case spv::OpSwitch: {
              uint32_t selector = term.arg(1);
              uint32_t defaultLabel = term.arg(2);
              uint32_t merge = block->mergeBlock;

              FlowContext switchCtx = tctx;
              switchCtx.stop = merge;
              switchCtx.switchMerge = merge;

              const SpvConstant* c = constant(selector);

              if (c) {
                uint32_t target = defaultLabel;

                for (uint32_t j = 3; j + 1 < term.count; j += 2) {
                  if (term.arg(j) == c->values[0])
                    target = term.arg(j + 1);
                }

                FlowContext caseCtx = tctx;
                caseCtx.stop = merge;
                uint32_t cont = emitBranch(label, target, caseCtx);
                if (cont) emitBlocks(cont, caseCtx);
              } else {
                std::string sel = expr(selector);

                if (isLegacy()) {
                  // No switch in GLSL 1.20.
                  for (uint32_t j = 3; j + 1 < term.count; j += 2) {
                    line(std::string(j == 3 ? "if" : "} else if") + " (" + sel + " == " + scalarLiteral(resultType(selector), term.arg(j)) + ") {");
                    m_indent += 1;
                    FlowContext caseCtx = tctx;
                    caseCtx.stop = merge;
                    uint32_t cont = emitBranch(label, term.arg(j + 1), caseCtx);
                    if (cont) emitBlocks(cont, caseCtx);
                    m_indent -= 1;
                  }

                  line(term.count > 3 ? "} else {" : "{");
                  m_indent += 1;
                  FlowContext caseCtx = tctx;
                  caseCtx.stop = merge;
                  uint32_t cont = emitBranch(label, defaultLabel, caseCtx);
                  if (cont) emitBlocks(cont, caseCtx);
                  m_indent -= 1;
                  line("}");
                } else {
                  line("switch (" + sel + ") {");

                  for (uint32_t j = 3; j + 1 < term.count; j += 2) {
                    line("case " + scalarLiteral(resultType(selector), term.arg(j)) + ": {");
                    m_indent += 1;
                    uint32_t cont = emitBranch(label, term.arg(j + 1), switchCtx);
                    if (cont) emitBlocks(cont, switchCtx);
                    line("break;");
                    m_indent -= 1;
                    line("}");
                  }

                  line("default: {");
                  m_indent += 1;
                  uint32_t cont = emitBranch(label, defaultLabel, switchCtx);
                  if (cont) emitBlocks(cont, switchCtx);
                  line("break;");
                  m_indent -= 1;
                  line("}");
                  line("}");
                }
              }

              next = emitBranch(label, merge, tctx, false);
            } break;

            case spv::OpReturn:
              line("return;");
              break;

            case spv::OpReturnValue:
              line("return " + expr(term.arg(1)) + ";");
              break;

            case spv::OpKill:
              line("discard;");
              break;

            case spv::OpUnreachable:
              break;

            default:
              fail(str("Unexpected terminator ", term.op));
              return;
          }

          if (isLoop) {
            if (next) {
              emitBlocks(next, loopCtx);
            }

            FlowContext cont = loopCtx;
            cont.stop = label;
            emitBlocks(block->continueBlock, cont);

            m_indent -= 1;
            line("}");

            label = block->mergeBlock;
            ctx = outer;

            if (label == ctx.stop)
              return;

            continue;
          }

          label = next;
        }
      }


      std::string accessChain(const SpvInstruction& ins, uint32_t& pointeeType) {
        uint32_t base = ins.arg(3);
        uint32_t baseType = type(resultType(base)).component;
        std::string result = expr(base);
        uint32_t first = 4;

        auto inBlock = m_inBlockVars.find(base);
        auto outBlock = m_outBlockArrays.find(base);

        if (inBlock != m_inBlockVars.end() || outBlock != m_outBlockArrays.end()) {
          // Per-vertex builtins: first the vertex, then the block member
          uint32_t structId = inBlock != m_inBlockVars.end() ? inBlock->second : outBlock->second;
          const SpvConstant* member = ins.count > 5 ? constant(ins.arg(5)) : nullptr;

          if (!member) { fail("Dynamic per-vertex block member"); return result; }

          const SpvDecoration& md = m_memberDecorations[memberKey(structId, member->values[0])];

          if (md.builtin < 0) { fail("Per-vertex block member without builtin"); return result; }

          result = std::string(inBlock != m_inBlockVars.end() ? "gl_in[" : "gl_out[")
            + intExpr(ins.arg(4)) + "]." + builtinName(uint32_t(md.builtin), inBlock != m_inBlockVars.end());
          baseType = type(structId).members[member->values[0]];
          first = 6;
        } else if (m_inBuiltinArrays.count(base)) {
          result = "gl_in[" + intExpr(ins.arg(4)) + "]." + builtinName(m_inBuiltinArrays[base], true);
          baseType = type(baseType).component;
          first = 5;
        } else if (m_blockVars.count(base) && !m_varSlots.count(base)) {
          const SpvConstant* c = constant(ins.arg(4));
          if (!c) { fail("Dynamic index into output block"); return result; }

          auto b = m_builtinMembers.find(uint32_t(memberKey(base, c->values[0])));
          if (b == m_builtinMembers.end()) { fail("Unknown output block member"); return result; }

          result = b->second;
          baseType = type(baseType).members[c->values[0]];
          first = 5;
        }

        for (uint32_t i = first; i < ins.count; i++) {
          uint32_t index = ins.arg(i);
          const SpvType& t = type(baseType);

          if (t.op == spv::OpTypeStruct) {
            const SpvConstant* c = constant(index);
            if (!c) { fail("Dynamic struct index"); return result; }
            result += ".m" + std::to_string(c->values[0]);
            baseType = t.members[c->values[0]];
          } else if (t.op == spv::OpTypeVector) {
            const SpvConstant* c = constant(index);
            if (c && c->values[0] < 4)
              result += std::string(".") + "xyzw"[c->values[0]];
            else
              result += "[" + intExpr(index) + "]";
            baseType = t.component;
          } else {
            result += "[" + intExpr(index) + "]";
            baseType = t.component;
          }
        }

        pointeeType = baseType;
        return result;
      }


      std::string intExpr(uint32_t valueId) {
        // Hull shaders may only write outputs at gl_InvocationID, literally
        if (m_invocationIdValues.count(valueId))
          return "gl_InvocationID";

        return expr(valueId);
      }


      bool flatAccessChain(const SpvInstruction& ins, FlatPointer& ptr) {
        uint32_t base = ins.arg(3);

        auto parent = m_flatPointers.find(base);

        if (parent != m_flatPointers.end()) {
          ptr = parent->second;
        } else {
          ptr.slot = m_varSlots[base];
          ptr.push = isPushConstant(base);
          ptr.typeId = type(resultType(base)).component;
          ptr.offset = 0;
        }

        for (uint32_t i = 4; i < ins.count; i++) {
          uint32_t index = ins.arg(i);
          const SpvType& t = type(ptr.typeId);
          const SpvConstant* c = constant(index);

          if (t.op == spv::OpTypeStruct) {
            if (!c) return fail("Dynamic struct index");
            uint32_t member = c->values[0];
            const SpvDecoration& d = m_memberDecorations[memberKey(ptr.typeId, member)];
            ptr.offset += uint32_t(std::max(d.offset, 0));
            ptr.matrixStride = d.matrixStride ? d.matrixStride : 16;
            ptr.rowMajor = d.rowMajor;
            ptr.typeId = t.members[member];
          } else if (t.op == spv::OpTypeArray || t.op == spv::OpTypeRuntimeArray) {
            uint32_t stride = m_decorations[ptr.typeId].arrayStride;
            if (!stride) stride = 16;

            if (c) {
              ptr.offset += c->values[0] * stride;
            } else {
              if (stride % 16)
                return fail("Dynamic indexing with stride not a multiple of 16");

              std::string term = "int(" + expr(index) + ")";
              if (stride != 16)
                term += " * " + std::to_string(stride / 16);

              ptr.dynamic = ptr.dynamic.empty() ? term : ptr.dynamic + " + " + term;
            }

            ptr.typeId = t.component;
          } else if (t.op == spv::OpTypeMatrix) {
            if (!c) return fail("Dynamic matrix column index");
            ptr.offset += c->values[0] * ptr.matrixStride;
            ptr.typeId = t.component;
          } else if (t.op == spv::OpTypeVector) {
            if (!c) return fail("Dynamic vector index into uniform array");
            ptr.offset += c->values[0] * 4;
            ptr.typeId = t.component;
          } else {
            return fail("Invalid flat access chain");
          }
        }

        return true;
      }


      bool isPushConstant(uint32_t varId) {
        for (size_t idx : m_globalVars) {
          if (m_insns[idx].arg(2) == varId)
            return spv::StorageClass(m_insns[idx].arg(3)) == spv::StorageClassPushConstant;
        }
        return false;
      }


      std::string flatArrayName(const FlatPointer& ptr, bool integer) {
        if (ptr.push) {
          (integer ? m_result.pushUsesInt : m_result.pushUsesFloat) = true;
          return integer ? "dxgl_pc_i" : "dxgl_pc_f";
        }

        for (auto& res : m_result.resources) {
          if (res.kind == GlslResourceKind::UniformArray && res.slot == ptr.slot) {
            (integer ? res.usesInt : res.usesFloat) = true;
            return res.name + (integer ? "_i" : "_f");
          }
        }

        fail("Unknown uniform array");
        return "dxgl_invalid";
      }


      std::string flatLoad(const FlatPointer& ptr, uint32_t typeId) {
        const SpvType& t = type(typeId);

        if (t.op == spv::OpTypeMatrix) {
          std::string r = typeName(typeId) + "(";

          for (uint32_t col = 0; col < t.count; col++) {
            FlatPointer colPtr = ptr;
            colPtr.offset += col * ptr.matrixStride;
            if (col) r += ", ";
            r += flatLoad(colPtr, t.component);
          }

          r += ")";
          return ptr.rowMajor ? "transpose(" + r + ")" : r;
        }

        if (t.op == spv::OpTypeArray || t.op == spv::OpTypeStruct) {
          std::string r = typeName(baseType(typeId)) + arraySuffix(typeId) + "(";
          uint32_t count = t.op == spv::OpTypeArray ? arrayLength(typeId) : uint32_t(t.members.size());

          for (uint32_t i = 0; i < count; i++) {
            FlatPointer e = ptr;
            uint32_t memberType;

            if (t.op == spv::OpTypeArray) {
              uint32_t stride = m_decorations[typeId].arrayStride;
              e.offset += i * (stride ? stride : 16);
              memberType = t.component;
            } else {
              const SpvDecoration& d = m_memberDecorations[memberKey(typeId, i)];
              e.offset += uint32_t(std::max(d.offset, 0));
              e.matrixStride = d.matrixStride ? d.matrixStride : 16;
              e.rowMajor = d.rowMajor;
              memberType = t.members[i];
            }

            if (i) r += ", ";
            r += flatLoad(e, memberType);
          }

          return r + ")";
        }

        bool integer = isInt(typeId) || isBool(typeId);
        uint32_t count = componentCount(typeId);
        uint32_t component = (ptr.offset % 16) / 4;

        if (component + count > 4)
          return fail("Uniform array element crosses vec4 boundary"), "0";

        std::string index = std::to_string(ptr.offset / 16);
        if (!ptr.dynamic.empty())
          index = index + " + " + ptr.dynamic;

        std::string r = flatArrayName(ptr, integer) + "[" + index + "]";

        if (count != 4) {
          r += ".";
          for (uint32_t i = 0; i < count; i++)
            r += "xyzw"[component + i];
        }

        if (isBool(typeId))
          return count == 1 ? "(" + r + " != 0)" : "notEqual(" + r + ", ivec" + std::to_string(count) + "(0))";

        if (isUnsigned(typeId) && !isLegacy())
          return (count == 1 ? std::string("uint") : "uvec" + std::to_string(count)) + "(" + r + ")";

        return r;
      }


      void assign(uint32_t resultId, const std::string& value) {
        line(id(resultId) + " = " + value + ";");
      }

      std::string typedOperand(uint32_t valueId, uint32_t wantType) {
        uint32_t t = resultType(valueId);

        if (isLegacy() || !isInt(t) || !isInt(wantType))
          return expr(valueId);

        if (isSigned(t) == isSigned(wantType))
          return expr(valueId);

        uint32_t n = componentCount(t);
        std::string name = isSigned(wantType)
          ? (n == 1 ? "int" : "ivec" + std::to_string(n))
          : (n == 1 ? "uint" : "uvec" + std::to_string(n));

        return name + "(" + expr(valueId) + ")";
      }

      std::string binaryOp(const SpvInstruction& ins, const char* op) {
        uint32_t rtype = ins.arg(1);

        if (isInt(rtype))
          return "(" + typedOperand(ins.arg(3), rtype) + " " + op + " " + typedOperand(ins.arg(4), rtype) + ")";

        return "(" + expr(ins.arg(3)) + " " + op + " " + expr(ins.arg(4)) + ")";
      }

      std::string compareOp(const SpvInstruction& ins, const char* op, const char* fn) {
        uint32_t a = ins.arg(3);
        uint32_t b = ins.arg(4);
        uint32_t operandType = resultType(a);

        std::string ea = expr(a);
        std::string eb = expr(b);

        if (isInt(operandType)) {
          bool wantSigned;

          switch (ins.op) {
            case spv::OpSLessThan: case spv::OpSLessThanEqual:
            case spv::OpSGreaterThan: case spv::OpSGreaterThanEqual:
              wantSigned = true; break;
            case spv::OpULessThan: case spv::OpULessThanEqual:
            case spv::OpUGreaterThan: case spv::OpUGreaterThanEqual:
              wantSigned = false; break;
            default:
              wantSigned = isSigned(operandType); break;
          }

          ea = signedOperand(a, wantSigned);
          eb = signedOperand(b, wantSigned);
        }

        if (componentCount(operandType) > 1)
          return std::string(fn) + "(" + ea + ", " + eb + ")";

        return "(" + ea + " " + op + " " + eb + ")";
      }

      std::string castTo(uint32_t typeId, const std::string& value) {
        return typeName(typeId) + "(" + value + ")";
      }

      std::string signedOperand(uint32_t valueId, bool wantSigned) {
        uint32_t t = resultType(valueId);

        if (isLegacy() || isSigned(t) == wantSigned || !isInt(t))
          return expr(valueId);

        uint32_t n = componentCount(t);
        std::string name = wantSigned
          ? (n == 1 ? "int" : "ivec" + std::to_string(n))
          : (n == 1 ? "uint" : "uvec" + std::to_string(n));

        return name + "(" + expr(valueId) + ")";
      }


      const SpvInstruction* findDef(uint32_t id) const {
        auto e = m_defIndex.find(id);
        return e != m_defIndex.end() ? &m_insns[e->second] : nullptr;
      }


      bool isClipDistancePointer(uint32_t ptr) const {
        const SpvInstruction* def = findDef(ptr);

        if (def && (def->op == spv::OpAccessChain || def->op == spv::OpInBoundsAccessChain))
          ptr = def->arg(3);

        auto d = m_decorations.find(ptr);
        return d != m_decorations.end() && d->second.builtin == spv::BuiltInClipDistance;
      }


      uint32_t peelZeroSelect(uint32_t valueId) const {
        // Strict D3D9 float emulation zeroes multiply operands where
        // the other one is zero, which leaves the dot product as is
        const SpvInstruction* def = findDef(valueId);

        if (def && def->op == spv::OpSelect && isConstant(def->arg(4)))
          return def->arg(5);

        return valueId;
      }


      void emitLegacyClipDistance(uint32_t valueId) {
        // GLSL 1.20 has no clip distances. D3D9 shaders compute them as
        // the dot product of one vector with each plane, so clip that
        // vector through gl_ClipVertex against GL clip planes holding
        // the same planes, which the state loads from the uniforms.
        if (m_result.clipPlaneSlot != ~0u)
          return;

        const SpvInstruction* dot = findDef(valueId);

        if (!dot || dot->op != spv::OpDot)
          return;

        for (uint32_t i = 0; i < 2; i++) {
          uint32_t plane  = peelZeroSelect(dot->arg(3 + i));
          uint32_t vertex = peelZeroSelect(dot->arg(4 - i));

          const SpvInstruction* load = findDef(plane);

          if (!load || load->op != spv::OpLoad)
            continue;

          auto flat = m_flatPointers.find(load->arg(3));

          if (flat == m_flatPointers.end() || flat->second.push)
            continue;

          line("gl_ClipVertex = " + expr(vertex) + ";");
          m_result.clipPlaneSlot = flat->second.slot;
          m_result.clipPlaneCount = clipDistanceCount();
          return;
        }
      }


      uint32_t clipDistanceCount() const {
        for (const auto& d : m_decorations) {
          if (d.second.builtin != spv::BuiltInClipDistance)
            continue;

          uint32_t pointee = type(resultType(d.first)).component;

          if (type(pointee).op == spv::OpTypeArray)
            return arrayLength(pointee);
        }

        return 0;
      }


      void emitInstruction(const SpvInstruction& ins) {
        if (!m_error.empty())
          return;

        // Skip folded results and unused pure instructions.
        if (hasResult(ins.op) && (isConstant(ins.arg(2)) || !m_live.count(ins.arg(2))))
          return;

        uint32_t rtype = ins.arg(1);
        uint32_t rid = ins.arg(2);

        switch (ins.op) {
          case spv::OpNop:
          case spv::OpLine:
          case spv::OpNoLine:
          case spv::OpSelectionMerge:
          case spv::OpLoopMerge:
          case spv::OpPhi:
          case spv::OpVariable:
            break;

          case spv::OpUndef:
            assign(rid, castTo(rtype, "0"));
            break;

          case spv::OpAccessChain:
          case spv::OpInBoundsAccessChain: {
            uint32_t base = ins.arg(3);

            if (m_flatVars.count(base) || m_flatPointers.count(base)) {
              FlatPointer ptr;
              if (flatAccessChain(ins, ptr))
                m_flatPointers[rid] = ptr;

              m_flatVars.insert(rid);
            } else {
              uint32_t pointee = 0;
              m_exprs[rid] = accessChain(ins, pointee);

              if (m_varSlots.count(base))
                m_varSlots[rid] = m_varSlots[base];
            }
          } break;

          case spv::OpLoad: {
            uint32_t ptr = ins.arg(3);
            const SpvType& t = type(rtype);

            // Samplers cannot be copied to locals in GLSL.
            if (t.op == spv::OpTypeSampledImage || t.op == spv::OpTypeImage || t.op == spv::OpTypeSampler) {
              m_exprs[rid] = expr(ptr);

              if (m_imageVars.count(ptr))
                m_imageOf[rid] = ptr;
              else if (m_imageOf.count(ptr))
                m_imageOf[rid] = m_imageOf[ptr];

              if (m_samplerVars.count(ptr))
                m_samplerOf[rid] = ptr;
              else if (m_samplerOf.count(ptr))
                m_samplerOf[rid] = m_samplerOf[ptr];
              break;
            }

            if (m_invocationIdVars.count(ptr))
              m_invocationIdValues.insert(rid);

            auto flat = m_flatPointers.find(ptr);

            if (flat != m_flatPointers.end()) {
              assign(rid, flatLoad(flat->second, rtype));
            } else if (m_flatVars.count(ptr)) {
              FlatPointer whole;
              whole.slot = m_varSlots[ptr];
              whole.push = isPushConstant(ptr);
              whole.typeId = rtype;
              assign(rid, flatLoad(whole, rtype));
            } else {
              assign(rid, expr(ptr));
            }
          } break;

          case spv::OpStore: {
            uint32_t ptr = ins.arg(1);

            if (isLegacy() && isClipDistancePointer(ptr)) {
              emitLegacyClipDistance(ins.arg(2));
              break;
            }

            if (m_flatPointers.count(ptr) || m_flatVars.count(ptr))
              return void(fail("Store to uniform array"));

            std::string dst = expr(ptr);
            std::string value = expr(ins.arg(2));

            // These GL builtins are int, the SPIR-V side often uses uint
            static const char* intBuiltins[] = { "gl_Layer", "gl_ViewportIndex",
              "gl_SampleMask", "gl_PrimitiveID", "gl_FragStencilRefARB" };

            for (const char* builtin : intBuiltins) {
              if (!dst.compare(0, std::strlen(builtin), builtin) && isUnsigned(resultType(ins.arg(2)))) {
                uint32_t n = componentCount(resultType(ins.arg(2)));
                value = (n == 1 ? std::string("int") : "ivec" + std::to_string(n)) + "(" + value + ")";
              }
            }

            line(dst + " = " + value + ";");
          } break;

          case spv::OpCopyObject:
            if (type(rtype).op == spv::OpTypeSampledImage || type(rtype).op == spv::OpTypePointer)
              m_exprs[rid] = expr(ins.arg(3));
            else
              assign(rid, expr(ins.arg(3)));
            break;

          case spv::OpSampledImage: {
            auto image = m_imageOf.find(ins.arg(3));
            auto sampler = m_samplerOf.find(ins.arg(4));

            if (image != m_imageOf.end() && sampler != m_samplerOf.end()) {
              m_exprs[rid] = comboName(image->second, sampler->second);
              m_imageOf[rid] = image->second;
            } else {
              m_exprs[rid] = expr(ins.arg(3));
            }
          } break;

          case spv::OpImage: {
            auto image = m_imageOf.find(ins.arg(3));

            if (image != m_imageOf.end()) {
              m_exprs[rid] = bareImageName(image->second);
              m_imageOf[rid] = image->second;
            } else {
              m_exprs[rid] = expr(ins.arg(3));
            }
          } break;

          case spv::OpCompositeConstruct: {
            std::string r = typeName(baseType(rtype)) + arraySuffix(rtype) + "(";
            for (uint32_t i = 3; i < ins.count; i++) {
              if (i > 3) r += ", ";
              r += expr(ins.arg(i));
            }
            assign(rid, r + ")");
          } break;

          case spv::OpCompositeExtract: {
            std::string r = expr(ins.arg(3));
            uint32_t t = resultType(ins.arg(3));

            for (uint32_t i = 4; i < ins.count; i++) {
              uint32_t idx = ins.arg(i);
              const SpvType& ct = type(t);

              if (ct.op == spv::OpTypeVector) {
                r += std::string(".") + "xyzw"[idx];
                t = ct.component;
              } else if (ct.op == spv::OpTypeStruct) {
                r += ".m" + std::to_string(idx);
                t = ct.members[idx];
              } else {
                r += "[" + std::to_string(idx) + "]";
                t = ct.component;
              }
            }

            assign(rid, r);
          } break;

          case spv::OpCompositeInsert: {
            assign(rid, expr(ins.arg(4)));
            std::string target = id(rid);
            uint32_t t = rtype;

            for (uint32_t i = 5; i < ins.count; i++) {
              uint32_t idx = ins.arg(i);
              const SpvType& ct = type(t);

              if (ct.op == spv::OpTypeVector) {
                target += std::string(".") + "xyzw"[idx];
                t = ct.component;
              } else if (ct.op == spv::OpTypeStruct) {
                target += ".m" + std::to_string(idx);
                t = ct.members[idx];
              } else {
                target += "[" + std::to_string(idx) + "]";
                t = ct.component;
              }
            }

            line(target + " = " + expr(ins.arg(3)) + ";");
          } break;

          case spv::OpVectorExtractDynamic:
            assign(rid, expr(ins.arg(3)) + "[" + intExpr(ins.arg(4)) + "]");
            break;

          case spv::OpVectorInsertDynamic:
            assign(rid, expr(ins.arg(3)));
            line(id(rid) + "[" + intExpr(ins.arg(5)) + "] = " + expr(ins.arg(4)) + ";");
            break;

          case spv::OpVectorShuffle: {
            uint32_t a = ins.arg(3);
            uint32_t b = ins.arg(4);
            uint32_t na = componentCount(resultType(a));
            bool allA = true, allB = true;

            for (uint32_t i = 5; i < ins.count; i++) {
              uint32_t idx = ins.arg(i);
              allA &= idx < na || idx == 0xFFFFFFFFu;
              allB &= idx >= na || idx == 0xFFFFFFFFu;
            }

            if (allA || allB) {
              std::string swizzle;
              for (uint32_t i = 5; i < ins.count; i++) {
                uint32_t idx = ins.arg(i);
                if (idx == 0xFFFFFFFFu) idx = allA ? 0 : na;
                swizzle += "xyzw"[allA ? idx : idx - na];
              }

              std::string src = expr(allA ? a : b);

              // No scalar swizzles before GLSL 4.20.
              if (componentCount(resultType(allA ? a : b)) == 1) {
                if (ins.count - 5 == 1)
                  assign(rid, src);
                else
                  assign(rid, castTo(rtype, src));
              } else {
                assign(rid, src + "." + swizzle);
              }
            } else {
              std::string r = typeName(rtype) + "(";
              for (uint32_t i = 5; i < ins.count; i++) {
                uint32_t idx = ins.arg(i);
                if (i > 5) r += ", ";
                if (idx == 0xFFFFFFFFu) idx = 0;
                uint32_t src = idx < na ? a : b;
                uint32_t comp = idx < na ? idx : idx - na;
                r += componentCount(resultType(src)) == 1
                  ? expr(src)
                  : expr(src) + "." + "xyzw"[comp];
              }
              assign(rid, r + ")");
            }
          } break;

          case spv::OpFAdd:
          case spv::OpIAdd:   assign(rid, binaryOp(ins, "+")); break;
          case spv::OpFSub:
          case spv::OpISub:   assign(rid, binaryOp(ins, "-")); break;
          case spv::OpFMul:
          case spv::OpIMul:
          case spv::OpVectorTimesScalar:
          case spv::OpMatrixTimesScalar:
          case spv::OpVectorTimesMatrix:
          case spv::OpMatrixTimesVector:
          case spv::OpMatrixTimesMatrix: assign(rid, binaryOp(ins, "*")); break;
          case spv::OpFDiv:
          case spv::OpSDiv:   assign(rid, binaryOp(ins, "/")); break;

          case spv::OpUDiv:
            assign(rid, "(" + signedOperand(ins.arg(3), false) + " / " + signedOperand(ins.arg(4), false) + ")");
            break;

          case spv::OpFNegate:
          case spv::OpSNegate:
            assign(rid, "(-" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpFMod:
            assign(rid, "mod(" + expr(ins.arg(3)) + ", " + expr(ins.arg(4)) + ")");
            break;

          case spv::OpFRem: {
            std::string a = expr(ins.arg(3)), b = expr(ins.arg(4));
            assign(rid, "(" + a + " - " + b + " * trunc(" + a + " / " + b + "))");
          } break;

          case spv::OpSRem:
          case spv::OpSMod:
          case spv::OpUMod:
            if (isLegacy()) {
              std::string a = expr(ins.arg(3)), b = expr(ins.arg(4));
              assign(rid, "(" + a + " - " + b + " * (" + a + " / " + b + "))");
            } else {
              assign(rid, binaryOp(ins, "%"));
            }
            break;

          case spv::OpDot:
            assign(rid, "dot(" + expr(ins.arg(3)) + ", " + expr(ins.arg(4)) + ")");
            break;

          case spv::OpTranspose:
            assign(rid, "transpose(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpOuterProduct:
            assign(rid, "outerProduct(" + expr(ins.arg(3)) + ", " + expr(ins.arg(4)) + ")");
            break;

          case spv::OpBitwiseAnd:
          case spv::OpBitwiseOr:
          case spv::OpBitwiseXor:
          case spv::OpNot:
          case spv::OpShiftLeftLogical:
          case spv::OpShiftRightLogical:
          case spv::OpShiftRightArithmetic:
          case spv::OpBitFieldUExtract:
          case spv::OpBitFieldSExtract:
          case spv::OpBitFieldInsert:
          case spv::OpBitCount:
          case spv::OpBitReverse:
            emitBitOp(ins);
            break;

          case spv::OpLogicalAnd:
          case spv::OpLogicalOr:
          case spv::OpLogicalEqual:
          case spv::OpLogicalNotEqual: {
            const char* op = ins.op == spv::OpLogicalAnd ? "&&"
                           : ins.op == spv::OpLogicalOr  ? "||"
                           : ins.op == spv::OpLogicalEqual ? "==" : "!=";
            uint32_t n = componentCount(rtype);

            if (n == 1) {
              assign(rid, binaryOp(ins, op));
            } else {
              std::string r = typeName(rtype) + "(";
              for (uint32_t i = 0; i < n; i++) {
                if (i) r += ", ";
                r += "(" + expr(ins.arg(3)) + "." + "xyzw"[i] + " " + op + " " + expr(ins.arg(4)) + "." + "xyzw"[i] + ")";
              }
              assign(rid, r + ")");
            }
          } break;

          case spv::OpLogicalNot:
            assign(rid, componentCount(rtype) == 1
              ? "(!" + expr(ins.arg(3)) + ")"
              : "not(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpSelect: {
            uint32_t cond = ins.arg(3);
            uint32_t n = componentCount(rtype);
            bool condValue;

            if (uniformCondition(cond, condValue)) {
              assign(rid, expr(condValue ? ins.arg(4) : ins.arg(5)));
              break;
            }

            if (componentCount(resultType(cond)) == 1 || n == 1) {
              assign(rid, "(" + expr(cond) + " ? " + expr(ins.arg(4)) + " : " + expr(ins.arg(5)) + ")");
            } else if (!isLegacy() && isFloat(rtype)) {
              assign(rid, "mix(" + expr(ins.arg(5)) + ", " + expr(ins.arg(4)) + ", " + expr(cond) + ")");
            } else {
              std::string r = typeName(rtype) + "(";
              for (uint32_t i = 0; i < n; i++) {
                std::string c(1, "xyzw"[i]);
                if (i) r += ", ";
                r += "(" + expr(cond) + "." + c + " ? " + expr(ins.arg(4)) + "." + c + " : " + expr(ins.arg(5)) + "." + c + ")";
              }
              assign(rid, r + ")");
            }
          } break;

          case spv::OpIEqual:
          case spv::OpFOrdEqual:
          case spv::OpFUnordEqual:
            assign(rid, compareOp(ins, "==", "equal"));
            break;

          case spv::OpINotEqual:
          case spv::OpFOrdNotEqual:
          case spv::OpFUnordNotEqual:
            assign(rid, compareOp(ins, "!=", "notEqual"));
            break;

          case spv::OpSLessThan:
          case spv::OpULessThan:
          case spv::OpFOrdLessThan:
          case spv::OpFUnordLessThan:
            assign(rid, compareOp(ins, "<", "lessThan"));
            break;

          case spv::OpSLessThanEqual:
          case spv::OpULessThanEqual:
          case spv::OpFOrdLessThanEqual:
          case spv::OpFUnordLessThanEqual:
            assign(rid, compareOp(ins, "<=", "lessThanEqual"));
            break;

          case spv::OpSGreaterThan:
          case spv::OpUGreaterThan:
          case spv::OpFOrdGreaterThan:
          case spv::OpFUnordGreaterThan:
            assign(rid, compareOp(ins, ">", "greaterThan"));
            break;

          case spv::OpSGreaterThanEqual:
          case spv::OpUGreaterThanEqual:
          case spv::OpFOrdGreaterThanEqual:
          case spv::OpFUnordGreaterThanEqual:
            assign(rid, compareOp(ins, ">=", "greaterThanEqual"));
            break;

          case spv::OpAny:
            assign(rid, componentCount(resultType(ins.arg(3))) == 1 ? expr(ins.arg(3)) : "any(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpAll:
            assign(rid, componentCount(resultType(ins.arg(3))) == 1 ? expr(ins.arg(3)) : "all(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpIsNan:
            assign(rid, isLegacy()
              ? "(" + expr(ins.arg(3)) + " != " + expr(ins.arg(3)) + ")"
              : "isnan(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpIsInf:
            assign(rid, isLegacy()
              ? "(abs(" + expr(ins.arg(3)) + ") > 3.402823466e+38)"
              : "isinf(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpConvertFToS:
          case spv::OpConvertFToU:
          case spv::OpConvertSToF:
          case spv::OpConvertUToF:
          case spv::OpSConvert:
          case spv::OpUConvert:
          case spv::OpFConvert:
            assign(rid, castTo(rtype, expr(ins.arg(3))));
            break;

          case spv::OpBitcast:
            emitBitcast(ins);
            break;

          case spv::OpDPdx:
          case spv::OpDPdxFine:
          case spv::OpDPdxCoarse:
            assign(rid, derivative("dFdx", ins.op == spv::OpDPdxFine, ins.op == spv::OpDPdxCoarse) + "(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpDPdy:
          case spv::OpDPdyFine:
          case spv::OpDPdyCoarse:
            assign(rid, derivative("dFdy", ins.op == spv::OpDPdyFine, ins.op == spv::OpDPdyCoarse) + "(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpFwidth:
          case spv::OpFwidthFine:
          case spv::OpFwidthCoarse:
            assign(rid, derivative("fwidth", ins.op == spv::OpFwidthFine, ins.op == spv::OpFwidthCoarse) + "(" + expr(ins.arg(3)) + ")");
            break;

          case spv::OpImageQueryLod:
            // Needs GLSL 4.00, which every mode that runs D3D10.1 has
            require("GL_ARB_texture_query_lod");
            assign(rid, castTo(rtype, "textureQueryLod(" + expr(ins.arg(3)) + ", "
              + pad1D(imageTypeOf(ins.arg(3)), expr(ins.arg(4)), componentCount(resultType(ins.arg(4))), false) + ")"));
            break;

          case spv::OpExtInst:
            emitExtInst(ins);
            break;

          case spv::OpFunctionCall: {
            std::string call = functionName(ins.arg(3)) + "(";
            for (uint32_t i = 4; i < ins.count; i++) {
              if (i > 4) call += ", ";
              call += expr(ins.arg(i));
            }
            call += ")";

            if (type(rtype).op == spv::OpTypeVoid)
              line(call + ";");
            else
              assign(rid, call);
          } break;

          case spv::OpImageSampleImplicitLod:
          case spv::OpImageSampleExplicitLod:
          case spv::OpImageSampleDrefImplicitLod:
          case spv::OpImageSampleDrefExplicitLod:
          case spv::OpImageSampleProjImplicitLod:
          case spv::OpImageSampleProjExplicitLod:
          case spv::OpImageSampleProjDrefImplicitLod:
          case spv::OpImageSampleProjDrefExplicitLod:
            emitImageSample(ins);
            break;

          case spv::OpImageFetch:
            emitImageFetch(ins);
            break;

          case spv::OpImageGather:
          case spv::OpImageDrefGather:
            emitImageGather(ins);
            break;

          case spv::OpImageQuerySizeLod:
          case spv::OpImageQuerySize:
            emitImageQuerySize(ins);
            break;

          case spv::OpImageQuerySamples:
            emitImageQuerySamples(ins);
            break;

          case spv::OpImageQueryLevels:
            if (isLegacy())
              assign(rid, "1");
            else if (imageTypeOf(ins.arg(3)).sampled == 2)
              assign(rid, castTo(rtype, "1"));
            else if (m_options.queryLevels && require("GL_ARB_texture_query_levels"))
              assign(rid, castTo(rtype, "textureQueryLevels(" + expr(ins.arg(3)) + ")"));
            else
              assign(rid, castTo(rtype, levelsUniform(expr(ins.arg(3)))));
            break;

          case spv::OpImageRead: {
            const SpvType& image = imageTypeOf(ins.arg(3));
            std::string object = expr(ins.arg(3));
            std::string range = image.dim == spv::DimBuffer ? bufferRange(object) : std::string();
            std::string r;

            if (range.empty()) {
              r = "imageLoad(" + object + ", " + imageCoord(image, ins.arg(4)) + ")";
            } else {
              std::string coord = imageCoord(ins.arg(4));
              r = "(uint(" + coord + ") < uint(" + range + ".y) ? imageLoad(" + object + ", "
                + coord + " + " + range + ".x) : " + imageVec4(image) + "(0))";
            }

            uint32_t n = componentCount(rtype);

            if (m_bgraImages.count(object))
              r = "(" + r + ").bgra";

            if (n != 4)
              r += "." + std::string("xyzw").substr(0, n);

            assign(rid, castTo(rtype, r));
          } break;

          case spv::OpImageWrite: {
            const SpvType& image = imageTypeOf(ins.arg(1));
            std::string object = expr(ins.arg(1));
            std::string range = image.dim == spv::DimBuffer ? bufferRange(object) : std::string();
            std::string coord = imageCoord(image, ins.arg(2));
            std::string data = imageVec4(image) + "(" + expr(ins.arg(3)) + ")";

            if (m_bgraImages.count(object))
              data = "(" + data + ").bgra";

            // Out of bounds stores are dropped with robust buffer access
            if (range.empty()) {
              line("imageStore(" + object + ", " + coord + ", " + data + ");");
            } else {
              line("if (uint(" + coord + ") < uint(" + range + ".y)) imageStore(" + object + ", "
                + coord + " + " + range + ".x, " + data + ");");
            }
          } break;

          case spv::OpImageTexelPointer: {
            TexelPointer ptr;
            ptr.image = expr(ins.arg(3));
            ptr.imageType = baseType(type(resultType(ins.arg(3))).component);
            ptr.coord = imageCoord(type(ptr.imageType), ins.arg(4));

            if (type(ptr.imageType).dim == spv::DimBuffer) {
              ptr.range = bufferRange(ptr.image);

              if (!ptr.range.empty()) {
                ptr.check = "uint(" + ptr.coord + ") < uint(" + ptr.range + ".y)";
                ptr.coord = ptr.coord + " + " + ptr.range + ".x";
              }
            }

            m_texelPointers[rid] = ptr;
          } break;

          case spv::OpAtomicLoad:
          case spv::OpAtomicStore:
          case spv::OpAtomicExchange:
          case spv::OpAtomicCompareExchange:
          case spv::OpAtomicIIncrement:
          case spv::OpAtomicIDecrement:
          case spv::OpAtomicIAdd:
          case spv::OpAtomicISub:
          case spv::OpAtomicSMin:
          case spv::OpAtomicUMin:
          case spv::OpAtomicSMax:
          case spv::OpAtomicUMax:
          case spv::OpAtomicAnd:
          case spv::OpAtomicOr:
          case spv::OpAtomicXor:
            emitAtomic(ins);
            break;

          case spv::OpArrayLength:
            assign(rid, castTo(rtype, expr(ins.arg(3)) + ".m" + std::to_string(ins.arg(4)) + ".length()"));
            break;

          case spv::OpControlBarrier:
            line("barrier();");
            break;

          case spv::OpDemoteToHelperInvocation:
            // Only emitted when the adapter reports demote
            m_extensions.insert("GL_EXT_demote_to_helper_invocation");
            line("demote;");
            break;

          case spv::OpIsHelperInvocationEXT:
            m_extensions.insert("GL_EXT_demote_to_helper_invocation");
            assign(rid, "helperInvocationEXT()");
            break;

          case spv::OpEmitVertex:
          case spv::OpEmitStreamVertex: {
            std::string copy = varyingCopyOut(std::string(m_indent * 2, ' '));

            if (!copy.empty())
              m_body << copy;

            if (appliesPosFixup())
              m_body << positionFixup(std::string(m_indent * 2, ' '));

            uint32_t stream = ins.op == spv::OpEmitStreamVertex ? streamIndex(ins.arg(1)) : 0u;

            if (stream) {
              hasGpuShader5();
              line("EmitStreamVertex(" + std::to_string(stream) + ");");
            } else {
              line("EmitVertex();");
            }
          } break;

          case spv::OpEndPrimitive:
            line("EndPrimitive();");
            break;

          case spv::OpEndStreamPrimitive: {
            uint32_t stream = streamIndex(ins.arg(1));

            if (stream) {
              hasGpuShader5();
              line("EndStreamPrimitive(" + std::to_string(stream) + ");");
            } else {
              line("EndPrimitive();");
            }
          } break;

          case spv::OpMemoryBarrier:
            line("memoryBarrier();");
            break;

          default:
            fail(str("Unsupported instruction ", ins.op));
            break;
        }
      }


      /// GL picks coarse or fine for the plain functions, Vulkan wants what was asked
      std::string derivative(const char* fn, bool fine, bool coarse) {
        if ((!fine && !coarse) || !m_options.derivativeControl)
          return fn;

        // Core only in GLSL 4.50, above every dialect we emit
        m_extensions.insert("GL_ARB_derivative_control");

        return std::string(fn) + (fine ? "Fine" : "Coarse");
      }


      /// 1D images are 2D textures one texel high in GL, so 1D
      /// coordinates get a second component. Arrays keep the layer
      /// last. Float coordinates sample the middle of the row.
      std::string pad1D(const SpvType& image, const std::string& coord, uint32_t count, bool integer) {
        if (image.dim != spv::Dim1D)
          return coord;

        std::string zero = integer ? "0" : "0.5";
        std::string vec = integer ? "ivec" : "vec";

        if (count == 1)
          return vec + "2(" + coord + ", " + zero + ")";

        std::string r = vec + std::to_string(count + 1) + "(" + coord + ".x, " + zero;

        for (uint32_t i = 1; i < count && i < 4; i++)
          r += std::string(", ") + coord + "." + "xyzw"[i];

        return r + ")";
      }


      /// Offsets and gradients get a zero second component instead
      std::string pad1DZero(const SpvType& image, const std::string& value, bool integer) {
        if (image.dim != spv::Dim1D || value.empty())
          return value;

        return integer
          ? "ivec2(" + value + ", 0)"
          : "vec2(" + value + ", 0.0)";
      }


      /// Name of the range uniform of a buffer resource, empty without one
      /// Rebuilds the texels of buffer views that GL texture buffers cannot
      /// hold, codes as in gl::TexelConversion. Signed normalized views read
      /// the unsigned format of the same size, packed and BGRA views read
      /// their bytes, so every bit of the memory comes through.
      std::string convertTexel(const std::string& value, const std::string& code, bool integer) {
        if (integer) {
          if (!std::exchange(m_texelHelperU, true)) {
            m_decls << "uvec4 dxgl_texel_u(uvec4 v, int c) {\n"
                       "  if ((c & 15) != 6) return v;\n"
                       "  uint w = v.x | (v.y << 8) | (v.z << 16) | (v.w << 24);\n"
                       "  return uvec4(w, w >> 10, w >> 20, w >> 30) & uvec4(1023u, 1023u, 1023u, 3u);\n"
                       "}\n";
          }

          return "dxgl_texel_u(" + value + ", " + code + ")";
        }

        if (!std::exchange(m_texelHelper, true)) {
          m_decls << "float dxgl_ufloat(uint x, uint mbits) {\n"
                     "  uint e = x >> mbits;\n"
                     "  float m = float(x & ((1u << mbits) - 1u)) / float(1u << mbits);\n"
                     "  if (e == 0u) return m * exp2(-14.0);\n"
                     "  if (e == 31u) return uintBitsToFloat(m != 0.0 ? 0x7fc00000u : 0x7f800000u);\n"
                     "  return exp2(float(e) - 15.0) * (1.0 + m);\n"
                     "}\n"
                     "vec4 dxgl_texel(vec4 v, int c) {\n"
                     "  int n = c >> 4;\n"
                     "  c &= 15;\n"
                     "  if (c == 0) return v;\n"
                     "  if (c == 3) return v.bgra;\n"
                     "  if (c <= 2) {\n"
                     "    float m = c == 1 ? 255.0 : 65535.0;\n"
                     "    vec4 b = floor(v * m + 0.5);\n"
                     "    b -= step(vec4(0.5 * m), b) * (m + 1.0);\n"
                     "    return mix(v, max(b / floor(0.5 * m), vec4(-1.0)), lessThan(ivec4(0, 1, 2, 3), ivec4(n)));\n"
                     "  }\n"
                     "  uvec4 b = uvec4(v * 255.0 + 0.5);\n"
                     "  uint w = b.x | (b.y << 8) | (b.z << 16) | (b.w << 24);\n"
                     "  if (c == 4) return vec4(uvec4(w, w >> 10, w >> 20, w >> 30) & uvec4(1023u, 1023u, 1023u, 3u)) / vec4(1023.0, 1023.0, 1023.0, 3.0);\n"
                     "  return vec4(dxgl_ufloat(w & 0x7ffu, 6u), dxgl_ufloat((w >> 11) & 0x7ffu, 6u), dxgl_ufloat(w >> 22, 5u), 1.0);\n"
                     "}\n";
        }

        return "dxgl_texel(" + value + ", " + code + ")";
      }


      std::string bufferRange(const std::string& object) const {
        return m_bufferRanges.count(object) ? object + "_range" : std::string();
      }


      std::string imageCoord(uint32_t coord) {
        uint32_t n = componentCount(resultType(coord));
        return (n == 1 ? std::string("int") : "ivec" + std::to_string(n)) + "(" + expr(coord) + ")";
      }


      std::string imageCoord(const SpvType& image, uint32_t coord) {
        return pad1D(image, imageCoord(coord), componentCount(resultType(coord)), true);
      }


      std::string imageVec4(const SpvType& image) {
        const SpvType& sampled = type(image.component);

        if (sampled.op == spv::OpTypeInt)
          return sampled.sign ? "ivec4" : "uvec4";

        return "vec4";
      }


      void emitAtomic(const SpvInstruction& ins) {
        bool hasResult = ins.op != spv::OpAtomicStore;
        uint32_t rtype = hasResult ? ins.arg(1) : 0u;
        uint32_t rid = hasResult ? ins.arg(2) : 0u;
        uint32_t ptr = hasResult ? ins.arg(3) : ins.arg(1);

        auto texel = m_texelPointers.find(ptr);
        bool image = texel != m_texelPointers.end();

        // Value operands sit behind scope and semantics
        uint32_t valueIdx = hasResult ? 6 : 4;

        std::string valueType;
        bool isSignedTarget;

        if (image) {
          const SpvType& t = type(texel->second.imageType);
          isSignedTarget = type(t.component).sign;
        } else {
          isSignedTarget = isSigned(type(resultType(ptr)).component);
        }

        valueType = isSignedTarget ? "int" : "uint";

        auto value = [&] (uint32_t idx) {
          return valueType + "(" + expr(ins.arg(idx)) + ")";
        };

        std::string target = image
          ? texel->second.image + ", " + texel->second.coord
          : expr(ptr);
        std::string prefix = image ? "imageAtomic" : "atomic";
        std::string call;

        // GLSL picks signed or unsigned min and max from the type of the
        // memory, SPIR-V from the instruction. Mismatches loop on a
        // compare and swap with the right comparison instead.
        bool signedOp = ins.op == spv::OpAtomicSMin || ins.op == spv::OpAtomicSMax;
        bool unsignedOp = ins.op == spv::OpAtomicUMin || ins.op == spv::OpAtomicUMax;

        if ((signedOp && !isSignedTarget) || (unsignedOp && isSignedTarget)) {
          bool isMax = ins.op == spv::OpAtomicSMax || ins.op == spv::OpAtomicUMax;
          std::string compType = signedOp ? "int" : "uint";
          std::string cur = "dxgl_at" + std::to_string(m_tempCounter++);
          std::string prev = "dxgl_at" + std::to_string(m_tempCounter++);
          std::string load = image ? "imageLoad(" + target + ").x" : target;
          std::string swap = image ? "imageAtomicCompSwap(" + target + ", " : "atomicCompSwap(" + target + ", ";
          std::string desired = valueType + "(" + (isMax ? "max(" : "min(") + compType + "(" + cur + "), "
            + compType + "(" + expr(ins.arg(valueIdx)) + ")))";

          std::string guard = image && !texel->second.check.empty() ? texel->second.check : "true";

          line(valueType + " " + cur + " = " + valueType + "(0);");
          line("if (" + guard + ") {");
          line("  " + cur + " = " + load + ";");
          line("  for (;;) {");
          line("    " + valueType + " " + prev + " = " + swap + cur + ", " + desired + ");");
          line("    if (" + prev + " == " + cur + ") break;");
          line("    " + cur + " = " + prev + ";");
          line("  }");
          line("}");

          assign(rid, castTo(rtype, cur));
          return;
        }

        switch (ins.op) {
          case spv::OpAtomicLoad:
            call = image ? "imageLoad(" + target + ").x" : target;
            break;

          case spv::OpAtomicStore:
            if (image && !texel->second.check.empty())
              line("if (" + texel->second.check + ") imageAtomicExchange(" + target + ", " + value(valueIdx) + ");");
            else if (image)
              line("imageAtomicExchange(" + target + ", " + value(valueIdx) + ");");
            else
              line("atomicExchange(" + target + ", " + value(valueIdx) + ");");
            return;

          case spv::OpAtomicExchange:
            call = prefix + "Exchange(" + target + ", " + value(valueIdx) + ")";
            break;

          case spv::OpAtomicCompareExchange:
            // Two memory semantics operands, then value and comparator
            call = prefix + "CompSwap(" + target + ", " + value(8) + ", " + value(7) + ")";
            break;

          case spv::OpAtomicIIncrement:
            call = prefix + "Add(" + target + ", " + valueType + "(1))";
            break;

          case spv::OpAtomicIDecrement:
            call = prefix + "Add(" + target + ", " + valueType + "(-1))";
            break;

          case spv::OpAtomicIAdd: call = prefix + "Add(" + target + ", " + value(valueIdx) + ")"; break;
          case spv::OpAtomicISub: call = prefix + "Add(" + target + ", -" + value(valueIdx) + ")"; break;
          case spv::OpAtomicSMin:
          case spv::OpAtomicUMin: call = prefix + "Min(" + target + ", " + value(valueIdx) + ")"; break;
          case spv::OpAtomicSMax:
          case spv::OpAtomicUMax: call = prefix + "Max(" + target + ", " + value(valueIdx) + ")"; break;
          case spv::OpAtomicAnd:  call = prefix + "And(" + target + ", " + value(valueIdx) + ")"; break;
          case spv::OpAtomicOr:   call = prefix + "Or(" + target + ", " + value(valueIdx) + ")"; break;
          case spv::OpAtomicXor:  call = prefix + "Xor(" + target + ", " + value(valueIdx) + ")"; break;

          default:
            fail(str("Unsupported atomic ", ins.op));
            return;
        }

        // Out of bounds atomics do nothing and return zero
        if (image && !texel->second.check.empty())
          call = "(" + texel->second.check + " ? " + call + " : " + valueType + "(0))";

        assign(rid, castTo(rtype, call));
      }


      void emitBitOp(const SpvInstruction& ins) {
        uint32_t rtype = ins.arg(1);
        uint32_t rid = ins.arg(2);

        // Folding gets rid of nearly all bit ops since they mostly work
        // on spec constants. Whatever is left cannot be done in GLSL 1.20.
        if (isLegacy())
          return void(fail(str("Integer bit operation ", ins.op, " in GLSL 1.20")));

        bool unsignedResult = isUnsigned(rtype);

        switch (ins.op) {
          case spv::OpBitwiseAnd: assign(rid, binaryOp(ins, "&")); break;
          case spv::OpBitwiseOr:  assign(rid, binaryOp(ins, "|")); break;
          case spv::OpBitwiseXor: assign(rid, binaryOp(ins, "^")); break;
          case spv::OpNot:        assign(rid, "(~" + expr(ins.arg(3)) + ")"); break;
          case spv::OpShiftLeftLogical:
            assign(rid, "(" + expr(ins.arg(3)) + " << " + expr(ins.arg(4)) + ")");
            break;

          case spv::OpShiftRightLogical: {
            std::string r = "(" + signedOperand(ins.arg(3), false) + " >> " + expr(ins.arg(4)) + ")";
            assign(rid, unsignedResult ? r : castTo(rtype, r));
          } break;

          case spv::OpShiftRightArithmetic: {
            std::string r = "(" + signedOperand(ins.arg(3), true) + " >> " + expr(ins.arg(4)) + ")";
            assign(rid, unsignedResult ? castTo(rtype, r) : r);
          } break;

          case spv::OpBitFieldUExtract: {
            std::string base = signedOperand(ins.arg(3), false);
            std::string count = expr(ins.arg(5));
            std::string mask = "((1u << " + count + ") - 1u)";
            const SpvConstant* c = constant(ins.arg(5));

            if (c && c->values[0] >= 32)
              assign(rid, castTo(rtype, "(" + base + " >> " + expr(ins.arg(4)) + ")"));
            else
              assign(rid, castTo(rtype, "((" + base + " >> " + expr(ins.arg(4)) + ") & " + mask + ")"));
          } break;

          case spv::OpBitFieldSExtract: {
            std::string base = signedOperand(ins.arg(3), true);
            std::string off = "int(" + expr(ins.arg(4)) + ")";
            std::string count = "int(" + expr(ins.arg(5)) + ")";

            if (hasGpuShader5()) {
              assign(rid, castTo(rtype, "bitfieldExtract(" + base + ", " + off + ", " + count + ")"));
            } else {
              // Shift the field to the top, then sign extend it back down
              uint32_t n = componentCount(rtype);
              std::string zero = (n == 1 ? std::string("int") : "ivec" + std::to_string(n)) + "(0)";
              assign(rid, castTo(rtype, "(" + count + " == 0 ? " + zero + " : "
                "((" + base + " << (32 - " + off + " - " + count + ")) >> (32 - " + count + ")))"));
            }
          } break;

          case spv::OpBitFieldInsert: {
            bool s = !unsignedResult;
            std::string base = signedOperand(ins.arg(3), s);
            std::string insert = signedOperand(ins.arg(4), s);
            std::string off = "int(" + expr(ins.arg(5)) + ")";
            std::string count = "int(" + expr(ins.arg(6)) + ")";

            if (hasGpuShader5()) {
              assign(rid, "bitfieldInsert(" + base + ", " + insert + ", " + off + ", " + count + ")");
            } else {
              std::string one = s ? "1" : "1u";
              std::string mask = "(" + count + " >= 32 ? ~" + (s ? "0" : "0u") + " : ((" + one + " << " + count + ") - " + one + "))";
              assign(rid, "((" + base + " & ~(" + mask + " << " + off + ")) | ((" + insert + " & " + mask + ") << " + off + "))");
            }
          } break;

          case spv::OpBitCount:
            if (!hasGpuShader5())
              return void(fail("Bit count needs GLSL 4.00"));
            assign(rid, castTo(rtype, "bitCount(" + expr(ins.arg(3)) + ")"));
            break;

          case spv::OpBitReverse:
            if (!hasGpuShader5())
              return void(fail("Bit reverse needs GLSL 4.00"));
            assign(rid, "bitfieldReverse(" + expr(ins.arg(3)) + ")");
            break;

          default:
            fail(str("Unsupported bit operation ", ins.op));
            break;
        }
      }


      void emitBitcast(const SpvInstruction& ins) {
        uint32_t rtype = ins.arg(1);
        uint32_t rid = ins.arg(2);
        uint32_t src = ins.arg(3);
        uint32_t stype = resultType(src);
        uint32_t n = componentCount(rtype);

        if (isLegacy()) {
          if (isInt(rtype) == isInt(stype))
            return assign(rid, expr(src));
          return void(fail("Bitcast between float and integer in GLSL 1.20"));
        }

        std::string vec = n == 1 ? "" : std::to_string(n);

        if (isFloat(rtype) && isSigned(stype))
          assign(rid, "intBitsToFloat(" + expr(src) + ")");
        else if (isFloat(rtype) && isUnsigned(stype))
          assign(rid, "uintBitsToFloat(" + expr(src) + ")");
        else if (isSigned(rtype) && isFloat(stype))
          assign(rid, "floatBitsToInt(" + expr(src) + ")");
        else if (isUnsigned(rtype) && isFloat(stype))
          assign(rid, "floatBitsToUint(" + expr(src) + ")");
        else
          assign(rid, castTo(rtype, expr(src)));
      }


      void emitExtInst(const SpvInstruction& ins) {
        uint32_t rtype = ins.arg(1);
        uint32_t rid = ins.arg(2);

        if (ins.arg(3) != m_glslExt)
          return void(fail("Unsupported extended instruction set"));

        uint32_t op = ins.arg(4);

        auto args = [this, &ins, rtype] () {
          std::string r;
          uint32_t n = componentCount(rtype);

          for (uint32_t i = 5; i < ins.count; i++) {
            if (i > 5) r += ", ";

            // Some generated code mixes vector sizes, truncate to the result size.
            uint32_t m = componentCount(resultType(ins.arg(i)));

            if (n > 1 && m > n && isFloat(rtype))
              r += typeName(rtype) + "(" + expr(ins.arg(i)) + ")";
            else
              r += expr(ins.arg(i));
          }
          return r;
        };

        auto call = [&] (const char* fn) {
          assign(rid, std::string(fn) + "(" + args() + ")");
        };

        std::string a = ins.count > 5 ? expr(ins.arg(5)) : std::string();

        switch (op) {
          case GLSLstd450Round:
            if (isLegacy()) assign(rid, "floor(" + a + " + 0.5)");
            else call("round");
            break;

          case GLSLstd450RoundEven:
            if (isLegacy()) assign(rid, "floor(" + a + " + 0.5)");
            else call("roundEven");
            break;

          case GLSLstd450Trunc:
            if (isLegacy()) assign(rid, "(sign(" + a + ") * floor(abs(" + a + ")))");
            else call("trunc");
            break;

          case GLSLstd450FAbs:
          case GLSLstd450SAbs:        call("abs"); break;
          case GLSLstd450FSign:
          case GLSLstd450SSign:       call("sign"); break;
          case GLSLstd450Floor:       call("floor"); break;
          case GLSLstd450Ceil:        call("ceil"); break;
          case GLSLstd450Fract:       call("fract"); break;
          case GLSLstd450Radians:     call("radians"); break;
          case GLSLstd450Degrees:     call("degrees"); break;
          case GLSLstd450Sin:         call("sin"); break;
          case GLSLstd450Cos:         call("cos"); break;
          case GLSLstd450Tan:         call("tan"); break;
          case GLSLstd450Asin:        call("asin"); break;
          case GLSLstd450Acos:        call("acos"); break;
          case GLSLstd450Atan:        call("atan"); break;
          case GLSLstd450Atan2:       call("atan"); break;
          case GLSLstd450Pow:         call("pow"); break;
          case GLSLstd450Exp:         call("exp"); break;
          case GLSLstd450Log:         call("log"); break;
          case GLSLstd450Exp2:        call("exp2"); break;
          case GLSLstd450Log2:        call("log2"); break;
          case GLSLstd450Sqrt:        call("sqrt"); break;
          case GLSLstd450InverseSqrt: call("inversesqrt"); break;
          case GLSLstd450Determinant: call("determinant"); break;
          case GLSLstd450FMin:
          case GLSLstd450UMin:
          case GLSLstd450SMin:
          case GLSLstd450NMin:        call("min"); break;
          case GLSLstd450FMax:
          case GLSLstd450UMax:
          case GLSLstd450SMax:
          case GLSLstd450NMax:        call("max"); break;
          case GLSLstd450FClamp:
          case GLSLstd450UClamp:
          case GLSLstd450SClamp:
          case GLSLstd450NClamp:      call("clamp"); break;
          case GLSLstd450FMix:        call("mix"); break;
          case GLSLstd450Step:        call("step"); break;
          case GLSLstd450SmoothStep:  call("smoothstep"); break;
          case GLSLstd450Length:      call("length"); break;
          case GLSLstd450Distance:    call("distance"); break;
          case GLSLstd450Cross:       call("cross"); break;
          case GLSLstd450Normalize:   call("normalize"); break;
          case GLSLstd450FaceForward: call("faceforward"); break;
          case GLSLstd450Reflect:     call("reflect"); break;
          case GLSLstd450Refract:     call("refract"); break;

          case GLSLstd450Fma:
            assign(rid, "(" + expr(ins.arg(5)) + " * " + expr(ins.arg(6)) + " + " + expr(ins.arg(7)) + ")");
            break;

          case GLSLstd450FindILsb:
          case GLSLstd450FindSMsb:
          case GLSLstd450FindUMsb:
            if (!hasGpuShader5())
              return void(fail("Bit search needs GLSL 4.00"));
            assign(rid, castTo(rtype, std::string(op == GLSLstd450FindILsb ? "findLSB(" : "findMSB(")
              + signedOperand(ins.arg(5), op == GLSLstd450FindSMsb) + ")"));
            break;

          case GLSLstd450UnpackUnorm4x8:
            if (hasGpuShader5()) call("unpackUnorm4x8");
            else assign(rid, "(vec4((uvec4(" + signedOperand(ins.arg(5), false) + ") >> uvec4(0u, 8u, 16u, 24u)) & 0xffu) / 255.0)");
            break;

          case GLSLstd450PackUnorm4x8:
            if (hasGpuShader5()) {
              call("packUnorm4x8");
            } else {
              std::string v = "uvec4(round(clamp(" + a + ", 0.0, 1.0) * 255.0))";
              assign(rid, "(" + v + ".x | (" + v + ".y << 8u) | (" + v + ".z << 16u) | (" + v + ".w << 24u))");
            }
            break;

          case GLSLstd450UnpackSnorm4x8:
          case GLSLstd450PackSnorm4x8:
          case GLSLstd450UnpackUnorm2x16:
          case GLSLstd450PackUnorm2x16:
          case GLSLstd450UnpackSnorm2x16:
          case GLSLstd450PackSnorm2x16:
          case GLSLstd450UnpackHalf2x16:
          case GLSLstd450PackHalf2x16: {
            if (!require("GL_ARB_shading_language_packing"))
              return void(fail(str("Packing instruction ", op, " needs GLSL 4.20")));

            static const std::pair<uint32_t, const char*> names[] = {
              { GLSLstd450UnpackSnorm4x8,  "unpackSnorm4x8"  }, { GLSLstd450PackSnorm4x8,  "packSnorm4x8"  },
              { GLSLstd450UnpackUnorm2x16, "unpackUnorm2x16" }, { GLSLstd450PackUnorm2x16, "packUnorm2x16" },
              { GLSLstd450UnpackSnorm2x16, "unpackSnorm2x16" }, { GLSLstd450PackSnorm2x16, "packSnorm2x16" },
              { GLSLstd450UnpackHalf2x16,  "unpackHalf2x16"  }, { GLSLstd450PackHalf2x16,  "packHalf2x16"  },
            };

            for (const auto& n : names) {
              if (n.first == op)
                call(n.second);
            }
          } break;

          case GLSLstd450MatrixInverse:
            if (isLegacy()) fail("Matrix inverse in GLSL 1.20");
            else call("inverse");
            break;

          default:
            fail(str("Unsupported GLSL.std.450 instruction ", op));
            break;
        }
      }


      struct ImageOperands {
        std::string bias, lod, gradX, gradY, offset, sample, minLod;
      };


      ImageOperands parseImageOperands(const SpvInstruction& ins, uint32_t idx) {
        ImageOperands r;

        if (idx >= ins.count)
          return r;

        uint32_t mask = ins.arg(idx++);

        if (mask & spv::ImageOperandsBiasMask)         r.bias  = expr(ins.arg(idx++));
        if (mask & spv::ImageOperandsLodMask)          r.lod   = expr(ins.arg(idx++));
        if (mask & spv::ImageOperandsGradMask)       { r.gradX = expr(ins.arg(idx++)); r.gradY = expr(ins.arg(idx++)); }
        if (mask & spv::ImageOperandsConstOffsetMask)  r.offset = expr(ins.arg(idx++));
        if (mask & spv::ImageOperandsOffsetMask)       r.offset = expr(ins.arg(idx++));
        if (mask & spv::ImageOperandsConstOffsetsMask) idx++;
        if (mask & spv::ImageOperandsSampleMask)       r.sample = expr(ins.arg(idx++));
        if (mask & spv::ImageOperandsMinLodMask)       r.minLod = expr(ins.arg(idx++));

        return r;
      }


      std::string sampleOperand(const SpvInstruction& ins) {
        ImageOperands ops = parseImageOperands(ins, 5);
        return ops.sample.empty() ? "0" : ops.sample;
      }


      const SpvType& imageTypeOf(uint32_t sampledImage) {
        uint32_t t = resultType(sampledImage);

        if (type(t).op == spv::OpTypePointer)
          t = type(t).component;

        t = baseType(t);

        if (type(t).op == spv::OpTypeSampledImage)
          t = type(t).component;

        return type(t);
      }


      void emitImageSample(const SpvInstruction& ins) {
        uint32_t rtype = ins.arg(1);
        uint32_t rid = ins.arg(2);
        std::string sampler = expr(ins.arg(3));
        std::string coord = expr(ins.arg(4));
        uint32_t coordType = resultType(ins.arg(4));
        uint32_t coordCount = componentCount(coordType);

        bool dref = ins.op == spv::OpImageSampleDrefImplicitLod
                 || ins.op == spv::OpImageSampleDrefExplicitLod
                 || ins.op == spv::OpImageSampleProjDrefImplicitLod
                 || ins.op == spv::OpImageSampleProjDrefExplicitLod;

        bool proj = ins.op == spv::OpImageSampleProjImplicitLod
                 || ins.op == spv::OpImageSampleProjExplicitLod
                 || ins.op == spv::OpImageSampleProjDrefImplicitLod
                 || ins.op == spv::OpImageSampleProjDrefExplicitLod;

        std::string drefValue;
        uint32_t operandIdx = 5;

        if (dref) {
          drefValue = expr(ins.arg(operandIdx++));
          markShadow(ins.arg(3));
        }

        ImageOperands ops = parseImageOperands(ins, operandIdx);
        const SpvType& image = imageTypeOf(ins.arg(3));

        if (image.dim == spv::Dim1D) {
          coord = pad1D(image, coord, coordCount, false);
          coordCount += 1;
          ops.gradX  = pad1DZero(image, ops.gradX, false);
          ops.gradY  = pad1DZero(image, ops.gradY, false);
          ops.offset = pad1DZero(image, ops.offset, true);
        }

        uint32_t dims = 2;
        switch (image.dim) {
          case spv::Dim3D:
          case spv::DimCube: dims = 3; break;
          default:           dims = 2; break;
        }

        if (image.arrayed)
          dims += 1;

        auto swz = [] (uint32_t n) {
          return std::string("xyzw").substr(0, n);
        };

        std::string c;

        // No projective lookups for cubes and arrays, divide by q ourselves.
        bool manualProj = proj && (image.dim == spv::DimCube || image.arrayed
          || (dref && dims > 2));

        if (manualProj) {
          std::string q = coordCount > dims ? coord + "." + "xyzw"[dims] : "1.0";
          std::string base = "(" + (coordCount > 1 ? coord + "." + swz(dims) : coord) + " / " + q + ")";

          if (dref)
            c = "vec" + std::to_string(dims + 1) + "(" + base + ", " + drefValue + ")";
          else
            c = base;

          proj = false;
        } else if (proj) {
          std::string q = coordCount > dims ? coord + "." + "xyzw"[dims] : "1.0";
          std::string base = coordCount > 1 ? coord + "." + swz(dims) : coord;

          if (dref)
            c = "vec4(" + base + ", " + drefValue + ", " + q + ")";
          else
            c = "vec" + std::to_string(dims + 1) + "(" + base + ", " + q + ")";
        } else {
          std::string base = coordCount > dims ? coord + "." + swz(dims) : coord;

          if (dref)
            c = "vec" + std::to_string(dims + 1) + "(" + base + ", " + drefValue + ")";
          else
            c = base;
        }

        std::string fn;
        std::string extra;

        // No textureLod for shadow arrays and cubes. Zero gradients pick
        // the base level, which is what D3D comparisons at LOD 0 want.
        bool noShadowLod = dref && !isLegacy() && (image.arrayed || image.dim == spv::DimCube);

        if (!ops.gradX.empty()) {
          fn = "textureGrad";
          extra = ", " + ops.gradX + ", " + ops.gradY;
        } else if (!ops.lod.empty() && noShadowLod) {
          std::string zero = image.dim == spv::DimCube ? "vec3(0.0)" : "vec2(0.0)";
          fn = "textureGrad";
          extra = ", " + zero + ", " + zero;
        } else if (!ops.lod.empty()) {
          fn = "textureLod";
          extra = ", " + ops.lod;
        } else {
          fn = "texture";
          if (!ops.bias.empty())
            extra = ", " + ops.bias;
        }

        if (proj)
          fn += fn == "texture" ? "Proj" : "";

        if (proj && fn != "textureProj") {
          fn = fn == "textureLod" ? "textureProjLod" : "textureProjGrad";
        }

        if (!ops.offset.empty() && !isLegacy()) {
          fn += "Offset";
          extra += ", " + ops.offset;
        }

        std::string result;

        if (isLegacy()) {
          result = legacySample(fn, image, dref, sampler, c, extra);
        } else {
          result = fn + "(" + sampler + ", " + c + extra + ")";
        }

        if (dref && componentCount(rtype) == 1 && isLegacy())
          result += ".r";

        assign(rid, result);
      }


      std::string legacySample(const std::string& fn, const SpvType& image, bool dref,
          const std::string& sampler, const std::string& coord, const std::string& extra) {
        std::string dim;

        // 1D images are 2D textures, coordinates are padded already
        switch (image.dim) {
          case spv::Dim3D:   dim = "3D"; break;
          case spv::DimCube: dim = "Cube"; break;
          default:           dim = "2D"; break;
        }

        std::string base = dref ? "shadow" + dim : "texture" + dim;
        std::string suffix;

        if (fn == "textureProj") {
          suffix = "Proj";
        } else if (fn == "textureLod") {
          suffix = "Lod";
        } else if (fn == "textureProjLod") {
          suffix = "ProjLod";
        } else if (fn == "textureGrad") {
          suffix = "GradARB";
        } else if (fn == "textureProjGrad") {
          suffix = "ProjGradARB";
        }

        // ARB_shader_texture_lod has the Lod functions under their vertex
        // shader names and Grad ones with an ARB suffix. No cube Dref.
        if (dref && image.dim == spv::DimCube)
          fail("Cube map depth comparison in GLSL 1.20");

        std::string result = base + suffix + "(" + sampler + ", " + coord + extra + ")";

        // Depth comparisons return the same value in every channel
        return dref ? result : swizzleUniform(sampler, result);
      }


      /// Applies the view swizzle as a matrix and a constant, for
      /// drivers without texture swizzle. Only GLSL 1.20 needs it,
      /// every driver that runs Main mode has texture swizzle.
      std::string swizzleUniform(const std::string& sampler, const std::string& value) {
        if (!m_options.emulateSwizzle)
          return signUniform(sampler, value);

        std::string name = sampler + "_swz";

        if (m_sizeUniforms.insert(name).second) {
          m_decls << "uniform mat4 " << name << ";\n";
          m_decls << "uniform vec4 " << name << "c;\n";

          GlslResource res;
          res.slot = m_samplerSlots[sampler];
          res.kind = GlslResourceKind::TextureSwizzle;
          res.name = name;
          m_result.resources.push_back(res);
        }

        return "(" + name + " * " + value + " + " + name + "c)";
      }


      /// Maps samples of biased signed storage back to signed values,
      /// on top of a swizzle the driver applies itself
      std::string signUniform(const std::string& sampler, const std::string& value) {
        if (!m_options.emulateSigned)
          return value;

        std::string name = sampler + "_sgn";

        if (m_sizeUniforms.insert(name).second) {
          m_decls << "uniform vec4 " << name << ";\n";
          m_decls << "uniform vec4 " << name << "c;\n";

          GlslResource res;
          res.slot = m_samplerSlots[sampler];
          res.kind = GlslResourceKind::TextureSign;
          res.name = name;
          m_result.resources.push_back(res);
        }

        return "(" + value + " * " + name + " + " + name + "c)";
      }


      /// Level count of the bound view, for drivers without textureQueryLevels
      std::string levelsUniform(const std::string& sampler) {
        std::string name = sampler + "_levels";

        if (m_sizeUniforms.insert(name).second) {
          m_decls << "uniform int " << name << ";\n";

          GlslResource res;
          res.slot = m_samplerSlots[sampler];
          res.kind = GlslResourceKind::TextureLevels;
          res.name = name;
          m_result.resources.push_back(res);
        }

        return name;
      }


      std::string sizeUniform(const std::string& sampler) {
        std::string name = sampler + "_size";

        if (m_sizeUniforms.insert(name).second) {
          m_decls << "uniform vec3 " << name << ";\n";

          GlslResource res;
          res.slot = m_samplerSlots[sampler];
          res.kind = GlslResourceKind::TextureSize;
          res.name = name;
          m_result.resources.push_back(res);
        }

        return name;
      }


      void emitImageFetch(const SpvInstruction& ins) {
        uint32_t rid = ins.arg(2);

        if (isLegacy()) {
          // texelFetch emulation, sample the texel center at an explicit LOD.
          const SpvType& image = imageTypeOf(ins.arg(3));
          std::string sampler = expr(ins.arg(3));
          ImageOperands ops = parseImageOperands(ins, 5);
          std::string lod = ops.lod.empty() ? "0.0" : "float(" + ops.lod + ")";

          // The size uniform holds the first level, halve it per level
          std::string size = "max(floor(" + sizeUniform(sampler) + " / exp2(" + lod + ")), vec3(1.0))";

          if (image.dim == spv::Dim3D) {
            assign(rid, swizzleUniform(sampler, "texture3DLod(" + sampler + ", (vec3(" + expr(ins.arg(4)) + ") + 0.5) / " + size + ", " + lod + ")"));
          } else if (image.dim == spv::Dim2D) {
            assign(rid, swizzleUniform(sampler, "texture2DLod(" + sampler + ", (vec2(" + expr(ins.arg(4)) + ") + 0.5) / " + size + ".xy, " + lod + ")"));
          } else {
            fail("Texel fetch on unsupported image type in GLSL 1.20");
          }
          return;
        }

        const SpvType& image = imageTypeOf(ins.arg(3));
        ImageOperands ops = parseImageOperands(ins, 5);
        std::string lod = ops.lod.empty() ? "0" : ops.lod;

        if (image.dim == spv::DimBuffer) {
          std::string object = expr(ins.arg(3));
          std::string coord = "int(" + expr(ins.arg(4)) + ")";
          std::string range = bufferRange(object);

          if (range.empty()) {
            assign(rid, "texelFetch(" + object + ", " + coord + ")");
          } else {
            std::string zero = imageVec4(image) + "(0)";
            std::string fetch = "(uint(" + coord + ") < uint(" + range + ".y) ? texelFetch(" + object + ", "
              + coord + " + " + range + ".x) : " + zero + ")";

            const SpvType& component = type(image.component);

            if (component.op == spv::OpTypeFloat || (component.op == spv::OpTypeInt && !component.sign))
              fetch = convertTexel(fetch, range + ".z", component.op == spv::OpTypeInt);

            assign(rid, fetch);
          }
        } else
        {
          uint32_t n = componentCount(resultType(ins.arg(4)));
          std::string coord = pad1D(image, (n == 1 ? std::string("int") : "ivec" + std::to_string(n)) + "(" + expr(ins.arg(4)) + ")", n, true);
          std::string object = expr(ins.arg(3));

          if (image.dim == spv::Dim1D)
            n += 1;

          // Multisampled fetches take a sample index instead of a LOD
          std::string last = image.ms ? "int(" + sampleOperand(ins) + ")" : "int(" + lod + ")";
          std::string fetch;
          std::string where = coord;

          if (!ops.offset.empty() && !image.ms) {
            std::string offset = pad1DZero(image, ops.offset, true);
            fetch = "texelFetchOffset(" + object + ", " + coord + ", " + last + ", " + offset + ")";
            where = "(" + coord + " + " + offset + ")";
          } else {
            fetch = "texelFetch(" + object + ", " + coord + ", " + last + ")";
          }

          // Out of range fetches are undefined in GL (GL 4.6 section
          // 11.1.3.2), D3D and robust Vulkan return zero
          std::string size = image.ms ? "textureSize(" + object + ")" : "textureSize(" + object + ", " + last + ")";
          std::string check = n == 1
            ? "uint(" + where + ") < uint(" + size + ")"
            : "all(lessThan(uvec" + std::to_string(n) + "(" + where + "), uvec" + std::to_string(n) + "(" + size + ")))";

          if (!image.ms && m_options.queryLevels) {
            require("GL_ARB_texture_query_levels");
            check = "uint(" + last + ") < uint(textureQueryLevels(" + object + ")) && " + check;
          } else if (image.ms && m_options.textureSamples) {
            // Core only in GLSL 4.50
            m_extensions.insert("GL_ARB_shader_texture_image_samples");
            check = "uint(" + last + ") < uint(textureSamples(" + object + ")) && " + check;
          }

          assign(rid, "((" + check + ") ? " + fetch + " : " + imageVec4(image) + "(0))");
        }
      }


      void emitLegacyGather(const SpvInstruction& ins, bool dref) {
        // D3D9 fetch4 on GLSL 1.20: read the four texels of the bilinear
        // footprint at their centers from the base level, in the order
        // textureGather returns them (GL 4.6 section 8.14.1)
        uint32_t rid = ins.arg(2);
        const SpvType& image = imageTypeOf(ins.arg(3));

        if (image.dim != spv::Dim2D || image.arrayed)
          return void(fail("Texture gather on other than 2D textures in GLSL 1.20"));

        std::string sampler = expr(ins.arg(3));
        std::string size = sizeUniform(sampler) + ".xy";
        std::string name = "_g" + std::to_string(rid);

        ImageOperands ops = parseImageOperands(ins, 6);

        line("vec2 " + name + "f = floor(" + expr(ins.arg(4)) + ".xy * " + size + " - 0.5);");

        if (!ops.offset.empty())
          line(name + "f += vec2(" + ops.offset + ");");

        line("vec2 " + name + "a = (" + name + "f + 0.5) / " + size + ";");
        line("vec2 " + name + "b = (" + name + "f + 1.5) / " + size + ";");

        std::string component;

        if (dref) {
          markShadow(ins.arg(3));
        } else {
          auto c = m_constants.find(ins.arg(5));
          uint32_t index = c != m_constants.end() && !c->second.values.empty() ? c->second.values[0] : 0u;
          component = std::string(".") + "xyzw"[std::min(index, 3u)];
        }

        auto texel = [&] (const std::string& u, const std::string& v) {
          std::string coord = "vec2(" + name + u + ", " + name + v + ")";

          if (dref)
            return "shadow2DLod(" + sampler + ", vec3(" + coord + ", " + expr(ins.arg(5)) + "), 0.0).x";

          return swizzleUniform(sampler, "texture2DLod(" + sampler + ", " + coord + ", 0.0)") + component;
        };

        assign(rid, "vec4(" + texel("a.x", "b.y") + ", " + texel("b.x", "b.y") + ", "
          + texel("b.x", "a.y") + ", " + texel("a.x", "a.y") + ")");
      }


      void emitImageGather(const SpvInstruction& ins) {
        uint32_t rid = ins.arg(2);
        bool dref = ins.op == spv::OpImageDrefGather;

        if (isLegacy())
          return emitLegacyGather(ins, dref);

        if (!require("GL_ARB_texture_gather"))
          return void(fail("Texture gather requires GLSL 4.00"));

        std::string sampler = expr(ins.arg(3));
        std::string coord = expr(ins.arg(4));

        // The component or the reference value sits before the operands.
        // GLSL wants the component as a constant expression.
        std::string last = dref ? expr(ins.arg(5)) : "int(" + expr(ins.arg(5)) + ")";

        if (dref)
          markShadow(ins.arg(3));

        ImageOperands ops = parseImageOperands(ins, 6);

        if (ops.offset.empty()) {
          assign(rid, "textureGather(" + sampler + ", " + coord + ", " + last + ")");
        } else {
          // Offsets that are not constant need GLSL 4.00 gather
          require("GL_ARB_gpu_shader5");
          assign(rid, "textureGatherOffset(" + sampler + ", " + coord + ", "
            + (dref ? last + ", " + ops.offset : ops.offset + ", " + last) + ")");
        }
      }


      void emitImageQuerySize(const SpvInstruction& ins) {
        uint32_t rtype = ins.arg(1);
        uint32_t rid = ins.arg(2);

        if (isLegacy()) {
          std::string size = sizeUniform(expr(ins.arg(3)));
          uint32_t n = componentCount(rtype);
          std::string swizzle = std::string("xyz").substr(0, std::min(n, 3u));
          assign(rid, castTo(rtype, size + "." + swizzle));
          return;
        }

        const SpvType& image = imageTypeOf(ins.arg(3));
        std::string object = expr(ins.arg(3));

        std::string range = image.dim == spv::DimBuffer ? bufferRange(object) : std::string();

        // Drop the height of the 2D texture behind a 1D image
        std::string swz = image.dim != spv::Dim1D ? "" : (image.arrayed ? ".xz" : ".x");

        if (!range.empty()) {
          assign(rid, castTo(rtype, range + ".y"));
        } else if (image.sampled == 2) {
          require("GL_ARB_shader_image_size");
          assign(rid, castTo(rtype, "imageSize(" + object + ")" + swz));
        } else if (image.dim == spv::DimBuffer || image.ms) {
          assign(rid, castTo(rtype, "textureSize(" + object + ")"));
        } else {
          std::string lod = ins.op == spv::OpImageQuerySizeLod ? expr(ins.arg(4)) : "0";
          assign(rid, castTo(rtype, "textureSize(" + object + ", int(" + lod + "))" + swz));
        }
      }


      void emitImageQuerySamples(const SpvInstruction& ins) {
        uint32_t rtype = ins.arg(1);
        uint32_t rid = ins.arg(2);
        const SpvType& image = imageTypeOf(ins.arg(3));
        std::string object = expr(ins.arg(3));

        if (m_options.textureSamples) {
          m_extensions.insert("GL_ARB_shader_texture_image_samples");
          assign(rid, castTo(rtype, std::string(image.sampled == 2 ? "imageSamples(" : "textureSamples(") + object + ")"));
          return;
        }

        std::string name = object + "_samples";

        if (m_sizeUniforms.insert(name).second) {
          m_decls << "uniform int " << name << ";\n";

          GlslResource res;
          res.slot = slotOfImage(ins.arg(3));
          res.kind = GlslResourceKind::TextureSamples;
          res.name = name;
          m_result.resources.push_back(res);
        }

        assign(rid, castTo(rtype, name));
      }


      uint32_t slotOfImage(uint32_t value) {
        auto image = m_imageOf.find(value);

        if (image != m_imageOf.end())
          return m_imageVars[image->second].slot;

        auto slot = m_samplerSlots.find(expr(value));
        return slot != m_samplerSlots.end() ? slot->second : 0u;
      }

    };

  }


  GlslStageInfo scanStage(
    const uint32_t*           code,
          size_t              wordCount) {
    GlslStageInfo info;

    std::unordered_map<uint32_t, int32_t> locations;
    std::unordered_map<uint32_t, uint8_t> interpolation;
    std::unordered_set<uint32_t> inputs;

    for (size_t pos = 5; pos < wordCount; ) {
      uint32_t op = code[pos] & spv::OpCodeMask;
      uint32_t count = code[pos] >> spv::WordCountShift;

      if (!count || pos + count > wordCount)
        break;

      const uint32_t* w = &code[pos];

      switch (op) {
        case spv::OpExecutionMode:
          switch (w[2]) {
            case spv::ExecutionModeSpacingEqual:
            case spv::ExecutionModeSpacingFractionalEven:
            case spv::ExecutionModeSpacingFractionalOdd:
              info.tessSpacing = w[2];
              break;

            case spv::ExecutionModeVertexOrderCw:
            case spv::ExecutionModeVertexOrderCcw:
              info.tessVertexOrder = w[2];
              break;

            case spv::ExecutionModePointMode:
              info.tessPointMode = true;
              break;
          }
          break;

        case spv::OpDecorate:
          switch (w[2]) {
            case spv::DecorationLocation:      locations[w[1]] = int32_t(w[3]); break;
            case spv::DecorationFlat:          interpolation[w[1]] |= GlslInterpolationFlat; break;
            case spv::DecorationNoPerspective: interpolation[w[1]] |= GlslInterpolationNoPerspective; break;
            case spv::DecorationCentroid:      interpolation[w[1]] |= GlslInterpolationCentroid; break;
            case spv::DecorationSample:        interpolation[w[1]] |= GlslInterpolationSample; break;
          }
          break;

        case spv::OpVariable:
          if (w[3] == spv::StorageClassInput)
            inputs.insert(w[2]);
          break;
      }

      pos += count;
    }

    for (uint32_t id : inputs) {
      auto l = locations.find(id);

      if (l == locations.end() || l->second < 0 || l->second >= 32)
        continue;

      auto i = interpolation.find(id);
      info.inputInterpolation[l->second] = i != interpolation.end() ? i->second : 0u;
      info.inputMask |= 1u << l->second;
    }

    return info;
  }


  bool translateSpirvToGlsl(
    const uint32_t*           code,
          size_t              wordCount,
    const GlslOptions&        options,
          GlslShader&         result) {
    result = GlslShader();

    Translator translator(code, wordCount, options, result);
    bool success = translator.run();

    if (!success)
      result.error = translator.error();

    return success;
  }

}
