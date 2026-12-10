// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestNetSerializerFixture.h"
#include "Iris/Core/IrisLog.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Tests/ReplicationSystem/ReplicationSystemServerClientTestFixture.h"
#include "Tests/ReplicationSystem/ReplicatedTestObject.h"

namespace UE::Net::Private
{

UE_NET_TEST_FIXTURE(FReplicationSystemServerClientTestFixture, TestClassReferenceNull)
{
	FReplicationSystemTestClient* Client = CreateClient();

	UTestReplicatedIrisObjectWithClassReference* ServerObject = Server->CreateObject<UTestReplicatedIrisObjectWithClassReference>();

	// Leave class references as null
	ServerObject->RawClassRef = nullptr;
	ServerObject->TypedClassRef = nullptr;

	Server->UpdateAndSend({Client});

	UTestReplicatedIrisObjectWithClassReference* ClientObject = Client->GetObjectAs<UTestReplicatedIrisObjectWithClassReference>(ServerObject->NetRefHandle);
	UE_NET_ASSERT_NE(ClientObject, nullptr);

	// Verify null class references replicated correctly
	UE_NET_ASSERT_EQ(ClientObject->RawClassRef.Get(), (UClass*)nullptr);
	UE_NET_ASSERT_EQ(ClientObject->TypedClassRef.Get(), (UClass*)nullptr);
}

UE_NET_TEST_FIXTURE(FReplicationSystemServerClientTestFixture, TestClassReferenceValid)
{
	FReplicationSystemTestClient* Client = CreateClient();

	UTestReplicatedIrisObjectWithClassReference* ServerObject = Server->CreateObject<UTestReplicatedIrisObjectWithClassReference>();

	// Set class references to valid classes
	ServerObject->RawClassRef = UTestReplicatedIrisObject::StaticClass();
	ServerObject->TypedClassRef = UTestReplicatedIrisObjectWithClassReference::StaticClass();

	Server->UpdateAndSend({Client});

	UTestReplicatedIrisObjectWithClassReference* ClientObject = Client->GetObjectAs<UTestReplicatedIrisObjectWithClassReference>(ServerObject->NetRefHandle);
	UE_NET_ASSERT_NE(ClientObject, nullptr);

	// Verify class references match
	UE_NET_ASSERT_EQ(ClientObject->RawClassRef.Get(), ServerObject->RawClassRef.Get());
	UE_NET_ASSERT_EQ(ClientObject->TypedClassRef.Get(), ServerObject->TypedClassRef.Get());
}

UE_NET_TEST_FIXTURE(FReplicationSystemServerClientTestFixture, TestClassReferenceChange)
{
	FReplicationSystemTestClient* Client = CreateClient();

	UTestReplicatedIrisObjectWithClassReference* ServerObject = Server->CreateObject<UTestReplicatedIrisObjectWithClassReference>();

	// Initial class reference
	ServerObject->TypedClassRef = UTestReplicatedIrisObject::StaticClass();

	Server->UpdateAndSend({Client});

	UTestReplicatedIrisObjectWithClassReference* ClientObject = Client->GetObjectAs<UTestReplicatedIrisObjectWithClassReference>(ServerObject->NetRefHandle);
	UE_NET_ASSERT_NE(ClientObject, nullptr);
	UE_NET_ASSERT_EQ(ClientObject->TypedClassRef.Get(), UTestReplicatedIrisObject::StaticClass());

	// Change class reference
	ServerObject->TypedClassRef = UTestReplicatedIrisObjectWithClassReference::StaticClass();

	Server->UpdateAndSend({Client});

	// Verify updated class reference
	UE_NET_ASSERT_EQ(ClientObject->TypedClassRef.Get(), UTestReplicatedIrisObjectWithClassReference::StaticClass());
}

UE_NET_TEST_FIXTURE(FReplicationSystemServerClientTestFixture, TestTypedClassReferenceValidation)
{
	FReplicationSystemTestClient* Client = CreateClient();

	UTestReplicatedIrisObjectWithClassReference* ServerObject = Server->CreateObject<UTestReplicatedIrisObjectWithClassReference>();

	// Set typed class reference to a valid child class
	ServerObject->TypedClassRef = UTestReplicatedIrisObjectWithClassReference::StaticClass();
	ServerObject->RawClassRef = UObject::StaticClass();

	Server->UpdateAndSend({Client});

	UTestReplicatedIrisObjectWithClassReference* ClientObject = Client->GetObjectAs<UTestReplicatedIrisObjectWithClassReference>(ServerObject->NetRefHandle);
	UE_NET_ASSERT_NE(ClientObject, nullptr);

	// RawClassRef has no type constraint, so any class should work
	UE_NET_ASSERT_EQ(ClientObject->RawClassRef.Get(), UObject::StaticClass());

	// TypedClassRef should be valid since it's a proper child
	UE_NET_ASSERT_EQ(ClientObject->TypedClassRef.Get(), UTestReplicatedIrisObjectWithClassReference::StaticClass());
}

UE_NET_TEST_FIXTURE(FReplicationSystemServerClientTestFixture, TestInvalidTypedClassReferenceRejected)
{
	FReplicationSystemTestClient* Client = CreateClient();

	UTestReplicatedIrisObjectWithClassReference* ServerObject = Server->CreateObject<UTestReplicatedIrisObjectWithClassReference>();
	ServerObject->TypedClassRef = UObject::StaticClass();

	// Suppress expected warning: "FClassNetSerializer: Forged class reference"
	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogIris, ELogVerbosity::Error);
		Server->UpdateAndSend({Client});
	}

	UTestReplicatedIrisObjectWithClassReference* ClientObject = Client->GetObjectAs<UTestReplicatedIrisObjectWithClassReference>(ServerObject->NetRefHandle);
	UE_NET_ASSERT_NE(ClientObject, nullptr);

	// TypedClassRef should be null because UObject is not a child of UReplicatedTestObject
	UE_NET_ASSERT_EQ(ClientObject->TypedClassRef.Get(), (UClass*)nullptr);
}
	
}
