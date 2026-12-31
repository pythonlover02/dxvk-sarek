#include "dxbc_glsl_compiler.h"

namespace dxvk {

  ///////////////////////////////////////////////////////////////
  // Resource names

  std::string DxbcGlslCompiler::samplerTypeName(const DxbcImageInfo& image, DxbcScalarType stype, bool shadow, bool storage) const {
    std::string prefix;

    if (stype == DxbcScalarType::Sint32) prefix = "i";
    if (stype == DxbcScalarType::Uint32) prefix = "u";

    std::string base = storage ? "image" : "sampler";
    std::string dim;

    // 1D images are 2D textures one texel high in GL
    switch (image.dim) {
      case spv::DimBuffer: dim = "Buffer"; break;
      case spv::Dim1D:
      case spv::Dim2D:     dim = image.ms ? "2DMS" : "2D"; break;
      case spv::Dim3D:     dim = "3D"; break;
      case spv::DimCube:   dim = "Cube"; break;
      default: throw DxvkError("DxbcGlslCompiler: Unsupported image dimension");
    }

    if (image.array)
      dim += "Array";

    std::string name = prefix + base + dim;

    if (shadow && !storage)
      name += "Shadow";

    return name;
  }


  GLenum DxbcGlslCompiler::imageTarget(const DxbcImageInfo& image) const {
    switch (image.dim) {
      case spv::Dim1D:
      case spv::Dim2D:
        if (image.ms)
          return image.array ? GL_TEXTURE_2D_MULTISAMPLE_ARRAY : GL_TEXTURE_2D_MULTISAMPLE;
        return image.array ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;

      case spv::DimCube:
        return image.array ? GL_TEXTURE_CUBE_MAP_ARRAY : GL_TEXTURE_CUBE_MAP;

      case spv::Dim3D:
        return GL_TEXTURE_3D;

      default:
        return 0;
    }
  }


  std::string DxbcGlslCompiler::textureObject(const DxbcRegister& reg) {
    const auto& texture = m_textures.at(reg.idx[0].offset);

    if (texture.type != DxbcResourceType::Typed || texture.imageInfo.dim == spv::DimBuffer) {
      std::string type = samplerTypeName(texture.imageInfo,
        texture.type == DxbcResourceType::Typed ? texture.sampledType : DxbcScalarType::Uint32, false, false);
      return m_writer.imageResource(texture.slot, "", type,
        gl::GlslResourceKind::TexelBuffer, 0, true, true);
    }

    return m_writer.combinedSampler(texture.slot, ~0u,
      samplerTypeName(texture.imageInfo, texture.sampledType, false, false),
      imageTarget(texture.imageInfo));
  }


  std::string DxbcGlslCompiler::sampledTexture(uint32_t textureId, uint32_t samplerId, bool depthCompare) {
    const auto& texture = m_textures.at(textureId);

    return m_writer.combinedSampler(texture.slot, m_samplers.at(samplerId),
      samplerTypeName(texture.imageInfo, texture.sampledType, depthCompare, false),
      imageTarget(texture.imageInfo));
  }


  std::string DxbcGlslCompiler::storageImage(uint32_t uavId) {
    auto& uav = m_uavs.at(uavId);

    bool buffer = uav.imageInfo.dim == spv::DimBuffer;
    bool read = (uav.access & VK_ACCESS_SHADER_READ_BIT) != 0;
    bool written = (uav.access & VK_ACCESS_SHADER_WRITE_BIT) != 0;

    DxbcScalarType stype = uav.type == DxbcResourceType::Typed ? uav.sampledType : DxbcScalarType::Uint32;
    int kind = stype == DxbcScalarType::Float32 ? 0 : (stype == DxbcScalarType::Sint32 ? 1 : 2);

    const char* scalarFormat = kind == 0 ? "r32f" : (kind == 1 ? "r32i" : "r32ui");
    const char* format = nullptr;

    // Same formats the SPIR-V compiler declares
    if (uav.type != DxbcResourceType::Typed)
      format = "r32ui";
    else if (m_analysis->uavInfos[uavId].accessAtomicOp
          || (m_analysis->uavInfos[uavId].accessTypedLoad
           && !m_moduleInfo.options.useStorageImageReadWithoutFormat))
      format = scalarFormat;

    // GL reads need a format, Vulkan takes it from the view. The
    // program key carries the format of the bound view, so reads
    // see the same data as on Vulkan.
    uint32_t unitFormat = 0;

    for (const auto& entry : m_writer.options().imageFormats) {
      if (entry.first == uav.slot)
        unitFormat = entry.second;
    }

    if (unitFormat == GL_BGRA && buffer && uav.type == DxbcResourceType::Typed) {
      uav.bgra = true;
      unitFormat = GL_RGBA8;
    }

    if (read && !format) {
      format = gl::glslImageFormatQualifier(unitFormat, kind);

      if (!format)
        format = scalarFormat;
    }

    std::string qualifiers;

    if (format)
      qualifiers += "layout(" + std::string(format) + ") ";

    if (uav.coherent)
      qualifiers += "coherent ";

    if (!read)
      qualifiers += "writeonly ";
    else if (!written)
      qualifiers += "readonly ";

    m_writer.require("GL_ARB_shader_image_load_store");

    return m_writer.imageResource(uav.slot, qualifiers,
      samplerTypeName(uav.imageInfo, stype, false, true),
      gl::GlslResourceKind::StorageImage, imageTarget(uav.imageInfo), buffer, buffer);
  }


  std::string DxbcGlslCompiler::bufferRange(const std::string& object) const {
    return object.compare(0, 6, "dxgl_r") == 0 ? object + "_range" : std::string();
  }


  std::string DxbcGlslCompiler::pad1D(const DxbcImageInfo& image, const std::string& coord, uint32_t count, bool integer) const {
    if (image.dim != spv::Dim1D)
      return coord;

    std::string zero = integer ? "0" : "0.5";
    std::string vec = integer ? "ivec" : "vec";

    if (count == 1)
      return vec + "2(" + coord + ", " + zero + ")";

    std::string r = vec + std::to_string(count + 1) + "(" + coord + ".x, " + zero;

    for (uint32_t i = 1; i < count && i < 4; i++)
      r += ", " + coord + "." + "xyzw"[i];

    return r + ")";
  }


  std::string DxbcGlslCompiler::pad1DZero(const DxbcImageInfo& image, const std::string& v, bool integer) const {
    if (image.dim != spv::Dim1D || v.empty())
      return v;

    return integer
      ? "ivec2(" + v + ", 0)"
      : "vec2(" + v + ", 0.0)";
  }


  std::string DxbcGlslCompiler::imageVec4(DxbcScalarType type) const {
    switch (type) {
      case DxbcScalarType::Sint32: return "ivec4";
      case DxbcScalarType::Uint32: return "uvec4";
      default:                     return "vec4";
    }
  }


  DxbcGlslCompiler::BufferInfo DxbcGlslCompiler::getBufferInfo(const DxbcRegister& reg) {
    const uint32_t registerId = reg.idx[0].offset;

    BufferInfo result = { };

    switch (reg.type) {
      case DxbcOperandType::Resource: {
        const auto& texture = m_textures.at(registerId);
        result.image  = texture.imageInfo;
        result.stype  = texture.sampledType;
        result.type   = texture.type;
        result.kind   = texture.bufferKind;
        result.slot   = texture.slot;
        result.stride = texture.structStride;
        result.align  = texture.structAlign;
        result.uav    = false;

        // Read only storage buffers may be uniform arrays, see rawBufferRead
        if (texture.bufferKind == DxbcGlslBufferKind::Storage)
          result.name = m_writer.storageBuffers() ? m_writer.storageUint(texture.slot, false, true, false) : std::string();
        else if (texture.bufferKind == DxbcGlslBufferKind::Texel || texture.type == DxbcResourceType::Typed)
          result.name = textureObject(reg);
      } break;

      case DxbcOperandType::UnorderedAccessView: {
        auto& uav = m_uavs.at(registerId);
        result.image  = uav.imageInfo;
        result.stype  = uav.sampledType;
        result.type   = uav.type;
        result.kind   = uav.bufferKind;
        result.slot   = uav.slot;
        result.stride = uav.structStride;
        result.align  = uav.structAlign;
        result.uav    = true;

        if (uav.bufferKind == DxbcGlslBufferKind::Storage) {
          result.name = m_writer.storageUint(uav.slot, uav.coherent,
            !(uav.access & VK_ACCESS_SHADER_WRITE_BIT),
            !(uav.access & VK_ACCESS_SHADER_READ_BIT));
        } else {
          result.name = storageImage(registerId);
        }
      } break;

      case DxbcOperandType::ThreadGroupSharedMemory: {
        result.image  = { spv::DimBuffer, 0, 0, 0 };
        result.stype  = DxbcScalarType::Uint32;
        result.type   = m_gRegs.at(registerId).type;
        result.kind   = DxbcGlslBufferKind::Shared;
        result.name   = m_gRegs.at(registerId).name;
        result.slot   = 0;
        result.stride = m_gRegs.at(registerId).elementStride;
        result.align  = 0;
        result.uav    = false;
      } break;

      default:
        throw DxvkError(str::format("DxbcGlslCompiler: Invalid operand type for buffer: ", reg.type));
    }

    return result;
  }


