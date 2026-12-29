#include "edit_ops_apply_internal.hpp"

#include <algorithm>
#include <cctype>

#include "dwg/core/document.hpp"
#include "dwg/core/model/entities/symbol_tables.hpp"

namespace dwg::api {

BlockHeaderIndex CollectBlockHeaders(const core::Document& doc) {
    BlockHeaderIndex index;
    for (const auto& t : doc.TableObjects()) {
        if (const auto* bh = dynamic_cast<const core::BlockHeaderObject*>(t.get())) {
            index.handles.insert(bh->HandleId());
            if (!bh->Name().empty()) {
                index.by_name.emplace(bh->Name(), bh->HandleId());
            }
        }
    }
    return index;
}

std::string ResolveBlockHeader(const BlockHeaderIndex& index, core::objects::EditOp* op) {
    if (op->block_header_handle == 0 && !op->block_name.empty()) {
        bool resolved = false;
        for (const auto& [name, handle] : index.by_name) {
            if (name.size() == op->block_name.size() &&
                std::equal(name.begin(), name.end(), op->block_name.begin(),
                           [](char a, char b) {
                               return std::tolower(static_cast<unsigned char>(a)) ==
                                      std::tolower(static_cast<unsigned char>(b));
                           })) {
                op->block_header_handle = handle;
                resolved = true;
                break;
            }
        }
        if (!resolved) {
            return "射程外：addBlockReference 的块名 '" + op->block_name + "' 不在本图块表里。";
        }
    }
    if (op->block_header_handle == 0) {
        return "射程外：addBlockReference 的块头句柄为空（要块头句柄或块名）。";
    }
    if (index.handles.count(op->block_header_handle) == 0) {
        return "射程外：addBlockReference 的块头句柄不在本图块头表里。";
    }
    return "";
}

}
