// Copyright (c) 2026 Clarisma / GeoDesk contributors
// SPDX-License-Identifier: LGPL-3.0-only

#include <algorithm>
#include <random>
#include <string>
#include <unordered_set>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <geodesk/feature/TileRef.h>

using namespace geodesk;

namespace {

std::string quadkey(TileRef t)
{
    std::string s;
    for (int z = t.zoom(); z > 0; z--)
    {
        uint32_t mask = uint32_t{1} << (z - 1);
        s += static_cast<char>('0' + ((t.column() & mask) ? 1 : 0) +
            ((t.row() & mask) ? 2 : 0));
    }
    return s;
}

std::vector<TileRef> allTiles(int maxZoom)
{
    std::vector<TileRef> tiles;
    for (int z = 0; z <= maxZoom; z++)
    {
        for (uint32_t row = 0; row < (1u << z); row++)
        {
            for (uint32_t col = 0; col < (1u << z); col++)
            {
                tiles.emplace_back(col, row, z);
            }
        }
    }
    return tiles;
}

} // namespace

TEST_CASE("TileRef: usable at compile time")
{
    constexpr TileRef t(8, 5, 4);
    static_assert(t.zoom() == 4 && t.column() == 8 && t.row() == 5);
    static_assert(TileRef::fromString("4/8/5") == t);
    static_assert(TileRef(0, 0, 1) < TileRef(1, 0, 1));
}

