#include "d3d9_fixed_function.h"

#ifdef DXVK_BACKEND_GL

#include "d3d9_caps.h"
#include "d3d9_spec_constants.h"
#include "d3d9_state.h"
#include "d3d9_util.h"

#include "../dxso/dxso_util.h"

#include "../dxvk/dxvk_spec_const.h"

#include "../dxgl/dxgl_glsl_writer.h"

#include <limits>

namespace dxvk {

  namespace {

    /**
     * \brief Fixed function shader in GLSL
     *
     * Same shaders the SPIR-V fixed function compiler makes, written
     * as GLSL for the GL backend. Without options it only works out
     * the interface of the shader.
     */
    class D3D9FFGlslCompiler {

    public:

      D3D9FFGlslCompiler(
        const D3D9FFShaderKeyVS&        key,
        const D3D9FixedFunctionOptions& options,
        const gl::GlslOptions*          glslOptions,
              gl::GlslShader*           result)
      : m_vertex  (true),
        m_vsKey   (key),
        m_options (options),
        m_writer  (GL_VERTEX_SHADER, glslOptions ? *glslOptions : m_defaultOptions, result ? *result : m_defaultResult) { }

      D3D9FFGlslCompiler(
        const D3D9FFShaderKeyFS&        key,
        const D3D9FixedFunctionOptions& options,
        const gl::GlslOptions*          glslOptions,
              gl::GlslShader*           result)
      : m_vertex  (false),
        m_fsKey   (key),
        m_options (options),
        m_writer  (GL_FRAGMENT_SHADER, glslOptions ? *glslOptions : m_defaultOptions, result ? *result : m_defaultResult) { }

      void compile() {
        if (m_vertex)
          compileVS();
        else
          compilePS();

        m_writer.finish();
      }

      DxvkShaderCreateInfo info() const {
        DxvkShaderCreateInfo info;
        info.stage = m_vertex ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
        info.resourceSlotCount = m_resourceSlots.size();
        info.resourceSlots = m_resourceSlots.data();
        info.inputMask = m_inputMask;
        info.outputMask = m_outputMask;
        info.pushConstOffset = m_pushConstOffset;
        info.pushConstSize = m_pushConstSize;
        return info;
      }

      gl::GlslStageInfo stageInfo() const {
        gl::GlslStageInfo info;
        info.inputMask = m_inputMask;

        if (!m_vertex) {
          for (uint32_t i = 0; i < m_isgn.elemCount; i++) {
            const auto& elem = m_isgn.elems[i];

            if (elem.slot < 32 && (m_inputMask & (1u << elem.slot)))
              info.inputInterpolation[elem.slot] = isFlat(elem.semantic) ? gl::GlslInterpolationFlat : 0;
          }
        }

        return info;
      }

      const DxsoIsgn& isgn() const {
        return m_isgn;
      }

    private:

      bool                      m_vertex;
      D3D9FFShaderKeyVS         m_vsKey;
      D3D9FFShaderKeyFS         m_fsKey;
      D3D9FixedFunctionOptions  m_options;

      gl::GlslOptions           m_defaultOptions;
      gl::GlslShader            m_defaultResult;
      gl::GlslWriter            m_writer;

      std::vector<DxvkResourceSlot> m_resourceSlots;

      uint32_t                  m_inputMask       = 0u;
      uint32_t                  m_outputMask      = 0u;
      uint32_t                  m_pushConstOffset = 0u;
      uint32_t                  m_pushConstSize   = 0u;

      DxsoIsgn                  m_isgn;
      DxsoIsgn                  m_osgn;

      uint32_t                  m_tempCount = 0;

      bool isFlat(DxsoSemantic semantic) const {
        bool diffuseOrSpec = semantic == DxsoSemantic{ DxsoUsage::Color, 0 }
                          || semantic == DxsoSemantic{ DxsoUsage::Color, 1 };

        return diffuseOrSpec && m_fsKey.Stages[0].Contents.GlobalFlatShade;
      }

      void line(const std::string& text) {
        m_writer.line(text);
      }

      std::string temp(const char* type, const std::string& expr) {
        std::string name = "_t" + std::to_string(m_tempCount++);
        line(std::string(type) + " " + name + " = " + expr + ";");
        return name;
      }

      std::string f(float value) const {
        return m_writer.floatLiteral(value);
      }

      void addResourceSlot(uint32_t slot, VkDescriptorType type, VkImageViewType view, VkAccessFlags access) {
        DxvkResourceSlot resource;
        resource.slot   = slot;
        resource.type   = type;
        resource.view   = view;
        resource.access = access;
        m_resourceSlots.push_back(resource);
      }

      std::string renderState(size_t byteOffset, uint32_t components = 1) {
        return m_writer.pushFloat(uint32_t(byteOffset), components);
      }

      uint32_t spec(D3D9SpecConstantId id) const {
        return m_writer.specValue(getSpecId(id), 0u);
      }

      /// Declares an input or output, returns its value or name
      std::string declareIO(bool input, DxsoSemantic semantic, bool builtin = false) {
        auto& sgn = input ? m_isgn : m_osgn;
        uint32_t& slots = input ? m_inputMask : m_outputMask;

        uint32_t i = sgn.elemCount++;
        uint32_t slot = i;

        if (!builtin) {
          if (input != m_vertex)
            slot = RegisterLinkerSlot(semantic);

          slots |= 1u << slot;
        }

        auto& elem = sgn.elems[i];
        elem.slot = slot;
        elem.semantic = semantic;

        if (builtin)
          return std::string();

        if (input) {
          return m_vertex
            ? m_writer.vertexInput(slot)
            : m_writer.varyingIn(slot, isFlat(semantic) ? gl::GlslInterpolationFlat : 0);
        }

        return m_vertex
          ? m_writer.varyingOut(slot)
          : m_writer.fragmentOutput(slot);
      }

      // Vertex shader constants, as vec4 of the D3D9FixedFunctionVS buffer
      static constexpr uint32_t VsVec4Count = (sizeof(D3D9FixedFunctionVS) + 15) / 16;

      // Matrices at the start of D3D9FixedFunctionVS
      static constexpr uint32_t WorldViewMatrix   = 0;
      static constexpr uint32_t NormalMatrix      = 1;
      static constexpr uint32_t InverseViewMatrix = 2;
      static constexpr uint32_t ProjMatrix        = 3;
      static constexpr uint32_t Texcoord0Matrix   = 4;

