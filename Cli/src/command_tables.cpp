#include "commands.hpp"

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "dwg/api/database.hpp"

namespace dwg_cli {
namespace {

std::unique_ptr<dwg::api::Database> OpenForTables(const std::string& path) {
    std::unique_ptr<dwg::api::Database> db;
    const auto rc = dwg::api::Database::TryOpen(path, db);

    if (rc == dwg::api::Result::kOk) return db;
    std::cerr << "LOAD_FAIL " << path << ' ' << dwg::api::ResultName(rc) << '\n';
    return nullptr;
}

std::string HexHandle(std::uint64_t handle) {
    std::ostringstream os;
    os << std::hex << std::nouppercase << handle;
    return os.str();
}

void PrintLayer(const dwg::api::TableObjectInfo& l) {

    std::cout << "    {\"handle\":\"" << HexHandle(l.handle) << "\",\"name\":\""
              << JsonEscape(l.name) << "\"";
    if (l.has_color) std::cout << ",\"color\":" << l.color;
    std::cout << ",\"dxf70\":" << l.dxf70 << ",\"frozen\":" << (l.frozen ? "true" : "false")
              << ",\"off\":" << (l.off ? "true" : "false")
              << ",\"frozenInNew\":" << (l.frozen_in_new ? "true" : "false")
              << ",\"locked\":" << (l.locked ? "true" : "false");
    if (l.plot_flag.has_value())
        std::cout << ",\"plotFlag\":" << (*l.plot_flag ? "true" : "false");
    if (l.line_weight_raw.has_value())
        std::cout << ",\"lineWeightRaw\":" << *l.line_weight_raw;
    std::cout << ",\"xrefRef\":" << (l.xref_ref ? "true" : "false")
              << ",\"xrefResolved\":" << l.xref_resolved
              << ",\"xrefDep\":" << (l.xref_dep ? "true" : "false");

    std::cout << ",\"linetypeHandle\":\"" << HexHandle(l.layer_ltype_handle) << "\"";
    if (!l.layer_linetype_name.empty())
        std::cout << ",\"linetypeName\":\"" << JsonEscape(l.layer_linetype_name) << "\"";
    if (l.layer_plot_style_handle != 0)
        std::cout << ",\"plotStyleHandle\":\"" << HexHandle(l.layer_plot_style_handle) << "\"";
    if (!l.layer_plot_style_name.empty())
        std::cout << ",\"plotStyleName\":\"" << JsonEscape(l.layer_plot_style_name) << "\"";
    if (l.layer_material_handle != 0)
        std::cout << ",\"materialHandle\":\"" << HexHandle(l.layer_material_handle) << "\"";
    if (!l.layer_material_name.empty())
        std::cout << ",\"materialName\":\"" << JsonEscape(l.layer_material_name) << "\"";
    if (l.layer_visual_style_handle != 0)
        std::cout << ",\"visualStyleHandle\":\"" << HexHandle(l.layer_visual_style_handle) << "\"";
    if (!l.layer_visual_style_name.empty())
        std::cout << ",\"visualStyleName\":\"" << JsonEscape(l.layer_visual_style_name) << "\"";
    std::cout << "}\n";
}

}

int RunTables(const Invocation& inv) {
    const auto db = OpenForTables(inv.input);
    if (db == nullptr) return kExitFailure;

    std::vector<const dwg::api::TableObjectInfo*> controls;
    std::vector<const dwg::api::TableObjectInfo*> layers;
    std::vector<const dwg::api::TableObjectInfo*> blocks;
    std::vector<const dwg::api::TableObjectInfo*> ltypes;
    std::vector<const dwg::api::TableObjectInfo*> styles;
    std::vector<const dwg::api::TableObjectInfo*> dimstyles;
    std::vector<const dwg::api::TableObjectInfo*> layouts;
    std::vector<const dwg::api::TableObjectInfo*> vports;
    std::vector<const dwg::api::TableObjectInfo*> appids;
    std::vector<const dwg::api::TableObjectInfo*> mlinestyles;
    for (const auto& t : db->TableObjects()) {
        if (t.kind == "Layer") layers.push_back(&t);
        else if (t.kind == "BlockHeader") blocks.push_back(&t);
        else if (t.kind == "Ltype") ltypes.push_back(&t);
        else if (t.kind == "Style") styles.push_back(&t);
        else if (t.kind == "Dimstyle") dimstyles.push_back(&t);
        else if (t.kind == "Layout") layouts.push_back(&t);
        else if (t.kind == "Vport") vports.push_back(&t);
        else if (t.kind == "Appid") appids.push_back(&t);
        else if (t.kind == "MlineStyle") mlinestyles.push_back(&t);
        else controls.push_back(&t);
    }
    const auto by_handle = [](const dwg::api::TableObjectInfo* a,
                              const dwg::api::TableObjectInfo* b) {
        return a->handle < b->handle;
    };
    std::sort(controls.begin(), controls.end(), by_handle);
    std::sort(layers.begin(), layers.end(), by_handle);
    std::sort(blocks.begin(), blocks.end(), by_handle);
    std::sort(ltypes.begin(), ltypes.end(), by_handle);
    std::sort(styles.begin(), styles.end(), by_handle);
    std::sort(dimstyles.begin(), dimstyles.end(), by_handle);
    std::sort(layouts.begin(), layouts.end(), by_handle);
    std::sort(vports.begin(), vports.end(), by_handle);
    std::sort(appids.begin(), appids.end(), by_handle);
    std::sort(mlinestyles.begin(), mlinestyles.end(), by_handle);

    std::cout << "tables: 控制对象=" << controls.size() << " 图层记录=" << layers.size()
              << " 块头=" << blocks.size() << " 线型=" << ltypes.size()
              << " 样式=" << styles.size() << " 标注样式=" << dimstyles.size()
              << " 布局=" << layouts.size() << " 视口=" << vports.size()
              << " 应用名=" << appids.size() << " 多线样式=" << mlinestyles.size() << '\n';

    std::cout << "controls:\n";
    for (const auto* c : controls) {
        std::cout << "  " << c->kind << "/" << HexHandle(static_cast<std::uint64_t>(
                                                           static_cast<std::uint16_t>(c->type_code)))
                  << " h=" << HexHandle(c->handle)
                  << " 条目=" << c->entries.size() << "/" << c->declared_entries
                  << " 闭合=" << (c->closed ? "是" : "否")
                  << (c->entries_closed ? "" : " 条目越帧")
                  << " 附加=" << c->extra_refs.size();
        if (c->num_more_handles >= 0)
            std::cout << " (more=" << c->num_more_handles << ")";
        if (c->has_strings) std::cout << " has_strings";
        std::cout << '\n';
        std::cout << "    entries:";
        for (const auto h : c->entries) std::cout << ' ' << HexHandle(h);
        std::cout << '\n';
        if (!c->extra_refs.empty()) {
            std::cout << "    extra:";
            for (const auto h : c->extra_refs) std::cout << ' ' << HexHandle(h);
            std::cout << '\n';
        }
    }

    std::cout << "layers:\n";
    for (const auto* l : layers) PrintLayer(*l);

    std::cout << "block_headers:\n";
    for (const auto* b : blocks) {
        std::cout << "  h=" << HexHandle(b->handle) << " \"" << b->name << "\""
                  << (b->anonymous ? " 匿名" : "")
                  << " 闭合=" << (b->closed ? "是" : "否")
                  << " owned=" << (b->owned_resolved ? std::to_string(b->owned.size())
                                                     : std::string("未解出"))
                  << " inserts=" << b->num_inserts
                  << " base=(" << b->base_x << ',' << b->base_y << ',' << b->base_z << ')'
                  << " preview=" << b->preview_size << '\n';
        if (b->owned_resolved) {
            std::cout << "    owned:";
            for (const auto h : b->owned) std::cout << ' ' << HexHandle(h);
            std::cout << '\n';
        }
    }

    std::cout << "ltypes:\n";
    for (const auto* l : ltypes) {
        std::cout << "  h=" << HexHandle(l->handle) << " \"" << l->name << "\""
                  << " 闭合=" << (l->closed ? "是" : "否")
                  << (l->has_text ? " 文字段" : "")
                  << " dashes=" << l->dashes.size() << "/" << l->num_dashes
                  << " pattern=" << l->pattern_len << '\n';
        if (!l->description.empty())
            std::cout << "    desc: \"" << l->description << "\"\n";
        for (const auto& d : l->dashes) {
            std::cout << "    dash: len=" << d.length
                      << " complex=" << d.complex_shapecode
                      << " off=(" << d.x_offset << ',' << d.y_offset << ')'
                      << " scale=" << d.scale
                      << " rot=" << d.rotation
                      << " shape=" << d.shape_flag << '\n';
        }
    }

    std::cout << "styles:\n";
    for (const auto* s : styles) {
        std::cout << "  h=" << HexHandle(s->handle) << " \"" << s->name << "\""
                  << (s->name.empty() ? " (匿名)" : "")
                  << " 闭合=" << (s->closed ? "是" : "否")
                  << " font=\"" << s->font_file << "\""
                  << " bigfont=\"" << s->bigfont_file << "\""
                  << " 高=" << s->fixed_height
                  << " 宽因子=" << s->width_factor
                  << " 倾斜=" << s->oblique_angle
                  << (s->is_shape ? " shape" : "")
                  << (s->is_vertical ? " 竖排" : "") << '\n';
    }

    std::cout << "dimstyles:\n";
    for (const auto* d : dimstyles) {
        std::cout << "  h=" << HexHandle(d->handle) << " \"" << d->name << "\""
                  << " 闭合=" << (d->closed ? "是" : "否")
                  << " scale=" << d->dimscale
                  << " asz=" << d->dimasz
                  << " txt=" << d->dimtxt
                  << " gap=" << d->dimgap
                  << " tad=" << d->dimtad
                  << " just=" << d->dimjust
                  << " 色(线/界/字)=" << d->dimclrd << '/' << d->dimclre << '/' << d->dimclrt
                  << " dec=" << d->dimdec
                  << (d->dimtol ? " 公差" : "")
                  << (d->dimtofl ? " 界间线" : "")
                  << (d->dimfxlon ? " 固定界线" : "") << '\n';
    }

    std::cout << "layouts:\n";
    for (const auto* l : layouts) {
        std::cout << "  h=" << HexHandle(l->handle) << " \"" << l->layout_name << "\""
                  << " 闭合=" << (l->closed ? "是" : "否")
                  << " 页签=" << l->tab_order
                  << " 纸张=\"" << l->paper_size << "\""
                  << " 介质=\"" << l->canonical_media_name << "\""
                  << " 范围=(" << l->ext_min_x << ',' << l->ext_min_y << ")-("
                  << l->ext_max_x << ',' << l->ext_max_y << ")"
                  << " 视口=" << l->num_viewports
                  << " 尾引=" << l->layout_tail_refs.size() << '\n';
    }

    std::cout << "vports:\n";
    for (const auto* v : vports) {
        std::cout << "  h=" << HexHandle(v->handle) << " \"" << v->name << "\""
                  << " 闭合=" << (v->closed ? "是" : "否")
                  << " viewsize=" << v->view_size
                  << " 宽=" << v->view_width
                  << " 比=" << v->aspect_ratio
                  << " 镜头=" << v->lens_length
                  << " 扭转=" << v->view_twist
                  << (v->has_r2007a_fields ? " R2007a" : "")
                  << " 栅格=" << v->grid_flags << '/' << v->grid_major << '\n';
    }

    std::cout << "appids:\n";
    for (const auto* a : appids) {
        std::cout << "  h=" << HexHandle(a->handle) << " \"" << a->name << "\""
                  << " 闭合=" << (a->closed ? "是" : "否") << '\n';
    }

    std::cout << "mlinestyles:\n";
    for (const auto* m : mlinestyles) {
        std::cout << "  h=" << HexHandle(m->handle) << " \"" << m->name << "\""
                  << " 闭合=" << (m->closed ? "是" : "否")
                  << " 线数=" << m->mline_lines.size()
                  << " 填充=" << m->fill_color_index << '/' << std::hex << m->fill_color_rgb
                  << std::dec
                  << " 角=" << m->start_angle << '/' << m->end_angle << '\n';
        for (std::size_t i = 0; i < m->mline_lines.size(); ++i) {
            const auto& l = m->mline_lines[i];
            std::cout << "    line[" << i << "] offset=" << l.offset
                      << " color=" << l.color_index << '/' << std::hex << l.color_rgb << std::dec
                      << " lt=" << (l.lt_handle != 0 ? HexHandle(l.lt_handle)
                                                     : std::to_string(l.lt_index))
                      << '\n';
        }
    }
    return kExitSuccess;
}

}
