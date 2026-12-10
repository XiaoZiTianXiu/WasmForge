// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/Iris/ReplicationSystem/NetRootObjectFactory.h"

#include "HAL/IConsoleManager.h"

#include "Iris/Config/IrisDynamicConfig.h"
#include "Iris/Core/IrisLog.h"
#include "Iris/Core/IrisLogUtils.h"
#include "Iris/ReplicationSystem/ObjectReplicationBridge.h"
#include "Iris/Serialization/NetBitStreamReader.h"
#include "Iris/Serialization/NetBitStreamWriter.h"
#include "Iris/Serialization/NetSerializationContext.h"
#include "Iris/Serialization/ObjectNetSerializer.h"
#include "Net/Iris/ReplicationSystem/NetRootObjectFactoryConfig.h"

#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NetRootObjectFactory)

namespace UE::Net::Private
{
	static const FName RootObjectFactoryName("RootObjectFactory");

	float DefaultRootObjectNetUpdateFrequency = 30.f;
	static FAutoConsoleVariableRef CVarDefaultRootObjectNetUpdateFrequency(
		TEXT("net.Iris.DefaultRootObjectNetUpdateFrequency"),
		DefaultRootObjectNetUpdateFrequency,
		TEXT("The default net update frequency of objects using the NetRootObjectFactory."));

	static const TCHAR* NetRootObjectFactoryIrisDynamicConfigSection = TEXT("NetRootObjectFactory");
	static const TCHAR* NetRootObjectFactoryIrisDynamicConfigExtensionsArray = TEXT("FactoryExtensionConfigs");
	static FIrisLogOnceTracker RootObjectFactory_DynamicConfigErrorTracker;
}

float UNetRootObjectFactory::GetDefaultNetUpdateFrequency()
{
	return UE::Net::Private::DefaultRootObjectNetUpdateFrequency;
}

FName UNetRootObjectFactory::GetFactoryName()
{
	return UE::Net::Private::RootObjectFactoryName;
}

void UNetRootObjectFactory::OnInit()
{
	Super::OnInit();

	FactoryExtensionInterfaceClass = UNetRootObjectFactoryExtension::StaticClass();

	LoadFactoryConfig();

	UE::Net::FIrisDynamicConfig::OnIrisDynamicConfigChange().AddUObject(this, &UNetRootObjectFactory::OnDynamicConfigChange);
}

void UNetRootObjectFactory::OnDeinit()
{
	UE::Net::FIrisDynamicConfig::OnIrisDynamicConfigChange().RemoveAll(this);

	FactoryExtensionInfos.Empty();
	StaticallyConfiguredFactoryExtensionObjectClasses.Empty();
	DynamicallyConfiguredFactoryExtensionObjectClasses.Empty();
	CachedClassesWithFactoryExtension.Empty();

	Super::OnDeinit();
}