      static constexpr uint32_t matrixIndex(uint32_t matrix) {
        return matrix * 4;
      }

      static constexpr uint32_t InverseOffsetIndex = 48;
      static constexpr uint32_t InverseExtentIndex = 49;
      static constexpr uint32_t GlobalAmbientIndex = 50;
      static constexpr uint32_t Light0Index        = 51;
      static constexpr uint32_t LightVec4Count     = sizeof(D3D9Light) / 16;
      static constexpr uint32_t MaterialIndex      = Light0Index + LightVec4Count * caps::MaxEnabledLights;

      uint32_t m_vsBuffer = 0;
      uint32_t m_blendBuffer = 0;

      std::string vsConst(uint32_t index) {
        return m_writer.uniformFloat(m_vsBuffer, VsVec4Count, std::to_string(index));
      }

      std::string vsConstInt(uint32_t index) {
        return m_writer.uniformInt(m_vsBuffer, VsVec4Count, std::to_string(index));
      }

      /// Matrix whose columns are the rows of the row major D3D9 matrix,
      /// so that M * v is v times the D3D9 matrix, and v * M the D3D9
      /// matrix times v.
      std::string vsMatrix(uint32_t matrix) {
        uint32_t base = matrixIndex(matrix);
        return temp("mat4", "mat4(" + vsConst(base) + ", " + vsConst(base + 1) + ", "
          + vsConst(base + 2) + ", " + vsConst(base + 3) + ")");
      }

