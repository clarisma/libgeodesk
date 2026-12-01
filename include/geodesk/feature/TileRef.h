// Copyright (c) 2026 Clarisma / GeoDesk contributors
// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <cassert>
#include <compare>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <clarisma/text/Format.h>
#include <clarisma/text/Parsing.h>
#include <clarisma/util/streamable.h> // for << operator support
#include <geodesk/feature/Tip.h>
#include <geodesk/geom/Box.h>
#include <geodesk/geom/Coordinate.h>
#include <geodesk/geom/Tile.h>

namespace geodesk {

using clarisma::operator<<;

/// @brief A 64-bit reference to a square tile at zoom levels 0 to 28,
/// using the same scheme as web-map ("XYZ") tiles: column 0 is at the
/// antimeridian (west), row 0 is at the northern edge of the map.
///
/// A TileRef can optionally carry the TIP of the tile within a
/// specific FeatureStore (only for zoom levels 0 to 15). The TIP is
/// a cached lookup result that is only meaningful for the store it
/// came from; it is therefore ignored by equality, hashing and ordering.
///
/// Layout (bits 0-7 always hold the zoom level):
///
///   Compact (zoom 0-15):  bits  8-31: TIP (0 = no TIP)
///                         bits 32-47: column
///                         bits 48-63: row
///
///   Wide (zoom 16-28):    bits  8-35: column
///                         bits 36-63: row
///
/// Bit 4 of the zoom level is set if and only if zoom >= 16, so it
/// doubles as the layout discriminator. Bits 5-7 are reserved (0).
/// If the compact layout is ever widened beyond zoom 15, the
/// discriminator must change -- this would alter the encoding.
///
/// TileRefs are ordered in Morton (Z-order / quadkey) order: a tile
/// sorts immediately before all of its descendants, and the descendants
/// of any tile form a contiguous range.
///
class TileRef
{
public:
    static constexpr int MAX_ZOOM = 28;
    static constexpr int MAX_COMPACT_ZOOM = 15;

    /// Creates a null TileRef
    constexpr TileRef() : value_(NULL_VALUE) {}

    /// Creates a TileRef from column, row and zoom level (same argument
    /// order as `Tile::fromColumnRowZoom()` and mercantile's `Tile(x, y, z)`).
    /// Arguments must be valid (see `isValid()`); the TIP must be null
    /// if zoom > MAX_COMPACT_ZOOM.
    constexpr TileRef(uint32_t col, uint32_t row, int zoom, Tip tip = Tip()) :
        value_(encode(col, row, zoom, tip))
    {
        assert(isValid(col, row, zoom));
        assert(uint32_t{tip} == 0 || zoom <= MAX_COMPACT_ZOOM);
    }

    explicit TileRef(Tile tile, Tip tip = Tip()) :
        TileRef(static_cast<uint32_t>(tile.column()),
            static_cast<uint32_t>(tile.row()), tile.zoom(), tip)
    {
    }

    static constexpr TileRef fromRaw(uint64_t raw) { return TileRef(raw, Raw{}); }
    constexpr uint64_t raw() const { return value_; }

    static constexpr bool isValid(uint32_t col, uint32_t row, int zoom)
    {
        if (zoom < 0 || zoom > MAX_ZOOM) return false;
        uint32_t extent = uint32_t{1} << zoom;
        return col < extent && row < extent;
    }

    /// Returns the tile at the given zoom level that contains
    /// the given (Mercator) coordinate
    static constexpr TileRef ofCoordinate(Coordinate c, int zoom)
    {
        assert(zoom >= 0 && zoom <= MAX_ZOOM);
        const int shift = 32 - zoom;
        const auto col = static_cast<uint32_t>(
            (static_cast<int64_t>(c.x) + (int64_t{1} << 31)) >> shift);
        const auto row = static_cast<uint32_t>(
            (int64_t{std::numeric_limits<int32_t>::max()} - c.y) >> shift);
        return TileRef(col, row, zoom);
    }

    /// Parses a tile in "zoom/column/row" format.
    /// Returns a null TileRef if the string is malformed or out of range.
    static constexpr TileRef fromString(std::string_view s)
    {
        const char* p = s.data();
        const char* end = p + s.size();
        uint32_t zoom, col, row;
        if (!clarisma::Parsing::parseUnsignedInt(p, end, zoom) || p == end || *p++ != '/') return {};
        if (!clarisma::Parsing::parseUnsignedInt(p, end, col) || p == end || *p++ != '/') return {};
        if (!clarisma::Parsing::parseUnsignedInt(p, end, row) || p != end) return {};
        if (zoom > MAX_ZOOM || !isValid(col, row, static_cast<int>(zoom))) return {};
        return TileRef(col, row, static_cast<int>(zoom));
    }

    constexpr bool isNull() const { return value_ == NULL_VALUE; }
    constexpr int zoom() const { return static_cast<int>(value_ & 0xff); }
    constexpr bool isCompact() const { return (value_ & WIDE_BIT) == 0; }

