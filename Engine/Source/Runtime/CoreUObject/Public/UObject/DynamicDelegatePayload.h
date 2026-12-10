// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ScriptDelegates.h"

#if UE_USE_DYNAMIC_DELEGATE_PAYLOADS

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/DelegatePayloadSchema.h"
#include "UObject/GCObject.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

class FFieldVariant;
class FProperty;
class UFunction;
class UScriptStruct;

namespace UE::CoreUObject::Private
{
	// A non-template delegate payload that owns a schema (with parameter names) and a UStruct
	// instance containing the payload data.  Created at bind time via the GDelegatePayloadCreateFunc
	// callback and used for serialisation, deserialisation, and ProcessEvent invocation.
	class FDynamicDelegatePropertyPayload
		: public UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>
		, public FGCObject
	{
	public:
		UE_NONCOPYABLE(FDynamicDelegatePropertyPayload);

		[[nodiscard]] COREUOBJECT_API explicit FDynamicDelegatePropertyPayload(UE::Core::Private::FDelegatePayloadSchema&& InSchema, UScriptStruct* InStruct, void* InData);
		COREUOBJECT_API ~FDynamicDelegatePropertyPayload();

		// IDynamicDelegatePayload interface
		COREUOBJECT_API void ProcessEvent(FWeakObjectPtr ObjectPtr, UFunction* Function, void* Parameters) const override;
		COREUOBJECT_API const UE::Core::Private::FDelegatePayloadSchema& GetSchema() const override;

		// FGCObject interface
		COREUOBJECT_API void AddReferencedObjects(FReferenceCollector& Collector) override;
		COREUOBJECT_API FString GetReferencerName() const override;

	private:
		UE::Core::Private::FDelegatePayloadSchema Schema;
		TObjectPtr<UScriptStruct> Struct = nullptr;
		uint8* Data = nullptr;

		friend struct FDelegatePayloadCoreUObjectOps;
	};

	// Creates an FProperty for the given field descriptor.  InOuter is either the owning
	// UScriptStruct (for top-level fields) or a container property (for inner fields).
	COREUOBJECT_API FProperty* CreatePropertyFromFieldDesc(FFieldVariant InOuter, const UE::Core::Private::FDelegatePayloadFieldDesc& Desc);

	// Builds a payload schema describing the non-return parameters of a UFunction signature.
	// Used by FDelegateProperty / FMulticastDelegateProperty serialization to thread the declared
	// signature into payload deserialization for migration.
	COREUOBJECT_API UE::Core::Private::FDelegatePayloadSchema BuildSchemaFromUFunction(const UFunction* Function);

	// Builds a transient UScriptStruct from a payload schema.  Returns nullptr on failure.
	COREUOBJECT_API UScriptStruct* BuildStructFromSchema(const UE::Core::Private::FDelegatePayloadSchema& Schema);
}

// Registers the CoreUObject payload callbacks into Core's function pointer slots.
// Must be called explicitly from FCoreUObjectModule::StartupModule — do not rely on static construction order.
COREUOBJECT_API void RegisterDynamicDelegatePayloadCallbacks();

#endif // UE_USE_DYNAMIC_DELEGATE_PAYLOADS