      void compileVS() {
        // Render state
        m_pushConstOffset = offsetof(D3D9RenderStateInfo, pointSize);
        m_pushConstSize   = sizeof(float) * 6;

        // Constant buffer
        m_vsBuffer = computeResourceSlotId(
          DxsoProgramType::VertexShader, DxsoBindingType::ConstantBuffer,
          DxsoConstantBuffers::VSFixedFunction);

        addResourceSlot(m_vsBuffer, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_UNIFORM_READ_BIT);

        const auto& key = m_vsKey.Data.Contents;

        if (key.VertexBlendMode == D3D9FF_VertexBlendMode_Normal) {
          m_blendBuffer = computeResourceSlotId(
            DxsoProgramType::VertexShader, DxsoBindingType::ConstantBuffer,
            DxsoConstantBuffers::VSVertexBlendData);

          addResourceSlot(m_blendBuffer, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_SHADER_READ_BIT);
        }

        // Inputs
        std::string inPosition = declareIO(true, DxsoSemantic{ DxsoUsage::Position, 0 });
        std::string inNormal   = declareIO(true, DxsoSemantic{ DxsoUsage::Normal, 0 });
        std::string inPosition1;
        std::string inNormal1;

        if (key.VertexBlendMode == D3D9FF_VertexBlendMode_Tween) {
          inPosition1 = declareIO(true, DxsoSemantic{ DxsoUsage::Position, 1 });
          inNormal1   = declareIO(true, DxsoSemantic{ DxsoUsage::Normal, 1 });
        } else {
          m_isgn.elemCount++;
          m_isgn.elemCount++;
        }

        std::array<std::string, caps::TextureStageCount> inTexcoord;

        for (uint32_t i = 0; i < caps::TextureStageCount; i++)
          inTexcoord[i] = declareIO(true, DxsoSemantic{ DxsoUsage::Texcoord, i });

        std::array<std::string, 2> inColor;

        if (key.HasColor0) {
          inColor[0] = declareIO(true, DxsoSemantic{ DxsoUsage::Color, 0 });
        } else {
          inColor[0] = "vec4(1.0)";
          m_isgn.elemCount++;
        }

        if (key.HasColor1) {
          inColor[1] = declareIO(true, DxsoSemantic{ DxsoUsage::Color, 1 });
        } else {
          inColor[1] = "vec4(0.0, 0.0, 0.0, 1.0)";
          m_isgn.elemCount++;
        }

        std::string inFog;

        if (key.HasFog)
          inFog = declareIO(true, DxsoSemantic{ DxsoUsage::Fog, 0 }) + ".x";
        else
          m_isgn.elemCount++;

        std::string inPointSize;

        if (key.HasPointSize)
          inPointSize = declareIO(true, DxsoSemantic{ DxsoUsage::PointSize, 0 }) + ".x";
        else
          m_isgn.elemCount++;

        std::string inBlendWeight;
        std::string inBlendIndices;

        if (key.VertexBlendMode == D3D9FF_VertexBlendMode_Normal) {
          inBlendWeight  = declareIO(true, DxsoSemantic{ DxsoUsage::BlendWeight, 0 });
          inBlendIndices = declareIO(true, DxsoSemantic{ DxsoUsage::BlendIndices, 0 });
        } else {
          m_isgn.elemCount++;
          m_isgn.elemCount++;
        }

        // Outputs
        declareIO(false, DxsoSemantic{ DxsoUsage::Position, 0 }, true);
        declareIO(false, DxsoSemantic{ DxsoUsage::PointSize, 0 }, true);

        std::string outNormal = declareIO(false, DxsoSemantic{ DxsoUsage::Normal, 0 });

        std::array<std::string, caps::TextureStageCount> outTexcoord;

        for (uint32_t i = 0; i < caps::TextureStageCount; i++)
          outTexcoord[i] = declareIO(false, DxsoSemantic{ DxsoUsage::Texcoord, i });

        std::string outColor0 = declareIO(false, DxsoSemantic{ DxsoUsage::Color, 0 });
        std::string outColor1 = declareIO(false, DxsoSemantic{ DxsoUsage::Color, 1 });
        std::string outFog    = declareIO(false, DxsoSemantic{ DxsoUsage::Fog, 0 });

        if (m_options.invariantPosition)
          m_writer.decls() << "invariant gl_Position;\n";

        std::string tweenFactor = vsConst(MaterialIndex + 4) + ".y";

        std::string vtx    = temp("vec4", inPosition);
        std::string normal = temp("vec3", inNormal + ".xyz");

        if (key.VertexBlendMode == D3D9FF_VertexBlendMode_Tween) {
          line(vtx + " = vec4(mix(" + vtx + ".xyz, " + inPosition1 + ".xyz, " + tweenFactor + "), " + vtx + ".w);");
          line(normal + " = mix(" + normal + ", " + inNormal1 + ".xyz, " + tweenFactor + ");");
        }

        std::string position;

        if (!key.HasPositionT) {
          if (key.VertexBlendMode == D3D9FF_VertexBlendMode_Normal) {
            std::string remaining = temp("float", f(1.0f));
            std::string vtxSum;
            std::string nrmSum;

            for (uint32_t i = 0; i <= key.VertexBlendCount; i++) {
              std::string index;

              if (key.VertexBlendIndexed) {
                std::string rounded = m_writer.legacy()
                  ? "floor(" + inBlendIndices + "." + "xyzw"[i] + " + 0.5)"
                  : "roundEven(" + inBlendIndices + "." + "xyzw"[i] + ")";
                index = temp("int", "int(" + rounded + ") * 4");
              } else {
                index = std::to_string(i * 4);
              }

              auto row = [&] (uint32_t r) {
                return m_writer.storageFloat(m_blendBuffer, "(" + index + " + " + std::to_string(r) + ")");
              };

              std::string worldview = temp("mat4", "mat4(" + row(0) + ", " + row(1) + ", " + row(2) + ", " + row(3) + ")");
              std::string nrmMtx = "mat3(" + worldview + "[0].xyz, " + worldview + "[1].xyz, " + worldview + "[2].xyz)";

              std::string vtxResult = temp("vec4", worldview + " * " + vtx);
              std::string nrmResult = temp("vec3", nrmMtx + " * " + normal);

              std::string weight;

              if (i != key.VertexBlendCount) {
                weight = temp("float", inBlendWeight + "." + "xyzw"[i]);
                line(remaining + " = " + remaining + " - " + weight + ";");
              } else {
                weight = remaining;
              }

              vtxSum = vtxSum.empty()
                ? temp("vec4", vtxResult + " * " + weight)
                : temp("vec4", vtxResult + " * " + weight + " + " + vtxSum);

              nrmSum = nrmSum.empty()
                ? temp("vec3", nrmResult + " * " + weight)
                : temp("vec3", nrmResult + " * " + weight + " + " + nrmSum);
            }

            line(vtx + " = " + vtxSum + ";");
            line(normal + " = " + nrmSum + ";");
          } else {
            std::string worldview = vsMatrix(WorldViewMatrix);
            line(vtx + " = " + worldview + " * " + vtx + ";");

            std::string normalMatrix = vsMatrix(NormalMatrix);
            line(normal + " = " + normal + " * mat3(" + normalMatrix + "[0].xyz, "
              + normalMatrix + "[1].xyz, " + normalMatrix + "[2].xyz);");
          }

          // Some games rely on normals not being normal.
          if (key.NormalizeNormals) {
            line(normal + " = all(equal(" + normal + ", vec3(0.0))) ? vec3(0.0) : normalize(" + normal + ");");
          }

          std::string proj = vsMatrix(ProjMatrix);
          position = temp("vec4", proj + " * " + vtx);
        } else {
          position = temp("vec4", inPosition);

          if (key.AlternatePixelCenter)
            line(position + ".xy = " + position + ".xy - vec2(0.5);");

          line(position + " = " + position + " * " + vsConst(InverseExtentIndex)
            + " + " + vsConst(InverseOffsetIndex) + ";");

          // Perspective correction, rhw is one where w is zero
          std::string rhw = temp("float", position + ".w == 0.0 ? 1.0 : 1.0 / " + position + ".w");
          line(position + " = vec4(" + position + ".xyz * " + rhw + ", " + rhw + ");");
        }

        line("gl_Position = " + position + ";");
        m_writer.writesPosition();

        std::string outNrm = temp("vec4", "vec4(" + normal + ", 1.0)");
        line(outNormal + " = " + outNrm + ";");

        for (uint32_t i = 0; i < caps::TextureStageCount; i++) {
          uint32_t inputIndex = (key.TexcoordIndices >> (i * 3)) & 0b111;
          uint32_t inputFlags = (key.TexcoordFlags >> (i * 3)) & 0b111;
          uint32_t texcoordCount = (key.TexcoordDeclMask >> (inputIndex * 3)) & 0b111;

          std::string transformed;

          uint32_t flags = (key.TransformFlags >> (i * 3)) & 0b111;
          uint32_t count;

          switch (inputFlags) {
            default:
            case (DXVK_TSS_TCI_PASSTHRU >> TCIOffset):
              transformed = temp("vec4", inTexcoord[inputIndex & 0xFF]);
              // Flags is the number of elements that get passed
              // to the rasterizer.
              count = flags;
              if (texcoordCount) {
                // Clamp by the number of elements in the texcoord input.
                if (!count || count > texcoordCount)
                  count = texcoordCount;
              } else {
                flags = D3DTTFF_DISABLE;
              }
              break;

            case (DXVK_TSS_TCI_CAMERASPACENORMAL >> TCIOffset):
              transformed = temp("vec4", outNrm);
              count = 4;
              break;

            case (DXVK_TSS_TCI_CAMERASPACEPOSITION >> TCIOffset):
              transformed = temp("vec4", "vec4(" + vtx + ".xyz, 1.0)");
              count = 4;
              break;

            case (DXVK_TSS_TCI_CAMERASPACEREFLECTIONVECTOR >> TCIOffset): {
              std::string reflection = temp("vec3", "reflect(normalize(" + vtx + ".xyz), " + normal + ")");
              transformed = temp("vec4", "vec4(" + reflection + ", 1.0)");
              count = 4;
              break;
            }

            case (DXVK_TSS_TCI_SPHEREMAP >> TCIOffset): {
              std::string reflection = temp("vec3", "reflect(normalize(" + vtx + ".xyz), " + normal + ")");
              std::string m = temp("float", "length(" + reflection + " + vec3(0.0, 0.0, 1.0)) * 2.0");
              transformed = temp("vec4", "vec4(" + reflection + ".xy / " + m + " + vec2(0.5), 0.0, 1.0)");
              count = 4;
              break;
            }
          }

          if (flags != D3DTTFF_DISABLE) {
            if (!key.HasPositionT) {
              for (uint32_t j = count; j < 4; j++) {
                // Outside the component count of the vertex declaration for this
                // texcoord, pad with zeroes, otherwise with ones. Native does this.
                uint32_t declCount = (key.TexcoordDeclMask >> (3 * inputIndex)) & 0x7;
                line(transformed + "." + "xyzw"[j] + " = " + (j > declCount ? "0.0" : "1.0") + ";");
              }

              std::string matrix = vsMatrix(Texcoord0Matrix + i);
              line(transformed + " = " + matrix + " * " + transformed + ";");
            }

            // Pad the unused section of it with the value for projection.
            uint32_t lastIdx = count - 1;

            for (uint32_t j = count; j < 4; j++)
              line(transformed + "." + "xyzw"[j] + " = " + transformed + "." + "xyzw"[lastIdx] + ";");
          }

          line(outTexcoord[i] + " = " + transformed + ";");
        }

        if (key.UseLighting) {
          auto pickSource = [&] (uint32_t source, uint32_t material) {
            if (source == D3DMCS_MATERIAL)
              return vsConst(MaterialIndex + material);
            else if (source == D3DMCS_COLOR1)
              return inColor[0];
            else
              return inColor[1];
          };

          std::string diffuseValue  = temp("vec4", "vec4(0.0)");
          std::string specularValue = temp("vec4", "vec4(0.0)");
          std::string ambientValue  = temp("vec4", "vec4(0.0)");

          std::string materialPower = vsConst(MaterialIndex + 4) + ".x";

          for (uint32_t i = 0; i < key.LightCount; i++) {
            uint32_t base = Light0Index + i * LightVec4Count;

            std::string diffuse   = vsConst(base + 0);
            std::string specular  = vsConst(base + 1);
            std::string ambient   = vsConst(base + 2);
            std::string position3 = temp("vec3", vsConst(base + 3) + ".xyz");
            std::string direction = temp("vec3", vsConst(base + 4) + ".xyz");
            std::string params0   = temp("vec4", vsConst(base + 5));
            std::string params1   = temp("vec4", vsConst(base + 6));
            std::string type      = temp("int", vsConstInt(base + 5) + ".x");

            std::string range   = params0 + ".y";
            std::string falloff = params0 + ".z";
            std::string atten0  = params0 + ".w";
            std::string atten1  = params1 + ".x";
            std::string atten2  = params1 + ".y";
            std::string theta   = params1 + ".z";
            std::string phi     = params1 + ".w";

            std::string isSpot        = temp("bool", type + " == " + std::to_string(int(D3DLIGHT_SPOT)));
            std::string isDirectional = temp("bool", type + " == " + std::to_string(int(D3DLIGHT_DIRECTIONAL)));

            std::string vtx3  = temp("vec3", vtx + ".xyz");
            std::string delta = temp("vec3", position3 + " - " + vtx3);
            std::string d     = temp("float", "length(" + delta + ")");

            if (key.UseLegacyLights)
              line(d + " = (" + range + " - " + d + ") / " + range + ";");

            std::string hitDir = temp("vec3", "normalize(" + isDirectional + " ? -" + direction + " : " + delta + ")");

            std::string atten = temp("float", d + " * " + atten2 + " + " + atten1);
            line(atten + " = " + d + " * " + atten + " + " + atten0 + ";");

            if (!key.UseLegacyLights)
              line(atten + " = 1.0 / " + atten + ";");

            line(atten + " = min(" + atten + ", " + f(std::numeric_limits<float>::max()) + ");");

            if (key.UseLegacyLights)
              line(atten + " = " + d + " < 0.0 ? 0.0 : " + atten + ";");
            else
              line(atten + " = " + d + " > " + range + " ? 0.0 : " + atten + ";");

            line(atten + " = " + isDirectional + " ? 1.0 : " + atten + ";");

            // Spot lighting
            std::string rho = temp("float", "dot(-" + hitDir + ", " + direction + ")");
            std::string spotAtten = temp("float", "pow((" + rho + " - " + phi + ") / (" + theta + " - " + phi + "), " + falloff + ")");
            line(spotAtten + " = " + rho + " > " + phi + " ? " + spotAtten + " : 0.0;");
            line(spotAtten + " = " + rho + " <= " + theta + " ? " + spotAtten + " : 1.0;");
            line(spotAtten + " = clamp(" + spotAtten + ", 0.0, 1.0);");
            line(atten + " = " + isSpot + " ? " + atten + " * " + spotAtten + " : " + atten + ";");

            std::string hitDot = temp("float", "clamp(dot(" + normal + ", " + hitDir + "), 0.0, 1.0)");
            std::string diffuseness = temp("float", hitDot + " * " + atten);

            std::string mid = key.LocalViewer
              ? temp("vec3", "normalize(" + hitDir + " - normalize(" + vtx3 + "))")
              : temp("vec3", "normalize(" + hitDir + " - vec3(0.0, 0.0, 1.0))");

            std::string midDot = temp("float", "clamp(dot(" + normal + ", " + mid + "), 0.0, 1.0)");
            std::string doSpec = temp("bool", midDot + " > 0.0 && " + hitDot + " > 0.0");

            if (key.UseLegacyLights)
              line(doSpec + " = " + doSpec + " && " + materialPower + " > 0.0;");

            std::string specularness = temp("float", doSpec + " ? pow(" + midDot + ", " + materialPower + ") * " + atten + " : 0.0");

            line(ambientValue  + " = " + ambientValue  + " + " + ambient  + " * " + atten + ";");
            line(diffuseValue  + " = " + diffuseValue  + " + " + diffuse  + " * " + diffuseness + ";");
            line(specularValue + " = " + specularValue + " + " + specular + " * " + specularness + ";");
          }

          std::string matDiffuse  = temp("vec4", pickSource(key.DiffuseSource,  0));
          std::string matAmbient  = temp("vec4", pickSource(key.AmbientSource,  1));
          std::string matSpecular = temp("vec4", pickSource(key.SpecularSource, 2));
          std::string matEmissive = temp("vec4", pickSource(key.EmissiveSource, 3));

          std::string color0 = temp("vec4", matAmbient + " * " + vsConst(GlobalAmbientIndex) + " + " + matEmissive);
          line(color0 + " = " + matAmbient + " * " + ambientValue + " + " + color0 + ";");
          line(color0 + " = " + matDiffuse + " * " + diffuseValue + " + " + color0 + ";");
          line(color0 + " = vec4(" + color0 + ".xyz, " + matDiffuse + ".w);");

          std::string color1 = temp("vec4", matSpecular + " * " + specularValue);

          line(outColor0 + " = clamp(" + color0 + ", vec4(0.0), vec4(1.0));");

          if (key.SpecularEnabled)
            line(outColor1 + " = clamp(" + color1 + ", vec4(0.0), vec4(1.0));");
          else
            line(outColor1 + " = " + inColor[1] + ";");
        } else {
          line(outColor0 + " = " + inColor[0] + ";");
          line(outColor1 + " = " + inColor[1] + ";");
        }

        // Fog, the fog factor goes to the fragment shader
        line(outFog + " = vec4(" + vertexFog(vtx, inFog, inColor[1]) + ", 0.0, 0.0, 0.0);");

        // Point size
        std::string pointSize = temp("float", key.HasPointSize
          ? inPointSize
          : renderState(offsetof(D3D9RenderStateInfo, pointSize)));

        if (spec(D3D9SpecConstantId::PointMode) & 1) {
          std::string scaleA = renderState(offsetof(D3D9RenderStateInfo, pointScaleA));
          std::string scaleB = renderState(offsetof(D3D9RenderStateInfo, pointScaleB));
          std::string scaleC = renderState(offsetof(D3D9RenderStateInfo, pointScaleC));

          std::string deSqr = temp("float", "dot(" + vtx + ".xyz, " + vtx + ".xyz)");
          std::string de = temp("float", "sqrt(" + deSqr + ")");
          std::string scale = temp("float", "sqrt(" + scaleA + " + (" + scaleB + " * " + de + " + " + scaleC + " * " + deSqr + "))");
          line(pointSize + " = " + pointSize + " / " + scale + ";");
        }

        line("gl_PointSize = clamp(" + pointSize + ", "
          + renderState(offsetof(D3D9RenderStateInfo, pointSizeMin)) + ", "
          + renderState(offsetof(D3D9RenderStateInfo, pointSizeMax)) + ");");

        if (key.VertexClipping && m_options.enableClipDistance)
          emitVsClipping(vtx);
      }

