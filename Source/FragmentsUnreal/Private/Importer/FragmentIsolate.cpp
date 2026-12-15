// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant

#include "Importer/FragmentIsolate.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Fragment/Fragment.h"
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

	int32 ApplyToRoot(AFragment& BucketRoot, const TSet<int64>* Before,
		TFunctionRef<float(int64)> OtherLayers, int32* OutChangedBuckets)
	{
		const TSet<int64>* After = BucketRoot.GetIsolateKeptLocalIds();
		const TSet<int64>& HiddenOneByOne = BucketRoot.GetHiddenLocalIds();
		auto Restore = [&](int64 LocalId) { return HiddenOneByOne.Contains(LocalId) ? 1.0f : OtherLayers(LocalId); };

		int32 ChangedInstances = 0;
		int32 ChangedBuckets = 0;
		TArray<int64> LocalIds;
		for (const TPair<FFragBucketKey, UHierarchicalInstancedStaticMeshComponent*>& Pair : BucketRoot.GetBuckets())
		{
			UHierarchicalInstancedStaticMeshComponent* HISMC = Pair.Value;
			if (!IsValid(HISMC)) continue;

			BucketRoot.GetAllLocalIdsForBucket(HISMC, LocalIds);
			if (LocalIds.Num() == 0) continue;

			const int32 Changed = ApplyToBucket(*HISMC, LocalIds, Before, After, Restore);
			ChangedInstances += Changed;
			ChangedBuckets += Changed > 0 ? 1 : 0;
		}
		if (OutChangedBuckets)
		{
			*OutChangedBuckets = ChangedBuckets;
		}
		return ChangedInstances;
	}
}