    constexpr uint32_t column() const
    {
        return static_cast<uint32_t>(isCompact() ?
            (value_ >> 32) & 0xffff : (value_ >> 8) & 0xfff'ffff);
    }

    constexpr uint32_t row() const
    {
        return static_cast<uint32_t>(isCompact() ? value_ >> 48 : value_ >> 36);
    }

    constexpr Tip tip() const
    {
        return Tip((value_ >> 8) & (isCompact() ? 0xffffff : 0));
    }

    constexpr bool hasTip() const { return uint32_t{tip()} != 0; }

    constexpr TileRef withTip(Tip tip) const
    {
        assert(!isNull() && isCompact());
        return TileRef((value_ & ~TIP_MASK) | (uint64_t{tip} << 8), Raw{});
    }

    constexpr TileRef withoutTip() const
    {
        return isCompact() ? TileRef(value_ & ~TIP_MASK, Raw{}) : *this;
    }

    /// Converts to the compact 32-bit Tile used internally by
    /// FeatureStore (zoom level must be 12 or lower)
    Tile toTile() const
    {
        assert(!isNull() && zoom() <= 12);
        return Tile::fromColumnRowZoom(static_cast<int>(column()),
            static_cast<int>(row()), zoom());
    }

    /// Returns the tile at the given (lower or equal) zoom level that
    /// contains this tile. The TIP is not retained.
    constexpr TileRef zoomedOut(int lowerZoom) const
    {
        assert(!isNull() && lowerZoom >= 0 && lowerZoom <= zoom());
        const int delta = zoom() - lowerZoom;
        return TileRef(column() >> delta, row() >> delta, lowerZoom);
    }

    constexpr TileRef parent() const
    {
        assert(zoom() > 0);
        return zoomedOut(zoom() - 1);
    }

    /// Returns true if `other` is this tile or one of its descendants
    constexpr bool contains(TileRef other) const
    {
        return other.zoom() >= zoom() &&
            other.zoomedOut(zoom()).withoutTip() == withoutTip();
    }

    /// The tile's extent in Mercator coordinates
    constexpr Box bounds() const
    {
        assert(!isNull());
        const int64_t extent = int64_t{1} << (32 - zoom());
        const int64_t minX = -(int64_t{1} << 31) + int64_t{column()} * extent;
        const int64_t minY = (int64_t{1} << 31) - (int64_t{row()} + 1) * extent;
        return Box(static_cast<int32_t>(minX), static_cast<int32_t>(minY),
            static_cast<int32_t>(minX + extent - 1),
            static_cast<int32_t>(minY + extent - 1));
    }

    /// The key that defines the sort order of TileRefs: the Morton code
    /// of column and row, scaled to MAX_ZOOM (56 bits), followed by the
    /// zoom level (5 bits), so a tile sorts before its descendants.
    /// A null TileRef sorts after all others.
    constexpr uint64_t mortonKey() const
    {
        if (isNull()) return std::numeric_limits<uint64_t>::max();
        const int shift = MAX_ZOOM - zoom();
        const uint64_t morton = (spreadBits(column()) | (spreadBits(row()) << 1))
            << (2 * shift);
        return (morton << 5) | static_cast<uint64_t>(zoom());
    }

    constexpr bool operator==(const TileRef& other) const
    {
        return withoutTip().value_ == other.withoutTip().value_;
    }

    constexpr std::strong_ordering operator<=>(const TileRef& other) const
    {
        return mortonKey() <=> other.mortonKey();
    }

    /// Writes the tile in "zoom/column/row" format (TIP is not included)
    char* formatReverse(char* end) const
    {
        using clarisma::Format::unsignedIntegerReverse;
        end = unsignedIntegerReverse(row(), end) - 1;
        *end = '/';
        end = unsignedIntegerReverse(column(), end) - 1;
        *end = '/';
        return unsignedIntegerReverse(static_cast<unsigned>(zoom()), end);
    }

    template<typename S>
    void format(S& out) const
    {
        char buf[32];
        char* end = &buf[sizeof(buf)];
        char* start = formatReverse(end);
        out.write(start, end - start);
    }

    std::string toString() const
    {
        char buf[32];
        char* end = &buf[sizeof(buf)];
        return std::string(formatReverse(end), end);
    }

private:
    static constexpr uint64_t NULL_VALUE = ~uint64_t{0};   // zoom 255
    static constexpr uint64_t WIDE_BIT = 0x10;              // bit 4 of zoom
    static constexpr uint64_t TIP_MASK = 0xffff'ff00;       // bits 8-31
    struct Raw {};

    constexpr TileRef(uint64_t value, Raw) : value_(value) {}

    static constexpr uint64_t encode(uint32_t col, uint32_t row, int zoom, Tip tip)
    {
        const auto z = static_cast<uint64_t>(zoom);
        return zoom <= MAX_COMPACT_ZOOM ?
            z | (uint64_t{tip} << 8) | (uint64_t{col} << 32) | (uint64_t{row} << 48) :
            z | (uint64_t{col} << 8) | (uint64_t{row} << 36);
    }

    /// Spreads the bits of a 32-bit value into the even bit positions
    static constexpr uint64_t spreadBits(uint32_t v)
    {
        uint64_t x = v;
        x = (x | (x << 16)) & 0x0000'ffff'0000'ffffULL;
        x = (x | (x << 8))  & 0x00ff'00ff'00ff'00ffULL;
        x = (x | (x << 4))  & 0x0f0f'0f0f'0f0f'0f0fULL;
        x = (x | (x << 2))  & 0x3333'3333'3333'3333ULL;
        x = (x | (x << 1))  & 0x5555'5555'5555'5555ULL;
        return x;
    }

    uint64_t value_;
};

static_assert(sizeof(TileRef) == 8);

} // namespace geodesk

template<>
struct std::hash<geodesk::TileRef>
{
    size_t operator()(const geodesk::TileRef& tile) const noexcept
    {
        return std::hash<uint64_t>()(tile.withoutTip().raw());
    }
};