      std::string vertexFog(const std::string& vtx, const std::string& inFog, const std::string& specular) {
        const auto& key = m_vsKey.Data.Contents;

        if (!spec(D3D9SpecConstantId::FogEnabled))
          return "0.0";

        std::string depth;

        if (key.RangeFog)
          depth = temp("float", "length(" + vtx + ".xyz)");
        else
          depth = temp("float", key.HasFog ? inFog : "abs(" + vtx + ".z)");

        std::string specularFog = key.HasColor1 ? specular + ".w" : "1.0";

        if (key.HasPositionT)
          return specularFog;

        std::string fogScale   = renderState(offsetof(D3D9RenderStateInfo, fogScale));
        std::string fogEnd     = renderState(offsetof(D3D9RenderStateInfo, fogEnd));
        std::string fogDensity = renderState(offsetof(D3D9RenderStateInfo, fogDensity));

        switch (spec(D3D9SpecConstantId::VertexFogMode)) {
          default:
          case D3DFOG_NONE:
            return specularFog;

          // (end - d) / (end - start)
          case D3DFOG_LINEAR:
            return temp("float", "clamp((" + fogEnd + " - " + depth + ") * " + fogScale + ", 0.0, 1.0)");

          // 1 / (e^[d * density])
          case D3DFOG_EXP:
            return temp("float", "exp(-(" + depth + " * " + fogDensity + "))");

          // 1 / (e^[d * density])^2
          case D3DFOG_EXP2: {
            std::string d = temp("float", depth + " * " + fogDensity);
            return temp("float", "exp(-(" + d + " * " + d + "))");
          }
        }
      }