UNetObjectFactory::FInstantiateResult UNetRootObjectFactory::InstantiateReplicatedObjectFromHeader(const FInstantiateContext& Context, const UE::Net::FNetObjectCreationHeader* Header)
{
	using namespace UE::Net;

	const FNetRootObjectCreationHeader* RootObjectHeader = static_cast<const FNetRootObjectCreationHeader*>(Header);

	// For stable objects, find the object via its pathname and bind it
	if (RootObjectHeader->bIsStable)
	{
		UObject* RootObjectPtr = Bridge->ResolveObjectReference(RootObjectHeader->Reference, Context.ResolveContext);

		if (!RootObjectPtr)
		{
			FInstantiateResult InstantiateResult;
			if (UE_LOG_ACTIVE(LogIris, Error))
			{
				const FString RootObjectReferenceStr = Bridge->DescribeObjectReference(RootObjectHeader->Reference, Context.ResolveContext);
				UE_LOGF(LogIris, Error, "%s: Failed to resolve stable reference: %ls . Could not find stable object to bind to.", __FUNCTION__, *RootObjectReferenceStr);
				InstantiateResult.FailureDiagnosticMessage = FString::Printf(TEXT("Stable object not found. Reference: %s"), *RootObjectReferenceStr);
			}
			return InstantiateResult;
		}

		UE_LOGF(LogIris, Verbose, "%s: Found stable object: %ls with Handle: %ls via: %ls", __FUNCTION__, *GetNameSafe(RootObjectPtr), *Context.Handle.ToString(), *Bridge->DescribeObjectReference(RootObjectHeader->Reference, Context.ResolveContext));

		return FInstantiateResult{ .Instance = RootObjectPtr };
	}

	// For preregistered objects, find the object in the list
	if (RootObjectHeader->bIsPreregistered)
	{
		// Nothing useable in the header

		UObject* RegisteredObject = Bridge->GetPreRegisteredObject(Context.Handle);
		if (!RegisteredObject)
		{
			FInstantiateResult InstantiateResult;
			if (UE_LOG_ACTIVE(LogIris, Error))
			{
				UE_LOGF(LogIris, Error, "%s Unable to find pre-registered root object: %ls", __FUNCTION__, *Context.Handle.ToString());
				InstantiateResult.FailureDiagnosticMessage = FString::Printf(TEXT("Pre-registered object not found. Handle %s"), *Context.Handle.ToString());
			}
			return InstantiateResult;
		}

		UE_LOGF(LogIris, Verbose, "%s: Found pre-registered object: %ls with Handle: %ls", __FUNCTION__, *GetNameSafe(RegisteredObject), *Context.Handle.ToString());

		return FInstantiateResult{ .Instance = RegisteredObject };
	}

	// For dynamic objects, spawn them from the template
	
	// Find the template
	UObject* Template = Bridge->ResolveObjectReference(RootObjectHeader->Reference, Context.ResolveContext);
	if (!Template)
	{
		FInstantiateResult InstantiateResult;
		if (UE_LOG_ACTIVE(LogIris, Error))
		{
			const FString TemplateReferenceStr = Bridge->DescribeObjectReference(RootObjectHeader->Reference, Context.ResolveContext);
			UE_LOGF(LogIris, Error, "%s Unable to instantiate root object, failed to resolve template: %ls", __FUNCTION__, *TemplateReferenceStr);
			InstantiateResult.FailureDiagnosticMessage = FString::Printf(TEXT("Dynamic object template not found. TemplateReference: %s"), *TemplateReferenceStr);
		}
		return InstantiateResult;
	}

	UObject* DynamicRootObject = NewObject<UObject>(GetTransientPackageAsObject(), Template->GetClass(), NAME_None, RF_NoFlags, Template);

	FInstantiateResult Result
	{ 
		.Instance = DynamicRootObject,
		.Template = Template, // Force the template to be used as the default init state source. It's possible GetArchetype() will be different then the template
	};

	// Dynamic objects may be destroyed.
	Result.Flags |= EReplicationBridgeCreateNetRefHandleResultFlags::AllowDestroyInstanceFromRemote;

	UE_LOGF(LogIris, Verbose, "%s: Spawned %ls from template: %ls with Handle: %ls", __FUNCTION__, *GetNameSafe(DynamicRootObject), *GetNameSafe(Template), *Context.Handle.ToString());
			
	return Result;
}

void UNetRootObjectFactory::DetachedFromReplication(const FDetachContext& Context, const TOptional<FSubObjectDetachContext>& SubObjectContext)
{
	using namespace UE::Net;

	UE_LOGF(LogIris, Verbose, "%s: %ls | Reason: %ls", __FUNCTION__, *GetNameSafe(Context.DetachedInstance), LexToString(Context.Reason));

	if (!Context.DetachedInstance)
	{
		return;
	}

	if (Context.Reason == EDetachReason::TornOff)
	{
		return;
	}
	
	const bool bIsStable = Context.DetachedInstance->IsNameStableForNetworking();
	const bool bCanBeDestroyed = !bIsStable || Context.Reason == EDetachReason::StaticDestroyed;
	
	if (bCanBeDestroyed)
	{
		Context.DetachedInstance->PreDestroyFromReplication();

		//TODO: Some objects will want to opt-out of being MarkAsGarbage to support verse semantics
		Context.DetachedInstance->MarkAsGarbage();
	}
}

TOptional<UNetObjectFactory::FWorldInfoData> UNetRootObjectFactory::GetWorldInfo(const FWorldInfoContext& Context) const
{
	//TODO: Currently the only way to add support for world infos to a class type is to derive from this factory.
	//		We should offer a faster customization path without forcing users to declare new concrete factories for every class type, for example by adding a new virtual to INetRootObjectFactoryExtension.

	ensureMsgf(false, TEXT("UNetRootObjectFactory::GetWorldInfo does not support object: %s with a world location. Classes that want to support spatial filtering need to implement the function in their own factory."), *GetNameSafe(Context.Instance));
	return NullOpt;
}

