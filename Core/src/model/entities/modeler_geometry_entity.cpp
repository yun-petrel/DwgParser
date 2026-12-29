#include "dwg/core/model/entities/modeler_geometry_entity.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "dwg/core/format/acis_sab.hpp"
#include "dwg/core/format/sat_text_geometry.hpp"
#include "dwg/core/io/bit_reader.hpp"

namespace dwg::core {
namespace {

constexpr std::int64_t kNoHandleStream = std::numeric_limits<std::int64_t>::max();

constexpr std::int64_t kMaxSatBlockBytes = 8'000'000;
constexpr std::size_t kMaxSatBlocks = 64;

constexpr std::size_t kMaxSabBytes = 16'000'000;

}

std::string ModelerGeometryEntity::DecodeSat(
    const std::vector<std::vector<std::uint8_t>>& blocks) {
    std::string text;
    for (const auto& block : blocks) {
        text.reserve(text.size() + block.size());
        for (const std::uint8_t b : block) {
            text.push_back(static_cast<char>(b <= 32 ? b : 159 - b));
        }
    }
    return text;
}

std::vector<std::uint8_t> ModelerGeometryEntity::ReadSabToEndMarker(
    io::BitReader& br, const std::int64_t hs_limit_bit) {
    static const std::string kStartMarker = "ACIS BinaryFile";
    static const std::string kEndMarker = "End-of-ACIS-data";

    std::vector<std::uint8_t> buffer;
    for (const char c : kStartMarker) {
        if (br.BitPosition() + 8 > hs_limit_bit) return {};
        const std::uint8_t b = br.ReadRC();
        if (b != static_cast<std::uint8_t>(c)) return {};
        buffer.push_back(b);
    }
    while (br.BitPosition() + 8 <= hs_limit_bit) {
        buffer.push_back(br.ReadRC());
        if (buffer.size() > kMaxSabBytes) return {};
        if (buffer.size() < kEndMarker.size()) continue;
        const std::size_t off = buffer.size() - kEndMarker.size();
        const bool hit = std::equal(kEndMarker.begin(), kEndMarker.end(),
                                    buffer.begin() + static_cast<std::ptrdiff_t>(off));
        if (hit) return buffer;
    }
    return {};
}

bool ModelerGeometryEntity::SetWireframePoint(const double x, const double y, const double z) {
    if (!geometry_captured_ || acis_empty_ || acis_version_ != 1 || !point_present_ ||
        point_start_bit_ < 0 || point_end_bit_ <= point_start_bit_ || !std::isfinite(x) ||
        !std::isfinite(y) || !std::isfinite(z)) {
        return false;
    }
    point_x_ = x;
    point_y_ = y;
    point_z_ = z;
    MarkModelEdited();
    return true;
}

void ModelerGeometryEntity::ReadBody(io::BitReader& br,
                                     const std::int64_t handle_stream_start_bit) {
    ReadModelerGeometry(br, handle_stream_start_bit);
}

Box3 ModelerGeometryEntity::Bounds() const {
    if (!acis_vertices_.empty()) {
        Box3 box;
        for (const auto& v : acis_vertices_) box.Add(v);
        if (box.IsValid()) return box;
    }
    if (point_present_) {
        Box3 box;
        box.Add(Vec3{point_x_, point_y_, point_z_});
        return box;
    }
    return Box3{};
}

void ModelerGeometryEntity::TranslateGeometry(const Vec3& delta) noexcept {
    if (point_present_) {
        point_x_ += delta.x;
        point_y_ += delta.y;
        point_z_ += delta.z;
    }
    for (auto& v : acis_vertices_) {
        v.x += delta.x;
        v.y += delta.y;
        v.z += delta.z;
    }
    MarkModelEdited();
}

bool ModelerGeometryEntity::WalkModelerGeometryFrame(io::BitReader& br,
                                                     const std::int64_t hs,
                                                     FrameWalk* out,
                                                     const bool solid_family) {
    const std::int64_t start = br.BitPosition();
    try {
        const bool empty = br.ReadB();
        int ver = 0;
        bool unknown_bit = false;
        std::int64_t payload_start = -1;
        std::int64_t payload_end = -1;
        std::int64_t residual = -1;
        std::vector<std::int64_t> sizes;
        std::vector<std::vector<std::uint8_t>> blocks;
        std::vector<std::uint8_t> sab;

        if (!empty) {

            unknown_bit = br.ReadB();
            ver = br.ReadBS();
            payload_start = br.BitPosition();
            if (ver == 1) {

                while (true) {
                    const std::int64_t sz = br.ReadBL();
                    if (sz <= 0) break;
                    if (sz > kMaxSatBlockBytes || sizes.size() > kMaxSatBlocks)
                        throw io::BitStreamError("SAT 块长越界");
                    std::vector<std::uint8_t> block(static_cast<std::size_t>(sz));
                    for (std::int64_t i = 0; i < sz; ++i)
                        block[static_cast<std::size_t>(i)] = br.ReadRC();
                    sizes.push_back(sz);
                    blocks.push_back(std::move(block));
                }
            } else if (ver == 2) {

                if (hs == kNoHandleStream)
                    throw io::BitStreamError("SAB(v2) 无法定位句柄流起点");
                sab = ReadSabToEndMarker(br, hs);
                if (sab.empty()) throw io::BitStreamError("SAB(v2) 未找到 End-of-ACIS-data");
            } else {
                throw io::BitStreamError("ACIS version 未支持");
            }

            payload_end = br.BitPosition();
        }

        bool wfp = false;
        bool pp = false;
        bool isop = false;
        double pt[3] = {0.0, 0.0, 0.0};
        std::int64_t comp_start[3] = {-1, -1, -1};
        int comp_bits[3] = {0, 0, 0};
        std::int64_t iso = 0;
        std::int64_t num_wires = -1;
        std::int64_t point_end = -1;
        int tail = -1;
        bool wire_unknown = false;
        if (ver != 2) {
            wfp = br.ReadB();
            if (wfp) {
                pp = br.ReadB();
                if (pp) {

                    for (int c = 0; c < 3; ++c) {
                        comp_start[c] = br.BitPosition();
                        pt[c] = br.ReadBD();
                        comp_bits[c] = static_cast<int>(br.BitPosition() - comp_start[c]);
                    }
                    point_end = br.BitPosition();
                }
                iso = br.ReadBL();
                isop = br.ReadB();

                if (isop) {
                    num_wires = br.ReadBL();
                    wire_unknown = num_wires != 0;
                }
            }
            const bool has_trailer = wfp || empty || !solid_family;
            if (has_trailer && !wire_unknown) {
                (void)br.ReadB();
                if (br.BitPosition() > hs) throw io::BitStreamError("越过句柄流起点");

                if (hs != kNoHandleStream) {
                    const std::int64_t probe = br.BitPosition();
                    const std::uint8_t bb = br.ReadBB();
                    if (br.BitPosition() == hs) {
                        tail = static_cast<int>(bb);
                    } else {
                        br.SetPosition(static_cast<std::size_t>(probe >> 3),
                                       static_cast<int>(probe & 7));
                    }
                }
            }

        } else if (br.BitPosition() > hs) {
            throw io::BitStreamError("越过句柄流起点");
        }

        if (hs != kNoHandleStream) residual = hs - br.BitPosition();

        out->ok = true;
        out->empty = empty;
        out->unknown_bit = unknown_bit;
        out->version = empty ? 0 : ver;
        out->start = start;
        out->payload_start = payload_start;
        out->payload_end = payload_end;
        out->wireframe = wfp;
        out->point_present = pp;
        for (int c = 0; c < 3; ++c) {
            out->point[c] = pt[c];
            out->point_comp_start[c] = comp_start[c];
            out->point_comp_bits[c] = comp_bits[c];
        }
        out->isolines = iso;
        out->isoline_present = isop;
        out->num_wires = num_wires;
        out->tail = tail;
        out->has_tail = tail >= 0;
        out->walk_end = br.BitPosition();
        out->residual = residual;
        out->sat_block_sizes = std::move(sizes);
        out->sat_block_bytes = std::move(blocks);
        out->sab_bytes = std::move(sab);
        out->sat_text = DecodeSat(out->sat_block_bytes);
        return true;
    } catch (const std::exception&) {

        br.SetPosition(static_cast<std::size_t>(start >> 3), static_cast<int>(start & 7));
        out->ok = false;
        return false;
    }
}

void ModelerGeometryEntity::ReadModelerGeometry(io::BitReader& br,
                                                const std::int64_t hs) {
    FrameWalk wk;
    if (!WalkModelerGeometryFrame(br, hs, &wk, solid_family_)) {
        geometry_captured_ = false;
        return;
    }
    geometry_captured_ = true;
    acis_empty_ = wk.empty;
    acis_unknown_bit_ = wk.unknown_bit;
    acis_version_ = wk.version;
    payload_start_bit_ = wk.payload_start;
    payload_end_bit_ = wk.payload_end;
    residual_bit_len_ = wk.residual;
    sat_obfuscated_ = !wk.empty && wk.version == 1;
    sat_block_sizes_ = std::move(wk.sat_block_sizes);
    sat_block_bytes_ = std::move(wk.sat_block_bytes);
    sat_text_ = std::move(wk.sat_text);
    sab_bytes_ = std::move(wk.sab_bytes);
    wireframe_data_present_ = wk.wireframe;
    point_present_ = wk.point_present;
    point_x_ = wk.point[0];
    point_y_ = wk.point[1];
    point_z_ = wk.point[2];
    point_start_bit_ = wk.point_comp_start[0];
    point_end_bit_ = wk.point_comp_start[2] + wk.point_comp_bits[2];
    isolines_ = wk.isolines;
    isoline_present_ = wk.isoline_present;
    tail_bits_ = wk.tail;

    if (acis_vertices_.empty()) {
        std::vector<Vec3> verts;
        if (acis_version_ == 1 && !sat_block_bytes_.empty() &&
            format::SatTextGeometry::TryReadVerticesTransformed(sat_text_, verts)) {
            acis_vertices_ = std::move(verts);
            acis_vertices_wcs_ = true;
        } else if (acis_version_ == 2 && !sab_bytes_.empty()) {
            bool wcs = false;
            if (format::AcisSab::TryReadVertices(sab_bytes_, verts, &wcs)) {
                acis_vertices_ = std::move(verts);
                acis_vertices_wcs_ = wcs;
            }
        }
    }
}

std::vector<edit::PropertyRow> ModelerGeometryEntity::CustomProperties() const {

    std::vector<edit::PropertyRow> rows;
    rows.push_back({"ACIS", "captured", geometry_captured_ ? "是" : "否", true});
    rows.push_back({"ACIS", "acisEmpty", acis_empty_ ? "是" : "否", true});
    rows.push_back({"ACIS", "acisVersion", std::to_string(acis_version_), true});

    const std::int64_t payload_bits =
        (payload_start_bit_ >= 0 && payload_end_bit_ >= payload_start_bit_)
            ? payload_end_bit_ - payload_start_bit_
            : 0;
    rows.push_back({"ACIS", "payloadBits", std::to_string(payload_bits), true});
    rows.push_back({"ACIS", "vertexCount", std::to_string(acis_vertices_.size()), true});

    const bool point_editable =
        geometry_captured_ && !acis_empty_ && acis_version_ == 1 && point_present_;
    rows.push_back({"ACIS", "wireframePoint",
                    "(" + edit::FormatNumber(point_x_) + ", " + edit::FormatNumber(point_y_) +
                        ", " + edit::FormatNumber(point_z_) + ")",
                    !point_editable});
    return rows;
}

EditStatus ModelerGeometryEntity::Apply(const edit::EditCommand& command) {

    if (command.kind == edit::EditCommandKind::kSetScalar &&
        IsCommonScalarKey(command.key))
        return Entity::Apply(command);

    using K = edit::EditCommandKind;
    if (command.kind != K::kSetScalar) return Entity::Apply(command);
    if (command.key == "wireframePointX" || command.key == "wireframePointY" ||
        command.key == "wireframePointZ") {
        double x = point_x_, y = point_y_, z = point_z_;
        if (command.key == "wireframePointX") x = command.scalar;
        else if (command.key == "wireframePointY") y = command.scalar;
        else z = command.scalar;

        if (!SetWireframePoint(x, y, z))
            return EditStatus::Fail(
                "ACIS 线框参考点不可改（需 SAT v1 且 point 在场；SAB/空/未解帧一律拒绝）");
        return EditStatus::Success();
    }
    return EditStatus::Fail("ACIS 实体不认识数值键: " + command.key);
}

EditStatus ModelerGeometryEntity::Transform(const Matrix2d& m) {

    if (acis_vertices_.empty() && !point_present_) {
        return EditStatus::Fail(
            "ACIS 实体无可用几何顶点/线框参考点，无法做二维仿射变换"
            "（边界表示负载不在本层改写）");
    }
    for (auto& v : acis_vertices_) v = m.Apply(v);
    if (point_present_) {
        const Vec3 moved = m.Apply(Vec3{point_x_, point_y_, point_z_});
        point_x_ = moved.x;
        point_y_ = moved.y;
        point_z_ = moved.z;
    }
    MarkModelEdited();
    return EditStatus::Success();
}

}
