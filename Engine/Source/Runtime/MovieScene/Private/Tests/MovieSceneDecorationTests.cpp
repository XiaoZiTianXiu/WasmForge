// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Decorations/MovieSceneDecorationContainer.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Tests/MovieSceneTestObjects.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

static void SaveStructToBytes(UScriptStruct* InStruct, void* InValue, TArray<uint8>& OutBytes)
{
	FMemoryWriter Writer(OutBytes);
	FObjectAndNameAsStringProxyArchive SaveAr(Writer, false);
	InStruct->SerializeItem(SaveAr, InValue, nullptr);
}

static void LoadStructFromBytes(const TArray<uint8>& InBytes, UScriptStruct* InStruct, void* InValue)
{
	FMemoryReader Reader(InBytes);
	FObjectAndNameAsStringProxyArchive LoadAr(Reader, true);
	InStruct->SerializeItem(LoadAr, InValue, nullptr);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationBackCompatTest
	, "System.Engine.Sequencer.Decorations.BackCompat"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationBackCompatTest::RunTest(const FString& InParameters)
{
	UObject* const DecorationA = NewObject<UTestMovieSceneObject>(GetTransientPackage(), NAME_None, RF_Transient);
	UObject* const DecorationB = NewObject<UTestMovieSceneObject>(GetTransientPackage(), NAME_None, RF_Transient);

	// Emulate data saved before decorations were stored as instanced structs:
	// a tagged ArrayProperty named Decorations with an ObjectProperty inner
	FTestMovieSceneLegacyDecorationContainer Legacy;
	Legacy.Decorations.Add(DecorationA);
	Legacy.Decorations.Add(nullptr);
	Legacy.Decorations.Add(DecorationB);

	TArray<uint8> LegacyBytes;
	SaveStructToBytes(FTestMovieSceneLegacyDecorationContainer::StaticStruct(), &Legacy, LegacyBytes);

	// Loading the legacy archive must route each element through FMovieSceneDecorationEntry::SerializeFromMismatchedTag
	FMovieSceneDecorationContainer Container;
	LoadStructFromBytes(LegacyBytes, FMovieSceneDecorationContainer::StaticStruct(), &Container);

	UTEST_EQUAL(TEXT("Upgraded container has one entry per legacy element"), Container.GetDecorationEntries().Num(), 3);

	TArray<TObjectPtr<UObject>> UpgradedDecorations = Container.GetDecorationObjects();
	UTEST_EQUAL(TEXT("Upgraded container has one object decoration per non-null legacy element"), UpgradedDecorations.Num(), 2);
	UTEST_EQUAL(TEXT("First decoration survived the upgrade in order"), UpgradedDecorations[0].Get(), DecorationA);
	UTEST_EQUAL(TEXT("Second decoration survived the upgrade in order"), UpgradedDecorations[1].Get(), DecorationB);

	UTEST_EQUAL(TEXT("FindDecoration resolves an upgraded decoration by class")
		, Container.FindDecoration(UTestMovieSceneObject::StaticClass()), DecorationA);

	UTEST_TRUE(TEXT("RemoveNulls strips the entry upgraded from a null legacy element"), Container.RemoveNulls());
	UTEST_EQUAL(TEXT("Only valid entries remain after RemoveNulls"), Container.GetDecorationEntries().Num(), 2);

	// An upgraded container must round-trip cleanly through the new format
	TArray<uint8> NewFormatBytes;
	SaveStructToBytes(FMovieSceneDecorationContainer::StaticStruct(), &Container, NewFormatBytes);

	FMovieSceneDecorationContainer RoundTrippedContainer;
	LoadStructFromBytes(NewFormatBytes, FMovieSceneDecorationContainer::StaticStruct(), &RoundTrippedContainer);

	TArray<TObjectPtr<UObject>> RoundTrippedDecorations = RoundTrippedContainer.GetDecorationObjects();
	UTEST_EQUAL(TEXT("Round-tripped container has both object decorations"), RoundTrippedDecorations.Num(), 2);
	UTEST_EQUAL(TEXT("First decoration survived the round-trip in order"), RoundTrippedDecorations[0].Get(), DecorationA);
	UTEST_EQUAL(TEXT("Second decoration survived the round-trip in order"), RoundTrippedDecorations[1].Get(), DecorationB);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationStructApiTest
	, "System.Engine.Sequencer.Decorations.StructApi"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationStructApiTest::RunTest(const FString& InParameters)
{
	FMovieSceneDecorationContainer Container;

	UTEST_NULL(TEXT("Struct decoration is absent before creation"), Container.FindDecoration<FTestMovieSceneDecorationStruct>());

	bool bCreated = false;
	FTestMovieSceneDecorationStruct* const Created = Container.GetOrCreateDecoration<FTestMovieSceneDecorationStruct>(&bCreated);
	UTEST_NOT_NULL(TEXT("GetOrCreateDecoration created a struct decoration"), Created);
	UTEST_TRUE(TEXT("Creation was reported through bOutCreated"), bCreated);

	Created->Value = 42;

	bCreated = false;
	FTestMovieSceneDecorationStruct* const Found = Container.GetOrCreateDecoration<FTestMovieSceneDecorationStruct>(&bCreated);
	UTEST_TRUE(TEXT("Second GetOrCreateDecoration returned the existing decoration"), Found == Created);
	UTEST_FALSE(TEXT("No creation was reported for an existing decoration"), bCreated);
	UTEST_EQUAL(TEXT("The existing decoration kept its value"), Found->Value, 42);

	// Valid struct decorations must survive RemoveNulls in a mixed container
	UObject* const ObjectDecoration = NewObject<UTestMovieSceneObject>(GetTransientPackage(), NAME_None, RF_Transient);
	Container.AddDecoration(ObjectDecoration, GetTransientPackage(), [](UObject*) {});
	UTEST_FALSE(TEXT("RemoveNulls found nothing to remove in a fully valid container"), Container.RemoveNulls());
	UTEST_EQUAL(TEXT("Both decorations remain after RemoveNulls"), Container.GetDecorationEntries().Num(), 2);

	// A mixed container must round-trip struct decorations alongside object decorations
	TArray<uint8> Bytes;
	SaveStructToBytes(FMovieSceneDecorationContainer::StaticStruct(), &Container, Bytes);

	FMovieSceneDecorationContainer RoundTrippedContainer;
	LoadStructFromBytes(Bytes, FMovieSceneDecorationContainer::StaticStruct(), &RoundTrippedContainer);

	UTEST_EQUAL(TEXT("Round-tripped container has both entries"), RoundTrippedContainer.GetDecorationEntries().Num(), 2);

	const FTestMovieSceneDecorationStruct* const RoundTrippedStruct = RoundTrippedContainer.FindDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_NOT_NULL(TEXT("Struct decoration survived the round-trip"), RoundTrippedStruct);
	UTEST_EQUAL(TEXT("Struct decoration value survived the round-trip"), RoundTrippedStruct->Value, 42);

	const UObject* const RoundTrippedObject = RoundTrippedContainer.FindDecoration(UTestMovieSceneObject::StaticClass());
	UTEST_TRUE(TEXT("Object decoration survived the round-trip"), RoundTrippedObject == ObjectDecoration);

	Container.RemoveDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_NULL(TEXT("Struct decoration is absent after removal"), Container.FindDecoration<FTestMovieSceneDecorationStruct>());

	const UObject* const RemainingObject = Container.FindDecoration(UTestMovieSceneObject::StaticClass());
	UTEST_NOT_NULL(TEXT("Object decoration is unaffected by struct removal"), RemainingObject);

	// Removing the object decoration must empty the container without disturbing entry bookkeeping
	Container.RemoveDecoration(UTestMovieSceneObject::StaticClass(), [](UObject*) {});
	UTEST_EQUAL(TEXT("Object decoration removal empties the container"), Container.GetDecorationEntries().Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationContainerObjectTest
	, "System.Engine.Sequencer.Decorations.ContainerObject"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationContainerObjectTest::RunTest(const FString& InParameters)
{
	UObject* const ObjectDecoration = NewObject<UTestMovieSceneObject>(GetTransientPackage(), NAME_None, RF_Transient);

	UTestMovieSceneTrack* const Track = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);
	Track->AddDecoration(ObjectDecoration);

	UTEST_EQUAL(TEXT("The object decoration was added to the container object"), Track->GetDecorationEntries().Num(), 1);
	UTEST_EQUAL(TEXT("The added decoration is found by its class"), Track->FindDecoration(UTestMovieSceneObject::StaticClass()), ObjectDecoration);

	// Struct decorations must not participate in the muted and disabled sets
	FTestMovieSceneDecorationStruct* const StructDecoration = Track->GetOrCreateDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_NOT_NULL(TEXT("Struct decoration was created on the container object"), StructDecoration);

	Track->SetDecorationMuted(ObjectDecoration, true);
	Track->SetDecorationDisabled(ObjectDecoration, true);

	UTEST_FALSE(TEXT("A muted and disabled object decoration is not active"), Track->IsDecorationActive(ObjectDecoration));
	UTEST_EQUAL(TEXT("No object decorations remain active"), Track->GetActiveDecorations().Num(), 0);
	UTEST_NOT_NULL(TEXT("The struct decoration is still reachable while the object decoration is muted"), Track->FindDecoration<FTestMovieSceneDecorationStruct>());

	// Removing the object decoration must clear its muted and disabled bookkeeping and leave the struct entry alone
	Track->RemoveDecoration<UTestMovieSceneObject>();
	UTEST_EQUAL(TEXT("Only the struct decoration remains"), Track->GetDecorationEntries().Num(), 1);
	UTEST_NOT_NULL(TEXT("The struct decoration survived object removal"), Track->FindDecoration<FTestMovieSceneDecorationStruct>());
	UTEST_FALSE(TEXT("Muted bookkeeping was cleared on removal"), Track->IsDecorationMuted(ObjectDecoration));
	UTEST_FALSE(TEXT("Disabled bookkeeping was cleared on removal"), Track->IsDecorationDisabled(ObjectDecoration));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationReentrantRemovalTest
	, "System.Engine.Sequencer.Decorations.ReentrantRemoval"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationReentrantRemovalTest::RunTest(const FString& InParameters)
{
	UTestReentrantRemovalTrack* const Track = NewObject<UTestReentrantRemovalTrack>(GetTransientPackage(), NAME_None, RF_Transient);

	UObject* const First = Track->GetOrCreateDecoration<UTestMovieSceneObject>();
	UObject* const Second = Track->GetOrCreateDecoration<UTestMovieSceneLifetimeDecoration>();

	// The handler for First removes Second while the container is mid-removal
	Track->RemoveDecoration<UTestMovieSceneObject>();

	UTEST_EQUAL(TEXT("Both decorations were removed"), Track->GetDecorationEntries().Num(), 0);
	UTEST_EQUAL(TEXT("Both removals were notified"), Track->RemovedDecorations.Num(), 2);
	UTEST_TRUE(TEXT("First removal was notified"), Track->RemovedDecorations.Contains(First));
	UTEST_TRUE(TEXT("Re-entrant removal was notified"), Track->RemovedDecorations.Contains(Second));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationSignatureTest
	, "System.Engine.Sequencer.Decorations.Signature"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationSignatureTest::RunTest(const FString& InParameters)
{
	UTestMovieSceneTrack* const Track = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);

	FGuid Signature = Track->GetSignature();
	Track->GetOrCreateDecoration<UTestMovieSceneObject>();
	UTEST_NOT_EQUAL(TEXT("Creating a decoration changes the signature"), Track->GetSignature(), Signature);

	Signature = Track->GetSignature();
	Track->GetOrCreateDecoration<UTestMovieSceneObject>();
	UTEST_EQUAL(TEXT("Finding an existing decoration leaves the signature alone"), Track->GetSignature(), Signature);

	Track->RemoveDecoration<UTestMovieSceneDerivedObject>();
	UTEST_EQUAL(TEXT("Removing a class that is not present leaves the signature alone"), Track->GetSignature(), Signature);

	Track->RemoveDecoration<UTestMovieSceneObject>();
	UTEST_NOT_EQUAL(TEXT("Removing a decoration changes the signature"), Track->GetSignature(), Signature);

	Signature = Track->GetSignature();
	Track->GetOrCreateDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_NOT_EQUAL(TEXT("Creating a struct decoration changes the signature"), Track->GetSignature(), Signature);

	Signature = Track->GetSignature();
	Track->GetOrCreateDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_EQUAL(TEXT("Finding an existing struct decoration leaves the signature alone"), Track->GetSignature(), Signature);

	Track->RemoveDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_NOT_EQUAL(TEXT("Removing a struct decoration changes the signature"), Track->GetSignature(), Signature);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationForEachTest
	, "System.Engine.Sequencer.Decorations.ForEach"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationForEachTest::RunTest(const FString& InParameters)
{
	UTestMovieSceneTrack* const Track = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);

	UObject* const Plain = Track->GetOrCreateDecoration<UTestMovieSceneObject>();
	UObject* const Lifetime = Track->GetOrCreateDecoration<UTestMovieSceneLifetimeDecoration>();
	Track->GetOrCreateDecoration<FTestMovieSceneDecorationStruct>();

	TArray<UObject*> Visited;
	Track->ForEachObjectDecoration([&Visited](UObject* const InDecoration)
		{
			Visited.Add(InDecoration);
		});
	UTEST_EQUAL(TEXT("ForEachObjectDecoration visits only the object decorations"), Visited.Num(), 2);

	int32 NumLifetime = 0;
	Track->ForEachObjectDecoration<IMovieSceneLifetimeDecoration>([&NumLifetime](IMovieSceneLifetimeDecoration*)
		{
			++NumLifetime;
		});
	UTEST_EQUAL(TEXT("Interface filter visits only the matching decoration"), NumLifetime, 1);

	int32 NumVisited = 0;
	Track->ForEachObjectDecorationBreakable([&NumVisited](UObject*)
		{
			++NumVisited;
			return false;
		});
	UTEST_EQUAL(TEXT("Returning false stops the walk after the first decoration"), NumVisited, 1);

	const TArray<TObjectPtr<UObject>> Objects = Track->GetDecorationObjects();
	UTEST_EQUAL(TEXT("GetDecorationObjects skips the struct entry"), Objects.Num(), 2);
	UTEST_TRUE(TEXT("GetDecorationObjects contains the plain decoration"), Objects.Contains(Plain));
	UTEST_TRUE(TEXT("GetDecorationObjects contains the lifetime decoration"), Objects.Contains(Lifetime));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationDerivedMatchTest
	, "System.Engine.Sequencer.Decorations.DerivedMatch"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationDerivedMatchTest::RunTest(const FString& InParameters)
{
	UTestMovieSceneTrack* const Track = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);

	UObject* const Derived = Track->GetOrCreateDecoration<UTestMovieSceneDerivedObject>();

	UTEST_TRUE(TEXT("Finding by the base class matches the derived decoration"), Track->FindDecoration<UTestMovieSceneObject>() == Derived);
	UTEST_TRUE(TEXT("Finding by the derived class matches it too"), Track->FindDecoration<UTestMovieSceneDerivedObject>() == Derived);

	// GetOrCreate by the base class must return the derived decoration rather than adding a second one
	UTEST_TRUE(TEXT("GetOrCreate by the base class returns the derived decoration"), Track->GetOrCreateDecoration<UTestMovieSceneObject>() == Derived);
	UTEST_EQUAL(TEXT("No second decoration was added"), Track->GetDecorationEntries().Num(), 1);

	Track->RemoveDecoration<UTestMovieSceneObject>();
	UTEST_NULL(TEXT("Removing by the base class removes the derived decoration"), Track->FindDecoration<UTestMovieSceneDerivedObject>());

	return true;
}

static void SaveObjectToBytes(UObject* InObject, TArray<uint8>& OutBytes, const bool bInPersistent, const bool bInTransacting)
{
	FMemoryWriter Writer(OutBytes, bInPersistent);
	Writer.SetIsTransacting(bInTransacting);
	FObjectAndNameAsStringProxyArchive SaveAr(Writer, false);
	InObject->Serialize(SaveAr);
}

static void LoadObjectFromBytes(const TArray<uint8>& InBytes, UObject* InObject, const bool bInPersistent, const bool bInTransacting)
{
	FMemoryReader Reader(InBytes, bInPersistent);
	Reader.SetIsTransacting(bInTransacting);
	FObjectAndNameAsStringProxyArchive LoadAr(Reader, true);
	InObject->Serialize(LoadAr);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationTransientSaveTest
	, "System.Engine.Sequencer.Decorations.TransientSave"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationTransientSaveTest::RunTest(const FString& InParameters)
{
	UTestMovieSceneTrack* const Track = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);

	UObject* const Persistent = Track->GetOrCreateDecoration<UTestMovieSceneObject>();
	UObject* const Transient = Track->GetOrCreateDecoration<UTestMovieSceneLifetimeDecoration>();
	Transient->SetFlags(RF_Transient);

	TArray<uint8> Bytes;
	SaveObjectToBytes(Track, Bytes, true, false);

	UTEST_EQUAL(TEXT("Saving leaves both decorations on the live object"), Track->GetDecorationEntries().Num(), 2);
	UTEST_TRUE(TEXT("Saving leaves the transient decoration on the live object"), Track->FindDecoration<UTestMovieSceneLifetimeDecoration>() == Transient);

	UTestMovieSceneTrack* const LoadedTrack = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);
	LoadObjectFromBytes(Bytes, LoadedTrack, true, false);

	UTEST_EQUAL(TEXT("Only the persistent decoration was saved"), LoadedTrack->GetDecorationEntries().Num(), 1);
	UTEST_TRUE(TEXT("The saved entry is the persistent decoration"), LoadedTrack->FindDecoration<UTestMovieSceneObject>() == Persistent);
	UTEST_NULL(TEXT("The transient decoration was not saved"), LoadedTrack->FindDecoration<UTestMovieSceneLifetimeDecoration>());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationTransientUndoTest
	, "System.Engine.Sequencer.Decorations.TransientUndo"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationTransientUndoTest::RunTest(const FString& InParameters)
{
	UTestMovieSceneTrack* const Track = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);

	UObject* const Persistent = Track->GetOrCreateDecoration<UTestMovieSceneObject>();
	UObject* const Transient = Track->GetOrCreateDecoration<UTestMovieSceneLifetimeDecoration>();
	Transient->SetFlags(RF_Transient);

	TArray<uint8> Snapshot;
	SaveObjectToBytes(Track, Snapshot, false, true);

	// Restoring a snapshot brings back the persistent decoration and leaves the live transient one alone
	Track->RemoveDecoration<UTestMovieSceneObject>();
	LoadObjectFromBytes(Snapshot, Track, false, true);

	UTEST_EQUAL(TEXT("Both decorations are present after restoring the snapshot"), Track->GetDecorationEntries().Num(), 2);
	UTEST_TRUE(TEXT("The persistent decoration was restored"), Track->FindDecoration<UTestMovieSceneObject>() == Persistent);
	UTEST_TRUE(TEXT("The transient decoration was kept"), Track->FindDecoration<UTestMovieSceneLifetimeDecoration>() == Transient);

	// The snapshot did not record the transient decoration, so restoring it does not revive one that was removed
	Track->RemoveDecoration<UTestMovieSceneLifetimeDecoration>();
	LoadObjectFromBytes(Snapshot, Track, false, true);

	UTEST_EQUAL(TEXT("Only the persistent decoration is present"), Track->GetDecorationEntries().Num(), 1);
	UTEST_NULL(TEXT("The removed transient decoration was not revived"), Track->FindDecoration<UTestMovieSceneLifetimeDecoration>());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationTransientOrderTest
	, "System.Engine.Sequencer.Decorations.TransientOrder"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationTransientOrderTest::RunTest(const FString& InParameters)
{
	UTestMovieSceneTrack* const Track = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);

	// A persistent decoration of a derived class must not stop a transient base class decoration from going back in
	UObject* const TransientBase = Track->GetOrCreateDecoration<UTestMovieSceneObject>();
	TransientBase->SetFlags(RF_Transient);
	UObject* const Lifetime = Track->GetOrCreateDecoration<UTestMovieSceneLifetimeDecoration>();
	UObject* const Derived = Track->GetOrCreateDecoration<UTestMovieSceneDerivedObject>();
	UTEST_EQUAL(TEXT("All three decorations were added"), Track->GetDecorationEntries().Num(), 3);

	auto TestLiveOrder = [this, Track, TransientBase, Lifetime, Derived](const TCHAR* InWhat)
		{
			const TArray<TObjectPtr<UObject>> Objects = Track->GetDecorationObjects();
			if (!TestEqual(FString::Printf(TEXT("%s keeps every decoration"), InWhat), Objects.Num(), 3))
			{
				return;
			}
			TestTrue(FString::Printf(TEXT("%s keeps the transient decoration first"), InWhat), Objects[0] == TransientBase);
			TestTrue(FString::Printf(TEXT("%s keeps the lifetime decoration second"), InWhat), Objects[1] == Lifetime);
			TestTrue(FString::Printf(TEXT("%s keeps the derived decoration third"), InWhat), Objects[2] == Derived);
		};

	TArray<uint8> Bytes;
	SaveObjectToBytes(Track, Bytes, true, false);
	TestLiveOrder(TEXT("A persistent save"));

	TArray<uint8> Snapshot;
	SaveObjectToBytes(Track, Snapshot, false, true);
	TestLiveOrder(TEXT("A transacting save"));

	LoadObjectFromBytes(Snapshot, Track, false, true);
	TestLiveOrder(TEXT("Restoring a snapshot"));
	UTEST_TRUE(TEXT("A base class lookup still finds the transient decoration after restoring a snapshot"), Track->FindDecoration<UTestMovieSceneObject>() == TransientBase);

	// Disabling the transient decoration must not change what is saved
	TArray<uint8> EnabledBytes;
	SaveObjectToBytes(Track, EnabledBytes, true, false);

	Track->SetDecorationDisabled(TransientBase, true);
	TArray<uint8> DisabledBytes;
	SaveObjectToBytes(Track, DisabledBytes, true, false);

	UTEST_EQUAL(TEXT("Disabling a transient decoration does not change the saved size"), DisabledBytes.Num(), EnabledBytes.Num());
	UTEST_TRUE(TEXT("The transient decoration is still disabled after saving"), Track->IsDecorationDisabled(TransientBase));

	LoadObjectFromBytes(Snapshot, Track, false, true);
	UTEST_TRUE(TEXT("The transient decoration is still disabled after restoring a snapshot"), Track->IsDecorationDisabled(TransientBase));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneDecorationTransientMuteTest
	, "System.Engine.Sequencer.Decorations.TransientMute"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneDecorationTransientMuteTest::RunTest(const FString& InParameters)
{
	UTestMovieSceneTrack* const Track = NewObject<UTestMovieSceneTrack>(GetTransientPackage(), NAME_None, RF_Transient);

	UObject* const Transient = Track->GetOrCreateDecoration<UTestMovieSceneObject>();
	Transient->SetFlags(RF_Transient);
	Track->SetDecorationMuted(Transient, true);

	TArray<uint8> Snapshot;
	SaveObjectToBytes(Track, Snapshot, false, true);
	UTEST_TRUE(TEXT("The transient decoration is still muted after a transacting save"), Track->IsDecorationMuted(Transient));

	LoadObjectFromBytes(Snapshot, Track, false, true);
	UTEST_TRUE(TEXT("The transient decoration is still muted after restoring a snapshot"), Track->IsDecorationMuted(Transient));

	// The snapshot did not record the mute, so restoring it does not mute a decoration that was removed and re-added
	Track->RemoveDecoration<UTestMovieSceneObject>();
	LoadObjectFromBytes(Snapshot, Track, false, true);
	UTEST_FALSE(TEXT("Restoring a snapshot does not bring back the mute of a removed decoration"), Track->IsDecorationMuted(Transient));

	Track->AddDecoration(Transient);
	UTEST_FALSE(TEXT("A re-added transient decoration is not muted by an old snapshot"), Track->IsDecorationMuted(Transient));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