  ///////////////////////////////////////////////////////////////
  // Raw and structured buffers

  DxbcGlslValue DxbcGlslCompiler::emitCalcBufferIndexStructured(DxbcGlslValue structId, DxbcGlslValue structOffset, uint32_t structStride) {
    DxbcGlslValue id = emitRegisterBitcast(structId, DxbcScalarType::Sint32);
    DxbcGlslValue offset = emitRegisterBitcast(structOffset, DxbcScalarType::Sint32);

    std::string ofs = m_moduleInfo.options.useSdivForBufferIndex
      ? "(" + offset.expr + " / 4)"
      : "int(uint(" + offset.expr + ") >> 2u)";

    return materialize(value({ DxbcScalarType::Sint32, 1 },
      "(" + id.expr + " * " + std::to_string(structStride / 4) + " + " + ofs + ")"));
  }


  DxbcGlslValue DxbcGlslCompiler::emitCalcBufferIndexRaw(DxbcGlslValue byteOffset) {
    DxbcGlslValue offset = emitRegisterBitcast(byteOffset, DxbcScalarType::Sint32);

    return materialize(value({ DxbcScalarType::Sint32, 1 },
      m_moduleInfo.options.useSdivForBufferIndex
        ? "(" + offset.expr + " / 4)"
        : "int(uint(" + offset.expr + ") >> 2u)"));
  }


  DxbcGlslValue DxbcGlslCompiler::emitCalcTexCoord(DxbcGlslValue coordVector, const DxbcImageInfo& imageInfo) {
    const uint32_t dim = getTexCoordDim(imageInfo);

    if (dim != coordVector.type.ccount)
      coordVector = emitRegisterExtract(coordVector, DxbcRegMask::firstN(dim));

    return coordVector;
  }


  DxbcGlslValue DxbcGlslCompiler::emitLoadTexCoord(const DxbcRegister& coordReg, const DxbcImageInfo& imageInfo) {
    return emitCalcTexCoord(emitRegisterLoad(coordReg, DxbcRegMask(true, true, true, true)), imageInfo);
  }


  std::string DxbcGlslCompiler::rawBufferRead(const BufferInfo& info, const DxbcRegister& operand, const std::string& index) {
    switch (info.kind) {
      case DxbcGlslBufferKind::Shared:
        return info.name + "[" + index + "]";

      case DxbcGlslBufferKind::Storage:
        return info.name.empty()
          ? m_writer.storageUintRead(info.slot, false, index)
          : info.name + "[" + index + "]";

      default: {
        std::string range = bufferRange(info.name);
        std::string fetch = operand.type == DxbcOperandType::Resource
          ? "texelFetch(" + info.name + ", " + index + " + " + range + ".x)"
          : "imageLoad(" + info.name + ", " + index + " + " + range + ".x)";

        std::string read = "(uint(" + index + ") < uint(" + range + ".y) ? " + fetch + " : uvec4(0))";

        if (operand.type == DxbcOperandType::Resource)
          read = m_writer.convertTexel(read, range + ".z", true);

        return read + ".x";
      }
    }
  }


  DxbcGlslValue DxbcGlslCompiler::emitRawBufferLoad(const DxbcRegister& operand, DxbcGlslValue elementIndex, DxbcRegMask writeMask) {
    const BufferInfo bufferInfo = getBufferInfo(operand);

    std::array<std::string, 4> ccomps;
    std::vector<std::string> scomps;

    for (uint32_t i = 0; i < 4; i++) {
      uint32_t sindex = operand.swizzle[i];

      if (!writeMask[i])
        continue;

      if (ccomps[sindex].empty()) {
        std::string index = "(" + elementIndex.expr + " + " + std::to_string(sindex) + ")";
        ccomps[sindex] = temp({ DxbcScalarType::Uint32, 1 }, rawBufferRead(bufferInfo, operand, index));
      }
    }

    for (uint32_t i = 0; i < 4; i++) {
      if (writeMask[i])
        scomps.push_back(ccomps[operand.swizzle[i]]);
    }

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Uint32, uint32_t(scomps.size()) };

    if (scomps.size() == 1) {
      result.expr = scomps[0];
    } else {
      result.expr = typeName(result.type) + "(";
      for (size_t i = 0; i < scomps.size(); i++)
        result.expr += (i ? ", " : "") + scomps[i];
      result.expr += ")";
    }

