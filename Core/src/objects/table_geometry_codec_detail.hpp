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