void UNetRootObjectFactory::FillRootObjectReplicationParams(const UE::Net::FRootObjectReplicationParamsContext& Context, UE::Net::FRootObjectReplicationParams& OutParams)
{
	using namespace UE::Net;

	INetRootObjectFactoryExtension* FactoryExtension = nullptr;
	bool bSearchLoadedExtensionConfigs = true;

	// If the object itself implements INetRootObjectFactoryExtension we get the replication params from there
	FactoryExtension = static_cast<INetRootObjectFactoryExtension*>(Context.Object->GetInterfaceAddress(FactoryExtensionInterfaceClass));

	// Check if the class or a superclass has configured an interface. We're looking for the closest parent or exact class match.
	if (!FactoryExtension)
	{
		const UClass* ObjectClass = Context.Object->GetClass();
		UE_ASSUME(ObjectClass != nullptr);
		const FTopLevelAssetPath ObjectClassPath = ObjectClass->GetClassPathName();

		// Check cached results
		if (FCachedFactoryExtensionInfo* ExtensionInfo = CachedClassesWithFactoryExtension.Find(ObjectClassPath))
		{
			// We have a perfect match
			bSearchLoadedExtensionConfigs = false;
			FactoryExtension = ExtensionInfo->Interface.GetInterface();
		}

		if (bSearchLoadedExtensionConfigs)
		{
			FCachedFactoryExtensionInfo ExtensionInfoForCache;
			const UClass* ClosestClassMatch = nullptr;
			bool bCacheResult = false;
			for (TArray<FFactoryExtensionInfo>::TIterator It = FactoryExtensionInfos.CreateIterator(); It; ++It)
			{
				FFactoryExtensionInfo& ExtensionInfo = *It;
				if (!ValidateAndUpdateFactoryExtensionInfo(ExtensionInfo))
				{
					// At this point the interface itself should have been found valid but the object class was not previously validated due to not existing at the time. This probably means the provided class path is in fact not a class!
					It.RemoveCurrentSwap();
					continue;
				}

				// We must handle the case where the class isn't known
				if (const UClass* Class = ExtensionInfo.ObjectClass.Get())
				{
					if (ObjectClass->IsChildOf(Class))
					{
						// Is this a better match than what we have?
						if (!ClosestClassMatch || Class->IsChildOf(ClosestClassMatch))
						{
							// Note that we don't cache the extension for the class. If a standalone class was used to implement the interface in order to save memory for vtables we should try to minimize the runtime memory footprint too.
							ClosestClassMatch = Class;
							FactoryExtension = ExtensionInfo.Interface.GetInterface();
							bCacheResult = ExtensionInfo.bCacheSubclasses;
							if (ExtensionInfo.bCacheSubclasses)
							{
								ExtensionInfoForCache.ObjectClassPath = Class->GetClassPathName();
								ExtensionInfoForCache.Interface = ExtensionInfo.Interface;
							}
						}
					}
				}
			}

			// If bCacheResult is set it means we found an interface we can use and that we should cache.
			if (bCacheResult)
			{
				// We're assuming this result is the best result. Any other case is likely the cause of missing module dependencies or bad load/unload order. We can't detect such issues.
				CachedClassesWithFactoryExtension.Emplace(ObjectClassPath, MoveTemp(ExtensionInfoForCache));
			}
		}
	}

	if (FactoryExtension)
	{
		FactoryExtension->FillRootObjectReplicationParams(Context, OutParams);
		return;
	}

	// It should suffice to ensure once. A single replicated instance of this class would ensure and assuming any testing whatsoever was performed the ensure should have triggered then rather than being hit in a live environment for the first time.
	ensureMsgf(false, TEXT("Class %s doesn't have an INetRootObjectFactoryExtension associated with it."), ToCStr(Context.Object->GetClass()->GetName()));

	// Use our factory defaults when they differ from FRootObjectReplicationParams defaults.
	OutParams.PollFrequency = UE::Net::Private::DefaultRootObjectNetUpdateFrequency;
}

