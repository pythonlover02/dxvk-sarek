#include "dxbc_analysis.h"
#include "dxbc_module.h"

#ifdef DXVK_BACKEND_GL
#include "dxbc_glsl.h"
#else
#include "dxbc_compiler.h"
#endif

namespace dxvk {
  
  DxbcModule::DxbcModule(DxbcReader& reader)
  : m_header(reader) {
    for (uint32_t i = 0; i < m_header.numChunks(); i++) {
      
      // The chunk tag is stored at the beginning of each chunk
      auto chunkReader = reader.clone(m_header.chunkOffset(i));
      auto tag         = chunkReader.readTag();
      
      // The chunk size follows right after the four-character
      // code. This does not include the eight bytes that are
      // consumed by the FourCC and chunk length entry.
      auto chunkLength = chunkReader.readu32();
      
      chunkReader = chunkReader.clone(8);
      chunkReader = chunkReader.resize(chunkLength);
      
      if ((tag == "SHDR") || (tag == "SHEX"))
        m_shexChunk = new DxbcShex(chunkReader);
      
      if ((tag == "ISGN") || (tag == "ISG1"))
        m_isgnChunk = new DxbcIsgn(chunkReader, tag);
      
      if ((tag == "OSGN") || (tag == "OSG5") || (tag == "OSG1"))
        m_osgnChunk = new DxbcIsgn(chunkReader, tag);
      
      if ((tag == "PCSG") || (tag == "PSG1"))
        m_psgnChunk = new DxbcIsgn(chunkReader, tag);
    }
  }
  
  
  DxbcModule::~DxbcModule() {
    
  }
  
  
  Rc<DxvkShader> DxbcModule::compile(
    const DxbcModuleInfo& moduleInfo,
    const std::string&    fileName) const {
    if (m_shexChunk == nullptr)
      throw DxvkError("DxbcModule::compile: No SHDR/SHEX chunk");
    
#ifdef DXVK_BACKEND_GL
    // The GL backend translates the bytecode to GLSL when a program links
    return createDxbcGlslShader(makeGlslInput(moduleInfo, fileName, false));
#else
    DxbcAnalysisInfo analysisInfo;
    
    DxbcAnalyzer analyzer(moduleInfo,
      m_shexChunk->programInfo(),
      m_isgnChunk, m_osgnChunk,
      m_psgnChunk, analysisInfo);
    
    this->runAnalyzer(analyzer, m_shexChunk->slice());
    
    DxbcCompiler compiler(
      fileName, moduleInfo,
      m_shexChunk->programInfo(),
      m_isgnChunk, m_osgnChunk,
      m_psgnChunk, analysisInfo);
    
    this->runCompiler(compiler, m_shexChunk->slice());
    
    return compiler.finalize();
#endif
  }
  
  
  Rc<DxvkShader> DxbcModule::compilePassthroughShader(
    const DxbcModuleInfo& moduleInfo,
    const std::string&    fileName) const {
    if (m_shexChunk == nullptr)
      throw DxvkError("DxbcModule::compile: No SHDR/SHEX chunk");
    
#ifdef DXVK_BACKEND_GL
    return createDxbcGlslShader(makeGlslInput(moduleInfo, fileName, true));
#else
    DxbcAnalysisInfo analysisInfo;

    DxbcCompiler compiler(
      fileName, moduleInfo,
      DxbcProgramType::GeometryShader,
      m_osgnChunk, m_osgnChunk,
      m_psgnChunk, analysisInfo);
    
    compiler.processXfbPassthrough();
    return compiler.finalize();
#endif
  }


#ifdef DXVK_BACKEND_GL
  std::shared_ptr<DxbcGlslInput> DxbcModule::makeGlslInput(
    const DxbcModuleInfo& moduleInfo,
    const std::string&    fileName,
          bool            passthrough) const {
    auto input = std::make_shared<DxbcGlslInput>();
    input->fileName    = fileName;
    input->options     = moduleInfo.options;
    input->programInfo = m_shexChunk->programInfo();
    input->isgn        = m_isgnChunk;
    input->osgn        = m_osgnChunk;
    input->psgn        = m_psgnChunk;
    input->shex        = m_shexChunk;
    input->passthrough = passthrough;

    if (moduleInfo.tess) {
      input->hasTess = true;
      input->tess = *moduleInfo.tess;
    }

    // Semantic names point into data the caller owns
    if (moduleInfo.xfb) {
      input->hasXfb = true;
      input->xfb = *moduleInfo.xfb;
      input->xfbNames.resize(input->xfb.entryCount);

      for (uint32_t i = 0; i < input->xfb.entryCount; i++) {
        input->xfbNames[i] = moduleInfo.xfb->entries[i].semanticName;
        input->xfb.entries[i].semanticName = input->xfbNames[i].c_str();
      }
    }

    return input;
  }
#else
  void DxbcModule::runAnalyzer(
          DxbcAnalyzer&       analyzer,
          DxbcCodeSlice       slice) const {
    DxbcDecodeContext decoder;
    
    while (!slice.atEnd()) {
      decoder.decodeInstruction(slice);
      
      analyzer.processInstruction(
        decoder.getInstruction());
    }
  }
  
  
  void DxbcModule::runCompiler(
          DxbcCompiler&       compiler,
          DxbcCodeSlice       slice) const {
    DxbcDecodeContext decoder;
    
    while (!slice.atEnd()) {
      decoder.decodeInstruction(slice);
      
      compiler.processInstruction(
        decoder.getInstruction());
    }
  }
#endif
  
}
