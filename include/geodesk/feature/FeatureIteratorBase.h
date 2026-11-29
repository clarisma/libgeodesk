// Copyright (c) 2024 Clarisma / GeoDesk contributors
// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <geodesk/feature/FeatureBase.h>
#include <geodesk/feature/MemberIterator.h>
#include <geodesk/feature/FeatureNodeIterator.h>
#include <geodesk/feature/WayNodeCursor.h>
#include <geodesk/filter/FeatureNodeFilter.h>
#include <geodesk/filter/WayNodeFilter.h>
#include <geodesk/query/Query.h>

#include "ParentRelationIterator.h"

#ifdef GEODESK_PYTHON
#include <Python.h>
#endif


namespace geodesk {

/// \cond

class GEODESK_API FeatureIteratorBase
{
public:
    explicit FeatureIteratorBase(const Selection& view);
    ~FeatureIteratorBase();

	FeatureIteratorBase(const FeatureIteratorBase&) = delete;
	FeatureIteratorBase& operator=(const FeatureIteratorBase&) = delete;
	FeatureIteratorBase(FeatureIteratorBase&&) = delete;
	FeatureIteratorBase& operator=(FeatureIteratorBase&&) = delete;

	const Feature& current() const { return current_; }	// TODO
#ifdef GEODESK_PYTHON
	/// Returns a borrowed reference to the current member's role,
	/// or Py_None if not iterating relation members.
	///
	PyObject* currentRole() const;
#endif

protected:
	const Feature& currentFeature() const { return current_; }
	void fetchNext();

private:
	void initNodeIterator(const Selection& view);
	void initParentWaysIterator(const Selection& view);
	void destroyParentWaysIterator();
	void initParentRelationsIterator(const FeatureStore* store, FeaturePtr member,
		FeatureTypes types, const MatcherHolder* matcher, const Filter* filter);
	void initParentRelationsIterator(const Selection& view);
	void switchToParentRelationsIterator();
	bool fetchNextParentWay();
	void fetchNextParentRelation();

	int type_;
	FeatureTypes acceptedTypes_;	// only used for parents
    Feature current_;
	union Storage
	{
		Query worldQuery;
		MemberIterator members;
		struct
		{
			WayNodeCursor cursor;
			FeatureNodeIterator featureNodes;
			NodePtr nextFeatureNode;
		} nodes;
		struct
		{
			union
			{
				Query parentWayQuery;
				ParentRelationIterator parentRelations;
			};
			union
			{
				FeatureNodeFilter featureNodeFilter;
				WayNodeFilter wayNodeFilter;
			};
		} parents;

	    // Default constructor
	    Storage() {}
	    // Destructor does nothing as we handle destruction manually
	    ~Storage() {}
	}
	storage_;
};


// \endcond

} // namespace geodesk


// Possible iterators:
// - empty -> nothing
// - world view -> Node,Way,Relation
// - purely coordinate nodes -> AnonymousNode
// - purely feature nodes -> Node
// - mix of feature nodes and coordinate nodes -> Node, AnonymousNode
// - members -> Node,Way,Relation
// - parent relations -> Relation
// - parent ways (type of world view) -> Way
// - both parent relations & parent ways -> Way,Relation