TEST_CASE("TileRef: compact layout (zoom 0-15)")
{
    TileRef t(0x1234, 0x5678, 15, Tip(0xABCDEF));
    REQUIRE(t.raw() == 0x5678'1234'ABCDEF'0FULL);
    REQUIRE(t.isCompact());
    REQUIRE(t.zoom() == 15);
    REQUIRE(t.column() == 0x1234);
    REQUIRE(t.row() == 0x5678);
    REQUIRE(t.tip() == Tip(0xABCDEF));
    REQUIRE(t.hasTip());
    REQUIRE_FALSE(t.withoutTip().hasTip());
    REQUIRE(t.withoutTip().withTip(Tip(7)).tip() == Tip(7));
}

TEST_CASE("TileRef: wide layout (zoom 16-28)")
{
    TileRef t(0xFFF'FFFF, 0xABC'DEF1, 28);
    REQUIRE(t.raw() == (28ULL | (0xFFF'FFFFULL << 8) | (0xABC'DEF1ULL << 36)));
    REQUIRE_FALSE(t.isCompact());
    REQUIRE(t.zoom() == 28);
    REQUIRE(t.column() == 0xFFF'FFFF);
    REQUIRE(t.row() == 0xABC'DEF1);
    REQUIRE_FALSE(t.hasTip());
}

TEST_CASE("TileRef: layout is determined by zoom level")
{
    for (int z = 0; z <= TileRef::MAX_ZOOM; z++)
    {
        uint32_t max = (1u << z) - 1;
        TileRef t(max, max, z);
        REQUIRE(t.isCompact() == (z <= TileRef::MAX_COMPACT_ZOOM));
        REQUIRE(t.zoom() == z);
        REQUIRE(t.column() == max);
        REQUIRE(t.row() == max);
        REQUIRE((t.raw() & 0xE0) == 0);     // reserved bits 5-7
    }
}

TEST_CASE("TileRef: validity")
{
    REQUIRE(TileRef::isValid(0, 0, 0));
    REQUIRE_FALSE(TileRef::isValid(1, 0, 0));
    REQUIRE(TileRef::isValid(15, 15, 4));
    REQUIRE_FALSE(TileRef::isValid(16, 0, 4));
    REQUIRE(TileRef::isValid((1u << 28) - 1, 0, 28));
    REQUIRE_FALSE(TileRef::isValid(0, 0, 29));
    REQUIRE_FALSE(TileRef::isValid(0, 0, -1));
    REQUIRE(TileRef().isNull());
    REQUIRE_FALSE(TileRef(0, 0, 0).isNull());
}

TEST_CASE("TileRef: TIP is ignored by equality and hashing")
{
    TileRef a(8, 5, 4);
    TileRef b(8, 5, 4, Tip(42));
    REQUIRE(a == b);
    REQUIRE((a <=> b) == std::strong_ordering::equal);
    REQUIRE(std::hash<TileRef>()(a) == std::hash<TileRef>()(b));
    std::unordered_set<TileRef> set{b};
    REQUIRE(set.contains(a));
    REQUIRE(a != TileRef(5, 8, 4));
    REQUIRE(a != TileRef(8, 5, 5));
}

TEST_CASE("TileRef: parsing and formatting")
{
    REQUIRE(TileRef::fromString("4/8/5") == TileRef(8, 5, 4));
    REQUIRE(TileRef::fromString("0/0/0") == TileRef(0, 0, 0));
    REQUIRE(TileRef::fromString("28/268435455/0") == TileRef((1u << 28) - 1, 0, 28));
    REQUIRE(TileRef(8, 5, 4).toString() == "4/8/5");
    REQUIRE(TileRef(8, 5, 4, Tip(99)).toString() == "4/8/5");
    REQUIRE(TileRef((1u << 28) - 1, 12345, 28).toString() == "28/268435455/12345");

    for (const char* bad : { "", "4", "4/8", "4/8/", "4/8/5/", "/8/5", "4//5",
        "4/16/0", "29/0/0", "-1/0/0", "4/+8/5", " 4/8/5", "4/8/5 ",
        "4/8/x", "1000000000/0/0", "4/8/5\n" })
    {
        INFO(bad);
        REQUIRE(TileRef::fromString(bad).isNull());
    }
}

TEST_CASE("TileRef: conversion to and from Tile")
{
    for (int z = 0; z <= 12; z++)
    {
        uint32_t max = (1u << z) - 1;
        TileRef ref(max, max / 2, z, Tip(123));
        Tile tile = ref.toTile();
        REQUIRE(tile.zoom() == z);
        REQUIRE(static_cast<uint32_t>(tile.column()) == max);
        REQUIRE(static_cast<uint32_t>(tile.row()) == max / 2);
        TileRef back(tile, Tip(123));
        REQUIRE(back == ref);
        REQUIRE(back.tip() == Tip(123));
    }
}

TEST_CASE("TileRef: bounds")
{
    // Zoom 0 covers the whole map
    Box world = TileRef(0, 0, 0).bounds();
    REQUIRE(world.minX() == std::numeric_limits<int32_t>::min());
    REQUIRE(world.minY() == std::numeric_limits<int32_t>::min());
    REQUIRE(world.maxX() == std::numeric_limits<int32_t>::max());
    REQUIRE(world.maxY() == std::numeric_limits<int32_t>::max());

    // Matches Tile::bounds() wherever Tile is defined
    // (Tile::leftX() is not defined for zoom 0)
    std::mt19937 rng(12345);
    for (int z = 1; z <= 12; z++)
    {
        std::uniform_int_distribution<uint32_t> dist(0, (1u << z) - 1);
        for (int i = 0; i < 100; i++)
        {
            TileRef ref(dist(rng), dist(rng), z);
            Box expected = ref.toTile().bounds();
            Box actual = ref.bounds();
            REQUIRE(actual.minX() == expected.minX());
            REQUIRE(actual.minY() == expected.minY());
            REQUIRE(actual.maxX() == expected.maxX());
            REQUIRE(actual.maxY() == expected.maxY());
        }
    }

    // Row 0 is north; the deepest tiles are 16 units wide
    TileRef nw(0, 0, 28);
    REQUIRE(nw.bounds().minX() == std::numeric_limits<int32_t>::min());
    REQUIRE(nw.bounds().maxY() == std::numeric_limits<int32_t>::max());
    REQUIRE(nw.bounds().maxX() - nw.bounds().minX() == 15);
}

TEST_CASE("TileRef: ofCoordinate is the inverse of bounds")
{
    std::mt19937 rng(54321);
    for (int z = 0; z <= TileRef::MAX_ZOOM; z++)
    {
        std::uniform_int_distribution<uint32_t> dist(0, (1u << z) - 1);
        for (int i = 0; i < 50; i++)
        {
            TileRef t(dist(rng), dist(rng), z);
            Box b = t.bounds();
            REQUIRE(TileRef::ofCoordinate(Coordinate(b.minX(), b.minY()), z) == t);
            REQUIRE(TileRef::ofCoordinate(Coordinate(b.maxX(), b.maxY()), z) == t);
        }
    }
}

TEST_CASE("TileRef: hierarchy")
{
    TileRef t(8, 5, 4);
    REQUIRE(t.parent() == TileRef(4, 2, 3));
    REQUIRE(t.zoomedOut(0) == TileRef(0, 0, 0));
    REQUIRE(t.zoomedOut(4) == t);
    REQUIRE(TileRef(0, 0, 0).contains(t));
    REQUIRE(t.parent().contains(t));
    REQUIRE(t.contains(t));
    REQUIRE_FALSE(t.contains(t.parent()));
    REQUIRE_FALSE(TileRef(5, 2, 3).contains(t));

    // across the compact/wide boundary
    TileRef deep(0xABCDEF, 0x123456, 24);
    REQUIRE(deep.zoomedOut(12).contains(deep));
    REQUIRE(deep.zoomedOut(15).isCompact());
    REQUIRE(deep.zoomedOut(15) == TileRef(0xABCDEF >> 9, 0x123456 >> 9, 15));
}

TEST_CASE("TileRef: Morton order within a 2x2 block is NW, NE, SW, SE")
{
    REQUIRE(TileRef(0, 0, 1) < TileRef(1, 0, 1));
    REQUIRE(TileRef(1, 0, 1) < TileRef(0, 1, 1));
    REQUIRE(TileRef(0, 1, 1) < TileRef(1, 1, 1));
}

TEST_CASE("TileRef: sort order matches quadkey order")
{
    std::vector<TileRef> tiles = allTiles(5);
    std::shuffle(tiles.begin(), tiles.end(), std::mt19937(7));
    std::vector<TileRef> byQuadkey = tiles;
    std::sort(tiles.begin(), tiles.end());
    std::sort(byQuadkey.begin(), byQuadkey.end(),
        [](TileRef a, TileRef b) { return quadkey(a) < quadkey(b); });
    REQUIRE(tiles == byQuadkey);
}

TEST_CASE("TileRef: descendants form a contiguous range after their ancestor")
{
    std::vector<TileRef> tiles = allTiles(5);
    std::sort(tiles.begin(), tiles.end());
    for (size_t i = 0; i < tiles.size(); i++)
    {
        size_t j = i + 1;
        while (j < tiles.size() && tiles[i].contains(tiles[j])) j++;
        size_t descendants = 0;
        for (int z = tiles[i].zoom() + 1; z <= 5; z++)
        {
            descendants += size_t{1} << (2 * (z - tiles[i].zoom()));
        }
        REQUIRE(j - i - 1 == descendants);
    }
}

TEST_CASE("TileRef: Morton order works across the compact/wide boundary")
{
    TileRef a(0x7FFF, 0x7FFF, 15);              // compact, SE corner
    TileRef aChild(0xFFFE, 0xFFFE, 16);         // wide, NW child of a
    TileRef b(0, 0, 16);                        // wide, NW corner of the map
    REQUIRE(b < a);
    REQUIRE(a < aChild);
    REQUIRE(TileRef(0, 0, 15) < b);             // ancestor before descendant
    REQUIRE(TileRef() > TileRef((1u << 28) - 1, (1u << 28) - 1, 28)); // null last
}
