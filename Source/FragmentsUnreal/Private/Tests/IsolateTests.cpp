// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant

// Isolate: a third layer on custom data slot 1 beside the floor and category filters. Only instances whose isolate
// state flips are written, the other filters keep what it hides hidden, and ClearFilter gives back what they want
// (an element hidden one by one stays hidden). Cells it keeps nothing of are skipped, cells it keeps part of hold LOD0.
#include "Misc/AutomationTest.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ConvexVolume.h"
#include "HAL/IConsoleManager.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Fragment/Fragment.h"
#include "Importer/FragmentFloorFilter.h"
#include "Importer/FragmentIsolate.h"
#include "Importer/FragmentModelWrapper.h"
#include "Misc/ScopeExit.h"
#include "Spatial/FragmentCellLodCombine.h"
#include "Spatial/FragmentModelTier.h"
#include "Spatial/FragmentProxyTiers.h"
#include "Spatial/FragmentRegistrationManager.h"
#include "Templates/Function.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace IsolateTestsPrivate
{
	UHierarchicalInstancedStaticMeshComponent* MakeBucket(int32 Instances)
	{
		UHierarchicalInstancedStaticMeshComponent* H =
			NewObject<UHierarchicalInstancedStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		H->SetNumCustomDataFloats(2);
		for (int32 i = 0; i < Instances; ++i)
		{
			H->AddInstance(FTransform(FVector(100.0 * i, 0, 0)));
		}
		return H;
	}

	float Slot1(const UHierarchicalInstancedStaticMeshComponent* H, int32 Instance)
	{
		return H->PerInstanceSMCustomData[Instance * H->NumCustomDataFloats + 1];
	}

	const auto NoOtherLayers = [](int64) { return 0.f; };

	/** A bucket root in World with one shell bucket (default cell) holding one instance per id, in order. */
	AFragment* MakeRoot(UWorld* World, const FString& Guid, const TArray<int64>& Ids)
	{
		AFragment* Root = World->SpawnActor<AFragment>();
		Root->SetAsBucketRoot(true);
		Root->SetModelGuid(Guid);
		for (int64 Id : Ids)
		{
			Root->AddHISMInstance(nullptr, nullptr, FTransform(FVector(100.0 * Id, 0, 0)), Id, /*InFloorId=*/0, /*bShell=*/true);
		}
		return Root;
	}

	float ElementSlot1(const AFragment* Root, int64 LocalId)
	{
		TArray<UHierarchicalInstancedStaticMeshComponent*> Comps;
		TArray<int32> Indices;
		if (!Root->GetInstancesForLocalId(LocalId, Comps, Indices)) return -1.f;
		return Slot1(Comps[0], Indices[0]);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateCellDecisionTest, "FragmentsUnreal.Isolate.CellDecision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateCellDecisionTest::RunTest(const FString& Parameters)
{
	using namespace UE::Fragments::Isolate;
	TestEqual(TEXT("nothing kept: skip the cell"), DecideCell(0, 5), ECellKeep::None);
	TestEqual(TEXT("some kept: hold the cell at LOD0"), DecideCell(2, 5), ECellKeep::Some);
	TestEqual(TEXT("everything kept: normal LOD"), DecideCell(5, 5), ECellKeep::All);
	TestEqual(TEXT("an empty cell is left alone"), DecideCell(0, 0), ECellKeep::All);
	TestEqual(TEXT("an element drawn twice counts twice"), DecideCell(1, 2), ECellKeep::Some);

	TestEqual(TEXT("left out: hidden over a dim"), SlotValue(true, 0.3f), 1.f);
	TestEqual(TEXT("kept: the other layers decide"), SlotValue(false, 0.3f), 0.3f);
	TestEqual(TEXT("kept and unfiltered: shown"), SlotValue(false, 0.f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateWritesOnlyChangesTest, "FragmentsUnreal.Isolate.WritesOnlyChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateWritesOnlyChangesTest::RunTest(const FString& Parameters)
{
	using namespace IsolateTestsPrivate;
	using namespace UE::Fragments::Isolate;

	UHierarchicalInstancedStaticMeshComponent* H = MakeBucket(4);
	H->AddToRoot();
	ON_SCOPE_EXIT { H->RemoveFromRoot(); };
	const TArray<int64> Ids = { 10, 11, 12, 13 };
	const TSet<int64> TwoKept = { 10, 11 };
	const TSet<int64> OneKept = { 10 };

	TestEqual(TEXT("isolating two hides the other two"), ApplyToBucket(*H, Ids, nullptr, &TwoKept, NoOtherLayers), 2);
	TestEqual(TEXT("kept element shown"), Slot1(H, 0), 0.f);
	TestEqual(TEXT("kept element shown (2)"), Slot1(H, 1), 0.f);
	TestEqual(TEXT("left-out element hidden"), Slot1(H, 2), 1.f);
	TestEqual(TEXT("left-out element hidden (2)"), Slot1(H, 3), 1.f);

	TestEqual(TEXT("the same isolate again writes nothing"), ApplyToBucket(*H, Ids, &TwoKept, &TwoKept, NoOtherLayers), 0);
	TestEqual(TEXT("narrowing to one writes only the element leaving"), ApplyToBucket(*H, Ids, &TwoKept, &OneKept, NoOtherLayers), 1);
	TestEqual(TEXT("element 11 now hidden"), Slot1(H, 1), 1.f);
	TestEqual(TEXT("widening back writes only the element returning"), ApplyToBucket(*H, Ids, &OneKept, &TwoKept, NoOtherLayers), 1);
	TestEqual(TEXT("element 11 shown again"), Slot1(H, 1), 0.f);

	TestEqual(TEXT("clearing writes only the hidden ones"), ApplyToBucket(*H, Ids, &TwoKept, nullptr, NoOtherLayers), 2);
	for (int32 i = 0; i < 4; ++i)
	{
		TestEqual(*FString::Printf(TEXT("instance %d shown after clear"), i), Slot1(H, i), 0.f);
	}
	TestEqual(TEXT("clearing with no isolate writes nothing"), ApplyToBucket(*H, Ids, nullptr, nullptr, NoOtherLayers), 0);
	return true;
}

// Ending an isolate gives a returning element what the other layers want, and an element the isolate never touched keeps
// whatever was written to it (a dim, or a hide from SetHiddenByLocalId).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateRestoresOtherLayersTest, "FragmentsUnreal.Isolate.RestoresOtherLayers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateRestoresOtherLayersTest::RunTest(const FString& Parameters)
{
	using namespace IsolateTestsPrivate;
	using namespace UE::Fragments::Isolate;

	UHierarchicalInstancedStaticMeshComponent* H = MakeBucket(3);
	H->AddToRoot();
	ON_SCOPE_EXIT { H->RemoveFromRoot(); };
	const TArray<int64> Ids = { 1, 2, 3 };
	// Element 1 is dimmed by someone else and kept; 2 and 3 are left out. The other layers want 2 dimmed, 3 floor-hidden.
	H->SetCustomDataValue(0, 1, 0.5f, false);
	const TSet<int64> Kept = { 1 };
	auto OtherLayers = [](int64 LocalId) { return LocalId == 2 ? 0.3f : (LocalId == 3 ? 1.f : 0.f); };

	TestEqual(TEXT("isolate hides the two left out"), ApplyToBucket(*H, Ids, nullptr, &Kept, OtherLayers), 2);
	TestEqual(TEXT("the kept element's dim is untouched"), Slot1(H, 0), 0.5f);
	TestEqual(TEXT("clearing restores one (the floor-hidden one is already 1)"), ApplyToBucket(*H, Ids, &Kept, nullptr, OtherLayers), 1);
	TestEqual(TEXT("still untouched"), Slot1(H, 0), 0.5f);
	TestEqual(TEXT("the category dim comes back"), Slot1(H, 1), 0.3f);
	TestEqual(TEXT("the cut floor stays hidden"), Slot1(H, 2), 1.f);
	return true;
}

// The floor filter keeps an isolate's hidden elements hidden: on main a floor coming back turned every 1 into 0.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateFloorFilterKeepsIsolateTest, "FragmentsUnreal.Isolate.FloorFilterKeepsIsolate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateFloorFilterKeepsIsolateTest::RunTest(const FString& Parameters)
{
	using namespace IsolateTestsPrivate;
	using namespace UE::Fragments;

	UHierarchicalInstancedStaticMeshComponent* H = MakeBucket(3);
	H->AddToRoot();
	ON_SCOPE_EXIT { H->RemoveFromRoot(); };
	const TArray<int64> Ids = { 1, 2, 3 };
	const TMap<int64, int16> Floors = { { 1, 0 }, { 2, 0 }, { 3, 1 } };
	const TSet<int64> Kept = { 1, 3 };

	Isolate::ApplyToBucket(*H, Ids, nullptr, &Kept, NoOtherLayers);
	TestEqual(TEXT("cutting floor 1 hides element 3"), FloorFilter::ApplyToBucket(*H, Ids, Floors, 0, 0, &Kept), 1);
	TestEqual(TEXT("element 2 is still isolated out"), Slot1(H, 1), 1.f);
	TestEqual(TEXT("bringing floor 1 back shows only element 3"), FloorFilter::ApplyToBucket(*H, Ids, Floors, 0, 1, &Kept), 1);
	TestEqual(TEXT("element 3 shown"), Slot1(H, 2), 0.f);
	TestEqual(TEXT("element 2 still hidden"), Slot1(H, 1), 1.f);
	TestEqual(TEXT("element 1 shown"), Slot1(H, 0), 0.f);
	TestEqual(TEXT("without the isolate the floor pass shows element 2"), FloorFilter::ApplyToBucket(*H, Ids, Floors, 0, 1), 1);
	TestEqual(TEXT("element 2 shown"), Slot1(H, 1), 0.f);
	return true;
}

// The whole round trip on one bucket: a floor range, an isolate, ClearFilter, and the floor range is back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateClearRestoresFloorRangeTest, "FragmentsUnreal.Isolate.ClearRestoresFloorRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateClearRestoresFloorRangeTest::RunTest(const FString& Parameters)
{
	using namespace IsolateTestsPrivate;
	using namespace UE::Fragments;

	UHierarchicalInstancedStaticMeshComponent* H = MakeBucket(4);
	UFragmentModelWrapper* Wrapper = NewObject<UFragmentModelWrapper>(GetTransientPackage(), NAME_None, RF_Transient);
	H->AddToRoot();
	Wrapper->AddToRoot();
	ON_SCOPE_EXIT { H->RemoveFromRoot(); Wrapper->RemoveFromRoot(); };

	const TArray<int64> Ids = { 1, 2, 3, 4 };
	Wrapper->LocalIdToFloor = { { 1, 0 }, { 2, 0 }, { 3, 1 }, { 4, 1 } };
	auto Restore = [Wrapper](int64 LocalId) { return Wrapper->FilterValueWithoutIsolate(LocalId); };

	// SetFloorVisibilityRange(0, 0): floor 1 cut.
	Wrapper->RememberFloorRange(0, 0);
	FloorFilter::ApplyToBucket(*H, Ids, Wrapper->LocalIdToFloor, 0, 0);

	// IsolateLocalIds({ 1, 4 }).
	const TSet<int64> Kept = { 1, 4 };
	TestEqual(TEXT("isolate writes only element 2 (3 is already floor-hidden)"),
		Isolate::ApplyToBucket(*H, Ids, nullptr, &Kept, Restore), 1);
	TestEqual(TEXT("element 4 is kept but its floor is cut"), Slot1(H, 3), 1.f);
	TestEqual(TEXT("the same isolate again writes nothing"), Isolate::ApplyToBucket(*H, Ids, &Kept, &Kept, Restore), 0);

	// ClearFilter.
	TestEqual(TEXT("clear writes only element 2"), Isolate::ApplyToBucket(*H, Ids, &Kept, nullptr, Restore), 1);
	TestEqual(TEXT("floor 0 shown: element 1"), Slot1(H, 0), 0.f);
	TestEqual(TEXT("floor 0 shown: element 2"), Slot1(H, 1), 0.f);
	TestEqual(TEXT("floor 1 still cut: element 3"), Slot1(H, 2), 1.f);
	TestEqual(TEXT("floor 1 still cut: element 4"), Slot1(H, 3), 1.f);

	// A category view remembered the same way: a returning element gets its dim back.
	FFragmentItem Root;
	FFragmentItem Door;
	Door.LocalId = 2;
	Door.Category = TEXT("IFCDOOR");
	Root.FragmentChildren.Add(&Door);
	Wrapper->SetModelItem(Root);
	Wrapper->RememberCategoryFilter(TSet<FString>{ TEXT("IFCWALL") }, 0.3f);
	TestEqual(TEXT("a dimmed category on a showing floor"), Wrapper->FilterValueWithoutIsolate(2), 0.3f);
	TestEqual(TEXT("hidden beats dimmed"), Wrapper->FilterValueWithoutIsolate(3), 1.f);

	Wrapper->ResetWrapper();
	TestEqual(TEXT("ResetWrapper forgets the layers"), Wrapper->FilterValueWithoutIsolate(3), 0.f);
	Wrapper->SetModelItem(FFragmentItem());   // Door lives on this stack frame
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateForcesCellsTierTest, "FragmentsUnreal.Isolate.ForcesCellsTier",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateForcesCellsTierTest::RunTest(const FString& Parameters)
{
	using namespace FragmentModelTier;
	// The far case from ModelTier.Overrides: a 50m-radius building 400m away under the reference view.
	FDecisionInputs In;
	In.ModelBoundsRadiusCm = 5000.0f;
	In.DistToBoxCm = 40000.0f;
	In.SseCoeff = FragmentProxyTiers::ViewCoeff(FragmentProxyTiers::kRefViewportHeightPx, FragmentProxyTiers::kRefProjM11);
	In.GeoCoeff = 0.033f;
	In.ThresholdPx = 16.0f;
	In.CoarsenFactor = 0.75f;
	In.Current = ETier::Proxy;
	TestEqual(TEXT("far away the proxy is used"), Decide(In), ETier::Proxy);
	In.bIsolateActive = true;
	TestEqual(TEXT("an isolate keeps the cells: the proxy would show what it hides"), Decide(In), ETier::Cells);
	return true;
}

// The registration counts each cell's kept instances: one cell holding elements 1 and 2.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateRegistrationTest, "FragmentsUnreal.Isolate.CellsFollowTheIsolate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateRegistrationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld=*/false);
	if (!TestNotNull(TEXT("test world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	const FString Guid = FGuid::NewGuid().ToString();
	AFragment* Root = IsolateTestsPrivate::MakeRoot(World, Guid, { 1, 2 });
	UFragmentRegistrationManager* RegMgr = NewObject<UFragmentRegistrationManager>(GetTransientPackage());
	UFragmentModelWrapper* Wrapper = NewObject<UFragmentModelWrapper>(GetTransientPackage());
	RegMgr->AddToRoot();
	Wrapper->AddToRoot();
	ON_SCOPE_EXIT { RegMgr->RemoveFromRoot(); Wrapper->RemoveFromRoot(); };
	Wrapper->ShellCells.Add(FCellId(), FCellMetadata());

	RegMgr->RegisterModel(Root, /*bHasDeferredInteriors=*/false, /*InProxyComponent=*/nullptr, Wrapper);
	TestFalse(TEXT("a fresh registration is not isolated"), RegMgr->IsModelIsolated(Guid));

	Root->ExchangeIsolate(true, TSet<int64>{ 1 });
	UE::Fragments::Isolate::FCellCounts Cells = RegMgr->RefreshIsolateForModel(Guid);
	TestTrue(TEXT("isolating sets it"), RegMgr->IsModelIsolated(Guid));
	TestEqual(TEXT("one of two kept: the cell holds LOD0"), Cells.Held, 1);
	TestEqual(TEXT("one of two kept: the cell is not skipped"), Cells.Hidden, 0);

	Root->ExchangeIsolate(true, TSet<int64>{ 99 });
	Cells = RegMgr->RefreshIsolateForModel(Guid);
	TestEqual(TEXT("none kept: the cell is skipped"), Cells.Hidden, 1);
	TestEqual(TEXT("none kept: nothing held"), Cells.Held, 0);

	Root->ExchangeIsolate(true, TSet<int64>{ 1, 2 });
	Cells = RegMgr->RefreshIsolateForModel(Guid);
	TestTrue(TEXT("both kept: the cell is left to its LOD"), Cells.Hidden == 0 && Cells.Held == 0);
	TestTrue(TEXT("both kept: still isolated (the proxy stays off)"), RegMgr->IsModelIsolated(Guid));

	Root->ExchangeIsolate(false, TSet<int64>());
	Cells = RegMgr->RefreshIsolateForModel(Guid);
	TestFalse(TEXT("clearing drops it"), RegMgr->IsModelIsolated(Guid));
	TestTrue(TEXT("clearing frees every cell"), Cells.Hidden == 0 && Cells.Held == 0);

	// A registration picks up an isolate already on the bucket root.
	Root->ExchangeIsolate(true, TSet<int64>{ 2 });
	RegMgr->UnregisterModel(Root);
	RegMgr->RegisterModel(Root, /*bHasDeferredInteriors=*/false, /*InProxyComponent=*/nullptr, Wrapper);
	TestTrue(TEXT("a re-registration keeps the root's isolate"), RegMgr->IsModelIsolated(Guid));

	TestFalse(TEXT("unknown GUID reads false"), RegMgr->IsModelIsolated(TEXT("no-such-model")));
	return true;
}

// The cell decision with the isolate flags, on a merged (LOD1) cell and on a promoted cell.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolatePromotedAndMergedCellsTest, "FragmentsUnreal.Isolate.PromotedAndMergedCells",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolatePromotedAndMergedCellsTest::RunTest(const FString& Parameters)
{
	using UE::Fragments::CellLod::DecideCellTargetState;
	if (const IConsoleVariable* ForceLod1 = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Fragments.LODDebug.ForceAllToLOD1"));
		ForceLod1 && ForceLod1->GetInt() != 0)
	{
		AddInfo(TEXT("r.Fragments.LODDebug.ForceAllToLOD1 is on; skipped"));
		return true;
	}

	UStaticMeshComponent* Merged = NewObject<UStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
	Merged->AddToRoot();
	ON_SCOPE_EXIT { Merged->RemoveFromRoot(); };

	FCellRegistrationData Cell;
	Cell.WorldBounds = FBox(FVector(0.0), FVector(100.0));
	Cell.MergedComponent = Merged;
	Cell.bMergeInFlight = false;
	Cell.LodState = ECellLodState::Merged_LOD1;
	const FVector Far(100000.0, 0.0, 0.0);
	const FConvexVolume NoFrustum;
	auto Decide = [&]() { return DecideCellTargetState(Cell, Far, NoFrustum, /*bDoFrustum=*/false, 2000.f, 500.f); };

	// Merged.
	TestTrue(TEXT("a far cell shows its merged mesh"), Decide() == ECellLodState::Merged_LOD1);
	Cell.bIsolateHold = true;
	TestTrue(TEXT("kept in part: the merged cell drops to its instances"), Decide() == ECellLodState::Active_LOD0);
	Cell.bIsolateHold = false;
	Cell.bIsolateHidden = true;
	TestTrue(TEXT("kept none: the merged cell is skipped"), Decide() == ECellLodState::Skipped);
	Cell.bIsolateHidden = false;
	TestTrue(TEXT("cleared: the merged mesh is back"), Decide() == ECellLodState::Merged_LOD1);

	// Promoted.
	Cell.HotPromoteOverride = true;
	Cell.LodState = ECellLodState::Active_LOD0;
	TestTrue(TEXT("a promoted cell is at LOD0"), Decide() == ECellLodState::Active_LOD0);
	Cell.bIsolateHidden = true;
	TestTrue(TEXT("kept none: the isolate wins over the promotion"), Decide() == ECellLodState::Skipped);
	Cell.bIsolateHidden = false;
	Cell.bIsolateHold = true;
	TestTrue(TEXT("kept in part: the promoted cell stays at LOD0"), Decide() == ECellLodState::Active_LOD0);
	Cell.HotPromoteOverride = false;
	TestTrue(TEXT("promotion cleared, isolate still holds LOD0"), Decide() == ECellLodState::Active_LOD0);

	// The floor filter and the isolate do not clear each other.
	Cell.bFilterHidden = true;
	TestTrue(TEXT("a cut floor wins over the hold"), Decide() == ECellLodState::Skipped);
	Cell.bIsolateHold = false;
	Cell.bIsolateHidden = true;
	Cell.bFilterHidden = false;
	TestTrue(TEXT("the floor coming back leaves the isolate's skip"), Decide() == ECellLodState::Skipped);
	TestFalse(TEXT("a skipped cell casts no merged shadow"), Cell.CastsMergedShadow());
	return true;
}

// The whole write on a bucket root: an element hidden one by one stays hidden through ClearFilter, the hidden queries
// count the isolate, and AFragment's own hide keeps an isolated-out element hidden.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateKeepsOneByOneHidesTest, "FragmentsUnreal.Isolate.ClearKeepsElementsHiddenOneByOne",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateKeepsOneByOneHidesTest::RunTest(const FString& Parameters)
{
	using namespace IsolateTestsPrivate;
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld=*/false);
	if (!TestNotNull(TEXT("test world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	AFragment* Root = MakeRoot(World, FGuid::NewGuid().ToString(), { 1, 2, 3 });
	Root->SetHiddenByLocalId(3, true);
	TestEqual(TEXT("one element hidden one by one"), Root->GetHiddenCount(), 1);

	// IsolateLocalIds({ 1 }).
	Root->ExchangeIsolate(true, TSet<int64>{ 1 });
	TestEqual(TEXT("isolate writes only element 2 (3 is already hidden)"),
		UE::Fragments::Isolate::ApplyToRoot(*Root, nullptr, NoOtherLayers), 1);
	TestEqual(TEXT("element 2 hidden"), ElementSlot1(Root, 2), 1.f);
	TestTrue(TEXT("IsLocalIdHidden sees the isolate"), Root->IsLocalIdHidden(2));
	TestFalse(TEXT("the kept element is not hidden"), Root->IsLocalIdHidden(1));
	TestEqual(TEXT("GetHiddenCount counts 2 and 3 once each"), Root->GetHiddenCount(), 2);
	TestTrue(TEXT("an id with no instance is not hidden"), !Root->IsLocalIdHidden(12345));

	Root->SetHiddenByLocalId(2, false);
	TestEqual(TEXT("showing an isolated-out element one by one leaves it hidden"), ElementSlot1(Root, 2), 1.f);

	// ClearFilter.
	const TSet<int64> Before = Root->ExchangeIsolate(false, TSet<int64>());
	TestEqual(TEXT("clear writes only element 2"), UE::Fragments::Isolate::ApplyToRoot(*Root, &Before, NoOtherLayers), 1);
	TestEqual(TEXT("element 2 back"), ElementSlot1(Root, 2), 0.f);
	TestEqual(TEXT("element 3 still hidden one by one"), ElementSlot1(Root, 3), 1.f);
	TestFalse(TEXT("element 2 no longer hidden"), Root->IsLocalIdHidden(2));
	TestEqual(TEXT("GetHiddenCount back to the one-by-one hide"), Root->GetHiddenCount(), 1);
	return true;
}

// Selection: a hit on an instance hidden through slot 1 does not resolve to its element; a dimmed one still does.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateHiddenHitTest, "FragmentsUnreal.Isolate.HiddenInstanceIsNotPicked",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateHiddenHitTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld=*/false);
	if (!TestNotNull(TEXT("test world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	AFragment* Root = World->SpawnActor<AFragment>();
	Root->SetAsBucketRoot(true);
	Root->AddHISMInstance(nullptr, nullptr, FTransform::Identity, /*InLocalId=*/42, /*InFloorId=*/0, /*bShell=*/true);

	TArray<UHierarchicalInstancedStaticMeshComponent*> Comps;
	TArray<int32> Indices;
	if (!TestTrue(TEXT("the element has an instance"), Root->GetInstancesForLocalId(42, Comps, Indices) && Comps.Num() == 1))
	{
		return false;
	}

	FHitResult Hit;
	Hit.Component = Comps[0];
	Hit.Item = Indices[0];
	int64 Picked = INDEX_NONE;
	TestTrue(TEXT("a shown instance resolves"), Root->ResolveHitToLocalId(Hit, Picked) && Picked == 42);
	Comps[0]->SetCustomDataValue(Indices[0], 1, 0.3f, false);
	TestTrue(TEXT("a dimmed instance still resolves"), Root->ResolveHitToLocalId(Hit, Picked));
	Comps[0]->SetCustomDataValue(Indices[0], 1, 1.f, false);
	TestFalse(TEXT("a hidden instance does not"), Root->ResolveHitToLocalId(Hit, Picked));
	Comps[0]->SetCustomDataValue(Indices[0], 1, 0.f, false);
	Root->ExchangeIsolate(true, TSet<int64>{ 7 });
	TestFalse(TEXT("an element the isolate leaves out does not"), Root->ResolveHitToLocalId(Hit, Picked));
	Root->ExchangeIsolate(false, TSet<int64>());
	TestTrue(TEXT("after the isolate it resolves again"), Root->ResolveHitToLocalId(Hit, Picked));
	return true;
}

#endif
