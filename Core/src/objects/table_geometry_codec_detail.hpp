// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dwg/core/io/bit_reader.hpp"
#include "dwg/core/io/bit_writer.hpp"
#include "dwg/core/objects/table_geometry_codec.hpp"
#include "tv_codepage.hpp"

namespace dwg::core::objects {
namespace table_detail {

void WriteTvTu(io::BitWriter& w, const std::string& value, bool trailing_nul);

void WriteStringStreamSize(io::BitWriter& w, std::uint32_t data_size);

struct WriteCtx {
    io::BitWriter* w = nullptr;
    std::vector<std::pair<std::string, bool>>* strings = nullptr;
    bool tu_inline = false;
    bool r2013_plus = false;
    Diagnostics* diags = nullptr;

    void Tv(const std::string& s, bool trailing_nul) {
        if (strings != nullptr) {
            strings->emplace_back(s, trailing_nul);
            return;
        }
        if (tu_inline)
            WriteTvTu(*w, s, trailing_nul);
        else
            WriteTvCodepage(*w, s, trailing_nul, diags);
    }
};

void ParseCmc(io::BitReader& br, TableCmcValue* out);
void WriteCmc(WriteCtx& ctx, const TableCmcValue& c);

void ParseContentFormat(io::BitReader& br, TableContentFormatValue* out);
void WriteContentFormat(WriteCtx& ctx, const TableContentFormatValue& f);

void ParseCellStyle(io::BitReader& br, TableCellStyleValue* out);
void WriteCellStyle(WriteCtx& ctx, const TableCellStyleValue& s);

void ParseCadValue(io::BitReader& br, bool r2007_plus, TableCadValue* out);
void WriteCadValue(WriteCtx& ctx, bool r2007_plus, const TableCadValue& v);

void ParseCustomItems(io::BitReader& br, std::int32_t nd,
                      std::vector<TableCustomItemValue>* out);
void WriteCustomItems(WriteCtx& ctx, const std::vector<TableCustomItemValue>& items);

void ParseCellThick(io::BitReader& br, TableCellThickValue* c);
void WriteCellThick(WriteCtx& ctx, const TableCellThickValue& c);

void ParseInsertPrefix(io::BitReader& br, bool thick, TableGeometryValue* out);
void WriteInsertPrefix(WriteCtx& ctx, bool thick, const TableGeometryValue& g);

bool ParseThinTable(io::BitReader& br, TableGeometryValue* out);

void WriteThinTable(WriteCtx& ctx, const TableGeometryValue& g, bool r2007_plus);

bool ParseThickTable(io::BitReader& br, TableGeometryValue* out);

void WriteThickTable(WriteCtx& ctx, const TableGeometryValue& g, bool r2013_plus);

}
}
