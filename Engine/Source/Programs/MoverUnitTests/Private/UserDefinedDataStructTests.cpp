// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UserDefinedStructSupport.h"

#include <catch2/catch_test_macros.hpp>

// A transient, property-less UScriptStruct stands in for a Blueprint User-Defined Struct: what matters here is that
// the struct type is a collectable UObject that nothing else references.

namespace UE::Mover::Test
{
	static UScriptStruct* MakeCollectableStructType()
	{
		UScriptStruct* StructType = NewObject<UScriptStruct>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UScriptStruct::StaticClass(), TEXT("MoverTestCollectableStruct")), RF_Transient);
		StructType->StaticLink(/*bRelinkExistingProperties*/true);
		return StructType;
	}
}

TEST_CASE("FMoverUserDefinedDataStruct keeps its struct type alive until the last instance is destroyed", "[Mover][UserDefinedStruct]")
{
	using namespace UE::Mover::Test;

	FWeakObjectPtr WeakStructType;
	TUniquePtr<FMoverUserDefinedDataStruct> Original = MakeUnique<FMoverUserDefinedDataStruct>();

	{
		UScriptStruct* StructType = MakeCollectableStructType();
		WeakStructType = StructType;
		Original->StructInstance.InitializeAs(StructType);
	}

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	REQUIRE(WeakStructType.IsValid());
	CHECK(Original->StructInstance.GetScriptStruct() == WeakStructType.Get());

	// A clone is a separate instance and must keep the type alive on its own once the original is gone
	TUniquePtr<FMoverUserDefinedDataStruct> Clone(static_cast<FMoverUserDefinedDataStruct*>(Original->Clone()));
	Original.Reset();

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	REQUIRE(WeakStructType.IsValid());
	CHECK(Clone->StructInstance.GetScriptStruct() == WeakStructType.Get());

	// Moving out of the clone transfers the instance; the moved-to wrapper now carries the reference
	FMoverUserDefinedDataStruct MovedTo(MoveTemp(*Clone));
	Clone.Reset();

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	REQUIRE(WeakStructType.IsValid());
	CHECK(MovedTo.StructInstance.GetScriptStruct() == WeakStructType.Get());

	// Once no instance of the type remains, it must become collectable again rather than leak
	MovedTo.StructInstance.Reset();

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	CHECK_FALSE(WeakStructType.IsValid());
}

TEST_CASE("FMoverUserDefinedDataStruct reports a struct type assigned after construction", "[Mover][UserDefinedStruct]")
{
	using namespace UE::Mover::Test;

	FWeakObjectPtr WeakStructType;
	FMoverUserDefinedDataStruct Wrapper;

	{
		UScriptStruct* StructType = MakeCollectableStructType();
		WeakStructType = StructType;

		// Assigning through an FInstancedStruct (as interpolation and net serialization do) bypasses the wrapper's
		// constructors entirely
		FInstancedStruct Source;
		Source.InitializeAs(StructType);
		Wrapper.StructInstance = Source;
	}

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	REQUIRE(WeakStructType.IsValid());
	CHECK(Wrapper.StructInstance.GetScriptStruct() == WeakStructType.Get());
}

TEST_CASE("FMoverUserDefinedDataStruct move assignment transfers the struct type and releases the replaced one", "[Mover][UserDefinedStruct]")
{
	using namespace UE::Mover::Test;

	FWeakObjectPtr WeakMovedType;
	FWeakObjectPtr WeakReplacedType;
	FMoverUserDefinedDataStruct Source;
	FMoverUserDefinedDataStruct Destination;

	{
		UScriptStruct* MovedType = MakeCollectableStructType();
		UScriptStruct* ReplacedType = MakeCollectableStructType();
		WeakMovedType = MovedType;
		WeakReplacedType = ReplacedType;
		Source.StructInstance.InitializeAs(MovedType);
		Destination.StructInstance.InitializeAs(ReplacedType);
	}

	Destination = MoveTemp(Source);

	CHECK_FALSE(Source.StructInstance.IsValid());

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	REQUIRE(WeakMovedType.IsValid());
	CHECK(Destination.StructInstance.GetScriptStruct() == WeakMovedType.Get());
	CHECK_FALSE(WeakReplacedType.IsValid());
}