    return result;
  }


  void DxbcGlslCompiler::emitRawBufferStore(const DxbcRegister& operand, DxbcGlslValue elementIndex, DxbcGlslValue v) {
    const BufferInfo bufferInfo = getBufferInfo(operand);

    v = materialize(emitRegisterBitcast(v, DxbcScalarType::Uint32));

    bool isTgsm = bufferInfo.kind == DxbcGlslBufferKind::Shared;

    if (!isTgsm)
      open("if (" + emitUavWriteTest(bufferInfo) + ") {");

    uint32_t srcComponentIndex = 0;

    for (uint32_t i = 0; i < 4; i++) {
      if (!operand.mask[i])
        continue;

      std::string src = component(v.expr, srcComponentIndex, v.type.ccount);
      std::string index = i ? "(" + elementIndex.expr + " + " + std::to_string(i) + ")" : elementIndex.expr;

      if (bufferInfo.kind == DxbcGlslBufferKind::Shared || bufferInfo.kind == DxbcGlslBufferKind::Storage) {
        line(bufferInfo.name + "[" + index + "] = " + src + ";");
      } else if (operand.type == DxbcOperandType::UnorderedAccessView) {
        std::string range = bufferRange(bufferInfo.name);
        line("if (uint(" + index + ") < uint(" + range + ".y)) imageStore(" + bufferInfo.name
          + ", " + index + " + " + range + ".x, uvec4(" + src + "));");
      } else {
        throw DxvkError("DxbcGlslCompiler: Invalid operand type for strucured/raw store");
      }

      srcComponentIndex += 1;
    }

    if (isTgsm && m_moduleInfo.options.forceTgsmBarriers)
      line("memoryBarrierShared();");

    if (!isTgsm)
      close();
  }


  DxbcGlslValue DxbcGlslCompiler::emitQueryBufferSize(const DxbcRegister& resource) {
    const BufferInfo bufferInfo = getBufferInfo(resource);

    return value({ DxbcScalarType::Uint32, 1 }, isBound(bufferInfo.slot)
      ? "uint(" + bufferInfo.name + ".length())" : "0u");
  }


  DxbcGlslValue DxbcGlslCompiler::emitQueryTexelBufferSize(const DxbcRegister& resource) {
    const BufferInfo bufferInfo = getBufferInfo(resource);

    return value({ DxbcScalarType::Uint32, 1 }, isBound(bufferInfo.slot)
      ? "uint(" + bufferRange(bufferInfo.name) + ".y)" : "0u");
  }


  DxbcGlslValue DxbcGlslCompiler::emitQueryTextureLods(const DxbcRegister& resource) {
    const BufferInfo info = getBufferInfo(resource);

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Uint32, 1 };

    if (!isBound(info.slot)) {
      result.expr = "0u";
    } else if (info.image.ms == 0 && info.image.sampled == 1) {
      if (m_writer.options().queryLevels && m_writer.require("GL_ARB_texture_query_levels"))
        result.expr = "uint(textureQueryLevels(" + info.name + "))";
      else
        result.expr = "uint(" + m_writer.textureUniform(info.name, "_levels", "int", gl::GlslResourceKind::TextureLevels) + ")";
    } else {
      result.expr = "1u";
    }

    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitQueryTextureSamples(const DxbcRegister& resource) {
    if (resource.type == DxbcOperandType::Rasterizer) {
      uint32_t count = spec(uint32_t(DxvkSpecConstantId::RasterizerSampleCount), 1u);
      return value({ DxbcScalarType::Uint32, 1 }, std::to_string(count) + "u");
    }

    const BufferInfo info = getBufferInfo(resource);

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Uint32, 1 };

    if (!isBound(info.slot)) {
      result.expr = "0u";
    } else if (!info.image.ms) {
      result.expr = "1u";
    } else if (m_writer.options().textureSamples) {
      m_writer.enable("GL_ARB_shader_texture_image_samples");
      result.expr = std::string(info.uav ? "uint(imageSamples(" : "uint(textureSamples(") + info.name + "))";
    } else {
      result.expr = "uint(" + m_writer.textureUniform(info.name, "_samples", "int", gl::GlslResourceKind::TextureSamples) + ")";
    }

    return result;
  }


  DxbcGlslValue DxbcGlslCompiler::emitQueryTextureSize(const DxbcRegister& resource, DxbcGlslValue lod) {
    const BufferInfo info = getBufferInfo(resource);

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Uint32, getTexSizeDim(info.image) };

    if (!isBound(info.slot))
      return emitBuildZeroVector(result.type);

    std::string swz = info.image.dim != spv::Dim1D ? "" : (info.image.array ? ".xz" : ".x");
    std::string size;

    if (info.image.dim == spv::DimBuffer) {
      size = bufferRange(info.name) + ".y";
    } else if (info.uav) {
      m_writer.require("GL_ARB_shader_image_size");
      size = "imageSize(" + info.name + ")" + swz;
    } else if (info.image.ms) {
      size = "textureSize(" + info.name + ")";
    } else {
      size = "textureSize(" + info.name + ", int(" + lod.expr + "))" + swz;
    }

    result.expr = typeName(result.type) + "(" + size + ")";
    return result;
  }


  void DxbcGlslCompiler::emitBufferQuery(const DxbcShaderInstruction& ins) {
    const BufferInfo bufferInfo = getBufferInfo(ins.src[0]);

    DxbcGlslValue result = bufferInfo.kind == DxbcGlslBufferKind::Storage
      ? emitQueryBufferSize(ins.src[0])
      : emitQueryTexelBufferSize(ins.src[0]);

    if (bufferInfo.type == DxbcResourceType::Raw)
      result.expr = "(" + result.expr + " * 4u)";
    else if (bufferInfo.type == DxbcResourceType::Structured)
      result.expr = "(" + result.expr + " / " + std::to_string(std::max(bufferInfo.stride / 4, 1u)) + "u)";

    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitBufferLoad(const DxbcShaderInstruction& ins) {
    const bool isStructured = ins.op == DxbcOpcode::LdStructured;

    const DxbcRegister& dstReg = ins.dst[0];
    const DxbcRegister& srcReg = isStructured ? ins.src[2] : ins.src[1];

    const BufferInfo bufferInfo = getBufferInfo(srcReg);

    const DxbcGlslValue elementIndex = isStructured
      ? emitCalcBufferIndexStructured(
          emitRegisterLoad(ins.src[0], DxbcRegMask(true, false, false, false)),
          emitRegisterLoad(ins.src[1], DxbcRegMask(true, false, false, false)),
          bufferInfo.stride)
      : emitCalcBufferIndexRaw(
          emitRegisterLoad(ins.src[0], DxbcRegMask(true, false, false, false)));

    emitRegisterStore(dstReg, emitRawBufferLoad(srcReg, elementIndex, dstReg.mask));
  }


  void DxbcGlslCompiler::emitBufferStore(const DxbcShaderInstruction& ins) {
    const bool isStructured = ins.op == DxbcOpcode::StoreStructured;

    const DxbcRegister& dstReg = ins.dst[0];
    const DxbcRegister& srcReg = isStructured ? ins.src[2] : ins.src[1];

    const BufferInfo bufferInfo = getBufferInfo(dstReg);

    const DxbcGlslValue elementIndex = isStructured
      ? emitCalcBufferIndexStructured(
          emitRegisterLoad(ins.src[0], DxbcRegMask(true, false, false, false)),
          emitRegisterLoad(ins.src[1], DxbcRegMask(true, false, false, false)),
          bufferInfo.stride)
      : emitCalcBufferIndexRaw(
          emitRegisterLoad(ins.src[0], DxbcRegMask(true, false, false, false)));

    emitRawBufferStore(dstReg, elementIndex, emitRegisterLoad(srcReg, dstReg.mask));
  }


  ///////////////////////////////////////////////////////////////
  // Atomics

  void DxbcGlslCompiler::emitAtomic(const DxbcShaderInstruction& ins) {
    const DxbcRegister& target = ins.dst[ins.dstCount - 1];
    const BufferInfo bufferInfo = getBufferInfo(target);

    bool isImm = ins.dstCount == 2;
    bool isUav = target.type == DxbcOperandType::UnorderedAccessView;

    if (isUav)
      open("if (" + emitUavWriteTest(bufferInfo) + ") {");

    // Address of the value
    const DxbcRegister& address = ins.src[0];
    DxbcGlslValue addressValue;

    switch (bufferInfo.type) {
      case DxbcResourceType::Raw:
        addressValue = emitCalcBufferIndexRaw(emitRegisterLoad(address, DxbcRegMask(true, false, false, false)));
        break;

      case DxbcResourceType::Structured: {
        const DxbcGlslValue components = materialize(emitRegisterLoad(address, DxbcRegMask(true, true, false, false)));

        addressValue = emitCalcBufferIndexStructured(
          emitRegisterExtract(components, DxbcRegMask(true, false, false, false)),
          emitRegisterExtract(components, DxbcRegMask(false, true, false, false)),
          bufferInfo.stride);
      } break;

      case DxbcResourceType::Typed: {
        if (bufferInfo.kind == DxbcGlslBufferKind::Shared)
          throw DxvkError("DxbcGlslCompiler: TGSM cannot be typed");

        addressValue = materialize(emitLoadTexCoord(address, m_uavs.at(target.idx[0].offset).imageInfo));
      } break;

      default:
        throw DxvkError("DxbcGlslCompiler: Unhandled resource type");
    }

    DxbcScalarType valueType = bufferInfo.type == DxbcResourceType::Typed
      ? bufferInfo.stype : DxbcScalarType::Uint32;

    std::array<DxbcGlslValue, 2> src;

    for (uint32_t i = 1; i < ins.srcCount; i++) {
      src[i - 1] = materialize(emitRegisterBitcast(
        emitRegisterLoad(ins.src[i], DxbcRegMask(true, false, false, false)),
        valueType));
    }

    bool image = bufferInfo.kind == DxbcGlslBufferKind::Texel
      || (bufferInfo.kind == DxbcGlslBufferKind::None && isUav);

    std::string targetExpr;
    std::string check;

    if (!image) {
      targetExpr = bufferInfo.name + "[" + addressValue.expr + "]";
    } else if (bufferInfo.image.dim == spv::DimBuffer) {
      std::string coord = emitRegisterBitcast(addressValue, DxbcScalarType::Sint32).expr;
      std::string range = bufferRange(bufferInfo.name);
      check = "uint(" + coord + ") < uint(" + range + ".y)";
      targetExpr = bufferInfo.name + ", " + coord + " + " + range + ".x";
    } else {
      uint32_t n = addressValue.type.ccount;
      std::string coord = (n == 1 ? std::string("int") : "ivec" + std::to_string(n)) + "(" + addressValue.expr + ")";
      targetExpr = bufferInfo.name + ", " + pad1D(bufferInfo.image, coord, n, true);
    }

    std::string valueTypeName = scalarTypeName(valueType);
    std::string prefix = image ? "imageAtomic" : "atomic";
    std::string call;

    bool isSignedTarget = valueType == DxbcScalarType::Sint32;

    // GLSL picks signed or unsigned min and max from the type of the
    // memory, D3D from the instruction. Mismatches loop on a compare
    // and swap with the right comparison instead.
    bool signedOp = ins.op == DxbcOpcode::AtomicIMin || ins.op == DxbcOpcode::ImmAtomicIMin
                 || ins.op == DxbcOpcode::AtomicIMax || ins.op == DxbcOpcode::ImmAtomicIMax;
    bool unsignedOp = ins.op == DxbcOpcode::AtomicUMin || ins.op == DxbcOpcode::ImmAtomicUMin
                   || ins.op == DxbcOpcode::AtomicUMax || ins.op == DxbcOpcode::ImmAtomicUMax;

    DxbcGlslValue result;
    result.type = { valueType, 1 };

    if ((signedOp && !isSignedTarget) || (unsignedOp && isSignedTarget)) {
      bool isMax = ins.op == DxbcOpcode::AtomicIMax || ins.op == DxbcOpcode::ImmAtomicIMax
                || ins.op == DxbcOpcode::AtomicUMax || ins.op == DxbcOpcode::ImmAtomicUMax;
      std::string compType = signedOp ? "int" : "uint";
      std::string cur = "_t" + std::to_string(m_tempCount++);
      std::string prev = "_t" + std::to_string(m_tempCount++);
      std::string load = image ? "imageLoad(" + targetExpr + ").x" : targetExpr;
      std::string swap = image ? "imageAtomicCompSwap(" + targetExpr + ", " : "atomicCompSwap(" + targetExpr + ", ";
      std::string desired = valueTypeName + "(" + (isMax ? "max(" : "min(") + compType + "(" + cur + "), "
        + compType + "(" + src[0].expr + ")))";

      line(valueTypeName + " " + cur + " = " + valueTypeName + "(0);");
      open("if (" + (check.empty() ? std::string("true") : check) + ") {");
      line(cur + " = " + load + ";");
      open("for (;;) {");
      line(valueTypeName + " " + prev + " = " + swap + cur + ", " + desired + ");");
      line("if (" + prev + " == " + cur + ") break;");
      line(cur + " = " + prev + ";");
      close();
      close();

      result.expr = cur;
    } else {
      switch (ins.op) {
        case DxbcOpcode::AtomicCmpStore:
        case DxbcOpcode::ImmAtomicCmpExch:
          call = prefix + "CompSwap(" + targetExpr + ", " + src[0].expr + ", " + src[1].expr + ")";
          break;

        case DxbcOpcode::ImmAtomicExch:
          call = prefix + "Exchange(" + targetExpr + ", " + src[0].expr + ")";
          break;

        case DxbcOpcode::AtomicIAdd:
        case DxbcOpcode::ImmAtomicIAdd:
          call = prefix + "Add(" + targetExpr + ", " + src[0].expr + ")";
          break;

        case DxbcOpcode::AtomicAnd:
        case DxbcOpcode::ImmAtomicAnd:
          call = prefix + "And(" + targetExpr + ", " + src[0].expr + ")";
          break;

        case DxbcOpcode::AtomicOr:
        case DxbcOpcode::ImmAtomicOr:
          call = prefix + "Or(" + targetExpr + ", " + src[0].expr + ")";
          break;

        case DxbcOpcode::AtomicXor:
        case DxbcOpcode::ImmAtomicXor:
          call = prefix + "Xor(" + targetExpr + ", " + src[0].expr + ")";
          break;

        case DxbcOpcode::AtomicIMin:
        case DxbcOpcode::ImmAtomicIMin:
        case DxbcOpcode::AtomicUMin:
        case DxbcOpcode::ImmAtomicUMin:
          call = prefix + "Min(" + targetExpr + ", " + src[0].expr + ")";
          break;

        case DxbcOpcode::AtomicIMax:
        case DxbcOpcode::ImmAtomicIMax:
        case DxbcOpcode::AtomicUMax:
        case DxbcOpcode::ImmAtomicUMax:
          call = prefix + "Max(" + targetExpr + ", " + src[0].expr + ")";
          break;

        default:
          Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));

          if (isUav)
            close();
          return;
      }

      // Out of bounds atomics do nothing and return zero
      if (!check.empty())
        call = "(" + check + " ? " + call + " : " + valueTypeName + "(0))";

      result.expr = temp(result.type, call);
    }

    if (isImm)
      emitRegisterStore(ins.dst[0], result);

    if (isUav)
      close();
  }


  void DxbcGlslCompiler::emitAtomicCounter(const DxbcShaderInstruction& ins) {
    const BufferInfo bufferInfo = getBufferInfo(ins.dst[1]);
    const uint32_t registerId = ins.dst[1].idx[0].offset;

    if (!m_uavs.at(registerId).hasCounter)
      emitDclUavCounter(registerId);

    open("if (" + emitUavWriteTest(bufferInfo) + ") {");

    std::string counter = m_writer.storageUint(m_uavs.at(registerId).ctrSlot, false, false, false) + "[0]";

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Uint32, 1 };

    switch (ins.op) {
      case DxbcOpcode::ImmAtomicAlloc:
        result.expr = temp(result.type, "atomicAdd(" + counter + ", 1u)");
        break;

      case DxbcOpcode::ImmAtomicConsume:
        result.expr = temp(result.type, "atomicAdd(" + counter + ", uint(-1)) - 1u");
        break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
        close();
        return;
    }

    emitRegisterStore(ins.dst[0], result);
    close();
  }


  void DxbcGlslCompiler::emitBarrier(const DxbcShaderInstruction& ins) {
    const DxbcSyncFlags flags = ins.controls.syncFlags();

    bool execution = flags.test(DxbcSyncFlag::ThreadsInGroup);
    bool shared    = flags.test(DxbcSyncFlag::ThreadGroupSharedMemory);
    bool uavGroup  = flags.test(DxbcSyncFlag::UavMemoryGroup);
    bool uavGlobal = flags.test(DxbcSyncFlag::UavMemoryGlobal);

    if (!execution && !shared && !uavGroup && !uavGlobal) {
      Logger::warn("DxbcGlslCompiler: sync instruction has no effect");
      return;
    }

    if (uavGlobal || uavGroup)
      line(uavGlobal ? "memoryBarrier();" : "groupMemoryBarrier();");
    else if (shared)
      line("memoryBarrierShared();");

    if (execution)
      line("barrier();");
  }


  ///////////////////////////////////////////////////////////////
  // Bit operations

  void DxbcGlslCompiler::emitBitExtract(const DxbcShaderInstruction& ins) {
    const bool isSigned = ins.op == DxbcOpcode::IBfe;

    DxbcGlslValue bitCnt = emitRegisterLoad(ins.src[0], ins.dst[0].mask);
    DxbcGlslValue bitOfs = emitRegisterLoad(ins.src[1], ins.dst[0].mask);

    if (ins.src[0].type != DxbcOperandType::Imm32)
      bitCnt = emitRegisterMaskBits(bitCnt, 0x1F);

    if (ins.src[1].type != DxbcOperandType::Imm32)
      bitOfs = emitRegisterMaskBits(bitOfs, 0x1F);

    bitCnt = materialize(emitRegisterBitcast(bitCnt, DxbcScalarType::Sint32));
    bitOfs = materialize(emitRegisterBitcast(bitOfs, DxbcScalarType::Sint32));

    const DxbcGlslValue src = materialize(emitRegisterLoad(ins.src[2], ins.dst[0].mask));
    const uint32_t n = src.type.ccount;

    std::vector<std::string> parts;

    for (uint32_t i = 0; i < n; i++) {
      std::string cnt = component(bitCnt.expr, i, bitCnt.type.ccount);
      std::string ofs = component(bitOfs.expr, i, bitOfs.type.ccount);
      std::string val = component(src.expr, i, n);

      if (isSigned) {
        std::string base = "int(" + val + ")";

        if (m_writer.gpuShader5()) {
          parts.push_back("bitfieldExtract(" + base + ", " + ofs + ", " + cnt + ")");
        } else {
          parts.push_back("(" + cnt + " == 0 ? 0 : ((" + base + " << (32 - " + ofs + " - " + cnt + ")) >> (32 - " + cnt + ")))");
        }
      } else {
        std::string base = "uint(" + val + ")";
        parts.push_back("((" + base + " >> " + ofs + ") & ((1u << " + cnt + ") - 1u))");
      }
    }

    DxbcGlslValue result;
    result.type = { isSigned ? DxbcScalarType::Sint32 : DxbcScalarType::Uint32, n };

    if (n == 1) {
      result.expr = parts[0];
    } else {
      result.expr = typeName(result.type) + "(";
      for (size_t i = 0; i < parts.size(); i++)
        result.expr += (i ? ", " : "") + parts[i];
      result.expr += ")";
    }

    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitBitInsert(const DxbcShaderInstruction& ins) {
    DxbcGlslValue bitCnt = emitRegisterLoad(ins.src[0], ins.dst[0].mask);
    DxbcGlslValue bitOfs = emitRegisterLoad(ins.src[1], ins.dst[0].mask);

    if (ins.src[0].type != DxbcOperandType::Imm32)
      bitCnt = emitRegisterMaskBits(bitCnt, 0x1F);

    if (ins.src[1].type != DxbcOperandType::Imm32)
      bitOfs = emitRegisterMaskBits(bitOfs, 0x1F);

    bitCnt = materialize(emitRegisterBitcast(bitCnt, DxbcScalarType::Sint32));
    bitOfs = materialize(emitRegisterBitcast(bitOfs, DxbcScalarType::Sint32));

    const DxbcGlslValue insert = materialize(emitRegisterBitcast(emitRegisterLoad(ins.src[2], ins.dst[0].mask), DxbcScalarType::Uint32));
    const DxbcGlslValue base   = materialize(emitRegisterBitcast(emitRegisterLoad(ins.src[3], ins.dst[0].mask), DxbcScalarType::Uint32));

    const uint32_t n = base.type.ccount;
    std::vector<std::string> parts;

    for (uint32_t i = 0; i < n; i++) {
      std::string cnt = component(bitCnt.expr, i, bitCnt.type.ccount);
      std::string ofs = component(bitOfs.expr, i, bitOfs.type.ccount);
      std::string b = component(base.expr, i, n);
      std::string s = component(insert.expr, i, insert.type.ccount);

      if (m_writer.gpuShader5()) {
        parts.push_back("bitfieldInsert(" + b + ", " + s + ", " + ofs + ", " + cnt + ")");
      } else {
        std::string mask = "(" + cnt + " >= 32 ? ~0u : ((1u << " + cnt + ") - 1u))";
        parts.push_back("((" + b + " & ~(" + mask + " << " + ofs + ")) | ((" + s + " & " + mask + ") << " + ofs + "))");
      }
    }

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Uint32, n };

    if (n == 1) {
      result.expr = parts[0];
    } else {
      result.expr = typeName(result.type) + "(";
      for (size_t i = 0; i < parts.size(); i++)
        result.expr += (i ? ", " : "") + parts[i];
      result.expr += ")";
    }

    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitBitScan(const DxbcShaderInstruction& ins) {
    DxbcGlslValue src = emitRegisterLoad(ins.src[0], ins.dst[0].mask);

    if (!m_writer.gpuShader5())
      throw DxvkError("DxbcGlslCompiler: Bit search needs GLSL 4.00");

    DxbcGlslValue dst;
    dst.type = { DxbcScalarType::Uint32, ins.dst[0].mask.popCount() };

    std::string uvec = typeName(dst.type);

    switch (ins.op) {
      case DxbcOpcode::FirstBitLo:
        dst.expr = uvec + "(findLSB(" + src.expr + "))";
        break;

      case DxbcOpcode::FirstBitHi:
        dst.expr = uvec + "(findMSB(" + emitRegisterBitcast(src, DxbcScalarType::Uint32).expr + "))";
        break;

      case DxbcOpcode::FirstBitShi:
        dst.expr = uvec + "(findMSB(" + emitRegisterBitcast(src, DxbcScalarType::Sint32).expr + "))";
        break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
        return;
    }

    if (ins.op == DxbcOpcode::FirstBitHi || ins.op == DxbcOpcode::FirstBitShi) {
      dst = materialize(dst);

      DxbcGlslValue const31 = emitBuildConstVecu32(31u, 31u, 31u, 31u, ins.dst[0].mask);
      DxbcGlslValue constff = emitBuildConstVecu32(~0u, ~0u, ~0u, ~0u, ins.dst[0].mask);

      std::string cond = compare("!=", "notEqual", dst, constff);
      dst.expr = select(cond, dst.type.ccount, value(dst.type, "(" + const31.expr + " - " + dst.expr + ")"), constff);
    }

    emitRegisterStore(ins.dst[0], dst);
  }


  ///////////////////////////////////////////////////////////////
  // Conversions

  void DxbcGlslCompiler::emitConvertFloat16(const DxbcShaderInstruction& ins) {
    const DxbcGlslValue src = materialize(emitRegisterLoad(ins.src[0], ins.dst[0].mask));

    const bool isPack = ins.op == DxbcOpcode::F32toF16;

    if (!m_writer.require("GL_ARB_shading_language_packing"))
      throw DxvkError("DxbcGlslCompiler: Half float conversion needs GLSL 4.20");

    const uint32_t n = src.type.ccount;
    std::vector<std::string> parts;

    for (uint32_t i = 0; i < n; i++) {
      std::string c = component(src.expr, i, n);

      if (isPack) {
        std::string packed = temp({ DxbcScalarType::Uint32, 1 }, "packHalf2x16(vec2(" + c + ", 0.0))");

        // Values that turn into infinity without being infinite
        // round down to the largest finite half instead
        parts.push_back("(((" + packed + " & 0x7fffu) == 0x7c00u && !isinf(" + c + ")) ? "
          + packed + " - 1u : " + packed + ")");
      } else {
        parts.push_back("unpackHalf2x16(" + c + ").x");
      }
    }

    DxbcGlslValue result;
    result.type = { isPack ? DxbcScalarType::Uint32 : DxbcScalarType::Float32, n };

    if (n == 1) {
      result.expr = parts[0];
    } else {
      result.expr = typeName(result.type) + "(";
      for (size_t i = 0; i < parts.size(); i++)
        result.expr += (i ? ", " : "") + parts[i];
      result.expr += ")";
    }

    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitConvertFloat64(const DxbcShaderInstruction& ins) {
    uint32_t dstBits = ins.dst[0].mask.popCount();

    DxbcRegMask srcMask = isDoubleType(ins.dst[0].dataType)
      ? DxbcRegMask(dstBits >= 2, dstBits >= 4, false, false)
      : DxbcRegMask(dstBits >= 1, dstBits >= 1, dstBits >= 2, dstBits >= 2);

    DxbcGlslValue val = emitRegisterLoad(ins.src[0], srcMask);

    DxbcGlslValue result;
    result.type = { ins.dst[0].dataType, val.type.ccount };

    switch (ins.op) {
      case DxbcOpcode::DtoF:
      case DxbcOpcode::FtoD:
      case DxbcOpcode::DtoI:
      case DxbcOpcode::DtoU:
      case DxbcOpcode::ItoD:
      case DxbcOpcode::UtoD:
        m_writer.require("GL_ARB_gpu_shader_fp64");
        result.expr = typeName(result.type) + "(" + val.expr + ")";
        break;

      default:
        Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
        return;
    }

    emitRegisterStore(ins.dst[0], result);
  }


  ///////////////////////////////////////////////////////////////
  // Interpolation

  void DxbcGlslCompiler::emitInterpolate(const DxbcShaderInstruction& ins) {
    uint32_t registerId = ins.src[0].idx[0].offset;

    if (!m_writer.gpuShader5())
      throw DxvkError("DxbcGlslCompiler: Interpolation functions need GLSL 4.00");

    // The varying itself, interpolation functions cannot take a copy
    std::string input = m_writer.varyingIn(registerId, m_vInterpolation.at(registerId));

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Float32, 4 };

    if (input == "vec4(0)") {
      result.expr = input;
    } else {
      switch (ins.op) {
        case DxbcOpcode::EvalCentroid:
          result.expr = "interpolateAtCentroid(" + input + ")";
          break;

        case DxbcOpcode::EvalSampleIndex: {
          const DxbcGlslValue sampleIndex = emitRegisterLoad(ins.src[1], DxbcRegMask(true, false, false, false));
          result.expr = "interpolateAtSample(" + input + ", int(" + sampleIndex.expr + "))";
        } break;

        case DxbcOpcode::EvalSnapped: {
          DxbcGlslValue offset = materialize(emitRegisterBitcast(
            emitRegisterLoad(ins.src[1], DxbcRegMask(true, true, false, false)), DxbcScalarType::Sint32));

          // Sign extend the low four bits, which hold sixteenths of a pixel
          std::string x = "((" + offset.expr + ".x << 28) >> 28)";
          std::string y = "((" + offset.expr + ".y << 28) >> 28)";

          result.expr = "interpolateAtOffset(" + input + ", vec2(float(" + x + "), float(" + y + ")) * 0.0625)";
        } break;

        default:
          Logger::warn(str::format("DxbcGlslCompiler: Unhandled instruction: ", ins.op));
          return;
      }
    }

    result = materialize(result);

    const DxbcGlslType regType = getInputRegType(registerId);

    if (regType.ccount < 4)
      result = emitRegisterExtract(result, DxbcRegMask::firstN(regType.ccount));

    result = emitRegisterSwizzle(result, ins.src[0].swizzle, ins.dst[0].mask);
    emitRegisterStore(ins.dst[0], result);
  }


  ///////////////////////////////////////////////////////////////
  // Textures

  void DxbcGlslCompiler::emitTextureQuery(const DxbcShaderInstruction& ins) {
    const BufferInfo resourceInfo = getBufferInfo(ins.src[1]);
    const DxbcResinfoType resinfoType = ins.controls.resinfoType();

    const DxbcGlslValue mipLod = materialize(emitRegisterBitcast(
      emitRegisterLoad(ins.src[0], DxbcRegMask(true, false, false, false)), DxbcScalarType::Uint32));

    const DxbcScalarType returnType = resinfoType == DxbcResinfoType::Uint
      ? DxbcScalarType::Uint32 : DxbcScalarType::Float32;

    DxbcGlslValue imageLevels = materialize(emitQueryTextureLods(ins.src[1]));

    // Sizes of levels that do not exist are zero, and the query
    // itself would be undefined for them, so clamp the level
    DxbcGlslValue safeLod = value(mipLod.type, "min(" + mipLod.expr + ", max(" + imageLevels.expr + ", 1u) - 1u)");
    DxbcGlslValue imageSize = materialize(emitQueryTextureSize(ins.src[1], safeLod));

    std::string cond = "(" + mipLod.expr + " < " + imageLevels.expr + ")";
    imageSize.expr = "(" + cond + " ? " + imageSize.expr + " : " + emitBuildZeroVector(imageSize.type).expr + ")";

    if (returnType == DxbcScalarType::Float32) {
      imageSize.type.ctype = DxbcScalarType::Float32;
      imageSize.expr = typeName(imageSize.type) + "(" + imageSize.expr + ")";

      imageLevels.type.ctype = DxbcScalarType::Float32;
      imageLevels.expr = "float(" + imageLevels.expr + ")";
    }

    imageSize = materialize(imageSize);

    const uint32_t imageCoordDim = imageSize.type.ccount;

    DxbcGlslValue imageLayers;

    if (resinfoType == DxbcResinfoType::RcpFloat && resourceInfo.image.array) {
      imageLayers = emitRegisterExtract(imageSize, DxbcRegMask::select(imageCoordDim - 1));
      imageSize   = emitRegisterExtract(imageSize, DxbcRegMask::firstN(imageCoordDim - 1));
    }

    if (resinfoType == DxbcResinfoType::RcpFloat) {
      imageSize.expr = "(" + emitBuildConstVecf32(1.0f, 1.0f, 1.0f, 1.0f,
        DxbcRegMask::firstN(imageSize.type.ccount)).expr + " / " + imageSize.expr + ")";
    }

    std::vector<std::string> parts = { imageSize.expr };

    if (!imageLayers.expr.empty())
      parts.push_back(imageLayers.expr);

    for (uint32_t i = imageCoordDim; i < 3; i++)
      parts.push_back(returnType == DxbcScalarType::Uint32 ? "0u" : "0.0");

    parts.push_back(imageLevels.expr);

    DxbcGlslValue result;
    result.type = { returnType, 4 };
    result.expr = typeName(result.type) + "(";
    for (size_t i = 0; i < parts.size(); i++)
      result.expr += (i ? ", " : "") + parts[i];
    result.expr += ")";

    result = emitRegisterSwizzle(materialize(result), ins.src[1].swizzle, ins.dst[0].mask);
    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitTextureQueryLod(const DxbcShaderInstruction& ins) {
    const DxbcRegister& texCoordReg = ins.src[0];
    const DxbcRegister& textureReg  = ins.src[1];
    const DxbcRegister& samplerReg  = ins.src[2];

    const auto& texture = m_textures.at(textureReg.idx[0].offset);

    const DxbcGlslValue coord = emitRegisterLoad(texCoordReg,
      DxbcRegMask::firstN(getTexLayerDim(texture.imageInfo)));

    if (!m_writer.require("GL_ARB_texture_query_lod"))
      throw DxvkError("DxbcGlslCompiler: LOD query needs GLSL 4.00");

    std::string sampler = sampledTexture(textureReg.idx[0].offset, samplerReg.idx[0].offset, false);
    std::string lod = "textureQueryLod(" + sampler + ", "
      + pad1D(texture.imageInfo, coord.expr, coord.type.ccount, false) + ")";

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Float32, 4 };
    result.expr = "vec4(" + lod + ", 0.0, 0.0)";

    result = emitRegisterSwizzle(materialize(result), ins.src[1].swizzle, ins.dst[0].mask);
    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitTextureQueryMs(const DxbcShaderInstruction& ins) {
    DxbcGlslValue sampleCount = emitQueryTextureSamples(ins.src[0]);

    if (ins.controls.returnType() != DxbcInstructionReturnType::Uint) {
      sampleCount.type = { DxbcScalarType::Float32, 1 };
      sampleCount.expr = "float(" + sampleCount.expr + ")";
    }

    emitRegisterStore(ins.dst[0], sampleCount);
  }


  void DxbcGlslCompiler::emitSamplePosArray() {
    if (m_samplePositions)
      return;

    m_samplePositions = true;

    m_decls << "const vec2 g_sample_pos[32] = vec2[32]("
      // Invalid sample count / unbound resource, 1 sample
      "vec2(0.0, 0.0), vec2(0.0, 0.0), "
      // 2 samples
      "vec2(0.25, 0.25), vec2(-0.25, -0.25), "
      // 4 samples
      "vec2(-0.125, -0.375), vec2(0.375, -0.125), vec2(-0.375, 0.125), vec2(0.125, 0.375), "
      // 8 samples
      "vec2(0.0625, -0.1875), vec2(-0.0625, 0.1875), vec2(0.3125, 0.0625), vec2(-0.1875, -0.3125), "
      "vec2(-0.3125, 0.3125), vec2(-0.4375, -0.0625), vec2(0.1875, 0.4375), vec2(0.4375, -0.4375), "
      // 16 samples
      "vec2(0.0625, 0.0625), vec2(-0.0625, -0.1875), vec2(-0.1875, 0.125), vec2(0.25, -0.0625), "
      "vec2(-0.3125, -0.125), vec2(0.125, 0.3125), vec2(0.3125, 0.1875), vec2(0.1875, -0.3125), "
      "vec2(-0.125, 0.375), vec2(0.0, -0.4375), vec2(-0.25, -0.375), vec2(-0.375, 0.25), "
      "vec2(-0.5, 0.0), vec2(0.4375, -0.25), vec2(0.375, 0.4375), vec2(-0.4375, -0.5));\n";
  }


  void DxbcGlslCompiler::emitTextureQueryMsPos(const DxbcShaderInstruction& ins) {
    emitSamplePosArray();

    DxbcGlslValue sampleCount = materialize(emitQueryTextureSamples(ins.src[0]));
    DxbcGlslValue sampleIndex = materialize(emitRegisterBitcast(
      emitRegisterLoad(ins.src[1], DxbcRegMask(true, false, false, false)), DxbcScalarType::Uint32));

    std::string lookupIndex = temp({ DxbcScalarType::Uint32, 1 },
      "(" + sampleCount.expr + " <= 16u && " + sampleIndex.expr + " < " + sampleCount.expr + ") ? "
      + sampleCount.expr + " + " + sampleIndex.expr + " : 0u");

    DxbcGlslValue result;
    result.type = { DxbcScalarType::Float32, 4 };
    result.expr = temp(result.type, "vec4(g_sample_pos[" + lookupIndex + "], 0.0, 0.0)");

    emitRegisterStore(ins.dst[0], emitRegisterSwizzle(result, ins.src[0].swizzle, ins.dst[0].mask));
  }


  std::string DxbcGlslCompiler::constOffset(const DxbcShaderInstruction& ins, uint32_t imageLayerDim) {
    if (ins.sampleControls.u == 0 && ins.sampleControls.v == 0 && ins.sampleControls.w == 0)
      return std::string();

    std::array<int32_t, 3> offsets = { ins.sampleControls.u, ins.sampleControls.v, ins.sampleControls.w };

    if (imageLayerDim == 1)
      return std::to_string(offsets[0]);

    std::string r = "ivec" + std::to_string(imageLayerDim) + "(";

    for (uint32_t i = 0; i < imageLayerDim; i++)
      r += (i ? ", " : "") + std::to_string(offsets[i]);

    return r + ")";
  }


  void DxbcGlslCompiler::emitTextureFetch(const DxbcShaderInstruction& ins) {
    const uint32_t textureId = ins.src[1].idx[0].offset;
    const auto& texture = m_textures.at(textureId);
    const DxbcImageInfo& image = texture.imageInfo;
    const uint32_t imageLayerDim = getTexLayerDim(image);

    const DxbcGlslValue address = materialize(emitRegisterBitcast(
      emitRegisterLoad(ins.src[0], DxbcRegMask(true, true, true, true)), DxbcScalarType::Sint32));

    std::string offset = constOffset(ins, imageLayerDim);

    DxbcGlslValue result;
    result.type = { texture.sampledType, 4 };

    bool bound = isBound(texture.slot) || m_moduleInfo.options.disableUnboundTextureOptimization;

    if (!bound) {
      result = emitBuildZeroVector(result.type);
    } else if (image.dim == spv::DimBuffer) {
      std::string object = textureObject(ins.src[1]);
      std::string coord = address.expr + ".x";
      std::string range = bufferRange(object);

      std::string fetch = "(uint(" + coord + ") < uint(" + range + ".y) ? texelFetch(" + object + ", "
        + coord + " + " + range + ".x) : " + imageVec4(texture.sampledType) + "(0))";

      if (texture.sampledType != DxbcScalarType::Sint32)
        fetch = m_writer.convertTexel(fetch, range + ".z", texture.sampledType == DxbcScalarType::Uint32);

      result.expr = fetch;
    } else {
      std::string object = textureObject(ins.src[1]);

      DxbcGlslValue coordValue = emitCalcTexCoord(address, image);
      uint32_t n = coordValue.type.ccount;
      std::string coord = pad1D(image, coordValue.expr, n, true);

      if (image.dim == spv::Dim1D)
        n += 1;

      std::string last;

      if (image.ms) {
        if (ins.op == DxbcOpcode::LdMs) {
          last = "int(" + emitRegisterBitcast(emitRegisterLoad(ins.src[2], DxbcRegMask(true, false, false, false)),
            DxbcScalarType::Sint32).expr + ")";
        } else {
          last = "0";
        }
      } else {
        last = ins.op != DxbcOpcode::LdMs ? address.expr + ".w" : "0";
      }

      last = temp({ DxbcScalarType::Sint32, 1 }, last);

      std::string fetch;
      std::string where = coord;

      if (!offset.empty() && !image.ms) {
        std::string off = pad1DZero(image, offset, true);
        fetch = "texelFetchOffset(" + object + ", " + coord + ", " + last + ", " + off + ")";
        where = "(" + coord + " + " + off + ")";
      } else {
        fetch = "texelFetch(" + object + ", " + coord + ", " + last + ")";
      }

      // Out of range fetches are undefined in GL, D3D returns zero
      std::string size = image.ms ? "textureSize(" + object + ")" : "textureSize(" + object + ", " + last + ")";
      std::string check = "all(lessThan(uvec" + std::to_string(n) + "(" + where + "), uvec"
        + std::to_string(n) + "(" + size + ")))";

      const auto& options = m_writer.options();

      if (!image.ms && options.queryLevels) {
        m_writer.require("GL_ARB_texture_query_levels");
        check = "uint(" + last + ") < uint(textureQueryLevels(" + object + ")) && " + check;
      } else if (image.ms && options.textureSamples) {
        m_writer.enable("GL_ARB_shader_texture_image_samples");
        check = "uint(" + last + ") < uint(textureSamples(" + object + ")) && " + check;
      }

      result.expr = "((" + check + ") ? " + fetch + " : " + imageVec4(texture.sampledType) + "(0))";
    }

    result = emitRegisterSwizzle(materialize(result), ins.src[1].swizzle, ins.dst[0].mask);
    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitTextureGather(const DxbcShaderInstruction& ins) {
    const bool isExtendedGather = ins.op == DxbcOpcode::Gather4Po
                               || ins.op == DxbcOpcode::Gather4PoC;

    const DxbcRegister& texCoordReg = ins.src[0];
    const DxbcRegister& textureReg  = ins.src[1 + isExtendedGather];
    const DxbcRegister& samplerReg  = ins.src[2 + isExtendedGather];

    const auto& texture = m_textures.at(textureReg.idx[0].offset);
    const uint32_t imageLayerDim = getTexLayerDim(texture.imageInfo);

    DxbcGlslValue coord = emitLoadTexCoord(texCoordReg, texture.imageInfo);

    const bool isDepthCompare = ins.op == DxbcOpcode::Gather4C
                             || ins.op == DxbcOpcode::Gather4PoC;

    const DxbcGlslValue referenceValue = isDepthCompare
      ? emitRegisterLoad(ins.src[3 + isExtendedGather], DxbcRegMask(true, false, false, false))
      : DxbcGlslValue();

    std::string offset;
    bool dynamicOffset = false;

    if (isExtendedGather) {
      offset = emitRegisterBitcast(emitRegisterLoad(ins.src[1], DxbcRegMask::firstN(imageLayerDim)),
        DxbcScalarType::Sint32).expr;
      dynamicOffset = true;
    } else {
      offset = constOffset(ins, imageLayerDim);
    }

    DxbcGlslValue result;
    result.type = { texture.sampledType, 4 };

    bool bound = isBound(texture.slot) || m_moduleInfo.options.disableUnboundTextureOptimization;

    if (!bound) {
      result = emitBuildZeroVector(result.type);
    } else {
      if (!m_writer.require("GL_ARB_texture_gather"))
        throw DxvkError("DxbcGlslCompiler: Texture gather needs GLSL 4.00");

      std::string sampler = sampledTexture(textureReg.idx[0].offset, samplerReg.idx[0].offset, isDepthCompare);
      std::string c = pad1D(texture.imageInfo, coord.expr, coord.type.ccount, false);
      std::string last = isDepthCompare
        ? emitRegisterBitcast(referenceValue, DxbcScalarType::Float32).expr
        : std::to_string(samplerReg.swizzle[0]);

      offset = pad1DZero(texture.imageInfo, offset, true);

      if (offset.empty()) {
        result.expr = "textureGather(" + sampler + ", " + c + ", " + last + ")";
      } else {
        if (dynamicOffset)
          m_writer.gpuShader5();

        result.expr = "textureGatherOffset(" + sampler + ", " + c + ", "
          + (isDepthCompare ? last + ", " + offset : offset + ", " + last) + ")";
      }
    }

    result = emitRegisterSwizzle(materialize(result), textureReg.swizzle, ins.dst[0].mask);
    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitTextureSample(const DxbcShaderInstruction& ins) {
    const DxbcRegister& texCoordReg = ins.src[0];
    const DxbcRegister& textureReg  = ins.src[1];
    const DxbcRegister& samplerReg  = ins.src[2];

    const auto& texture = m_textures.at(textureReg.idx[0].offset);
    const DxbcImageInfo& image = texture.imageInfo;
    const uint32_t imageLayerDim = getTexLayerDim(image);

    DxbcGlslValue coord = materialize(emitRegisterBitcast(
      emitLoadTexCoord(texCoordReg, image), DxbcScalarType::Float32));

    const bool isDepthCompare = ins.op == DxbcOpcode::SampleC
                             || ins.op == DxbcOpcode::SampleClz;

    DxbcGlslValue referenceValue = isDepthCompare
      ? emitRegisterBitcast(emitRegisterLoad(ins.src[3], DxbcRegMask(true, false, false, false)), DxbcScalarType::Float32)
      : DxbcGlslValue();

    const bool hasExplicitGradients = ins.op == DxbcOpcode::SampleD;

    std::string gradX = hasExplicitGradients
      ? emitRegisterBitcast(emitRegisterLoad(ins.src[3], DxbcRegMask::firstN(imageLayerDim)), DxbcScalarType::Float32).expr
      : std::string();

    std::string gradY = hasExplicitGradients
      ? emitRegisterBitcast(emitRegisterLoad(ins.src[4], DxbcRegMask::firstN(imageLayerDim)), DxbcScalarType::Float32).expr
      : std::string();

    const bool hasLod = ins.op == DxbcOpcode::SampleL
                     || ins.op == DxbcOpcode::SampleB;

    std::string lod = hasLod
      ? emitRegisterBitcast(emitRegisterLoad(ins.src[3], DxbcRegMask(true, false, false, false)), DxbcScalarType::Float32).expr
      : std::string();

    std::string bias;

    if (ins.op == DxbcOpcode::SampleB)
      std::swap(lod, bias);

    if (ins.op == DxbcOpcode::SampleClz)
      lod = "0.0";

    std::string offset = constOffset(ins, imageLayerDim);

    DxbcGlslValue result;
    result.type = { texture.sampledType, isDepthCompare ? 1u : 4u };

    bool bound = isBound(texture.slot) || m_moduleInfo.options.disableUnboundTextureOptimization;

    if (!bound) {
      result = emitBuildZeroVector(result.type);
    } else {
      std::string sampler = sampledTexture(textureReg.idx[0].offset, samplerReg.idx[0].offset, isDepthCompare);

      uint32_t coordCount = coord.type.ccount;
      std::string c = coord.expr;

      if (image.dim == spv::Dim1D) {
        c = pad1D(image, c, coordCount, false);
        coordCount += 1;
        gradX  = pad1DZero(image, gradX, false);
        gradY  = pad1DZero(image, gradY, false);
        offset = pad1DZero(image, offset, true);
      }

      // Cube map arrays take the reference as an extra argument
      bool separateRef = isDepthCompare && image.dim == spv::DimCube && image.array;

      if (isDepthCompare && !separateRef)
        c = "vec" + std::to_string(coordCount + 1) + "(" + c + ", " + referenceValue.expr + ")";

      std::string fn;
      std::string extra;

      // No textureLod for shadow arrays and cubes. Zero gradients pick
      // the base level, which is what D3D comparisons at LOD 0 want.
      bool noShadowLod = isDepthCompare && (image.array || image.dim == spv::DimCube);

      if (!gradX.empty()) {
        fn = "textureGrad";
        extra = ", " + gradX + ", " + gradY;
      } else if (!lod.empty() && noShadowLod && !separateRef) {
        std::string zero = image.dim == spv::DimCube ? "vec3(0.0)" : "vec2(0.0)";
        fn = "textureGrad";
        extra = ", " + zero + ", " + zero;
      } else if (!lod.empty() && !separateRef) {
        fn = "textureLod";
        extra = ", " + lod;
      } else {
        fn = "texture";

        if (separateRef)
          extra = ", " + referenceValue.expr;
        else if (!bias.empty())
          extra = ", " + bias;
      }

      if (!offset.empty() && image.dim != spv::DimCube) {
        fn += "Offset";
        extra += ", " + offset;
      }

      result.expr = fn + "(" + sampler + ", " + c + extra + ")";
    }

    if (result.type.ccount != 1)
      result = emitRegisterSwizzle(materialize(result), textureReg.swizzle, ins.dst[0].mask);

    emitRegisterStore(ins.dst[0], result);
  }


  void DxbcGlslCompiler::emitTypedUavLoad(const DxbcShaderInstruction& ins) {
    const uint32_t registerId = ins.src[1].idx[0].offset;
    const auto& uav = m_uavs.at(registerId);

    DxbcGlslValue texCoord = materialize(emitRegisterBitcast(
      emitLoadTexCoord(ins.src[0], uav.imageInfo), DxbcScalarType::Sint32));

    std::string object = storageImage(registerId);
    std::string vec4 = imageVec4(uav.sampledType);
    std::string read;

    if (uav.imageInfo.dim == spv::DimBuffer) {
      std::string range = bufferRange(object);
      read = "(uint(" + texCoord.expr + ") < uint(" + range + ".y) ? imageLoad(" + object + ", "
        + texCoord.expr + " + " + range + ".x) : " + vec4 + "(0))";
    } else {
      read = "imageLoad(" + object + ", " + pad1D(uav.imageInfo, texCoord.expr, texCoord.type.ccount, true) + ")";
    }

    if (m_uavs.at(registerId).bgra)
      read = "(" + read + ").bgra";

    DxbcGlslValue uavValue = value({ uav.sampledType, 4 }, read);
    uavValue = emitRegisterSwizzle(materialize(uavValue), ins.src[1].swizzle, ins.dst[0].mask);

    emitRegisterStore(ins.dst[0], uavValue);
  }


  void DxbcGlslCompiler::emitTypedUavStore(const DxbcShaderInstruction& ins) {
    const BufferInfo uavInfo = getBufferInfo(ins.dst[0]);
    const uint32_t registerId = ins.dst[0].idx[0].offset;

    open("if (" + emitUavWriteTest(uavInfo) + ") {");

    DxbcGlslValue texCoord = materialize(emitRegisterBitcast(
      emitLoadTexCoord(ins.src[0], uavInfo.image), DxbcScalarType::Sint32));

    std::string data = imageVec4(uavInfo.stype) + "(" + emitRegisterBitcast(
      emitRegisterLoad(ins.src[1], DxbcRegMask(true, true, true, true)), uavInfo.stype).expr + ")";

    if (m_uavs.at(registerId).bgra)
      data = "(" + data + ").bgra";

    if (uavInfo.image.dim == spv::DimBuffer) {
      std::string range = bufferRange(uavInfo.name);
      line("if (uint(" + texCoord.expr + ") < uint(" + range + ".y)) imageStore(" + uavInfo.name + ", "
        + texCoord.expr + " + " + range + ".x, " + data + ");");
    } else {
      line("imageStore(" + uavInfo.name + ", " + pad1D(uavInfo.image, texCoord.expr, texCoord.type.ccount, true)
        + ", " + data + ");");
    }

    close();
  }

}
