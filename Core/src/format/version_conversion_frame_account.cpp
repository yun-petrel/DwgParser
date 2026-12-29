#include "version_conversion_internal.hpp"

#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>

namespace dwg::core::version_conversion_detail {

bool FinalizeFrameAccount(const FrameAccountInput& in, DwgVersion source, DwgVersion target,
                          ConvertStats& stats, Diagnostics& diags,
                          const format::ClassTable& classes) {
    const int reencoded = in.reencoded;
    const int carried = in.carried;
    const int rejected = in.rejected;
    const int named_reencoded = in.named_reencoded;
    const int named_loss = in.named_loss;
    const int rescan_reencoded = in.rescan_reencoded;
    const int rescan_carried = in.rescan_carried;
    const int proxy_built = in.proxy_built;
    const int class_rekeyed = in.class_rekeyed;
    const std::size_t frame_count = in.frame_count;
    const auto& cross_family_carried = in.cross_family_carried;

    stats.frames_reencoded += reencoded;
    stats.frames_carried += carried;
    stats.frames_rejected += rejected;

    int cross_family_total = 0;
    for (const auto& [code, count] : cross_family_carried) {
        (void)code;
        cross_family_total += count;
    }
    stats.cross_family_carried += cross_family_total;
    stats.cross_family_by_type = cross_family_carried;
    stats.frames_total = stats.frames_reencoded + stats.frames_carried + stats.frames_rejected;
    if (stats.frames_total != static_cast<int>(frame_count)) {
        diags.Error("跨版本转换：帧账不守恒（total=" +
                    std::to_string(stats.frames_total) + "，定界帧=" +
                    std::to_string(frame_count) + "）");
    }
    if (stats.cross_family_carried > stats.frames_carried) {
        diags.Error("跨版本转换：cross_family_carried 超过 frames_carried（" +
                    std::to_string(stats.cross_family_carried) + " > " +
                    std::to_string(stats.frames_carried) + "）");
    }
    if (!cross_family_carried.empty()) {
        std::string breakdown;
        int total = 0;
        for (const auto& [code, count] : cross_family_carried) {
            total += count;
            if (!breakdown.empty()) breakdown += "、";
            const std::string_view nm = classes.NameOf(static_cast<std::int16_t>(code));
            std::string display(nm);
            if (display.empty()) {
                if (code == 499) display = "ACAD_PROXY_OBJECT";
                else if (code == 498) display = "ACAD_PROXY_ENTITY";
                else display = "Unknown(0x" + std::to_string(code) + ")";
            }
            breakdown += display + "×" + std::to_string(count);
        }

        bool skip_530_refusal = false;
        if (const char* e = std::getenv("DWG_T1129_SKIP_530_REFUSAL"))
            skip_530_refusal = std::string(e) == "1";
        if (IsR2010Plus(target) && !IsR2010Plus(source) && !skip_530_refusal) {
            for (const auto& [code, count] : cross_family_carried) {
                if (code == 530 || code == 542) {

                    diags.Error("跨版本转换：R2004 源 " +
                                std::string(code == 530 ? "ACAD_TABLE(530)" : "RASTERVARIABLES(542)") +
                                " → R2010+ 目标的跨帧头族对称写器未建模（薄→厚/对象头 BS→BOT），"
                                "具名拒（不产半内容）——" +
                                std::string(GetVersionName(source)) + " → " +
                                std::string(GetVersionName(target)) +
                                "，type=" + std::to_string(code) + "×" + std::to_string(count));
                    return false;
                }
            }
        }
        const std::string msg =
            "跨版本转换：跨帧头族原样搬运 " + std::to_string(total) + " 帧（" + breakdown + "，" +
            std::string(GetVersionName(source)) + " → " +
            std::string(GetVersionName(target)) +
            "）——BOT↔BS 原语不同，目标档会把这些帧读成伪码/Unknown，自证不报错但内容已丢";
        diags.Warn(msg);
        stats.notes.push_back(msg);
    }
    stats.notes.push_back("帧重编码：按目标档重写 " + std::to_string(reencoded) + " 帧" +
                          (named_reencoded > 0
                               ? "（其中非实体对象 " + std::to_string(named_reencoded) + " 帧）"
                               : std::string()) +
                          "，" +
                          "无对称写器原样搬 " + std::to_string(carried) + " 帧" +
                          (rejected > 0 ? "，拒 " + std::to_string(rejected) + " 帧" : "") +
                          (class_rekeyed > 0
                               ? "，类号重键 " + std::to_string(class_rekeyed) + " 帧"
                               : "") +
                          (rescan_reencoded + rescan_carried > 0
                               ? "；映射外补扫帧 " +
                                     std::to_string(rescan_reencoded + rescan_carried) +
                                     " 枚并入帧序（重编码 " + std::to_string(rescan_reencoded) +
                                     "，原样搬 " + std::to_string(rescan_carried) +
                                     "，不建映射条目）"
                               : std::string()));
    if (named_loss > 0)
        stats.notes.push_back("非实体对象帧具名损失 " + std::to_string(named_loss) +
                              " 帧（XRECORD 尾部残项按源放宽支语义丢弃，逐帧见诊断）");
    if (proxy_built > 0)
        stats.notes.push_back("复杂自定义对象代理化 " + std::to_string(proxy_built) +
                              " 帧（t1077：498/499 代理帧，逐帧见诊断）");
    return true;
}

}
