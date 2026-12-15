// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant

#include "Importer/FragmentIsolate.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Importer/FragmentFloorFilter.h"
#include "Templates/Function.h"

namespace UE::Fragments::Isolate
{
	ECellKeep DecideCell(int32 KeptInstances, int32 TotalInstances)
	{
		if (TotalInstances <= 0 || KeptInstances >= TotalInstances)
		{
			return ECellKeep::All;
		}
		return KeptInstances <= 0 ? ECellKeep::None : ECellKeep::Some;
	}

	float SlotValue(bool bHiddenByIsolate, float OtherLayers)
	{
		return bHiddenByIsolate ? 1.0f : OtherLayers;
	}

	int32 ApplyToBucket(UInstancedStaticMeshComponent& Bucket, TConstArrayView<int64> LocalIds,
		const TSet<int64>* Before, const TSet<int64>* After, TFunctionRef<float(int64)> RestoreValue)
	{
		const int32 Stride = Bucket.NumCustomDataFloats;
		return FloorFilter::WriteSlot(Bucket, LocalIds.Num(), [&](int32 i)
		{
			const int64 LocalId = LocalIds[i];
			const bool bWasHidden = Before && !Before->Contains(LocalId);
			const bool bNowHidden = After && !After->Contains(LocalId);
			if (bNowHidden)
			{
				return 1.0f;
			}
			// WriteSlot only calls this for an index it has checked.
			const float Current = Bucket.PerInstanceSMCustomData[i * Stride + FloorFilter::HiddenSlot];
			return bWasHidden ? SlotValue(false, RestoreValue(LocalId)) : Current;
		});
	}
}