TUniquePtr<UE::Net::FNetObjectCreationHeader> UNetRootObjectFactory::CreateAndFillHeader(UE::Net::FNetRefHandle Handle)
{
	using namespace UE::Net;

	UObject* RootObjectPtr = Bridge->GetReplicatedObject(Handle);

	if (!RootObjectPtr)
	{
		UE_LOGF(LogIris, Error, "%s: no instance associated with handle: %ls", __FUNCTION__, *Handle.ToString());
		return nullptr;
	}

	TUniquePtr<FNetRootObjectCreationHeader> RootObjectHeader(new FNetRootObjectCreationHeader);

	const bool bSuccess = FillHeader(RootObjectHeader.Get(), Handle, RootObjectPtr);

	if (!bSuccess)
	{
		return nullptr;
	}
	
	return RootObjectHeader;
}

bool UNetRootObjectFactory::FillHeader(UE::Net::FNetRootObjectCreationHeader* RootObjectHeader, UE::Net::FNetRefHandle Handle, const UObject* RootObjectPtr)
{
	using namespace UE::Net;

	const FNetObjectReference RootObjectReference = Bridge->GetOrCreateObjectReference(RootObjectPtr);

	if (!RootObjectReference.IsValid())
	{
		UE_LOGF(LogIris, Error, "%s: could not create NetReference for %ls (handle: %ls)", __FUNCTION__, *GetNameSafe(RootObjectPtr), *Handle.ToString());
		return false;
	}

	// Stable object
	if (Handle.IsStatic() || RootObjectPtr->IsNameStableForNetworking())
	{
		RootObjectHeader->bIsStable = true;
		RootObjectHeader->Reference = RootObjectReference;

		return true;
	}

	// Preregistered object
	if (Bridge->IsNetRefHandlePreRegistered(Handle))
	{
		RootObjectHeader->bIsPreregistered = true;

		return true;
	}

	// Dynamic object
	const UObject* Archetype = RootObjectPtr->GetArchetype();
	checkf(Archetype, TEXT("No archetype found for: %s"), *GetNameSafe(RootObjectPtr));
	checkf(Archetype->NeedsLoadForClient(), TEXT("Archetype: %s of object: %s will not exist on the client"), *GetNameSafe(Archetype), *GetNameSafe(RootObjectPtr));
		
	const FNetObjectReference ArchetypeReference = Bridge->GetOrCreateObjectReference(Archetype);
	if (!ArchetypeReference.IsValid())
	{
		UE_LOGF(LogIris, Error, "%s: could not create NetReference for archetype: %ls", __FUNCTION__, *GetNameSafe(Archetype));
		return false;
	}

	RootObjectHeader->Reference = ArchetypeReference;
	
	return true;
}

TUniquePtr<UE::Net::FNetObjectCreationHeader> UNetRootObjectFactory::CreateAndDeserializeHeader(const UE::Net::FCreationHeaderContext& Context)
{
	using namespace UE::Net;

	TUniquePtr<FNetRootObjectCreationHeader> RootObjectHeader(new FNetRootObjectCreationHeader);
	const bool bSuccess = RootObjectHeader->Deserialize(Context);

	if (!bSuccess)
	{
		return nullptr;
	}
	
	return RootObjectHeader;
}

bool UNetRootObjectFactory::SerializeHeader(const UE::Net::FCreationHeaderContext& Context, const UE::Net::FNetObjectCreationHeader* Header)
{
	using namespace UE::Net;

	const FNetRootObjectCreationHeader* RootObjectHeader = static_cast<const FNetRootObjectCreationHeader*>(Header);
	return RootObjectHeader->Serialize(Context);
}

void UNetRootObjectFactory::LoadFactoryConfig()
{
	LoadFactoryConfig(GetDefault<UNetRootObjectFactoryConfig>());
	ReloadDynamicFactoryConfig();
}

