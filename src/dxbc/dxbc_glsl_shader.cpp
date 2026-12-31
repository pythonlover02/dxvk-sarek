#include "dxbc_glsl_compiler.h"

namespace dxvk {

  namespace {

    /**
     * \brief Runs the analyzer and the GLSL compiler over the code
     */
    void runGlslCompiler(
      const DxbcGlslInput&      input,
            DxbcAnalysisInfo&   analysis,
            DxbcGlslCompiler&   compiler) {
      if (input.passthrough) {
        compiler.processXfbPassthrough();
      } else {
        DxbcDecodeContext decoder;
        DxbcCodeSlice slice = input.shex->slice();

        while (!slice.atEnd()) {
          decoder.decodeInstruction(slice);
          compiler.processInstruction(decoder.getInstruction());
        }
      }

      compiler.finalize();
    }


    void runAnalyzer(
      const DxbcGlslInput&      input,
            DxbcAnalysisInfo&   analysis) {
      if (input.passthrough)
        return;

      DxbcModuleInfo moduleInfo = input.moduleInfo();

      DxbcAnalyzer analyzer(moduleInfo, input.programInfo,
        input.isgn, input.osgn, input.psgn, analysis);

      DxbcDecodeContext decoder;
      DxbcCodeSlice slice = input.shex->slice();

      while (!slice.atEnd()) {
        decoder.decodeInstruction(slice);
        analyzer.processInstruction(decoder.getInstruction());
      }
    }


    /// GLSL source of a DXBC shader, translated when a program links
    class DxbcGlslSource : public DxvkGlslSource {

    public:

      DxbcGlslSource(
        const std::shared_ptr<DxbcGlslInput>& input,
        const gl::GlslStageInfo&              stageInfo)
      : m_input(input), m_stageInfo(stageInfo) { }

      bool translate(const gl::GlslOptions& options, gl::GlslShader& result) const override {
        try {
          DxbcAnalysisInfo analysis;
          runAnalyzer(*m_input, analysis);

          DxbcGlslCompiler compiler(*m_input, analysis, &options, &result);
          runGlslCompiler(*m_input, analysis, compiler);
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

      std::shared_ptr<DxbcGlslInput> m_input;
      gl::GlslStageInfo              m_stageInfo;

    };

  }


  Rc<DxvkShader> createDxbcGlslShader(
    const std::shared_ptr<DxbcGlslInput>& input) {
    DxbcAnalysisInfo analysis;
    runAnalyzer(*input, analysis);

    DxbcGlslCompiler compiler(*input, analysis, nullptr, nullptr);
    runGlslCompiler(*input, analysis, compiler);

    DxvkShaderCreateInfo info = compiler.info();

    Rc<DxvkShader> shader = new DxvkShader(info, SpirvCodeBuffer());
    shader->setGlslSource(new DxbcGlslSource(input, compiler.stageInfo()));
    shader->setFlags(compiler.flags());
    return shader;
  }

}
