#ifndef PS2RECOMP_VU_TRANSLATOR_H
#define PS2RECOMP_VU_TRANSLATOR_H

#include <string>

namespace ps2recomp
{
    struct Instruction;
    class CodeGenerator;

    class VuTranslator
    {
    public:
        explicit VuTranslator(CodeGenerator &codeGenerator);
        std::string translate(const Instruction &inst);

    private:
        std::string translateOp(const Instruction &inst);
        // VU0 macro-mode FMAC ops update the MAC flags (CFC2 vi17): code for that, or "".
        static std::string macFlagUpdate(const Instruction &inst);

        CodeGenerator &m_codeGenerator;
    };
}

#endif // PS2RECOMP_VU_TRANSLATOR_H