void UNetRootObjectFactory::LoadFactoryConfig(const UNetRootObjectFactoryConfig* Config)
{
	ensure(FactoryExtensionInfos.IsEmpty());

	// Load factory extensions from UNetRootObjectFactoryConfig
	for (const FNetRootObjectFactoryExtensionConfig& ExtensionConfig : Config->GetFactoryExtensionConfigs())
	{
		FFactoryExtensionInfo FactoryExtensionInfo;
		FactoryExtensionInfo.ObjectClassPath = FSoftObjectPath(ExtensionConfig.ObjectClassName);
		FactoryExtensionInfo.InterfacePath = FTopLevelAssetPath(ExtensionConfig.InterfaceClassName);
		FactoryExtensionInfo.bCacheSubclasses = ExtensionConfig.bCacheSubclasses;

		if (ValidateAndUpdateFactoryExtensionInfo(FactoryExtensionInfo))
		{
			StaticallyConfiguredFactoryExtensionObjectClasses.Add(FactoryExtensionInfo.ObjectClassPath.GetUniqueID().GetAssetPath());
			FactoryExtensionInfos.Add(MoveTemp(FactoryExtensionInfo));
		}
	}
}

void UNetRootObjectFactory::ReloadDynamicFactoryConfig()
{
	using namespace UE::Net;

	// Reconfigure factory extensions. We support adding new config entries via dynamic config, but not modifying the static configuration.
	TArray<FString> FactoryExtensionLines;
	FactoryExtensionLines.Reserve(DynamicallyConfiguredFactoryExtensionObjectClasses.Num());
	FIrisDynamicConfig::GetArray(Private::NetRootObjectFactoryIrisDynamicConfigSection, Private::NetRootObjectFactoryIrisDynamicConfigExtensionsArray, FactoryExtensionLines);
	
	TArray<FFactoryExtensionInfo> NewFactoryExtensions;
	TSet<FTopLevelAssetPath> NewOrExistingFactoryExtensionObjectClasses;

	if (!FactoryExtensionLines.IsEmpty())
	{
		NewFactoryExtensions.Reserve(FactoryExtensionLines.Num());

		auto UnusedStructNameProvider = []{return FString();};

		const UScriptStruct* ExtensionConfigStruct = FNetRootObjectFactoryExtensionConfig::StaticStruct();
		for (const FString& FactoryExtensionLine : FactoryExtensionLines)
		{
			constexpr int32 PortFlags = 0;
			FNetRootObjectFactoryExtensionConfig ExtensionConfig;
			if (ExtensionConfigStruct->ImportText(*FactoryExtensionLine, &ExtensionConfig, static_cast<UObject*>(nullptr), PortFlags, static_cast<FOutputDevice*>(nullptr), UnusedStructNameProvider))
			{
				FFactoryExtensionInfo FactoryExtensionInfo;
				FactoryExtensionInfo.ObjectClassPath = FSoftObjectPath(ExtensionConfig.ObjectClassName);
				FTopLevelAssetPath ObjectClassPath = FactoryExtensionInfo.ObjectClassPath.GetUniqueID().GetAssetPath();
				// Ignore classes already covered by the static config
				if (StaticallyConfiguredFactoryExtensionObjectClasses.Find(ObjectClassPath))
				{
					if (UE_LOG_ACTIVE(LogIris, Error))
					{
						UE_CLOGF(Private::RootObjectFactory_DynamicConfigErrorTracker.ShouldLog(GetTypeHash(ObjectClassPath)), LogIris, Error, "Ignoring user supplied dynamic config entry that clashes with entry loaded from UNetRootObjectFactoryConfig. \"%ls\"", *FactoryExtensionLine);
					}
					continue;
				}

				// Ignore classes already covered by the dynamic config. We don't support configuring the same object class from multiple config sources so we're going to assume the config for the object class is intact.
				if (DynamicallyConfiguredFactoryExtensionObjectClasses.Find(ObjectClassPath))
				{
					NewOrExistingFactoryExtensionObjectClasses.Add(ObjectClassPath);
					continue;
				}

				// This is a new config entry.
				FactoryExtensionInfo.InterfacePath = FTopLevelAssetPath(ExtensionConfig.InterfaceClassName);
				FactoryExtensionInfo.bCacheSubclasses = ExtensionConfig.bCacheSubclasses;
				FactoryExtensionInfo.bIsDynamicallyConfigured = true;

				if (ValidateAndUpdateFactoryExtensionInfo(FactoryExtensionInfo))
				{
					NewOrExistingFactoryExtensionObjectClasses.Add(ObjectClassPath);
					NewFactoryExtensions.Add(MoveTemp(FactoryExtensionInfo));
				}
			}
			else
			{
				if (UE_LOG_ACTIVE(LogIris, Error))
				{
					UE_CLOGF(Private::RootObjectFactory_DynamicConfigErrorTracker.ShouldLog(GetTypeHash(FactoryExtensionLine)), LogIris, Error, "User supplied dynamic config entry could not be parsed as a FNetRootObjectFactoryExtensionConfig: \"%ls\"", *FactoryExtensionLine);
				}
			}
		}
	}

	// Modify the factory extensions based on which object classes are still configured
	if (!(DynamicallyConfiguredFactoryExtensionObjectClasses.IsEmpty() && NewOrExistingFactoryExtensionObjectClasses.IsEmpty()))
	{
		// Remove unloaded factory extensions
		{
			const TSet<FTopLevelAssetPath> ObjectClassesToRemove = DynamicallyConfiguredFactoryExtensionObjectClasses.Difference(NewOrExistingFactoryExtensionObjectClasses);
			for (const FTopLevelAssetPath& ObjectClass : ObjectClassesToRemove)
			{
				RemoveDynamicConfigFactoryExtensionInfo(ObjectClass);
			}
		}

		// Add new factory extensions
		{
			FactoryExtensionInfos.Append(NewFactoryExtensions);
		}

		// Update set of dynamically configured factory extension object classes
		DynamicallyConfiguredFactoryExtensionObjectClasses = MoveTemp(NewOrExistingFactoryExtensionObjectClasses);
	}
}

