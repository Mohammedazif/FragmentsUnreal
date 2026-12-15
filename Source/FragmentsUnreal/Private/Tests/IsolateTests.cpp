// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant

// Isolate: a third layer on custom data slot 1 beside the floor and category filters. Only instances whose isolate
// state flips are written, the other filters keep what it hides hidden, and ClearFilter gives back what they want.
#include "Misc/AutomationTest.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Fragment/Fragment.h"
#include "Importer/FragmentFloorFilter.h"
#include "Importer/FragmentIsolate.h"
#include "Importer/FragmentModelWrapper.h"
#include "Misc/ScopeExit.h"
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
	FloorFilter::ApplyToBucket(*H, Ids, Wrapper->LocalIdToFloor, 0, 0, Wrapper->GetIsolatedLocalIds());

	// IsolateLocalIds({ 1, 4 }).
	TestNull(TEXT("no isolate yet"), Wrapper->GetIsolatedLocalIds());
	const TSet<int64> Before = Wrapper->ExchangeIsolate(true, TSet<int64>{ 1, 4 });
	TestTrue(TEXT("nothing was isolated before"), Before.IsEmpty());
	TestTrue(TEXT("element 2 is left out"), Wrapper->IsHiddenByIsolate(2));
	TestFalse(TEXT("element 4 is kept"), Wrapper->IsHiddenByIsolate(4));
	TestEqual(TEXT("isolate writes only element 2 (3 is already floor-hidden)"),
		Isolate::ApplyToBucket(*H, Ids, nullptr, Wrapper->GetIsolatedLocalIds(), Restore), 1);
	TestEqual(TEXT("element 4 is kept but its floor is cut"), Slot1(H, 3), 1.f);
	TestEqual(TEXT("the same isolate again writes nothing"),
		Isolate::ApplyToBucket(*H, Ids, Wrapper->GetIsolatedLocalIds(), Wrapper->GetIsolatedLocalIds(), Restore), 0);

	// ClearFilter.
	const TSet<int64> Was = Wrapper->ExchangeIsolate(false, TSet<int64>());
	TestNull(TEXT("isolate ended"), Wrapper->GetIsolatedLocalIds());
	TestEqual(TEXT("clear writes only element 2"), Isolate::ApplyToBucket(*H, Ids, &Was, nullptr, Restore), 1);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIsolateRegistrationTest, "FragmentsUnreal.Isolate.RegistrationFollowsTheModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIsolateRegistrationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld=*/false);
	if (!TestNotNull(TEXT("test world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	const FString Guid = FGuid::NewGuid().ToString();
	auto MakeRoot = [World, &Guid]()
	{
		AFragment* Root = World->SpawnActor<AFragment>();
		Root->SetAsBucketRoot(true);
		Root->SetModelGuid(Guid);
		return Root;
	};

	UFragmentRegistrationManager* RegMgr = NewObject<UFragmentRegistrationManager>(GetTransientPackage());
	UFragmentModelWrapper* Wrapper = NewObject<UFragmentModelWrapper>(GetTransientPackage());
	RegMgr->AddToRoot();
	Wrapper->AddToRoot();
	ON_SCOPE_EXIT { RegMgr->RemoveFromRoot(); Wrapper->RemoveFromRoot(); };

	AFragment* First = MakeRoot();
	RegMgr->RegisterModel(First);
	TestFalse(TEXT("a fresh registration is not isolated"), RegMgr->IsModelIsolated(Guid));
	const TSet<int64> Kept = { 7 };
	RegMgr->SetIsolateForModel(Guid, &Kept);
	TestTrue(TEXT("isolating sets it"), RegMgr->IsModelIsolated(Guid));
	RegMgr->SetIsolateForModel(Guid, nullptr);
	TestFalse(TEXT("clearing drops it"), RegMgr->IsModelIsolated(Guid));

	// An isolate set on the model before (or across) a registration is picked up from the wrapper.
	Wrapper->ExchangeIsolate(true, TSet<int64>{ 7 });
	RegMgr->UnregisterModel(First);
	RegMgr->RegisterModel(MakeRoot(), /*bHasDeferredInteriors=*/false, /*InProxyComponent=*/nullptr, Wrapper);
	TestTrue(TEXT("a re-registration keeps the model's isolate"), RegMgr->IsModelIsolated(Guid));

	TestFalse(TEXT("unknown GUID reads false"), RegMgr->IsModelIsolated(TEXT("no-such-model")));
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
	return true;
}

#endif
