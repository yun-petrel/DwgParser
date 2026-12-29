#include "dwg/api/svg_export.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <utility>

namespace dwg::api {
namespace {

constexpr std::pair<int, std::string_view> kFixedNames[] = {
    {0x01, "Text"},       {0x02, "Attrib"},      {0x03, "AttDef"},       {0x04, "Block"},
    {0x05, "EndBlk"},     {0x06, "SeqEnd"},      {0x07, "Insert"},       {0x08, "MInsert"},
    {0x0A, "Vertex2D"},   {0x0B, "Vertex3D"},    {0x0C, "VertexMesh"},   {0x0D, "VertexPFace"},
    {0x0E, "VertexPFaceFace"}, {0x0F, "Polyline2D"}, {0x10, "Polyline3D"}, {0x11, "Arc"},
    {0x12, "Circle"},     {0x13, "Line"},        {0x14, "DimOrdinate"},  {0x15, "DimLinear"},
    {0x16, "DimAligned"}, {0x17, "DimAng3pt"},   {0x18, "DimAng2ln"},    {0x19, "DimRadius"},
    {0x1A, "DimDiameter"},{0x1B, "Point"},       {0x1C, "3dFace"},       {0x1D, "PolylinePFace"},
    {0x1E, "PolylineMesh"},{0x1F, "Solid"},      {0x20, "Trace"},        {0x21, "Shape"},
    {0x22, "Viewport"},   {0x23, "Ellipse"},     {0x24, "Spline"},       {0x25, "Region"},
    {0x26, "Solid3d"},    {0x27, "Body"},        {0x28, "Ray"},          {0x29, "XLine"},
    {0x2A, "Dictionary"}, {0x2B, "OleFrame"},    {0x2C, "MText"},        {0x2D, "Leader"},
    {0x2E, "Tolerance"},  {0x2F, "Mline"},       {0x30, "BlockControl"}, {0x31, "BlockHeader"},
    {0x32, "LayerControl"},{0x33, "Layer"},      {0x34, "StyleControl"}, {0x35, "Style"},
    {0x38, "LtypeControl"},{0x39, "Ltype"},      {0x3C, "ViewControl"},  {0x3D, "View"},
    {0x3E, "UcsControl"}, {0x3F, "Ucs"},         {0x40, "VportControl"}, {0x41, "Vport"},
    {0x42, "AppidControl"},{0x43, "Appid"},      {0x44, "DimstyleControl"},{0x45, "Dimstyle"},
    {0x46, "VxControl"},  {0x47, "VxTableRecord"},{0x48, "Group"},       {0x49, "MlineStyle"},
    {0x4A, "Ole2Frame"},  {0x4B, "Dummy"},       {0x4C, "LongTransaction"},{0x4D, "LwPolyline"},
    {0x4E, "Hatch"},      {0x4F, "XRecord"},     {0x50, "Placeholder"},  {0x51, "VbaProject"},
    {0x52, "Layout"},
};

}

std::string_view TypeNameOf(std::int16_t type_code) noexcept {
    if (type_code >= 500) return "Unknown";
    for (const auto& [code, name] : kFixedNames)
        if (code == type_code) return name;
    return "Unknown";
}

}