// This function is trying to deal with factory extensions in dynamically loaded and unloaded modules. Classes are allowed to be unloaded without giving us prior notice, but the extension interface configs requires being unloaded by FIrisDynamicConfig or never becoming invalid.
bool UNetRootObjectFactory::ValidateAndUpdateFactoryExtensionInfo(UNetRootObjectFactory::FFactoryExtensionInfo& OutExtensionInfo)
{
	using namespace UE::Net;

	if (!OutExtensionInfo.ObjectClass.IsValid())
	{
		if (!OutExtensionInfo.ObjectClassPath.IsValid())
		{
			if (UE_LOG_ACTIVE(LogIris, Error))
			{
				UE_CLOGF(Private::RootObjectFactory_DynamicConfigErrorTracker.ShouldLog(GetTypeHash(OutExtensionInfo.ObjectClassPath.ToString())), LogIris, Error, "Ignoring NetRootObjectFactoryExtension config entry for invalid class path %ls.", ToCStr(OutExtensionInfo.ObjectClassPath.ToString()));
			}
			return false;
		}

		if (const UObject* ObjectClass = OutExtensionInfo.ObjectClassPath.Get())
		{
			if (const UClass* Class = Cast<UClass>(ObjectClass))
			{
				OutExtensionInfo.ObjectClass = Class;
			}
			else
			{
				if (UE_LOG_ACTIVE(LogIris, Error))
				{
					UE_CLOGF(Private::RootObjectFactory_DynamicConfigErrorTracker.ShouldLog(GetTypeHash(OutExtensionInfo.ObjectClassPath.ToString())), LogIris, Error, "Object %ls is not a class. Ignoring this NetRootObjectFactoryExtension config entry for class path %ls.", ToCStr(ObjectClass->GetFName().ToString()), ToCStr(OutExtensionInfo.ObjectClassPath.ToString()));
				}
				return false;
			}
		}
	}

	if (!OutExtensionInfo.InterfaceObject.IsValid())
	{
		if (const UClass* InterfaceClass = Cast<UClass>(StaticFindObject(UClass::StaticClass(), OutExtensionInfo.InterfacePath)))
		{
			// Validate that the class actually implements the desired interface
			if (InterfaceClass->ImplementsInterface(FactoryExtensionInterfaceClass))
			{
				UObject* InterfaceObject = NewObject<UObject>(GetTransientPackageAsObject(), InterfaceClass);
				OutExtensionInfo.InterfaceObject = TStrongObjectPtr<UObject>(InterfaceObject);
				OutExtensionInfo.Interface = InterfaceObject;
				return true;
			}
			else
			{
				if (UE_LOG_ACTIVE(LogIris, Error))
				{
					UE_CLOGF(Private::RootObjectFactory_DynamicConfigErrorTracker.ShouldLog(GetTypeHash(InterfaceClass->GetClassPathName())), LogIris, Error, "Interface class %ls for object class %ls does not implement INetRootObjectFactoryExtension. Ignoring this FactoryExtension config entry.", ToCStr(OutExtensionInfo.InterfacePath.ToString()), ToCStr(OutExtensionInfo.ObjectClassPath.ToString()));
				}
				return false;
			}
		}
		else
		{
			if (UE_LOG_ACTIVE(LogIris, Error))
			{
				UE_CLOGF(Private::RootObjectFactory_DynamicConfigErrorTracker.ShouldLog(GetTypeHash(OutExtensionInfo.InterfacePath.ToString())), LogIris, Error, "Interface class %ls for object class %ls could not be found. Ignoring this FactoryExtension config entry.", ToCStr(OutExtensionInfo.InterfacePath.ToString()), ToCStr(OutExtensionInfo.ObjectClassPath.ToString()));
			}
			return false;
		}
	}

	// At this point the interface is valid and the object class has not been found to be invalid but we may not have had the ability to validate it yet.
	return true;
}

