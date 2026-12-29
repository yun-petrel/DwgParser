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

namespace dwg::core {

class Entity;
class Line;
class Circle;
class Arc;
class Ellipse;
class Point;
class LwPolyline;
class Polyline2d;
class Vertex2d;
class Polyline3d;
class Vertex3d;
class Spline;
class MLine;
class Shape;
class TextBase;
class Text;
class AttDef;
class Attrib;
class MText;
class MLeader;
class Leader;
class Tolerance;
class DimensionBase;
class Insert;
class SolidBase;
class Face3d;
class InfiniteLineBase;
class Viewport;
class Hatch;
class ModelerGeometryEntity;
class Table;
class Wipeout;
class Mesh;
class SymbolTableControlObject;
class LayerRecordObject;
class BlockHeaderObject;
class LtypeRecordObject;
class StyleRecordObject;
class DimStyleRecordObject;
class LayoutRecordObject;
class VportRecordObject;
class AppidRecordObject;
class MLineStyleRecordObject;

class EntityVisitor {
public:
    virtual ~EntityVisitor() = default;

    virtual void Visit(const Entity&) {}

    virtual void Visit(const Line&) {}
    virtual void Visit(const Circle&) {}
    virtual void Visit(const Arc&) {}
    virtual void Visit(const Ellipse&) {}
    virtual void Visit(const Point&) {}
    virtual void Visit(const LwPolyline&) {}
    virtual void Visit(const Polyline2d&) {}
    virtual void Visit(const Vertex2d&) {}
    virtual void Visit(const Polyline3d&) {}
    virtual void Visit(const Vertex3d&) {}
    virtual void Visit(const Spline&) {}
    virtual void Visit(const MLine&) {}
    virtual void Visit(const SolidBase&) {}
    virtual void Visit(const Face3d&) {}
    virtual void Visit(const InfiniteLineBase&) {}
    virtual void Visit(const ModelerGeometryEntity&) {}

    virtual void Visit(const Shape&) {}
    virtual void Visit(const TextBase&) {}
    virtual void Visit(const Text&) {}
    virtual void Visit(const MText&) {}
    virtual void Visit(const MLeader&) {}
    virtual void Visit(const Leader&) {}
    virtual void Visit(const Tolerance&) {}
    virtual void Visit(const DimensionBase&) {}

    virtual void Visit(const Insert&) {}
    virtual void Visit(const Viewport&) {}
    virtual void Visit(const Hatch&) {}
    virtual void Visit(const Table&) {}
    virtual void Visit(const Wipeout&) {}
    virtual void Visit(const Mesh&) {}

    virtual void Visit(const SymbolTableControlObject&) {}
    virtual void Visit(const LayerRecordObject&) {}
    virtual void Visit(const BlockHeaderObject&) {}
    virtual void Visit(const LtypeRecordObject&) {}
    virtual void Visit(const StyleRecordObject&) {}
    virtual void Visit(const DimStyleRecordObject&) {}
    virtual void Visit(const LayoutRecordObject&) {}
    virtual void Visit(const VportRecordObject&) {}
    virtual void Visit(const AppidRecordObject&) {}
    virtual void Visit(const MLineStyleRecordObject&) {}
};

class MutableEntityVisitor {
public:
    virtual ~MutableEntityVisitor() = default;

    virtual void Visit(Entity&) {}
    virtual void Visit(TextBase&) {}
    virtual void Visit(MText&) {}
    virtual void Visit(DimensionBase&) {}
    virtual void Visit(ModelerGeometryEntity&) {}
};

}