      void emitVsClipping(const std::string& vtx) {
        std::string inverseView = vsMatrix(InverseViewMatrix);
        std::string worldPos = temp("vec4", vtx + " * " + inverseView);

        uint32_t bindingId = computeResourceSlotId(
          DxsoProgramType::VertexShader, DxsoBindingType::ConstantBuffer,
          DxsoConstantBuffers::VSClipPlanes);

        addResourceSlot(bindingId, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_UNIFORM_READ_BIT);

        if (m_writer.legacy()) {
          m_writer.legacyClipVertex(worldPos, bindingId, caps::MaxClipPlanes);
          return;
        }

        m_writer.decls() << "out float gl_ClipDistance[" << caps::MaxClipPlanes << "];\n";

        for (uint32_t i = 0; i < caps::MaxClipPlanes; i++) {
          std::string plane = m_writer.uniformFloat(bindingId, caps::MaxClipPlanes, std::to_string(i));
          line("gl_ClipDistance[" + std::to_string(i) + "] = dot(" + worldPos + ", " + plane + ");");
        }
      }

      std::string sharedPs(uint32_t stage, uint32_t member) {
        uint32_t slot = computeResourceSlotId(DxsoProgramType::PixelShader,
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
            return "0.0";
        }
      }

      void compilePS() {
        m_pushConstOffset = 0;
        m_pushConstSize   = offsetof(D3D9RenderStateInfo, pointSize);

        bool isSprite = (spec(D3D9SpecConstantId::PointMode) >> 1) & 1;

        // Texture coordinates are replaced by gl_PointCoord
        // for point sprites
        std::array<std::string, caps::TextureStageCount> inTexcoord;

        for (uint32_t i = 0; i < caps::TextureStageCount; i++) {
          inTexcoord[i] = declareIO(true, DxsoSemantic{ DxsoUsage::Texcoord, i });

          if (isSprite)
            inTexcoord[i] = "vec4(gl_PointCoord, 0.0, 0.0)";
        }

        std::string diffuse  = declareIO(true, DxsoSemantic{ DxsoUsage::Color, 0 });
        std::string specular = declareIO(true, DxsoSemantic{ DxsoUsage::Color, 1 });
        std::string inFog    = declareIO(true, DxsoSemantic{ DxsoUsage::Fog, 0 }) + ".x";
        declareIO(true, DxsoSemantic{ DxsoUsage::Position, 0 }, true);

        std::string outColor = declareIO(false, DxsoSemantic{ DxsoUsage::Color, 0 });

        // Constant buffer
        uint32_t psBuffer = computeResourceSlotId(
          DxsoProgramType::PixelShader, DxsoBindingType::ConstantBuffer,
          DxsoConstantBuffers::PSFixedFunction);

        addResourceSlot(psBuffer, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_UNIFORM_READ_BIT);

        std::string textureFactor = temp("vec4", m_writer.uniformFloat(psBuffer, 1, "0"));

        // Samplers
        std::array<GLenum, caps::TextureStageCount> targets;
        std::array<uint32_t, caps::TextureStageCount> texcoordCounts;
        std::array<uint32_t, caps::TextureStageCount> bindings;

        for (uint32_t i = 0; i < caps::TextureStageCount; i++) {
          D3DRESOURCETYPE type = D3DRESOURCETYPE(m_fsKey.Stages[i].Contents.Type + D3DRTYPE_TEXTURE);
          VkImageViewType viewType;

          switch (type) {
            default:
            case D3DRTYPE_TEXTURE:
              targets[i] = GL_TEXTURE_2D;
              texcoordCounts[i] = m_fsKey.Stages[i].Contents.SampleDref ? 3 : 2;
              viewType = VK_IMAGE_VIEW_TYPE_2D;
              break;
            case D3DRTYPE_CUBETEXTURE:
              targets[i] = GL_TEXTURE_CUBE_MAP;
              texcoordCounts[i] = 3;
              viewType = VK_IMAGE_VIEW_TYPE_CUBE;
              break;
            case D3DRTYPE_VOLUMETEXTURE:
              targets[i] = GL_TEXTURE_3D;
              texcoordCounts[i] = 3;
              viewType = VK_IMAGE_VIEW_TYPE_3D;
              break;
          }

          bindings[i] = computeSamplerSlotId(DxsoProgramType::PixelShader, i, 0u);

          addResourceSlot(bindings[i], VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            viewType, VK_ACCESS_SHADER_READ_BIT);
        }

        uint32_t sharedSlot = computeResourceSlotId(DxsoProgramType::PixelShader,
          DxsoBindingType::ConstantBuffer, PSShared);

        addResourceSlot(sharedSlot, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_UNIFORM_READ_BIT);

        std::string current = temp("vec4", diffuse);
        std::string tempReg = temp("vec4", "vec4(0.0)");
        std::string texture = temp("vec4", "vec4(0.0, 0.0, 0.0, 1.0)");

        for (uint32_t i = 0; i < caps::TextureStageCount; i++) {
          const auto& stage = m_fsKey.Stages[i].Contents;

          bool processedTexture = false;

          auto getTexture = [&] () {
            if (processedTexture)
              return texture;

            processedTexture = true;

            uint32_t texcoordCnt = texcoordCounts[i];
            bool shouldProject = stage.Projected;

            // Always use w for the projection, the vertex
            // shader puts the correct value there
            std::string texcoord = temp("vec4", inTexcoord[i]);
            std::string projValue = texcoord + ".w";

            bool bump = i != 0 && (
              m_fsKey.Stages[i - 1].Contents.ColorOp == D3DTOP_BUMPENVMAP ||
              m_fsKey.Stages[i - 1].Contents.ColorOp == D3DTOP_BUMPENVMAPLUMINANCE);

            if (bump) {
              if (shouldProject)
                line(texcoord + " = " + texcoord + " * (1.0 / " + projValue + ");");

              for (uint32_t c = 0; c < 2; c++) {
                std::string bm = sharedPs(i - 1, D3D9SharedPSStages_BumpEnvMat0 + c);
                line(texcoord + "." + "xy"[c] + " = " + texcoord + "." + "xy"[c] + " + dot(" + bm + ", " + texture + ".xy);");
              }

              shouldProject = false;
            }

            bool bound = m_writer.specValue(bindings[i], 1u) != 0;
            std::string swizzle = std::string("xyzw").substr(0, texcoordCnt);

            std::string result;

            if (!bound) {
              result = "vec4(0.0, 0.0, 0.0, 1.0)";
            } else if (stage.SampleDref) {
              std::string reference = texcoord + ".z";

              // [D3D8] Scale Dref to [0..(2^N - 1)] for D24S8 and D16 if Dref scaling is enabled
              if (m_options.drefScaling)
                reference = "(" + reference + " * " + f(GetDrefScaleFactor(m_options.drefScaling)) + ")";

              // Clamp Dref to [0..1] for D32F emulating UNORM textures, as the
              // shader path does. Stage i samples from pixel shader sampler i.
              if ((spec(D3D9SpecConstantId::DrefClamp) >> i) & 1)
                reference = "clamp(" + reference + ", 0.0, 1.0)";

              gl::GlslSample s;
              s.sampler   = m_writer.sampler(bindings[i], targets[i], true);
              s.target    = targets[i];
              s.shadow    = true;
              s.coord     = texcoord + ".xy";
              s.reference = reference;
              result = "vec4(" + m_writer.sample(s) + ")";
            } else {
              std::string coord = texcoord + "." + swizzle;

              if (shouldProject)
                coord = "(" + coord + " / " + projValue + ")";

              gl::GlslSample s;
              s.sampler = m_writer.sampler(bindings[i], targets[i], false);
              s.target  = targets[i];
              s.coord   = coord;
              result = m_writer.sample(s);
            }

            line(texture + " = " + result + ";");

            // Color keying reads back a texel at its integer coordinate, which
            // limits it to 2D stages. Read the texel at its center with an
            // explicit level, which every GLSL version can do.
            if (bound && stage.ColorKeyEnable && !stage.SampleDref
             && D3DRESOURCETYPE(stage.Type + D3DRTYPE_TEXTURE) == D3DRTYPE_TEXTURE) {
              std::string sampler = m_writer.sampler(bindings[i], targets[i], false);
              std::string ckCoord = temp("vec2", texcoord + ".xy");

              if (shouldProject)
                line(ckCoord + " = " + ckCoord + " * (1.0 / " + projValue + ");");

              std::string size = temp("vec2", m_writer.textureSize(sampler, targets[i]) + ".xy");
              std::string pos = temp("vec2", ckCoord + " * " + size);
              line(pos + " = sign(" + pos + ") * floor(abs(" + pos + "));");

              auto address = [&] (uint32_t mode, const char* c) {
                std::string p = pos + "." + c;
                std::string n = size + "." + c;

                if (mode == D3DTADDRESS_CLAMP) {
                  line(p + " = clamp(" + p + ", 0.0, " + n + " - 1.0);");
                } else if (mode == D3DTADDRESS_MIRROR) {
                  std::string wrapped = temp("float", "mod(" + p + ", 2.0 * " + n + ")");
                  line(p + " = min(" + wrapped + ", 2.0 * " + n + " - " + wrapped + " - 1.0);");
                } else {
                  line(p + " = mod(" + p + ", " + n + ");");
                }
              };

              address(stage.AddressU, "x");
              address(stage.AddressV, "y");

              gl::GlslSample s;
              s.sampler  = sampler;
              s.target   = targets[i];
              s.coord    = "((" + pos + " + vec2(0.5)) / " + size + ")";
              s.lod      = gl::GlslLod::Explicit;
              s.lodValue = "0.0";

              std::string texel = temp("vec4", "floor(" + m_writer.sample(s) + " * 255.0)");

              auto decode = [] (uint32_t key) {
                return "vec4(" + std::to_string((key >> 16) & 0xFF) + ".0, "
                  + std::to_string((key >> 8) & 0xFF) + ".0, "
                  + std::to_string(key & 0xFF) + ".0, "
                  + std::to_string((key >> 24) & 0xFF) + ".0)";
              };

              line("if (all(greaterThanEqual(" + texel + ", " + decode(stage.ColorKeyLow) + "))"
                + " && all(lessThanEqual(" + texel + ", " + decode(stage.ColorKeyHigh) + "))) discard;");
            }

            if (bound && i != 0 && m_fsKey.Stages[i - 1].Contents.ColorOp == D3DTOP_BUMPENVMAPLUMINANCE) {
              std::string lScale  = sharedPs(i - 1, D3D9SharedPSStages_BumpEnvLScale);
              std::string lOffset = sharedPs(i - 1, D3D9SharedPSStages_BumpEnvLOffset);
              line(texture + " = " + texture + " * clamp(" + texture + ".z * " + lScale + " + " + lOffset + ", 0.0, 1.0);");
            }

            return texture;
          };

          auto alphaReplicate = [] (const std::string& reg) {
            return "vec4((" + reg + ").w)";
          };

          auto complement = [] (const std::string& reg) {
            return "(vec4(1.0) - " + reg + ")";
          };

          auto saturate = [] (const std::string& reg) {
            return "clamp(" + reg + ", vec4(0.0), vec4(1.0))";
          };

          auto getArg = [&] (uint32_t arg) {
            std::string reg = "vec4(1.0)";

            switch (arg & D3DTA_SELECTMASK) {
              case D3DTA_CONSTANT:
                reg = sharedPs(i, D3D9SharedPSStages_Constant);
                break;
              case D3DTA_CURRENT:
                reg = current;
                break;
              case D3DTA_DIFFUSE:
                reg = diffuse;
                break;
              case D3DTA_SPECULAR:
                reg = specular;
                break;
              case D3DTA_TEMP:
                reg = tempReg;
                break;
              case D3DTA_TEXTURE:
                reg = getTexture();
                break;
              case D3DTA_TFACTOR:
                reg = textureFactor;
                break;
              default:
                break;
            }

            // reg = 1 - reg
            if (arg & D3DTA_COMPLEMENT)
              reg = complement(reg);

            // reg = reg.wwww
            if (arg & D3DTA_ALPHAREPLICATE)
              reg = alphaReplicate(reg);

            return temp("vec4", reg);
          };

          auto doOp = [&] (D3DTEXTUREOP op, const std::string& dst, std::array<std::string, TextureArgCount> arg) {
            std::string result = dst;

            switch (op) {
              case D3DTOP_SELECTARG1:
                result = arg[1];
                break;

              case D3DTOP_SELECTARG2:
                result = arg[2];
                break;

              case D3DTOP_MODULATE4X:
                result = saturate("(" + arg[1] + " * " + arg[2] + " * 4.0)");
                break;

              case D3DTOP_MODULATE2X:
                result = saturate("(" + arg[1] + " * " + arg[2] + " * 2.0)");
                break;

              case D3DTOP_MODULATE:
                result = "(" + arg[1] + " * " + arg[2] + ")";
                break;

              case D3DTOP_ADDSIGNED2X:
                result = saturate("((" + arg[1] + " + (" + arg[2] + " - vec4(0.5))) * 2.0)");
                break;

              case D3DTOP_ADDSIGNED:
                result = saturate("(" + arg[1] + " + (" + arg[2] + " - vec4(0.5)))");
                break;

              case D3DTOP_ADD:
                result = saturate("(" + arg[1] + " + " + arg[2] + ")");
                break;

              case D3DTOP_SUBTRACT:
                result = saturate("(" + arg[1] + " - " + arg[2] + ")");
                break;

              case D3DTOP_ADDSMOOTH:
                result = saturate("(" + complement(arg[1]) + " * " + arg[2] + " + " + arg[1] + ")");
                break;

              case D3DTOP_BLENDDIFFUSEALPHA:
                result = "mix(" + arg[2] + ", " + arg[1] + ", " + alphaReplicate(diffuse) + ")";
                break;

              case D3DTOP_BLENDTEXTUREALPHA:
                result = "mix(" + arg[2] + ", " + arg[1] + ", " + alphaReplicate(getTexture()) + ")";
                break;

              case D3DTOP_BLENDFACTORALPHA:
                result = "mix(" + arg[2] + ", " + arg[1] + ", " + alphaReplicate(textureFactor) + ")";
                break;

              case D3DTOP_BLENDTEXTUREALPHAPM:
                result = saturate("(" + arg[2] + " * " + complement(alphaReplicate(getTexture())) + " + " + arg[1] + ")");
                break;

              case D3DTOP_BLENDCURRENTALPHA:
                result = "mix(" + arg[2] + ", " + arg[1] + ", " + alphaReplicate(current) + ")";
                break;

              case D3DTOP_PREMODULATE:
                Logger::warn("D3DTOP_PREMODULATE: not implemented");
                break;

              case D3DTOP_MODULATEALPHA_ADDCOLOR:
                result = saturate("(" + alphaReplicate(arg[1]) + " * " + arg[2] + " + " + arg[1] + ")");
                break;

              case D3DTOP_MODULATECOLOR_ADDALPHA:
                result = saturate("(" + arg[1] + " * " + arg[2] + " + " + alphaReplicate(arg[1]) + ")");
                break;

              case D3DTOP_MODULATEINVALPHA_ADDCOLOR:
                result = saturate("(" + complement(alphaReplicate(arg[1])) + " * " + arg[2] + " + " + arg[1] + ")");
                break;

              case D3DTOP_MODULATEINVCOLOR_ADDALPHA:
                result = saturate("(" + complement(arg[1]) + " * " + arg[2] + " + " + alphaReplicate(arg[1]) + ")");
                break;

              case D3DTOP_BUMPENVMAPLUMINANCE:
              case D3DTOP_BUMPENVMAP:
                // Load texture for the next stage...
                getTexture();
                break;

              case D3DTOP_DOTPRODUCT3:
                result = saturate("vec4(dot(" + arg[1] + ".xyz - vec3(0.5), " + arg[2] + ".xyz - vec3(0.5)) * 4.0)");
                break;

              case D3DTOP_MULTIPLYADD:
                result = saturate("(" + arg[1] + " * " + arg[2] + " + " + arg[0] + ")");
                break;

              case D3DTOP_LERP:
                result = "mix(" + arg[2] + ", " + arg[1] + ", " + arg[0] + ")";
                break;

              default:
                Logger::warn("Unhandled texture op!");
                break;
            }

            return result;
          };

          const std::string& dst = stage.ResultIsTemp ? tempReg : current;

          D3DTEXTUREOP colorOp = D3DTEXTUREOP(stage.ColorOp);

          // This cancels all subsequent stages.
          if (colorOp == D3DTOP_DISABLE)
            break;

          std::array<uint32_t, TextureArgCount> colorArgs = {
            stage.ColorArg0, stage.ColorArg1, stage.ColorArg2 };

          D3DTEXTUREOP alphaOp = D3DTEXTUREOP(stage.AlphaOp);

          std::array<uint32_t, TextureArgCount> alphaArgs = {
            stage.AlphaArg0, stage.AlphaArg1, stage.AlphaArg2 };

          auto processArgs = [&] (const std::array<uint32_t, TextureArgCount>& args) {
            std::array<std::string, TextureArgCount> result;

            for (uint32_t a = 0; a < TextureArgCount; a++)
              result[a] = getArg(args[a]);

            return result;
          };

          // Fast path if alpha/color path is identical.
          // D3DTOP_DOTPRODUCT3 also has special quirky behaviour here.
          const bool fastPath = colorOp == alphaOp && colorArgs == alphaArgs;

          if (fastPath || colorOp == D3DTOP_DOTPRODUCT3) {
            std::string result = doOp(colorOp, dst, processArgs(colorArgs));

            if (result != dst)
              line(dst + " = " + result + ";");
          } else {
            std::string colorResult = dst;
            std::string alphaResult = dst;

            colorResult = temp("vec4", doOp(colorOp, dst, processArgs(colorArgs)));

            if (alphaOp != D3DTOP_DISABLE)
              alphaResult = temp("vec4", doOp(alphaOp, dst, processArgs(alphaArgs)));

            line(dst + " = vec4(" + colorResult + ".xyz, " + dst + ".w);");

            if (alphaResult != dst)
              line(dst + ".w = " + alphaResult + ".w;");
          }
        }

        if (m_fsKey.Stages[0].Contents.GlobalSpecularEnable)
          line(current + " = " + current + " + " + specular + " * vec4(1.0, 1.0, 1.0, 0.0);");

        // Fog
        if (spec(D3D9SpecConstantId::FogEnabled)) {
          std::string fogColor   = renderState(offsetof(D3D9RenderStateInfo, fogColor), 3);
          std::string fogScale   = renderState(offsetof(D3D9RenderStateInfo, fogScale));
          std::string fogEnd     = renderState(offsetof(D3D9RenderStateInfo, fogEnd));
          std::string fogDensity = renderState(offsetof(D3D9RenderStateInfo, fogDensity));

          std::string depth = temp("float", "gl_FragCoord.z * (1.0 / gl_FragCoord.w)");
          std::string factor;

          switch (spec(D3D9SpecConstantId::PixelFogMode)) {
            default:
            case D3DFOG_NONE:
              factor = inFog;
              break;

            case D3DFOG_LINEAR:
              factor = "clamp((" + fogEnd + " - " + depth + ") * " + fogScale + ", 0.0, 1.0)";
              break;

            case D3DFOG_EXP:
              factor = "exp(-(" + depth + " * " + fogDensity + "))";
              break;

            case D3DFOG_EXP2: {
              std::string d = temp("float", depth + " * " + fogDensity);
              factor = "exp(-(" + d + " * " + d + "))";
            } break;
          }

          factor = temp("float", factor);
          line(current + " = vec4(mix(" + fogColor + ", " + current + ".xyz, vec3(" + factor + ")), " + current + ".w);");
        }

        line(outColor + " = " + current + ";");

        // Alpha test
        uint32_t alphaFunc = spec(D3D9SpecConstantId::AlphaCompareOp);

        if (alphaFunc != VK_COMPARE_OP_ALWAYS) {
          std::string alpha = current + ".w";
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
      }

    };