void UNetRootObjectFactory::RemoveDynamicConfigFactoryExtensionInfo(const FTopLevelAssetPath& ObjectClassPath)
{
	for (TArray<FFactoryExtensionInfo>::TIterator ExtensionIt = FactoryExtensionInfos.CreateIterator(); ExtensionIt; ++ExtensionIt)
	{
		const FFactoryExtensionInfo& ExtensionInfo = *ExtensionIt;
		if (!ExtensionInfo.bIsDynamicallyConfigured)
		{
			continue;
		}

		if (ExtensionInfo.ObjectClassPath.GetUniqueID().GetAssetPath() != ObjectClassPath)
		{
			continue;
		}

		// Remove cached info for subclasses
		if (ExtensionInfo.bCacheSubclasses)
		{
			for (TMap<FTopLevelAssetPath, FCachedFactoryExtensionInfo>::TIterator SubclassIt = CachedClassesWithFactoryExtension.CreateIterator(); SubclassIt; ++SubclassIt)
			{
				if (SubclassIt->Value.ObjectClassPath == ObjectClassPath)
				{
					SubclassIt.RemoveCurrent();
				}
			}
		}

		ExtensionIt.RemoveCurrentSwap();
		break;
	}
}

void UNetRootObjectFactory::OnDynamicConfigChange(const TSet<FString>& ModifiedSections)
{
	if (ModifiedSections.Find(UE::Net::Private::NetRootObjectFactoryIrisDynamicConfigSection))
	{
		ReloadDynamicFactoryConfig();
	}
}

//------------------------------------------------------------------------
// FNetRootObjectCreationHeader
//------------------------------------------------------------------------

namespace UE::Net
{

FString FNetRootObjectCreationHeader:: ToString() const
{
	return FString::Printf(TEXT("\n\tFNetRootObjectCreationHeader (ProtocolId:0x%x):\n\t"
								"%s\n\t"
								"Reference=%s")
						   , GetProtocolId()
						   , bIsStable ? TEXT("Stable") : (bIsPreregistered ? TEXT("Preregistered") : TEXT("Dynamic"))
						   , *Reference.ToString()
						   );
}

bool FNetRootObjectCreationHeader::Serialize(const UE::Net::FCreationHeaderContext& Context) const
{
	FNetBitStreamWriter* Writer = Context.Serialization.GetBitStreamWriter();
	
	Writer->WriteBool(bIsStable);

	if (bIsStable)
	{
		WriteFullNetObjectReference(Context.Serialization, Reference);
	}
	else
	{
		Writer->WriteBool(bIsPreregistered);

		if (!bIsPreregistered)
		{
			WriteFullNetObjectReference(Context.Serialization, Reference);
		}
	}

	return Writer->IsOverflown() == false;
}

bool FNetRootObjectCreationHeader::Deserialize(const UE::Net::FCreationHeaderContext& Context)
{
	FNetBitStreamReader* Reader = Context.Serialization.GetBitStreamReader();

	bIsStable = Reader->ReadBool();

	if (bIsStable)
	{
		ReadFullNetObjectReference(Context.Serialization, Reference);
	}
	else
	{
		bIsPreregistered = Reader->ReadBool();

		if (!bIsPreregistered)
		{
			ReadFullNetObjectReference(Context.Serialization, Reference);
		}
	}

	return Reader->IsOverflown() == false;
}

} // end namespace UE::Net

