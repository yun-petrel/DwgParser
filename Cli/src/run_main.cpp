#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "args.hpp"
#include "cli.hpp"
#include "commands.hpp"
#include "text_encoding.hpp"

namespace dwg_cli {
namespace {

constexpr std::string_view kProgramVersion = "0.1.0";

int DispatchParsed(const std::vector<std::string>& args) {

    if (args.empty()) {
        std::cout << UsageText();
        return kExitUsage;
    }

    Invocation inv;
    int rc = kExitSuccess;

    try {
        if (!TryParseInvocation(args, inv, rc)) return rc;

        if (const auto font = inv.Value("--font"); font.has_value() && !font->empty()) {
#if defined(_WIN32)
            _putenv_s("DWG_TTF_FONT", font->c_str());
            _putenv_s("DWG_TTF_FORCE", "1");
#else
            setenv("DWG_TTF_FONT", font->c_str(), 1);
            setenv("DWG_TTF_FORCE", "1", 1);
#endif
        }

        if (inv.Has("--help")) {
            std::cout << UsageText();
            return kExitSuccess;
        }
        if (inv.Has("--version")) {
            std::cout << "dwgcli " << kProgramVersion << '\n';
            return kExitSuccess;
        }

        if (inv.Has("--out") || inv.Has("--convert")) return RunWrite(inv);
        if (inv.Has("--inspect")) return RunInspect(inv);
        if (inv.Has("--fieldize")) return RunFieldize(inv);
        if (inv.Has("--census")) return RunCensus(inv);
        if (ArtifactFaceCount(inv) > 1) return RunQueryMulti(inv);
        if (inv.Has("--json")) return RunJson(inv);
        if (inv.Has("--svg")) return RunSvg(inv);
        if (inv.Has("--png")) return RunPng(inv);
    if (inv.Has("--pngL")) return RunPngLayered(inv);
    if (inv.Has("--svgL")) return RunSvgLayered(inv);
        if (inv.Has("--pdf")) return RunPdf(inv);
    if (inv.Has("--pdfL")) return RunPdfLayered(inv);
    if (inv.Has("--png-layout")) return RunPngLayout(inv);
    if (inv.Has("--pdf-layout")) return RunPdfLayout(inv);
        if (inv.Has("--types")) return RunTypes(inv);
        if (inv.Has("--objects")) return RunObjects(inv);
        if (inv.Has("--entities")) return RunEntities(inv);
        if (inv.Has("--tables")) return RunTables(inv);
        if (inv.Has("--vars")) return RunVars(inv);
        if (inv.Has("--diagnostics")) return RunDiagnostics(inv);
        if (inv.Has("--strings")) return RunStrings(inv);
        if (inv.Has("--classes")) return RunClasses(inv);
        if (inv.Has("--preview")) return RunPreview(inv);
        if (inv.Has("--acis")) return RunAcis(inv);
        if (inv.Has("--eedaudit")) return RunEedAudit(inv);

        if (inv.Has("--space-summary"))
            return inv.Has("--info") ? RunInfoWithSpaceSummary(inv) : RunSpaceSummary(inv);
        return RunInfo(inv);
    } catch (const std::exception& ex) {
        std::cerr << "CLI_THROW " << ex.what() << '\n';
        return kExitFailure;
    } catch (...) {

        std::cerr << "CLI_THROW 未知异常（非 std::exception，兜底 rc=1）" << '\n';
        return kExitFailure;
    }
}

}

int RunMain(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i] != nullptr ? argv[i] : "");
    return DispatchParsed(args);
}

int RunMainWide(int argc, wchar_t** argv) {

    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i)
        args.push_back(dwg_cli::WideToUtf8(argv[i] != nullptr ? argv[i] : L""));
    return DispatchParsed(args);
}

}