    /// GLSL source of a fixed function shader
    template<typename Key>
    class D3D9FFGlslSource : public DxvkGlslSource {

    public:

      D3D9FFGlslSource(
        const Key&                      key,
        const D3D9FixedFunctionOptions& options,
        const gl::GlslStageInfo&        stageInfo)
      : m_key(key), m_options(options), m_stageInfo(stageInfo) { }

      bool translate(const gl::GlslOptions& options, gl::GlslShader& result) const override {
        try {
          D3D9FFGlslCompiler compiler(m_key, m_options, &options, &result);
          compiler.compile();
          return result.error.empty();
        } catch (const DxvkError& e) {
          result.error = e.message();
          return false;
        }
      }

      gl::GlslStageInfo stageInfo() const override {
        return m_stageInfo;
      }

    private:

      Key                      m_key;
      D3D9FixedFunctionOptions m_options;
      gl::GlslStageInfo        m_stageInfo;

    };


    template<typename Key>
    Rc<DxvkShader> createShader(
      const Key&                      key,
      const D3D9FixedFunctionOptions& options,
            DxsoIsgn&                 isgn) {
      D3D9FFGlslCompiler compiler(key, options, nullptr, nullptr);
      compiler.compile();

      isgn = compiler.isgn();

      DxvkShaderCreateInfo info = compiler.info();
      Rc<DxvkShader> shader = new DxvkShader(info, SpirvCodeBuffer());
      shader->setGlslSource(new D3D9FFGlslSource<Key>(key, options, compiler.stageInfo()));
      return shader;
    }

  }


  Rc<DxvkShader> CompileFixedFunctionGlsl(
    const D3D9FFShaderKeyVS&        key,
    const D3D9FixedFunctionOptions& options,
          DxsoIsgn&                 isgn) {
    return createShader(key, options, isgn);
  }


  Rc<DxvkShader> CompileFixedFunctionGlsl(
    const D3D9FFShaderKeyFS&        key,
    const D3D9FixedFunctionOptions& options,
          DxsoIsgn&                 isgn) {
    return createShader(key, options, isgn);
  }

}

#endif
