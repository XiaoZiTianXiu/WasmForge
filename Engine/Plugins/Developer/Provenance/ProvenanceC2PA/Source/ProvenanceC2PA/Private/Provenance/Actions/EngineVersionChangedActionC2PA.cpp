// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Actions/EngineVersionChangedActionC2PA.h"

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Provenance/Actions/ActionUtilsC2PA.h"
#include "Provenance/Assertions/EngineIdentityAssertionC2PA.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/SharedPointer.h"

namespace UE::ProvenanceC2PA::EngineVersionChangedActionDetail
{
static FString MakeActionJson(const FEngineIdentity& InPreviousEngine, const FEngineIdentitySettings& InEngineIdentitySettings)
{
	// An object rather than exported struct text, matching the assertion that states the build recording now: the two
	// describe the same thing and a reader should not have to take them apart two different ways. Nesting is legal here
	// because a parameter value is a CBOR value, and the library carries one through to the signature untouched.
	const TSharedRef<FJsonObject> Previous = EngineIdentityAssertion::MakeEngineObject(InPreviousEngine, InEngineIdentitySettings);

	const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
	Parameters->SetObjectField(Keys::Unreal::CustomData::DataParameter, Previous);

	const TSharedRef<FJsonObject> Action = MakeShared<FJsonObject>();
	Action->SetStringField(TEXT("action"), Keys::Unreal::Actions::EngineVersionChangedActionName);

	// The specification calls a description "important for custom actions", and it is the only thing that makes this one
	// mean anything to a viewer that has never heard of Unreal.
	Action->SetStringField(TEXT("description"), TEXT("Everything recorded before this point was recorded by the earlier Unreal Engine build named here."));
	Action->SetObjectField(TEXT("parameters"), Parameters);

	FString ActionJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ActionJson);
	FJsonSerializer::Serialize(Action, Writer);
	return ActionJson;
}
}

namespace UE::ProvenanceC2PA::EngineVersionChangedAction
{
bool AddEngineVersionChangedAction(
	C2paFFI::FC2paBuilder& InBuilder, const FEngineIdentity& InPreviousEngine, const FEngineIdentitySettings& InEngineIdentitySettings)
{
	const FString ActionJson = EngineVersionChangedActionDetail::MakeActionJson(InPreviousEngine, InEngineIdentitySettings);
	return ActionUtils::AddAction(InBuilder, ActionJson, TEXT("that the engine build changed"));
}

TOptional<FEngineIdentity> ReadPreviousEngine(const FJsonObject& InAction)
{
	const TSharedPtr<FJsonObject>* Parameters = nullptr;
	const TSharedPtr<FJsonObject>* Previous = nullptr;
	if (!InAction.TryGetObjectField(TEXT("parameters"), Parameters)
		|| !(*Parameters)->TryGetObjectField(Keys::Unreal::CustomData::DataParameter, Previous))
	{
		return {};
	}

	return EngineIdentityAssertion::ReadEngineObject(**Previous);
}
}

#endif // WITH_C2PA
