// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant

#pragma once

#include "CoreMinimal.h"
#include "Templates/FunctionFwd.h"

class UInstancedStaticMeshComponent;

/**
 * Isolate (IsolateLocalIds and the other Isolate nodes): a model shows only a set of elements and hides the rest.
 * It is the third layer on custom data slot 1, beside the floor and category filters (FloorFilter). An element outside
 * the set is hidden (1) whatever the other two say; an element in the set shows what they say. ClearFilter removes this
 * layer only, so the floor range and category view in place before the isolate come back.
 */
namespace UE::Fragments::Isolate
{
	/** How much of a cell an isolate keeps, from its instance counts. */
	enum class ECellKeep : uint8
	{
		/** Nothing kept: the whole cell is skipped, merged mesh included, the way a floor filter skips a cut floor. */
		None,
		/** Some kept: the cell is held at LOD0, because a merged mesh cannot hide single elements and slot 1 can. */
		Some,
		/** Everything kept (or nothing to keep): the cell follows the normal LOD rules. */
		All,
	};

	FRAGMENTSUNREAL_API ECellKeep DecideCell(int32 KeptInstances, int32 TotalInstances);

	/** Slot 1 for one element: hidden when the isolate leaves it out, otherwise what the floor and category layers want. */
	FRAGMENTSUNREAL_API float SlotValue(bool bHiddenByIsolate, float OtherLayers);

	/**
	 * Writes slot 1 for one bucket (LocalIds[i] is instance i) when the isolate set goes from Before to After (null:
	 * no isolate). Only the instances whose isolate state flips are written: one leaving the set becomes 1, one coming
	 * back gets RestoreValue(LocalId), the value the floor and category layers want. Every other instance keeps its
	 * value, so a dim or a hide written by someone else survives. Returns how many instances changed.
	 */
	FRAGMENTSUNREAL_API int32 ApplyToBucket(UInstancedStaticMeshComponent& Bucket, TConstArrayView<int64> LocalIds,
		const TSet<int64>* Before, const TSet<int64>* After, TFunctionRef<float(int64)> RestoreValue);
}
