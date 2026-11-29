// Copyright (c) 2024 Clarisma / GeoDesk contributors
// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <geodesk/feature/RelatedIterator.h>
#include <geodesk/feature/RelationPtr.h>

namespace geodesk {

/// \cond lowlevel
///
class ParentRelationIterator : public RelatedIterator<ParentRelationIterator,RelationPtr,0,2>
{
public:
    ParentRelationIterator(const FeatureStore* store, DataPtr pRelTable,
        FeatureTypes types, const MatcherHolder* matcher, const Filter* filter) :
        RelatedIterator(store, pRelTable, Tex::RELATIONS_START_TEX,
            matcher, filter),
        types_(types)
    {
    }

    ParentRelationIterator(const FeatureStore* store, DataPtr pRelTable) :
        RelatedIterator(store, pRelTable, Tex::RELATIONS_START_TEX,
            store->borrowAllMatcher(), nullptr),
        types_(FeatureTypes::ALL)
    {
    }

    bool accept(FeaturePtr feature) const	// CRTP override
    {
        if (!types_.acceptFlags(feature.flags())) return false;
        if (!matcher_->mainMatcher().accept(feature)) return false;
        return filter_ == nullptr || filter_->accept(
            store_, feature, FastFilterHint());
    }

private:
    FeatureTypes types_;
};

// \endcond
} // namespace geodesk
