#include <iostream>

#include "commands.hpp"

namespace dwg_cli {

int RunFieldize(const Invocation&) {
    std::cerr << "FIELDIZE_FAIL not-implemented 基线缺口：Core 无 XRECORD/VPORT/APPID/SCALE "
                 "四族捕获射程普查（C# DwgDiagnostics.FieldizeReport 对应件），实现另票\n";
    return kExitFailure;
}

int RunCensus(const Invocation&) {
    std::cerr << "CENSUS_FAIL not-implemented 基线缺口：Core 无对象侧字段化射程普查"
                 "（C# DwgDiagnostics.CensusReport 对应件），实现另票\n";
    return kExitFailure;
}

}
