// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigHierarchy.h"

#include "AnimationCoreLibrary.h"
#include "Async/TaskGraphInterfaces.h"
#include "ControlRig.h"

#include "Engine/World.h"
#include "Rigs/RigHierarchyElements.h"
#include "Rigs/RigHierarchyController.h"
#include "ModularRigRuleManager.h"
#include "Units/RigUnitContext.h"
#include "Math/ControlRigMathLibrary.h"
#include "Misc/ScopeLock.h"
#include "AutoRTFM.h"
#include "UObject/AnimObjectVersion.h"
#include "ControlRigObjectVersion.h"
#include "ControlRigOverride.h"
#include "IControlRigObjectBinding.h"
#include "ModularRig.h"
#include "Algo/Count.h"
#include "HAL/LowLevelMemTracker.h"
#include "Misc/Compression.h"
#include "Promises/RigPromiseStore.h"
#include "UObject/ICookInfo.h"
#include "RigVMCore/RigVMScriptErrors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigHierarchy)

LLM_DEFINE_TAG(ControlRig);
LLM_DEFINE_TAG(ControlRig_Hierarchy);
LLM_DEFINE_TAG(ControlRig_Hierarchy_Topology);
LLM_DEFINE_TAG(ControlRig_Hierarchy_Elements);
LLM_DEFINE_TAG(ControlRig_Hierarchy_Storage);
LLM_DEFINE_TAG(ControlRig_Hierarchy_Metadata);
LLM_DEFINE_TAG(ControlRig_Hierarchy_Components);
LLM_DEFINE_TAG(ControlRig_PoseAdapter);

DEFINE_LOG_CATEGORY(LogHierarchy);
DEFINE_LOG_CATEGORY(LogControlRigCOW);
// COW trace CVar must live outside #if WITH_EDITOR because COW_TRACE call sites in this .cpp and RigHierarchyTopology.cpp are non-editor runtime code.
TAutoConsoleVariable<int32> CVarControlRigHierarchyCOWTrace(TEXT("ControlRig.Hierarchy.COWTrace"), 0, TEXT("If nonzero, logs topology copy-on-write lifecycle and mutation events to LogControlRigCOW."));

#if WITH_EDITOR
#include "RigVMPythonUtils.h"
#include "RigVMPythonUtilsInternal.h"
#include "RigVMRuntimeAsset.h"
#include "RigVMStringUtils.h"
#include "RigVMModel/RigVMSchema.h"
#include "ScopedTransaction.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/TransactionObjectEvent.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Algo/Transform.h"
#include "Algo/Sort.h"

static FCriticalSection GRigHierarchyStackTraceMutex;
static char GRigHierarchyStackTrace[65536];
static void RigHierarchyCaptureCallStack(FString& OutCallstack, uint32 NumCallsToIgnore)
{
	UE::TScopeLock ScopeLock(GRigHierarchyStackTraceMutex);
	GRigHierarchyStackTrace[0] = 0;
	FPlatformStackWalk::StackWalkAndDump(GRigHierarchyStackTrace, 65535, 1 + NumCallsToIgnore);
	OutCallstack = ANSI_TO_TCHAR(GRigHierarchyStackTrace);
}

// CVar to record all transform changes 
static TAutoConsoleVariable<int32> CVarControlRigHierarchyTraceAlways(TEXT("ControlRig.Hierarchy.TraceAlways"), 0, TEXT("if nonzero we will record all transform changes."));
static TAutoConsoleVariable<int32> CVarControlRigHierarchyTraceCallstack(TEXT("ControlRig.Hierarchy.TraceCallstack"), 0, TEXT("if nonzero we will record the callstack for any trace entry.\nOnly works if(ControlRig.Hierarchy.TraceEnabled != 0)"));
static TAutoConsoleVariable<int32> CVarControlRigHierarchyTracePrecision(TEXT("ControlRig.Hierarchy.TracePrecision"), 3, TEXT("sets the number digits in a float when tracing hierarchies."));
static TAutoConsoleVariable<int32> CVarControlRigHierarchyTraceOnSpawn(TEXT("ControlRig.Hierarchy.TraceOnSpawn"), 0, TEXT("sets the number of frames to trace when a new hierarchy is spawned"));
TAutoConsoleVariable<bool> CVarControlRigHierarchyEnableRotationOrder(TEXT("ControlRig.Hierarchy.EnableRotationOrder"), true, TEXT("enables the rotation order for controls"));
TAutoConsoleVariable<bool> CVarControlRigHierarchyEnableModules(TEXT("ControlRig.Hierarchy.Modules"), true, TEXT("enables the modular rigging functionality"));
static TAutoConsoleVariable<bool> CVarControlRigHierarchyTreatAvailableSpaceSafe(TEXT("ControlRig.Hierarchy.TreatAvailableSpacesAsSafeForSpaceSwitching"), true, TEXT("Controls will be able to space switch to the list of available spaces, even if the space switch would cause a cycle."));
static TAutoConsoleVariable<bool> CVarControlRigHierarchyAllowToIgnoreCycles(TEXT("ControlRig.Hierarchy.AllowToIgnoreCycles"), true, TEXT("With this option turned on users can ignore cycles by clicking ignore in a modal dialog during the user interaction."));

static int32 sRigHierarchyLastTrace = INDEX_NONE;

// A console command to trace a single frame / single execution for a control rig anim node / control rig component
FAutoConsoleCommandWithWorldAndArgs FCmdControlRigHierarchyTraceFrames
(
	TEXT("ControlRig.Hierarchy.Trace"),
	TEXT("Traces changes in a hierarchy for a provided number of executions (defaults to 1).\nYou can use ControlRig.Hierarchy.TraceCallstack to enable callstack tracing as part of this."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InParams, UWorld* InWorld)
	{
		int32 NumFrames = 1;
		if(InParams.Num() > 0)
		{
			NumFrames = FCString::Atoi(*InParams[0]);
		}
		
		TArray<UObject*> Instances;
		URigHierarchy::StaticClass()->GetDefaultObject()->GetArchetypeInstances(Instances);

		for(UObject* Instance : Instances)
		{
			if (Instance->HasAnyFlags(RF_ClassDefaultObject))
			{
				continue;
			}
			
			// we'll just trace all of them for now
			//if(Instance->GetWorld() == InWorld)
			if(Instance->GetTypedOuter<UControlRig>() != nullptr)
			{
				CastChecked<URigHierarchy>(Instance)->TraceFrames(NumFrames);
			}
		}
	})
);

#endif

////////////////////////////////////////////////////////////////////////////////
// URigHierarchy
////////////////////////////////////////////////////////////////////////////////

#if URIGHIERARCHY_ENSURE_CACHE_VALIDITY
bool URigHierarchy::bEnableValidityCheckbyDefault = true;
#else
bool URigHierarchy::bEnableValidityCheckbyDefault = false;
#endif

const FLazyName URigHierarchy::DefaultParentKeyLabel = TEXT("Parent");
const FLazyName URigHierarchy::WorldSpaceKeyLabel = TEXT("World");

URigHierarchy::URigHierarchy()
: RigHierarchyTopology(MakeShared<FRigHierarchyTopology, RigHierarchyTopologySPMode>())
, bEnableDirtyPropagation(true)
, bRecordCurveChanges(true)
, TransformStackIndex(0)
, bTransactingForTransformChange(false)
, MaxNameLength(GetDefaultMaxNameLength())
, bIsInteracting(false)
, TransformStackIndexAtInteractionStart(0)
, bSuspendNotifications(false)
, bSuspendMetadataNotifications(false)
, bSuspendNameSpaceKeyWarnings(false)
, HierarchyController(nullptr)
, bIsControllerAvailable(true)
, ResetPoseHash(INDEX_NONE)
, bIsCopyingHierarchy(false)
#if WITH_EDITOR
, bPropagatingChange(false)
, bForcePropagation(false)
, TraceFramesLeft(0)
, TraceFramesCaptured(0)
#endif
, bEnableCacheValidityCheck(bEnableValidityCheckbyDefault)
, HierarchyForCacheValidation()
, bUsePreferredEulerAngles(true)
, bAllowNameSpaceWhenSanitizingName(false)
, ExecuteContext(nullptr)
#if WITH_EDITOR
, bRecordInstructionsAtRuntime(true)
#endif
, ElementKeyRedirector(nullptr)
, ElementBeingDestroyed(nullptr)
{
	COW_TRACE("Created topo=0x%p owner=%s", RigHierarchyTopology.Get(), *GetPathName());
	Reset();
#if WITH_EDITOR
	TraceFrames(CVarControlRigHierarchyTraceOnSpawn->GetInt());
#endif
}

void URigHierarchy::BeginDestroy()
{
	// In BeginDestroy (not the destructor) because Empty() touches UObject members that GC may have cleared by destructor time.
	Empty();                       // clears state, fires Notify
	if (RigHierarchyTopology.IsValid())
	{
		RigHierarchyTopology->ReleaseSharedInstance();
	}
	RigHierarchyTopology.Reset();  // drops topology ref
	Super::BeginDestroy();
}

void URigHierarchy::Serialize(FArchive& Ar)
{
	LLM_SCOPE_BYTAG(ControlRig);
	
	Ar.UsingCustomVersion(FAnimObjectVersion::GUID);
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	if (Ar.IsSaving() || Ar.IsObjectReferenceCollector() || Ar.IsCountingMemory())
	{
		Save(Ar);
	}
	else if (Ar.IsLoading())
	{
		Load(Ar);
	}
	else
	{
		// remove due to FPIEFixupSerializer hitting this checkNoEntry();
	}
}

void URigHierarchy::AddReferencedObjects(UObject* InpThis, FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(InpThis, Collector);

	URigHierarchy* pThis = static_cast<URigHierarchy*>(InpThis);
	UE::TScopeLock Lock(pThis->ElementsLock);
	for (FRigBaseElement* Element : pThis->GetElements())
	{
		Collector.AddPropertyReferencesWithStructARO(Element->GetScriptStruct(), Element, pThis);
	}
}

void URigHierarchy::Save(FArchive& Ar)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::Save);
	UE::TScopeLock Lock(ElementsLock);
	UE_RIGVM_ARCHIVETRACE_SCOPE(Ar, FString::Printf(TEXT("URigHierarchy(%s)"), *GetName()));

	Ar.UsingCustomVersion(FAnimObjectVersion::GUID);
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	if(Ar.IsTransacting())
	{
		Ar << TransformStackIndex;
		UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("TransformStackIndex"));
		Ar << bTransactingForTransformChange;
		UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("bTransactingForTransformChange"));
		
		if(bTransactingForTransformChange)
		{
			return;
		}

		TArray<FRigHierarchyKey> SelectedKeys = GetSelectedHierarchyKeys();
		Ar << SelectedKeys;
		UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("SelectedKeys"));
	}

	// EnsureCacheValidity is a WITH_EDITOR-only debug validation; safe to skip during GC reference collection.
	if (!Ar.IsObjectReferenceCollector())
	{
		EnsureCacheValidity();
	}

	// ComputeAllTransforms must always run to ensure dirty state is resolved.
	// Skipping it during reference collection leaves Local/Global pairs simultaneously dirty,
	// which causes ensures in GetControlOffsetTransform and similar callers.
	ComputeAllTransforms();

	FRigHierarchySerializationSettings SerializationSettings(Ar);
	if(SerializationSettings.bIsSerializingToPackage)
	{
		SerializationSettings.bSerializeGlobalTransform = false;
		SerializationSettings.bSerializeCurrentTransform = false;
		SerializationSettings.bUseCompressedArchive = true;
	}
	
	SerializationSettings.Save(Ar);

	FArchive* ArchiveForElements = &Ar;

	TArray<uint8> UncompressedBytes;
	TArray<FName> UniqueNames;
	FRigHierarchyMemoryWriter MemoryWriter(UncompressedBytes, UniqueNames, Ar.IsPersistent());
	if(SerializationSettings.bUseCompressedArchive)
	{
		MemoryWriter.UsingCustomVersion(FAnimObjectVersion::GUID);
		MemoryWriter.UsingCustomVersion(FControlRigObjectVersion::GUID);
		
		ArchiveForElements = &MemoryWriter;
	}

	FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();
	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	FRigHierarchyElementsInfo& ElementsInfo = HierarchyTopology.GetElementsInfo();
	*ArchiveForElements << ElementsInfo;

	// Persist the content hash so post-load GetTopologyHash() is free (no depth-order rewalk).
	// GetTopologyHash() forces a fresh recompute if the lazy cache is stale.
	uint32 ContentHash = HierarchyTopology.GetTopologyHash();
	*ArchiveForElements << ContentHash;

	const FHierarchyElementsArray& Elements = GetElements();

	int32 ElementCount = Elements.Num();
	*ArchiveForElements << ElementCount;

	for(int32 ElementIndex = 0; ElementIndex < ElementCount; ElementIndex++)
	{
		FRigBaseElement* Element = Elements[ElementIndex];

		// store the key
		FRigElementKey Key = Element->GetKey();
		*ArchiveForElements << Key;
	}

	SerializationSettings.SerializationPhase = FRigHierarchySerializationSettings::StaticData;
	for(int32 ElementIndex = 0; ElementIndex < ElementCount; ElementIndex++)
	{
		FRigBaseElement* Element = Elements[ElementIndex];
		Element->Serialize(*ArchiveForElements, this, SerializationSettings);
	}

	SerializationSettings.SerializationPhase = FRigHierarchySerializationSettings::InterElementData;
	for(int32 ElementIndex = 0; ElementIndex < ElementCount; ElementIndex++)
	{
		FRigBaseElement* Element = Elements[ElementIndex];
		Element->Serialize(*ArchiveForElements, this, SerializationSettings);
	}

	*ArchiveForElements << PreviousHierarchyNameMap;
	*ArchiveForElements << PreviousHierarchyParentMap;

	{
		TMap<FRigElementKey, FMetadataStorage> ElementMetadataToSave;

		const FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
		for (const FRigBaseElement* Element: GetElements())
		{
			const int32 MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[Element->Index];
			if (ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
			{
				ElementMetadataToSave.Add(Element->Key, ElementMetadataStorage[MetadataStorageIndex]);
			}
		}
		
		*ArchiveForElements << ElementMetadataToSave;
	}

	FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();

	// save all components
	int32 NumComponents = 0;
	for(FInstancedStruct& InstancedStruct : ElementComponents)
	{
		if(InstancedStruct.IsValid())
		{
			NumComponents++;
		}
	}
	*ArchiveForElements << NumComponents;
	if(NumComponents > 0)
	{
		TArray<const UScriptStruct*> ComponentScriptStructs;
		for(FInstancedStruct& InstancedStruct : ElementComponents)
		{
			if(InstancedStruct.IsValid())
			{
				FRigBaseComponent* Component = InstancedStruct.GetMutablePtr<FRigBaseComponent>();
				UScriptStruct* ScriptStruct = Component->GetScriptStruct();
				ComponentScriptStructs.AddUnique(ScriptStruct);

				// if the reference collector is running also provide the script struct itself.
				// this makes sure that dependency plugins will be loaded and understood as a dependency
				// of this asset.
				if(Ar.IsObjectReferenceCollector())
				{
					Ar << ScriptStruct;
				}
			}
		}

		TArray<FString> ScriptStructNames;
		ScriptStructNames.Reserve(ComponentScriptStructs.Num());
		for(const UScriptStruct* ScriptStruct : ComponentScriptStructs)
		{
			ScriptStructNames.Add(ScriptStruct->GetStructCPPName());
		}
		*ArchiveForElements << ScriptStructNames;
		
		for(FInstancedStruct& InstancedStruct : ElementComponents)
		{
			if(InstancedStruct.IsValid())
			{
				FRigBaseComponent* Component = InstancedStruct.GetMutablePtr<FRigBaseComponent>();
				const UScriptStruct* ScriptStruct = Component->GetScriptStruct();
				
				int32 IndexOfScriptStruct = ComponentScriptStructs.Find(ScriptStruct);
				check(ComponentScriptStructs.IsValidIndex(IndexOfScriptStruct));
				*ArchiveForElements << IndexOfScriptStruct;

				// we store the archive position after the component. we do this so we can recover from
				// loading content which cannot resolve the component's script struct.
				int64 ArchivePositionBeforeComponent = ArchiveForElements->GetArchiveState().Tell();
				int64 ArchivePositionAfterComponent = 0; // now known yet
				*ArchiveForElements << ArchivePositionAfterComponent;

				// serialize the component and take note of the pos of the archive
				Component->Serialize(*ArchiveForElements);
				ArchivePositionAfterComponent = ArchiveForElements->GetArchiveState().Tell();

				// save this again so we can skip during load
				ArchiveForElements->Seek(ArchivePositionBeforeComponent);
				*ArchiveForElements << ArchivePositionAfterComponent;
				ArchiveForElements->Seek(ArchivePositionAfterComponent);
			}
		}
	}

	if(SerializationSettings.bUseCompressedArchive)
	{
		// It is possible for compression to actually increase the size of the data, so we over allocate here to handle that.
		int32 UncompressedSize = UncompressedBytes.Num();
		int32 CompressedSize = FCompression::CompressMemoryBound(NAME_Oodle, UncompressedSize);

		TArray<uint8> CompressedBytes;
		CompressedBytes.SetNumUninitialized(CompressedSize);

		bool bStoreCompressedBytes = FCompression::CompressMemory(NAME_Oodle, CompressedBytes.GetData(), CompressedSize, UncompressedBytes.GetData(), UncompressedBytes.Num(), COMPRESS_BiasMemory);
		if(bStoreCompressedBytes)
		{
			if(CompressedSize < UncompressedSize)
			{
				CompressedBytes.SetNum(CompressedSize);
			}
			else
			{
				bStoreCompressedBytes = false;
			}
		}

		Ar << UniqueNames;
		Ar << UncompressedSize;
		Ar << bStoreCompressedBytes;
		if(bStoreCompressedBytes)
		{
			Ar << CompressedBytes;
		}
		else
		{
			Ar << UncompressedBytes;
		}
		UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("CompressedElements"));
	}
}

void URigHierarchy::Load(FArchive& Ar)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::Load);
	UE::TScopeLock Lock(ElementsLock);
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);

	// unlink any existing pose adapter
	UnlinkPoseAdapter();

	TArray<FRigHierarchyKey> SelectedKeys;
	if(Ar.IsTransacting())
	{
		bool bOnlySerializedTransformStackIndex = false;
		Ar << TransformStackIndex;
		Ar << bOnlySerializedTransformStackIndex;
		
		if(bOnlySerializedTransformStackIndex)
		{
			return;
		}

		Ar << SelectedKeys;
	}

	// If a controller is found where the outer is this hierarchy, make sure it is configured correctly
#if UE_WITH_REMOTE_OBJECT_HANDLE
	if (!Ar.IsMigratingRemoteObjects())
#endif
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::Load_FindController);
		TArray<UObject*> ChildObjects;
		GetObjectsWithOuter(this, ChildObjects, EGetObjectsFlags::None);
		ChildObjects = ChildObjects.FilterByPredicate([](UObject* Object)
			{ return Object->IsA<URigHierarchyController>();});
		if (!ChildObjects.IsEmpty())
		{
			ensure(ChildObjects.Num() == 1); // there should only be one controller
			bIsControllerAvailable = true;
			HierarchyController = Cast<URigHierarchyController>(ChildObjects[0]);
			HierarchyController->SetHierarchy(this);
		}
	}
	
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::Load_Reset);
		ResetState_Impl(true);
	}

	FRigHierarchySerializationSettings SerializationSettings(Ar);
	if(Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyCompactTransformSerialization)
	{
		SerializationSettings.Load(Ar);
	}
	else if(Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyCompressElements)
	{
		Ar << SerializationSettings.bUseCompressedArchive;
	}
	SerializationSettings.SerializationPhase = FRigHierarchySerializationSettings::StaticData;

	FArchive* ArchiveForElements = &Ar;

	TUniquePtr<FRigHierarchyMemoryReader> MemoryReader;
	TArray<uint8> UncompressedBytes;
	TArray<uint8> CompressedBytes;
	TArray<FName> UniqueNames;
	if(SerializationSettings.bUseCompressedArchive)
	{
		// this block is not going to be entered if we are in an older asset
		// ( < FControlRigObjectVersion::RigHierarchyCompressElements ) since
		// bUseCompressedArchive can only be true in that case.
		Ar << UniqueNames;
		
		int32 UncompressedSize = 0;
		Ar << UncompressedSize;

		bool bStoreCompressedBytes = false;
		Ar << bStoreCompressedBytes;

		Ar << CompressedBytes;

		if(bStoreCompressedBytes)
		{
			UncompressedBytes.SetNumUninitialized(UncompressedSize);

			bool bSuccess = FCompression::UncompressMemory(NAME_Oodle, UncompressedBytes.GetData(), UncompressedSize, CompressedBytes.GetData(), CompressedBytes.Num());
			verify(bSuccess);
		}

		MemoryReader = MakeUnique<FRigHierarchyMemoryReader>(bStoreCompressedBytes ? UncompressedBytes : CompressedBytes, UniqueNames, Ar.IsPersistent());
		ArchiveForElements = MemoryReader.Get();
		
		// force to use the versions from within the main archive
		ArchiveForElements->SetCustomVersions(Ar.GetCustomVersions());
	}

	FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();
	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	FRigHierarchyElementsInfo ElementsInfo;

	uint32 LoadedContentHash = 0;
	bool bHasLoadedContentHash = false;
	if (ArchiveForElements->CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyTopology)
	{
		*ArchiveForElements << ElementsInfo;
		*ArchiveForElements << LoadedContentHash;
		bHasLoadedContentHash = true;
	}

	{
		TGuardValue<bool> SuspendNotifGuard(GetSuspendNotificationsFlag(), true);
		HierarchyTopology.Initialize(ElementsInfo);
		HierarchyStorage.Initialize(ElementsInfo);
	}

	int32 ElementCount = 0;
	*ArchiveForElements << ElementCount;

	PoseVersionPerElement.Reset();

	int32 NumTransforms = 0;
	int32 NumDirtyStates = 0;
	int32 NumCurves = 0;

	GetElementIndexLookupMutable().Reserve(ElementCount);

	FHierarchyElementsArray& Elements = GetElementsMutable();

	const bool bAllocateStoragePerElement = ArchiveForElements->CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::RigHierarchyIndirectElementStorage;

	for(int32 ElementIndex = 0; ElementIndex < ElementCount; ElementIndex++)
	{
		FRigElementKey Key;
		*ArchiveForElements << Key;

		FRigBaseElement* Element = HierarchyTopology.AllocateElement(Key.Type, Key.Name);
		check(Element);

		const int32 NewElementIndex = HierarchyTopology.AddElement(Element, FRigElementKey());

		if(bAllocateStoragePerElement)
		{
			AllocateDefaultElementStorage(Element, false);
			Element->Load(*ArchiveForElements, this, SerializationSettings);
		}
		else
		{
			NumTransforms += Element->GetNumTransforms();
			NumDirtyStates += Element->GetNumTransforms();
			NumCurves += Element->GetNumCurves();
		}
	}

	if(!bAllocateStoragePerElement) // if we can allocate the storage as one big buffer...
	{
		FRigHierarchyStorage::FTransformsStorage& ElementTransforms = GetElementTransforms();
		FRigHierarchyStorage::FTransformsDirtyStateStorage& ElementDirtyStates = GetElementDirtyStates();
		FRigHierarchyStorage::FCurvesStorage& ElementCurves = GetElementCurves();
		FRigHierarchyStorage::FCurvesValueSetStorage& ElementCurvesValueSet = GetElementCurvesValueSetStorage();

		ElementTransforms.Reserve(NumTransforms);
		ElementDirtyStates.Reserve(NumDirtyStates);
		ElementCurves.Reserve(NumCurves);
		ElementCurvesValueSet.Reserve(NumCurves);

		ElementTransforms.AllocateDefaulted(NumTransforms);
		ElementDirtyStates.AllocateDefaulted(NumDirtyStates);
		// CurveStorage and CurvesValueSetStorage are a parallel SOA pair. Both are freshly
		// reset by HierarchyStorage.Initialize() above -- both must allocate the same count.
		ElementCurves.AllocateDefaulted(NumCurves);
		ElementCurvesValueSet.AllocateDefaulted(NumCurves);
		checkf(ElementCurves.Num() == ElementCurvesValueSet.Num(),
			TEXT("CurveStorage and CurvesValueSetStorage size mismatch (%d vs %d). "
			     "Both pools must be allocated in lockstep from freshly initialized storage."),
			ElementCurves.Num(), ElementCurvesValueSet.Num());

		int32 UsedCurveIndex = 0;

		TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::Load_ElementStorageAndData);
		const FRigHierarchyElementsInfo& CurrentElementsInfo = HierarchyTopology.GetElementsInfo();
		for(int32 ElementIndex = 0; ElementIndex < ElementCount; ElementIndex++)
		{
			FRigBaseElement* Element = Elements[ElementIndex];
			
			if (FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Element))
			{
				const ERigElementType ElementType = TransformElement->GetType();
				const int32 ElementSubIndex = TransformElement->GetSubIndex();

				// Assign the canonical transform index to each transform type, so we don't have to sort if no elements are added in the construction event
				// It uses the current Topology ElementsInfo, as it contains the required information to calculate the correct index
				TStaticArray<int32, ERigTransformType::NumTransformTypes> PoseIndices;
				for (int32 TypeIndex = 0; TypeIndex < ERigTransformType::NumTransformTypes; ++TypeIndex)
				{
					PoseIndices[TypeIndex] = CurrentElementsInfo.GetTransformIndex(ElementType, ElementSubIndex,
						ERigTransformStorageType::Pose, static_cast<ERigTransformType::Type>(TypeIndex));
				}
				TransformElement->PoseStorage.SetIndices(PoseIndices);
				TransformElement->PoseDirtyState.SetIndices(PoseIndices);

				if (FRigControlElement* ControlElement = Cast<FRigControlElement>(TransformElement))
				{
					TStaticArray<int32, ERigTransformType::NumTransformTypes> OffsetIndices;
					for (int32 TypeIndex = 0; TypeIndex < ERigTransformType::NumTransformTypes; ++TypeIndex)
					{
						OffsetIndices[TypeIndex] = CurrentElementsInfo.GetTransformIndex(ElementType, ElementSubIndex,
							ERigTransformStorageType::Offset, static_cast<ERigTransformType::Type>(TypeIndex));
					}
					ControlElement->OffsetStorage.SetIndices(OffsetIndices);
					ControlElement->OffsetDirtyState.SetIndices(OffsetIndices);

					TStaticArray<int32, ERigTransformType::NumTransformTypes> ShapeIndices;
					for (int32 TypeIndex = 0; TypeIndex < ERigTransformType::NumTransformTypes; ++TypeIndex)
					{
						ShapeIndices[TypeIndex] = CurrentElementsInfo.GetTransformIndex(ElementType, ElementSubIndex,
							ERigTransformStorageType::Shape, static_cast<ERigTransformType::Type>(TypeIndex));
					}
					ControlElement->ShapeStorage.SetIndices(ShapeIndices);
					ControlElement->ShapeDirtyState.SetIndices(ShapeIndices);
				}
			}
			else if (FRigCurveElement* CurveElement = Cast<FRigCurveElement>(Element))
			{
				CurveElement->StorageIndex = UsedCurveIndex++;
			}

			Element->AllocateStorage(HierarchyTopology, HierarchyStorage);

			Element->Load(*ArchiveForElements, this, SerializationSettings);
		}
	}

	SerializationSettings.SerializationPhase = FRigHierarchySerializationSettings::InterElementData;
	for(int32 ElementIndex = 0; ElementIndex < ElementCount; ElementIndex++)
	{
		FRigBaseElement* Element = Elements[ElementIndex];
		Element->Load(*ArchiveForElements, this, SerializationSettings);
	}

	for(int32 ElementIndex = 0; ElementIndex < ElementCount; ElementIndex++)
	{
		if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Elements[ElementIndex]))
		{
			FRigBaseElementParentArray CurrentParents = GetParents(TransformElement, false);
			for (FRigBaseElement* CurrentParent : CurrentParents)
			{
				if(FRigTransformElement* TransformParent = Cast<FRigTransformElement>(CurrentParent))
				{
					// Catches a self-parent record planted in serialized asset data -- bypasses
					// AddParent and FRigHierarchyTopology::AddElementToDirty (both guard this).
					// UE_LOGF runs in Test cooks even though ensureMsgf is gated out there.
					if (TransformParent == TransformElement)
					{
						UE_LOGF(LogControlRig, Warning, "URigHierarchy::Load: serialized self-parent record on element %ls in hierarchy %ls -- skipping AddUnique to avoid PropagateDirtyFlags recursion.", *TransformElement->GetKey().ToString(), *GetPathName());
						continue;
					}
					TransformParent->ElementsToDirty.AddUnique(TransformElement);
				}
			}
		}
	}

	if(Ar.IsTransacting())
	{
		for(const FRigHierarchyKey& SelectedKey : SelectedKeys)
		{
			if(SelectedKey.IsElement())
			{
				if(FRigBaseElement* Element = Find<FRigBaseElement>(SelectedKey.GetElement()))
				{
					SetElementSelected(Element, true);
					OrderedSelection.Add(SelectedKey);
				}
			}
			else if(SelectedKey.IsComponent())
			{
				if(FRigBaseComponent* Component = FindComponent(SelectedKey.GetComponent()))
				{
					Component->bSelected = true;
					OrderedSelection.Add(SelectedKey);
				}
			}
		}
	}

	if (ArchiveForElements->CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyStoringPreviousNames)
	{
		if (ArchiveForElements->CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyPreviousNameAndParentMapUsingHierarchyKey)
		{
			*ArchiveForElements << PreviousHierarchyNameMap;
			*ArchiveForElements << PreviousHierarchyParentMap;
		}
		else
		{
			TMap<FRigElementKey, FRigElementKey> PreviousNameMap;
			TMap<FRigElementKey, FRigElementKey> PreviousParentMap;
			*ArchiveForElements << PreviousNameMap;
			*ArchiveForElements << PreviousParentMap;

			PreviousHierarchyNameMap.Reset();
			for(const TPair<FRigElementKey, FRigElementKey>& Pair : PreviousNameMap)
			{
				PreviousHierarchyNameMap.Add(Pair.Key, Pair.Value);
			}

			PreviousHierarchyParentMap.Reset();
			for(const TPair<FRigElementKey, FRigElementKey>& Pair : PreviousParentMap)
			{
				PreviousHierarchyParentMap.Add(Pair.Key, Pair.Value);
			}
		}
	}
	else
	{
		PreviousHierarchyNameMap.Reset();
		PreviousHierarchyParentMap.Reset();
	}

	if (ArchiveForElements->CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyStoresElementMetadata)
	{
		FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
		ElementMetadataStorage.Reset();

		TMap<FRigElementKey, FMetadataStorage> LoadedElementMetadata;
		
		*ArchiveForElements << LoadedElementMetadata;
		for (TPair<FRigElementKey, FMetadataStorage>& Entry: LoadedElementMetadata)
		{
			FRigBaseElement* Element = Find(Entry.Key);
			if (ensure(Element != nullptr))
			{
				const int32 NewStorageIndex = ElementMetadataStorage.Num();
				ElementMetadataStorage.Add(MoveTemp(Entry.Value));
				RigHierarchyStorage.GetElementMetadataIndexLookup()[Element->Index] = NewStorageIndex;
			}
		}
	}

	if (ArchiveForElements->CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyStoresComponents)
	{
		FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();
		TMap<FRigComponentKey, int32>& ComponentIndexLookup = GetComponentIndexLookup();

		ElementComponents.Reset();
		ComponentIndexLookup.Reset();

		int32 NumComponents = 0;
		*ArchiveForElements << NumComponents;

		if(NumComponents > 0)
		{
			ElementComponents.AddZeroed(NumComponents);
			ComponentIndexLookup.Reserve(NumComponents);

			TArray<FString> ScriptStructNames;
			*ArchiveForElements << ScriptStructNames;

			TArray<UScriptStruct*> ComponentScriptStructs;
			ComponentScriptStructs.AddZeroed(ScriptStructNames.Num());

			for(int32 ScriptStructIndex = 0; ScriptStructIndex < ScriptStructNames.Num(); ScriptStructIndex++)
			{
				// this lookup makes sure to avoid loading things syncronously,
				// and it also relies on FindGlobally - which internally uses
				// the core redirects in case the structure has been renamed.
				if(UScriptStruct* ScriptStruct = Cast<UScriptStruct>(RigVMTypeUtils::ObjectFromCPPType(ScriptStructNames[ScriptStructIndex])))
				{
					ComponentScriptStructs[ScriptStructIndex] = ScriptStruct;
				}
			}

			for (int32 ComponentIndex = 0; ComponentIndex < ElementComponents.Num(); ComponentIndex++)
			{
				int32 IndexOfScriptStruct = 0;
				*ArchiveForElements << IndexOfScriptStruct;
				check(ComponentScriptStructs.IsValidIndex(IndexOfScriptStruct));

				// we know the position of the archive so we can skip the data
				// in case we cannot resolve the component
				int64 ArchivePositionAfterComponent = 0;
				*ArchiveForElements << ArchivePositionAfterComponent;

				UScriptStruct* ScriptStruct = ComponentScriptStructs[IndexOfScriptStruct];
				if (ScriptStruct == nullptr)
				{
					ArchiveForElements->Seek(ArchivePositionAfterComponent);
					continue;
				}

				ArchiveForElements->Preload(ScriptStruct);

				FInstancedStruct& InstancedStruct = ElementComponents[ComponentIndex];
				InstancedStruct.InitializeAs(ScriptStruct);
				
				FRigBaseComponent* Component = InstancedStruct.GetMutablePtr<FRigBaseComponent>();
				Component->Serialize(*ArchiveForElements);

				Component->IndexInHierarchy = ComponentIndex;

				FRigBaseElement* Element = Find(Component->GetElementKey());
				if (ensure(Element))
				{
					Component->IndexInElement = GetElementComponentIndices(Element).Add(Component->IndexInHierarchy);

					FRigBaseComponentTopologyData TopologyComponentData(Component->GetKey(), GetTypeHash(Component->GetScriptStruct()), Component->IndexInElement);
					const int32 TopologyComponentIndex = HierarchyTopology.AddComponent(TopologyComponentData);
					check(TopologyComponentIndex == ComponentIndex);

					ComponentIndexLookup.Add(Component->GetKey(), ComponentIndex);
				}
				else
				{
					UE_LOGF(
						LogControlRig,
						Warning,
						"%ls: Can't find an owning element for component '%ls.%ls' - this component will not be loaded.",
						*GetPathName(),
						*Component->GetElementKey().Name.ToString(),
						*Component->GetKey().Name.ToString()
					);
				}
			}
		}
	}

	// set the max name length but respect the length of elements + components
	SetMaxNameLength(GetDefaultMaxNameLength());

	if (IsSortElementStorageNeeded())
	{
		// Old-format assets allocate storage one element at a time (element-major layout).
		// Sort to canonical type-major layout so CommitBoneMappings reads correct storage indices.
		PerformSortElementStorage();
	}

	// Single bump after the deserialization loop populated the hierarchy. Replaces
	// the per-element/per-component bumps that used to fire from inside the inner
	// FRigHierarchyTopology::Add* methods. StampContentHashCache below relies on
	// this final version to mark the loaded hash valid.
	IncrementTopologyVersion();
	IncrementStorageLayoutVersion();

	if (bHasLoadedContentHash)
	{
		// Stamp the lazy cache after all elements and any sort are complete, so
		// TopologyVersion is at its final value and the cache is valid for the loaded topology.
		HierarchyTopology.StampContentHashCache(LoadedContentHash);
	}
}

void URigHierarchy::PostLoad()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::PostLoad);
	UObject::PostLoad();

	LLM_SCOPE_BYTAG(ControlRig);

	CleanupInvalidCaches();

	Notify(ERigHierarchyNotification::HierarchyReset, {});
}

#if WITH_EDITORONLY_DATA
void URigHierarchy::DeclareConstructClasses(TArray<FTopLevelAssetPath>& OutConstructClasses, const UClass* SpecificSubclass)
{
	Super::DeclareConstructClasses(OutConstructClasses, SpecificSubclass);
	OutConstructClasses.Add(FTopLevelAssetPath(URigHierarchyController::StaticClass()));
}
#endif

void URigHierarchy::Reset()
{
	LLM_SCOPE_BYTAG(ControlRig);

	Reset_Impl(true);
}

void URigHierarchy::Empty()
{
	LLM_SCOPE_BYTAG(ControlRig);

	Reset_Impl(true, /*bRecreateEmptyTopology=*/false);
}

void URigHierarchy::Reset(const FRigHierarchyElementsInfo& InElementsInfo)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::Reset);
	UE_LOGF(LogHierarchy, Verbose, "URigHierarchy::Reset -- Elements: %d, Bones: %d, Controls: %d, Curves: %d",
		InElementsInfo.GetNumElements(), InElementsInfo.GetNumBones(),
		InElementsInfo.GetNumControls(), InElementsInfo.GetNumCurves());
	{
		UE::TScopeLock Lock(ElementsLock);

		RigHierarchyStorage.Empty();
		RigHierarchyStorage.Initialize(InElementsInfo);

		if (RigHierarchyTopology.IsValid())
		{
			RigHierarchyTopology->ReleaseSharedInstance();
		}
		RigHierarchyTopology = MakeShared<FRigHierarchyTopology, RigHierarchyTopologySPMode>();
		COW_TRACE("Created topo=0x%p owner=%s", RigHierarchyTopology.Get(), *GetPathName());
		RigHierarchyTopology->Initialize(InElementsInfo);
	}

	Reset_Impl(false);
}

void URigHierarchy::Reset_Impl(bool bResetElements, bool bRecreateEmptyTopology)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::Reset_Impl);
	ResetState_Impl(bResetElements, bRecreateEmptyTopology);

	{
		FGCScopeGuard Guard;
		Notify(ERigHierarchyNotification::HierarchyReset, {});
	}
}

void URigHierarchy::ResetState_Impl(bool bResetElements, bool bRecreateEmptyTopology)
{
	RigHierarchyStorage.GetParentWeightVersion().ResetVersion();
	bEnableDirtyPropagation = true;
	NonUniqueShortNamesCache.Reset();

	if(bResetElements)
	{
		UE::TScopeLock Lock(ElementsLock);

		RigHierarchyStorage.Reset();
		if (!IsTopologyExclusivelyOwned())
		{
			if (bRecreateEmptyTopology)
			{
				if (RigHierarchyTopology.IsValid())
				{
					RigHierarchyTopology->ReleaseSharedInstance();
				}
				RigHierarchyTopology = MakeShared<FRigHierarchyTopology, RigHierarchyTopologySPMode>();
				COW_TRACE("Created topo=0x%p owner=%s", RigHierarchyTopology.Get(), *GetPathName());
			}
			// else: leave the shared topology alone; caller is about to drop our reference (Empty()/BeginDestroy path).
		}
		else
		{
			RigHierarchyTopology->Reset();
		}
		// Reset to sentinel values so IsSortElementStorageNeeded() returns true before the first
		// PostConstruction() of this lifecycle.
		PostConstructionTopologyVersion = TNumericLimits<uint32>::Max();
		PostConstructionStorageLayoutVersion = TNumericLimits<uint32>::Max();
	}

	ResetPoseHash = INDEX_NONE;
	RigHierarchyStorage.GetResetPoseIsFilteredOut().Reset();
	ElementsToRetainLocalTransform.Reset();
	DefaultParentPerElement.Reset();
	OrderedSelection.Reset();
	PoseVersionPerElement.Reset();
	ElementDependencyCache.Reset();

	InvalidateCachedChildren();

	// EnsureCacheValidityImpl only copies storage into the validation hierarchy while the
	// topologies compare equal, so it has to be reset along with this one. Nothing listens
	// to it, so reset its state only: this runs under ElementsLock from Load and CopyHierarchy.
	if(HierarchyForCacheValidation)
	{
		HierarchyForCacheValidation->ResetState_Impl(true);
	}

	SetMaxNameLength(GetDefaultMaxNameLength());
}

#if WITH_EDITOR

void URigHierarchy::ForEachListeningHierarchy(TFunctionRef<void(const FRigHierarchyListener&)> PerListeningHierarchyFunction)
{
	CleanupListeningHierarchies();

	// Snapshot under the lock and iterate the copy: the callback reaches into the listening hierarchies,
	// so holding ListeningHierarchiesLock across it would stop being a leaf lock
	TArray<FRigHierarchyListener> Listeners;
	{
		UE::TScopeLock<FTransactionallySafeCriticalSection> Lock(ListeningHierarchiesLock);
		Listeners = ListeningHierarchies;
	}

	for(const FRigHierarchyListener& Listener : Listeners)
	{
		if (Listener.Hierarchy.IsValid())
		{
			PerListeningHierarchyFunction(Listener);
		}
	}
}

#endif

void URigHierarchy::ResetToDefault()
{
	// Read DefaultHierarchyPtr under the lock, then release before calling CopyHierarchy:
	// CopyHierarchy dispatches HierarchyReset and HierarchyCopied after its own ElementsLock
	// is released, so holding an outer ElementsLock here would recreate the lock-order inversion
	// those deferred notifications were moved to avoid.
	// The raw pointer is safe after the lock release: DefaultHierarchyPtr is either a CDO
	// hierarchy (pinned by its class) or a RuntimeAsset hierarchy held alive by this rig's
	// asset reference -- GC cannot collect it while ResetToDefault runs on a live UControlRig.
	URigHierarchy* DefaultHierarchy = nullptr;
	{
		UE::TScopeLock Lock(ElementsLock);
		if(DefaultHierarchyPtr.IsValid())
		{
			DefaultHierarchy = DefaultHierarchyPtr.Get();
#if WITH_EDITOR
			ComputeAllTransforms();
#endif
		}
	}

	if(DefaultHierarchy)
	{
		CopyHierarchy(DefaultHierarchy);
		// For RuntimeAssets DefaultHierarchy is the live asset hierarchy and can carry stale
		// dirty flags from editor interactions. Resolve them before construction. Not needed
		// at runtime: cooked packages strip current and global transforms, so deserialized
		// state is always consistently dirty.
#if WITH_EDITOR
		ComputeAllTransforms();
#endif
		return;
	}
	Reset();
}

bool URigHierarchy::CopyTopologyOnWriteIfRequired()
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if (!IsTopologyExclusivelyOwned())
	{
		const TGuardValue<bool> MarkCopyingHierarchy(bIsCopyingHierarchy, true);
		CopyTopologyFrom(this, true);
		// ChildElementCache holds raw FRigBaseElement* pointers from the old topology.
		// CopyFrom preserves the topology version, so the version check in
		// EnsureCachedChildrenAreCurrent would pass even though the pointers are now stale
		// (the old topology may be freed once other TSharedPtr holders release it).
		InvalidateCachedChildren();
		return true;
	}
	return false;
}

void URigHierarchy::CopyHierarchy(const URigHierarchy* InHierarchy)
{
	return CopyHierarchy(InHierarchy, false);
}

void URigHierarchy::CopyHierarchy(const URigHierarchy* InHierarchy, bool bFullCopy)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::CopyHierarchy);
	if (!InHierarchy)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot copy the hierarchy. InHierarchy is invalid."));
		return;
	}

	// When InHierarchy is this, the hierarchy already holds the content, so skip the copy and keep the state a reset would clear.
	if (InHierarchy == this)
	{
		return;
	}

	const TGuardValue<bool> MarkCopyingHierarchy(bIsCopyingHierarchy, true);

	LLM_SCOPE_BYTAG(ControlRig);

	TArray<FRigHierarchyKey> PreviousSelection;
	{
		UE::TScopeLock Lock(ElementsLock);

		const FHierarchyElementsArray& Elements = GetElements();
		const FHierarchyElementsArray& InElements = InHierarchy->GetElements();
		if(Elements.Num() == 0 && InElements.Num() == 0)
		{
			return;
		}

		PreviousSelection = GetSelectedHierarchyKeys();

		// unlink any existing pose adapter
		UnlinkPoseAdapter();

		// Nothing may notify under ElementsLock: callbacks can re-enter a locked method on a
		// second hierarchy, or take the GC lock while GC waits on ElementsLock. HierarchyReset
		// is dispatched below, after the lock is released.
		TGuardValue<bool> SuppressNotif(bSuspendNotifications, true);
		TGuardValue<bool> SuppressMetadataNotif(bSuspendMetadataNotifications, true);

		constexpr bool bResetElements = false;
		ResetState_Impl(bResetElements);

		// CopyTopologyFrom / CopyStorageFrom overwrite TopologyVersion and StorageLayoutVersion
		// with the source hierarchy's values, which are unrelated to THIS hierarchy's
		// PostConstruction lifecycle. Force the sentinels to MAX so IsSortElementStorageNeeded()
		// / IsShrinkElementStorageNeeded() report "out of date" until the next PostConstruction()
		// re-syncs them against the freshly-copied state.
		PostConstructionTopologyVersion = TNumericLimits<uint32>::Max();
		PostConstructionStorageLayoutVersion = TNumericLimits<uint32>::Max();

		CopyTopologyFrom(InHierarchy, bFullCopy);
		CopyStorageFrom(InHierarchy);

		// CopyStorageFrom copies InHierarchy's selection bits verbatim, but ResetState_Impl
		// already cleared OrderedSelection -- zero the bits to keep both in sync.
		// PreviousSelection (restored below) will reselect the correct elements.
		RigHierarchyStorage.ClearAllSelections();

		PreviousHierarchyNameMap.Append(InHierarchy->PreviousHierarchyNameMap);
		PreviousHierarchyParentMap.Append(InHierarchy->PreviousHierarchyParentMap);

		// make sure the curves are marked as unset after copying
		UnsetCurveValues();
	}

	if (MetadataChangedDelegate.IsBound())
	{
		MetadataChangedDelegate.Broadcast(FRigElementKey(ERigElementType::All), NAME_None);
	}

	EnsureCacheValidity();

	// bIsCopyingHierarchy stays true through both notifications; TGuardValue restores it on exit.
	// HierarchyReset handlers use IsCopyingHierarchy() to suppress copy-inappropriate side effects;
	// HierarchyCopied handlers are responsible for any deferred post-copy work.
	// Guard against GC like Reset_Impl does; this is safe here since ElementsLock is released.
	{
		FGCScopeGuard Guard;
		Notify(ERigHierarchyNotification::HierarchyReset, {});
	}
	bIsCopyingHierarchy = false;
	Notify(ERigHierarchyNotification::HierarchyCopied, {});

	if(!PreviousSelection.IsEmpty())
	{
		if(URigHierarchyController* Controller = GetController())
		{
			Controller->SetHierarchySelection(PreviousSelection, false);
		}
	}
}

uint32 URigHierarchy::GetNameHash() const
{
	UE::TScopeLock Lock(ElementsLock);
	
	uint32 Hash = GetTypeHash(GetTopologyVersion());
	const FHierarchyElementsArray& Elements = GetElements();
	for (int32 ElementIndex = 0; ElementIndex < Elements.Num(); ElementIndex++)
	{
		const FRigBaseElement* Element = Elements[ElementIndex];
		Hash = HashCombine(Hash, GetTypeHash(Element->GetFName()));
	}
	return Hash;	
}

uint32 URigHierarchy::GetTopologyHash() const
{
	UE::TScopeLock Lock(ElementsLock);
	return GetRigHierarchyTopology().GetTopologyHash();
}

uint32 URigHierarchy::GetTopologyHash(bool bIncludeTopologyVersion, bool bIncludeTransientControls) const
{
	UE::TScopeLock Lock(ElementsLock);
	const uint32 StructuralHash = GetRigHierarchyTopology().GetTopologyHash(bIncludeTransientControls);
	if (bIncludeTopologyVersion)
	{
		return HashCombine(GetTopologyVersion(), StructuralHash);
	}
	return StructuralHash;
}

#if WITH_EDITOR

bool URigHierarchy::HasOnlyUniqueShortNames(ERigElementType InElementType) const
{
	if(!NonUniqueShortNamesCache.IsValid(GetTopologyVersion()))
	{
		TSet<FRigElementKey> NonUniqueShortNames;
		int32 MaxNum = 0;
		for (uint32 TypeBit = (uint32)ERigElementType::First;
		     TypeBit <= (uint32)ERigElementType::Last;
		     TypeBit <<= 1)
		{
			if (((uint32)ERigElementType::All & TypeBit) == 0) { continue; }
			MaxNum = FMath::Max(MaxNum, GetRigHierarchyTopology().GetNumElementsOfType((ERigElementType)TypeBit));
		}

		TSet<FName> UniqueNames;
		UniqueNames.Reserve(MaxNum);

		for (uint32 TypeBit = (uint32)ERigElementType::First;
		     TypeBit <= (uint32)ERigElementType::Last;
		     TypeBit <<= 1)
		{
			if (((uint32)ERigElementType::All & TypeBit) == 0) { continue; }
			ERigElementType Type = (ERigElementType)TypeBit;
			UniqueNames.Reset();

			for(const FRigBaseElement* Element : GetRigHierarchyTopology().GetTypedElementArray(Type))
			{
				FName Name = Element->GetFName();
				const FRigHierarchyModulePath Path(Name);
				if(Path.IsValid())
				{
					Name = Path.GetElementFName();
				}
				if(UniqueNames.Contains(Name))
				{
					NonUniqueShortNames.Add({Name, Element->GetType()});
				}
				UniqueNames.Add(Name);
			}
		}

		NonUniqueShortNamesCache.Set(NonUniqueShortNames, GetTopologyVersion());
	}

	// if we don't have any non-unique short names - exit early
	if(NonUniqueShortNamesCache.Get().IsEmpty())
	{
		return true;
	}

	// if there's any non-unique short names and we queried for all element types - exit early
	if(InElementType == ERigElementType::All)
	{
		return false;
	}

	// if we find any non-unique short name for the given element type...
	const uint8 InElementTypeAsUInt8 = static_cast<uint8>(InElementType);
	for(const FRigElementKey& Key : NonUniqueShortNamesCache.Get())
	{
		if ((InElementTypeAsUInt8 & static_cast<uint8>(Key.Type)) != 0)
		{
			return false;
		}
	}

	return true;
}

bool URigHierarchy::HasUniqueShortName(ERigElementType InElementType, const FRigName& InName) const
{
	FName Name = InName.GetFName();
	if(Name.IsNone())
	{
		return true;
	}
	
	if(HasOnlyUniqueShortNames(ERigElementType::All))
	{
		return true;
	}

	const FRigHierarchyModulePath Path(InName.ToString());
	if(Path.IsValid())
	{
		Name = Path.GetElementFName(); 
	}

	return !NonUniqueShortNamesCache.Get().Contains({Name, InElementType});
}

bool URigHierarchy::HasUniqueShortName(ERigElementType InElementType, const FString& InName) const
{
	if(InName.IsEmpty())
	{
		return true;
	}
	return HasUniqueShortName(InElementType, FRigName(InName));
}

bool URigHierarchy::HasUniqueShortName(const FRigBaseElement* InElement) const
{
	return HasUniqueShortName(InElement->GetType(), FRigName(InElement->GetFName()));
}

void URigHierarchy::RegisterListeningHierarchy(URigHierarchy* InHierarchy)
{
	if (InHierarchy)
	{
		// Instances of the same rig class register themselves here concurrently from the worker threads
		// that instantiate them, so the scan and the insert have to be atomic together
		UE::TScopeLock<FTransactionallySafeCriticalSection> Lock(ListeningHierarchiesLock);

		bool bFoundListener = false;
		for(int32 ListenerIndex = ListeningHierarchies.Num() - 1; ListenerIndex >= 0; ListenerIndex--)
		{
			const URigHierarchy::FRigHierarchyListener& Listener = ListeningHierarchies[ListenerIndex];
			if(Listener.Hierarchy.IsValid())
			{
				if(Listener.Hierarchy.Get() == InHierarchy)
				{
					bFoundListener = true;
					break;
				}
			}
		}

		if(!bFoundListener)
		{
			URigHierarchy::FRigHierarchyListener Listener;
			Listener.Hierarchy = InHierarchy;
			ListeningHierarchies.Add(Listener);
		}
	}
}

void URigHierarchy::UnregisterListeningHierarchy(URigHierarchy* InHierarchy)
{
	if (InHierarchy)
	{
		// Called from UControlRig::BeginDestroy on the game thread during GC, concurrently with worker
		// threads registering
		UE::TScopeLock<FTransactionallySafeCriticalSection> Lock(ListeningHierarchiesLock);

		for(int32 ListenerIndex = ListeningHierarchies.Num() - 1; ListenerIndex >= 0; ListenerIndex--)
		{
			const URigHierarchy::FRigHierarchyListener& Listener = ListeningHierarchies[ListenerIndex];
			if(Listener.Hierarchy.IsValid())
			{
				if(Listener.Hierarchy.Get() == InHierarchy)
				{
					ListeningHierarchies.RemoveAt(ListenerIndex);
				}
			}
		}
	}
}

void URigHierarchy::ClearListeningHierarchy()
{
	UE::TScopeLock<FTransactionallySafeCriticalSection> Lock(ListeningHierarchiesLock);

	ListeningHierarchies.Reset();
}

void URigHierarchy::CleanupListeningHierarchies()
{
	UE::TScopeLock<FTransactionallySafeCriticalSection> Lock(ListeningHierarchiesLock);

	ListeningHierarchies = ListeningHierarchies.FilterByPredicate([](const URigHierarchy::FRigHierarchyListener& Listener)
		{
			return Listener.Hierarchy.IsValid() &&
					!Listener.Hierarchy->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed | RF_MirroredGarbage);
		});
}
#endif

void URigHierarchy::PostConstruction()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::PostConstruction);
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	const bool bNeedSort = IsSortElementStorageNeeded();
	const bool bNeedShrinkElements = IsShrinkElementStorageNeeded();
	const bool bNeedShrinkComponents = IsShrinkComponentStorageNeeded();

	if (!bNeedSort && !bNeedShrinkElements && !bNeedShrinkComponents)
	{
		return;
	}

	// Sort and ShrinkElements move transform storage indices; ShrinkComponents
	// only touches component storage. Per the StorageLayoutVersion contract,
	// only bump StorageLayout when transform indices actually moved.
	const FRigHierarchyMutationGuard::EBumpFlags BumpFlags = (bNeedSort || bNeedShrinkElements)
		? FRigHierarchyMutationGuard::EBumpFlags::TopologyAndStorageLayout
		: FRigHierarchyMutationGuard::EBumpFlags::Topology;

	{
		FRigHierarchyMutationGuard TopologyMutationGuard(this, BumpFlags);

		if (bNeedSort)
		{
			PerformSortElementStorage();
		}
		if (bNeedShrinkElements)
		{
			PerformShrinkElementStorage();
		}
		if (bNeedShrinkComponents)
		{
			PerformShrinkComponentStorage();
		}
	}
	// guard dtor fired: lock released, both versions bumped.

	PostConstructionTopologyVersion = GetTopologyVersion();
	PostConstructionStorageLayoutVersion = GetStorageLayoutVersion();
}

void URigHierarchy::CopyPose(URigHierarchy* InHierarchy, bool bCurrent, bool bInitial, bool bWeights, bool bMatchPoseInGlobalIfNeeded)
{
	if (!InHierarchy)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot copy the pose. InHierarchy is invalid."));
		return;
	}

	LLM_SCOPE_BYTAG(ControlRig);

	// if we need to copy the weights but the hierarchies are topologically
	// different we need to reset the topology. this is expensive and should
	// only happen during construction of the hierarchy itself.
	if (bWeights && (GetTopologyVersion() != InHierarchy->GetTopologyVersion()))
	{
		CopyHierarchy(InHierarchy);
	}

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	const FHierarchyElementsArray& Elements = GetElements();
	const bool bPerformTopologyCheck = GetTopologyVersion() != InHierarchy->GetTopologyVersion();
	for (int32 ElementIndex = 0; ElementIndex < Elements.Num(); ElementIndex++)
	{
		FRigBaseElement* Element = Elements[ElementIndex];
		if(FRigBaseElement* OtherElement = InHierarchy->Find(Element->GetKey()))
		{
			Element->CopyPose(HierarchyStorage, InHierarchy->GetRigHierarchyStorage(), OtherElement, bCurrent, bInitial, bWeights);
			IncrementPoseVersion(Element->Index);

			// if the topologies don't match and we are supposed to match
			// elements in global space...
			if(bMatchPoseInGlobalIfNeeded && bPerformTopologyCheck)
			{
				FRigMultiParentElement* MultiParentElementA = Cast<FRigMultiParentElement>(Element);
				FRigMultiParentElement* MultiParentElementB = Cast<FRigMultiParentElement>(OtherElement);
				if(MultiParentElementA && MultiParentElementB)
				{
					const TArray<FRigElementParentConstraintTopology>& ParentConstraintsA = GetRigElementParentConstraintsTopology(MultiParentElementA);
					const TArray<FRigElementParentConstraintTopology>& ParentConstraintsB = GetRigElementParentConstraintsTopology(MultiParentElementB);

					if(ParentConstraintsA.Num() != ParentConstraintsB.Num())
					{
						const FRigControlElement* ControlElementA = Cast<FRigControlElement>(Element);
						const FRigControlElement* ControlElementB = Cast<FRigControlElement>(OtherElement);
						if(ControlElementA && ControlElementB)
						{
							if(bCurrent)
							{
								SetElementTransform(HierarchyStorage, ControlElementA, ERigTransformStorageType::Offset, ERigTransformType::CurrentGlobal, InHierarchy->GetControlOffsetTransform(ControlElementB, ERigTransformType::CurrentGlobal));
								MarkElementTransformClean(HierarchyStorage, ControlElementA, ERigTransformStorageType::Offset, ERigTransformType::CurrentGlobal);
								MarkElementTransformDirty(HierarchyStorage, ControlElementA, ERigTransformStorageType::Offset, ERigTransformType::CurrentLocal);
								MarkElementTransformDirty(HierarchyStorage, ControlElementA, ERigTransformStorageType::Pose, ERigTransformType::CurrentGlobal);
								MarkElementTransformDirty(HierarchyStorage, ControlElementA, ERigTransformStorageType::Shape, ERigTransformType::CurrentGlobal);
								IncrementPoseVersion(ControlElementA->Index);
							}
							if(bInitial)
							{
								SetElementTransform(HierarchyStorage, ControlElementA, ERigTransformStorageType::Offset, ERigTransformType::InitialGlobal, InHierarchy->GetControlOffsetTransform(ControlElementB, ERigTransformType::InitialGlobal));
								MarkElementTransformClean(HierarchyStorage, ControlElementA, ERigTransformStorageType::Offset, ERigTransformType::InitialGlobal);
								MarkElementTransformDirty(HierarchyStorage, ControlElementA, ERigTransformStorageType::Offset, ERigTransformType::InitialLocal);
								MarkElementTransformDirty(HierarchyStorage, ControlElementA, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal);
								MarkElementTransformDirty(HierarchyStorage, ControlElementA, ERigTransformStorageType::Shape, ERigTransformType::InitialGlobal);
								IncrementPoseVersion(ControlElementA->Index);
							}
						}
						else
						{
							if(bCurrent)
							{
								SetElementTransform(HierarchyStorage, MultiParentElementA, ERigTransformStorageType::Pose, ERigTransformType::CurrentGlobal, InHierarchy->GetTransform(MultiParentElementB, ERigTransformType::CurrentGlobal));
								MarkElementTransformClean(HierarchyStorage, MultiParentElementA, ERigTransformStorageType::Pose, ERigTransformType::CurrentGlobal);
								MarkElementTransformDirty(HierarchyStorage, MultiParentElementA, ERigTransformStorageType::Pose, ERigTransformType::CurrentLocal);
								IncrementPoseVersion(MultiParentElementA->Index);
							}
							if(bInitial)
							{
								SetElementTransform(HierarchyStorage, MultiParentElementA, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal, InHierarchy->GetTransform(MultiParentElementB, ERigTransformType::InitialGlobal));
								MarkElementTransformClean(HierarchyStorage, MultiParentElementA, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal);
								MarkElementTransformDirty(HierarchyStorage, MultiParentElementA, ERigTransformStorageType::Pose, ERigTransformType::InitialLocal);
								IncrementPoseVersion(MultiParentElementA->Index);
							}
						}
					}
				}
			}
		}
	}

	EnsureCacheValidity();
}

void URigHierarchy::UpdateReferences(const FRigVMExecuteContext* InContext)
{
	check(InContext);
	LLM_SCOPE_BYTAG(ControlRig);
	
	for (FRigReferenceElement* Reference : GetElementsPerType<FRigReferenceElement>())
	{
		const FTransform InitialWorldTransform = GetReferenceWorldTransform(InContext, Reference, true);
		const FTransform CurrentWorldTransform = GetReferenceWorldTransform(InContext, Reference, false);

		const FTransform InitialGlobalTransform = InitialWorldTransform.GetRelativeTransform(InContext->GetToWorldSpaceTransform());
		const FTransform CurrentGlobalTransform = CurrentWorldTransform.GetRelativeTransform(InContext->GetToWorldSpaceTransform());

		const FTransform InitialParentTransform = GetParentTransform(Reference, ERigTransformType::InitialGlobal);
		const FTransform CurrentParentTransform = GetParentTransform(Reference, ERigTransformType::CurrentGlobal);

		const FTransform InitialLocalTransform = InitialGlobalTransform.GetRelativeTransform(InitialParentTransform);
		const FTransform CurrentLocalTransform = CurrentGlobalTransform.GetRelativeTransform(CurrentParentTransform);

		SetTransform(Reference, InitialLocalTransform, ERigTransformType::InitialLocal, true, false);
		SetTransform(Reference, CurrentLocalTransform, ERigTransformType::CurrentLocal, true, false);
	}
}

void URigHierarchy::ResetPoseToInitial(ERigElementType InTypeFilter)
{
	LLM_SCOPE_BYTAG(ControlRig);
	bool bPerformFiltering = InTypeFilter != ERigElementType::All;
	
	UE::TScopeLock Lock(ElementsLock);
	const TGuardValue<bool> DisableRecordingOfCurveChanges(GetRecordCurveChangesFlag(), false);

	const FHierarchyElementsArray& Elements = GetElements();

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	// if we are resetting the pose on some elements, we need to check if
	// any of affected elements has any children that would not be affected
	// by resetting the pose. if all children are affected we can use the
	// fast path.
	if(bPerformFiltering)
	{
		const int32 Hash = HashCombine(GetTopologyVersion(), (int32)InTypeFilter);
		if(Hash != ResetPoseHash)
		{
			RigHierarchyStorage.GetResetPoseIsFilteredOut().Reset();
			ElementsToRetainLocalTransform.Reset();
			ResetPoseHash = Hash;

			// let's look at all elements and mark all parent of unaffected children
			RigHierarchyStorage.GetResetPoseIsFilteredOut().Init(false, Elements.Num());

			Traverse([this, InTypeFilter](FRigBaseElement* InElement, bool& bContinue)
			{
				bContinue = true;
				RigHierarchyStorage.GetResetPoseIsFilteredOut()[InElement->GetIndex()] = !InElement->IsTypeOf(InTypeFilter);

				// make sure to distribute the filtering options from
				// the parent to the children of the part of the tree
				const FRigBaseElementParentArray Parents = GetParents(InElement);
				for(const FRigBaseElement* Parent : Parents)
				{
					if(!RigHierarchyStorage.GetResetPoseIsFilteredOut()[Parent->GetIndex()])
					{
						if(InElement->IsA<FRigNullElement>() || InElement->IsA<FRigControlElement>())
						{
							ElementsToRetainLocalTransform.Add(InElement->GetIndex());
						}
						else
						{
							RigHierarchyStorage.GetResetPoseIsFilteredOut()[InElement->GetIndex()] = false;
						}
					}
				}
			});
		}

		// if the per element state is empty
		// it means that the filter doesn't affect 
		if(RigHierarchyStorage.GetResetPoseIsFilteredOut().IsEmpty())
		{
			bPerformFiltering = false;
		}
	}

	if(bPerformFiltering)
	{
		for(const int32 ElementIndex : ElementsToRetainLocalTransform)
		{
			if(FRigTransformElement* TransformElement = Get<FRigTransformElement>(ElementIndex))
			{
				// compute the local value if necessary
				GetTransform(TransformElement, ERigTransformType::CurrentLocal);

				if(FRigControlElement* ControlElement = Cast<FRigControlElement>(TransformElement))
				{
					// compute the local offset if necessary
					GetControlOffsetTransform(ControlElement, ERigTransformType::CurrentLocal);
					GetControlShapeTransform(ControlElement, ERigTransformType::CurrentLocal);
				}

				PropagateDirtyFlags(TransformElement, false, true, true, false);
			}
		}
		
		for(const int32 ElementIndex : ElementsToRetainLocalTransform)
		{
			if(FRigTransformElement* TransformElement = Get<FRigTransformElement>(ElementIndex))
			{
				if(TransformElement->GetDirtyState().IsDirty(HierarchyStorage, ERigTransformType::CurrentGlobal))
				{
					continue;
				}
				
				MarkElementTransformDirty(HierarchyStorage, TransformElement, ERigTransformStorageType::Pose, ERigTransformType::CurrentGlobal);

				if(FRigControlElement* ControlElement = Cast<FRigControlElement>(TransformElement))
				{
					MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, ERigTransformType::CurrentGlobal);
					MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::CurrentGlobal);
				}

				PropagateDirtyFlags(TransformElement, false, true, false, true);
			}
		}
	}

	for(int32 ElementIndex=0; ElementIndex<Elements.Num(); ElementIndex++)
	{
		if(!RigHierarchyStorage.GetResetPoseIsFilteredOut().IsEmpty() && bPerformFiltering)
		{
			if(RigHierarchyStorage.GetResetPoseIsFilteredOut()[ElementIndex])
			{
				continue;
			}
		}

		// reset the weights to the initial values as well
		if(FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(Elements[ElementIndex]))
		{
			TArray<FRigElementParentConstraintData>& ParentConstraintsData = GetRigElementParentConstraintsData(MultiParentElement);
			for(FRigElementParentConstraintData& ParentConstraintData : ParentConstraintsData)
			{
				ParentConstraintData.SetCurrentWeight(ParentConstraintData.GetInitialWeight());
			}
		}

		if(FRigControlElement* ControlElement = Cast<FRigControlElement>(Elements[ElementIndex]))
		{
			constexpr bool bIncludeDirtyState = true;
			URigHierarchy::SetElementCurrentTransformToInitial(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, bIncludeDirtyState);
			URigHierarchy::SetElementCurrentTransformToInitial(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, bIncludeDirtyState);
			ControlElement->PreferredEulerAngles.Current = ControlElement->PreferredEulerAngles.Initial;
		}

		if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Elements[ElementIndex]))
		{
			constexpr bool bIncludeDirtyState = true;
			URigHierarchy::SetElementCurrentTransformToInitial(HierarchyStorage, TransformElement, ERigTransformStorageType::Pose, bIncludeDirtyState);
		}
	}
	
	EnsureCacheValidity();
}

void URigHierarchy::ResetCurveValues()
{
	LLM_SCOPE_BYTAG(ControlRig);

	const TGuardValue<bool> DisableRecordingOfCurveChanges(GetRecordCurveChangesFlag(), false);

	for(FRigCurveElement* CurveElement : GetCurveElements())
	{
		SetCurveValue(CurveElement, 0.f);
	}
}

void URigHierarchy::UnsetCurveValues(bool bSetupUndo)
{
	LLM_SCOPE_BYTAG(ControlRig);
	for(FRigCurveElement* CurveElement : GetCurveElements())
	{
		UnsetCurveValue(CurveElement, bSetupUndo);
	}
	ResetChangedCurveIndices();
}

const TConstArrayView<int32> URigHierarchy::GetChangedCurveIndicesView() const
{
	return RigHierarchyStorage.GetChangedCurveIndicesView();
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
const TArray<int32>& URigHierarchy::GetChangedCurveIndices() const
{
	static const TArray<int32> Dummy;
	ensureMsgf(false, TEXT("GetChangedCurveIndices is deprecated and always returns empty. Use GetChangedCurveIndicesView() instead."));
	return Dummy;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void URigHierarchy::ResetChangedCurveIndices()
{
	RigHierarchyStorage.ResetChangedCurveIndices();
}

int32 URigHierarchy::Num(ERigElementType InElementType) const
{
	return GetRigHierarchyTopology().GetNumElementsOfType(InElementType);
}

bool URigHierarchy::IsProcedural(const FRigElementKey& InKey) const
{
	return IsProcedural(Find(InKey));
}

bool URigHierarchy::IsProcedural(const FRigBaseElement* InElement) const
{
	if(InElement == nullptr)
	{
		return false;
	}
	return InElement->IsProcedural();
}

bool URigHierarchy::IsProcedural(const FRigComponentKey& InKey) const
{
	return IsProcedural(FindComponent(InKey));
}

bool URigHierarchy::IsProcedural(const FRigBaseComponent* InComponent) const
{
	if(InComponent == nullptr)
	{
		return false;
	}
	return InComponent->IsProcedural();
}

bool URigHierarchy::IsProcedural(const FRigHierarchyKey& InKey) const
{
	if(InKey.IsElement())
	{
		return IsProcedural(InKey.GetElement());
	}
	if(InKey.IsComponent())
	{
		return IsProcedural(InKey.GetComponent());
	}
	return false;
}

int32 URigHierarchy::GetIndex(const FRigElementKey& InKey, bool bFollowRedirector) const
{
	if(ElementKeyRedirector && bFollowRedirector)
	{
		if(FRigElementKeyRedirector::FCachedKeyArray* CachedRigElements = ElementKeyRedirector->Find(InKey))
		{
			if(CachedRigElements->Num() == 1)
			{
				if((*CachedRigElements)[0].UpdateCache(this))
				{
					return (*CachedRigElements)[0].GetIndex();
				}
			}
			return INDEX_NONE;
		}
	}
	
	if(const int32* Index = GetElementIndexLookup().Find(InKey))
	{
		return *Index;
	}

	if(const int32* Index = DeprecatedKeyLookup.Find(InKey))
	{
		return *Index;
	}

	const FRigElementKey PatchedKey = PatchElementKeyInLookup(InKey);
	if(PatchedKey != InKey)
	{
#if WITH_EDITOR
		if(!IsLoading() && !bSuspendNameSpaceKeyWarnings)
		{
			const int32 NumReceivedNameSpaceBasedKeys = ReceivedNameSpaceBasedKeys.Num(); 
			if(ReceivedNameSpaceBasedKeys.AddUnique(InKey) == NumReceivedNameSpaceBasedKeys)
			{
				if(!IsRunningCookCommandlet() && !IsRunningCookOnTheFly())
				{
					UE_LOGF(
						LogControlRig,
						Warning,
						"%ls: Element '%ls' has been accessed using a namespace based key ('%ls'). Please consider updating your code.",
						*GetPathName(),
						*PatchedKey.ToString(),
						*InKey.ToString()
					);
				}
			}
		}
#endif
		return GetIndex(PatchedKey);
	}
	return INDEX_NONE;
}

int32 URigHierarchy::GetSpawnIndex(const FRigHierarchyKey& InKey) const
{
	if(InKey.IsComponent())
	{
		if(const FRigBaseComponent* Component = FindComponent(InKey.GetComponent()))
		{
			return Component->GetSpawnIndex();
		}
	}
	else if(const FRigBaseElement* Element = Find(InKey.GetElement()))
	{
		return Element->GetSpawnIndex();
	}
	return INDEX_NONE;
}

const FRigBaseComponent* URigHierarchy::FindComponent(const FRigComponentKey& InKey) const
{
	const int32 ComponentIndex = GetComponentIndex(InKey);
	if(ComponentIndex != INDEX_NONE)
	{
		return GetComponent(ComponentIndex);
	}
	return nullptr;
}

FRigBaseComponent* URigHierarchy::FindComponent(const FRigComponentKey& InKey)
{
	const int32 ComponentIndex = GetComponentIndex(InKey);
	if(ComponentIndex != INDEX_NONE)
	{
		return GetComponent(ComponentIndex);
	}
	return nullptr;
}

TArray<const FRigBaseComponent*> URigHierarchy::GetComponents(const UScriptStruct* InComponentStruct) const
{
	check(InComponentStruct);
	check(InComponentStruct->IsChildOf(FRigBaseComponent::StaticStruct()));
	
	const FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();

	TArray<const FRigBaseComponent*> Result;
	for(const FInstancedStruct& ComponentInstancedStruct : ElementComponents)
	{
		if(ComponentInstancedStruct.GetScriptStruct() == InComponentStruct)
		{
			Result.Add(reinterpret_cast<const FRigBaseComponent*>(ComponentInstancedStruct.GetMemory()));
		}
	}
	return Result;
}

int32 URigHierarchy::GetComponentIndex(const FRigComponentKey& InComponentKey, bool bFollowRedirector) const
{
	if(bFollowRedirector)
	{
		if(ElementKeyRedirector == nullptr)
		{
			bFollowRedirector = false;
		}
	}

	const TMap<FRigComponentKey, int32>& ComponentIndexLookup = GetComponentIndexLookup();

	if(!bFollowRedirector)
	{
		if(!ComponentIndexLookup.Contains(InComponentKey))
		{
			bFollowRedirector = true;
		}
	}
	
	if(bFollowRedirector)
	{
		const FHierarchyElementsArray& Elements = GetElements();

		const int32 ElementIndex = GetIndex(InComponentKey.ElementKey);
		if(ElementIndex != INDEX_NONE)
		{
			const FRigElementKey& RedirectedKey = Elements[ElementIndex]->GetKey(); 
			if(RedirectedKey != InComponentKey.ElementKey)
			{
				const FRigComponentKey RedirectedComponentKey(RedirectedKey, InComponentKey.Name);
				return GetComponentIndex(RedirectedComponentKey, false);
			}
		}
	}
	
	if(const int32* IndexPtr = ComponentIndexLookup.Find(InComponentKey))
	{
		const FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();
		check(ElementComponents.IsValidIndex(*IndexPtr));
		check(ElementComponents[*IndexPtr].IsValid());
		return (*IndexPtr);
	}
	return INDEX_NONE;
}

const FRigBaseComponent* URigHierarchy::GetComponent(int32 InIndex) const
{
	const FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();
	if(ElementComponents.IsValidIndex(InIndex))
	{
		if(ElementComponents[InIndex].IsValid())
		{
			return ElementComponents[InIndex].GetPtr<FRigBaseComponent>();
		}
	}
	return nullptr;
}

FRigBaseComponent* URigHierarchy::GetComponent(int32 InIndex)
{
	FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();
	if(ElementComponents.IsValidIndex(InIndex))
	{
		if(ElementComponents[InIndex].IsValid())
		{
			return ElementComponents[InIndex].GetMutablePtr<FRigBaseComponent>();
		}
	}
	return nullptr;
}

int32 URigHierarchy::NumComponents() const
{
	const FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();
	return Algo::CountIf(ElementComponents, [](const FInstancedStruct& InComponentInstancedStruct)
	{
		return InComponentInstancedStruct.IsValid();
	});
}

int32 URigHierarchy::NumComponents(const UScriptStruct* InComponentStruct) const
{
	check(InComponentStruct);
	check(InComponentStruct->IsChildOf(FRigBaseComponent::StaticStruct()));

	const FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();
	return Algo::CountIf(ElementComponents, [InComponentStruct](const FInstancedStruct& InComponentInstancedStruct)
	{
		return InComponentInstancedStruct.GetScriptStruct() == InComponentStruct;
	});
}

int32 URigHierarchy::NumComponents(FRigElementKey InElement) const
{
	if(const FRigBaseElement* Element = Find(InElement))
	{
		return NumComponents(Element);
	}
	return 0;
}

int32 URigHierarchy::NumComponents(const FRigBaseElement* InElement) const
{
	const FRigElementComponentIndices& ElementComponentIndices = GetElementComponentIndices(InElement);
	return ElementComponentIndices.Num();
}

TArray<FRigComponentKey> URigHierarchy::GetAllComponentKeys() const
{
	const TMap<FRigComponentKey, int32>& ComponentIndexLookup = GetComponentIndexLookup();

	TArray<FRigComponentKey> Keys;
	ComponentIndexLookup.GenerateKeyArray(Keys);
	return Keys;
}

TArray<FRigComponentKey> URigHierarchy::GetComponentKeys(FRigElementKey InElement) const
{
	return GetComponentKeys(Find(InElement));
}

TArray<FRigComponentKey> URigHierarchy::GetComponentKeys(const FRigBaseElement* InElement) const
{
	TArray<FRigComponentKey> Keys;

	if (InElement != nullptr)
	{
		const TArray<int32>& ComponentIndices = GetElementComponentIndices(InElement);
		for (const int32& ComponentIndex : ComponentIndices)
		{
			if (const FRigBaseComponent* Component = GetComponent(ComponentIndex))
			{
				Keys.Add(Component->GetKey());
			}
		}
	}

	return Keys;
}

FRigComponentKey URigHierarchy::GetComponentKey(FRigElementKey InElement, int32 InComponentIndex) const
{
	return GetComponentKey(Find(InElement), InComponentIndex);
}

FRigComponentKey URigHierarchy::GetComponentKey(const FRigBaseElement* InElement, int32 InComponentIndex) const
{
	if (InElement != nullptr)
	{
		const TArray<int32>& ComponentIndices = GetElementComponentIndices(InElement);
		if (ComponentIndices.IsValidIndex(InComponentIndex))
		{
			if (const FRigBaseComponent* Component = GetComponent(ComponentIndices[InComponentIndex]))
			{
				return Component->GetKey();
			}
		}
	}
	return FRigComponentKey();
}

FName URigHierarchy::GetComponentName(FRigElementKey InElement, int32 InComponentIndex) const
{
	if(const FRigBaseElement* Element = Find(InElement))
	{
		if(const FRigBaseComponent* Component = GetComponent(Element, InComponentIndex))
		{
			return Component->GetFName();
		}
	}
	return NAME_None;
}

UScriptStruct* URigHierarchy::GetComponentType(FRigElementKey InElement, int32 InComponentIndex) const
{
	if(const FRigBaseElement* Element = Find(InElement))
	{
		if(const FRigBaseComponent* Component = GetComponent(Element, InComponentIndex))
		{
			return Component->GetScriptStruct();
		}
	}
	return nullptr;
}

FString URigHierarchy::GetComponentContent(FRigElementKey InElement, int32 InComponentIndex) const
{
	if(const FRigBaseElement* Element = Find(InElement))
	{
		if(const FRigBaseComponent* Component = GetComponent(Element, InComponentIndex))
		{
			return Component->GetContentAsText();
		}
	}
	return FString();
}

bool URigHierarchy::CanAddComponent(FRigElementKey InElementKey, const UScriptStruct* InComponentStruct, FString* OutFailureReason) const
{
	check(InComponentStruct);

	if(!InElementKey.IsValid())
	{
		if(OutFailureReason)
		{
			*OutFailureReason = FString::Printf(TEXT("InElementKey %s is not valid."), *InElementKey.ToString());
		}
		return false;
	}

	if(!InComponentStruct->IsChildOf(FRigBaseComponent::StaticStruct()))
	{
		if(OutFailureReason)
		{
			*OutFailureReason = FString::Printf(TEXT("The provided structure '%s' is not a component."), *InComponentStruct->GetName());
		}
		return false;
	}

	const FRigBaseElement* Element = Find(InElementKey);
	if(Element == nullptr)
	{
		if(OutFailureReason)
		{
			*OutFailureReason = FString::Printf(TEXT("The element %s cannot be found."), *InElementKey.ToString());
		}
		return false;
	}

	const FStructOnScope StructOnScope(InComponentStruct);
	if(const FRigBaseComponent* StructMemory = reinterpret_cast<const FRigBaseComponent*>(StructOnScope.GetStructMemory()))
	{
		if(StructMemory->IsSingleton())
		{
			if(Element)
			{
				const int32 NumElementComponents = NumComponents(Element);
				for(int32 Index = 0; Index < NumElementComponents; Index++)
				{
					if(const FRigBaseComponent* ExistingComponent = GetComponent(Element, Index))
					{
						if(ExistingComponent->GetScriptStruct() == InComponentStruct)
						{
							if(OutFailureReason)
							{
								*OutFailureReason = FString::Printf(TEXT("A component of type '%s' already exists on element '%s'."), *InComponentStruct->GetName(), *InElementKey.ToString());
							}
							return false;
						}
					}
				}
			}
		}
		if(!StructMemory->CanBeAddedTo(InElementKey, this, OutFailureReason))
		{
			return false;
		}
	}
	return true;
}

bool URigHierarchy::CanAddComponent(FRigElementKey InElementKey, const FRigBaseComponent* InComponent, FString* OutFailureReason) const
{
	if(!CanAddComponent(InElementKey, InComponent->GetScriptStruct(), OutFailureReason))
	{
		return false;
	}
	if(InComponent->GetElementKey() == InElementKey)
	{
		if(OutFailureReason)
		{
			*OutFailureReason = TEXT("Component is already under target element.");
		}
		return false;
	}
	return true;
}

int32 URigHierarchy::GetNextSpawnIndex() const
{
	return GetRigHierarchyTopology().GetNextSpawnIndex();
}

TArray<FRigControlElement*> URigHierarchy::GetTransientControls() const
{
	TArray<FRigControlElement*> TransientControls;
	
	for (FRigControlElement* ControlElement : GetControlElements())
	{
		const FControlSettingsTopology& ControlSettings = GetControlSettingsTopology(ControlElement);
		if (ControlSettings.bIsTransientControl)
		{
			TransientControls.Add(ControlElement);
		}
	}
		
	return TransientControls;
}

const FRigBaseComponent* URigHierarchy::GetComponent(const FRigBaseElement* InElement, int32 InElementComponentIndex) const
{
	return const_cast<URigHierarchy*>(this)->GetComponent(InElement, InElementComponentIndex);
}

FRigBaseComponent* URigHierarchy::GetComponent(const FRigBaseElement* InElement, int32 InElementComponentIndex)
{
	if (InElement != nullptr)
	{
		const TArray<int32>& ComponentIndices = GetElementComponentIndices(InElement);
		if (ComponentIndices.IsValidIndex(InElementComponentIndex))
		{
			if (FRigBaseComponent* Component = GetComponent(ComponentIndices[InElementComponentIndex]))
			{
				return Component;
			}
		}
	}
	return nullptr;
}

const FRigBaseComponent* URigHierarchy::GetFirstComponent(const FRigBaseElement* InElement, const UScriptStruct* InComponentStruct) const
{
	return const_cast<URigHierarchy*>(this)->GetFirstComponent(InElement, InComponentStruct);
}

FRigBaseComponent* URigHierarchy::GetFirstComponent(const FRigBaseElement* InElement, const UScriptStruct* InComponentStruct)
{
	if (InElement == nullptr)
	{
		return nullptr;
	}
	const FRigElementComponentIndices& ElementComponentIndices = GetElementComponentIndices(InElement);
	if (ElementComponentIndices.Num() > 0)
	{
		FRigHierarchyStorage::FComponentsStorage& ComponentsStorage = GetElementComponents();
		for (int32 ComponentIndex : ElementComponentIndices)
		{
			if (ComponentsStorage.IsValidIndex(ComponentIndex))
			{
				if (FRigBaseComponent* Component = ComponentsStorage[ComponentIndex].GetMutablePtr<FRigBaseComponent>())
				{
					if (Component->IsA(InComponentStruct))
					{
						return Component;
					}
				}
			}
		}
	}
	return nullptr;
}

FRigBaseComponent* URigHierarchy::FindComponent(const FRigBaseElement* InElement, const FName& InName)
{
	const FRigElementComponentIndices& ElementComponentIndices = GetElementComponentIndices(InElement);
	if (ElementComponentIndices.Num() > 0)
	{
		FRigHierarchyStorage::FComponentsStorage& ComponentsStorage = GetElementComponents();
		for (int32 ComponentIndex : ElementComponentIndices)
		{
			if (ComponentsStorage.IsValidIndex(ComponentIndex))
			{
				if (FRigBaseComponent* Component = ComponentsStorage[ComponentIndex].GetMutablePtr<FRigBaseComponent>())
				{
					if(Component->GetName() == InName)
					{
						return Component;
					}
				}
			}
		}
	}
	return nullptr;
}

FRigElementComponentIndices& URigHierarchy::GetElementComponentIndices(FRigBaseElement* InElement)
{
	check(InElement != nullptr);
	return GetRigHierarchyTopology().GetElementComponentIndices(InElement);
}


TArray<FRigSocketState> URigHierarchy::GetSocketStates() const
{
	const TArray<FRigElementKey> Keys = GetSocketKeys(true);
	TArray<FRigSocketState> States;
	States.Reserve(Keys.Num());
	for(const FRigElementKey& Key : Keys)
	{
		const FRigSocketElement* Socket = FindChecked<FRigSocketElement>(Key);
		if(!Socket->IsProcedural())
		{
			States.Add(Socket->GetSocketState(this));
		}
	}
	return States;
}

TArray<FRigElementKey> URigHierarchy::RestoreSocketsFromStates(TArray<FRigSocketState> InStates, bool bSetupUndoRedo)
{
	TArray<FRigElementKey> Keys;
	for(const FRigSocketState& State : InStates)
	{
		FRigElementKey Key(State.Name, ERigElementType::Socket);

		if(FRigSocketElement* Socket = Find<FRigSocketElement>(Key))
		{
			GetController()->SetParent(Key, State.Parent);
			Socket->SetColor(State.Color, this);
			Socket->SetDescription(State.Description, this);
			SetInitialLocalTransform(Key, State.InitialLocalTransform);
			SetLocalTransform(Key, State.InitialLocalTransform);
		}
		else
		{
			Key = GetController()->AddSocket(State.Name, State.Parent, State.InitialLocalTransform, false, State.Color, State.Description, bSetupUndoRedo, false);
		}

		Keys.Add(Key);
	}
	return Keys;
}

TArray<FRigConnectorState> URigHierarchy::GetConnectorStates() const
{
	const TArray<FRigElementKey> Keys = GetConnectorKeys(true);
	TArray<FRigConnectorState> States;
	States.Reserve(Keys.Num());
	for(const FRigElementKey& Key : Keys)
	{
		const FRigConnectorElement* Connector = FindChecked<FRigConnectorElement>(Key);
		if(!Connector->IsProcedural())
		{
			States.Add(Connector->GetConnectorState(this));
		}
	}
	return States;
}

TArray<FRigElementKey> URigHierarchy::RestoreConnectorsFromStates(TArray<FRigConnectorState> InStates, bool bSetupUndoRedo)
{
	TArray<FRigElementKey> Keys;
	for(const FRigConnectorState& State : InStates)
	{
		FRigElementKey Key(State.Name, ERigElementType::Connector);

		if(const FRigConnectorElement* Connector = Find<FRigConnectorElement>(Key))
		{
			SetConnectorSettings(Key, State.Settings, bSetupUndoRedo, false, false);
		}
		else
		{
			Key = GetController()->AddConnector(State.Name, State.Settings, bSetupUndoRedo, false);
		}

		Keys.Add(Key);
	}
	return Keys;
}

TArray<FName> URigHierarchy::GetMetadataNames(FRigElementKey InItem) const
{
	TArray<FName> Names;
	if (const FRigBaseElement* Element = Find(InItem))
	{
		FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
		const int32 MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[Element->Index];
		if (ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
		{
			ElementMetadataStorage[MetadataStorageIndex].MetadataMap.GetKeys(Names);
		}
	}
	return Names;
}

ERigMetadataType URigHierarchy::GetMetadataType(FRigElementKey InItem, FName InMetadataName) const
{
	if (const FRigBaseElement* Element = Find(InItem))
	{
		const int32 MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[Element->Index];
		if (MetadataStorageIndex != INDEX_NONE)
		{
			const FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
			if (const FRigBaseMetadata* const* MetadataPtrPtr = ElementMetadataStorage[MetadataStorageIndex].MetadataMap.Find(InMetadataName))
			{
				return (*MetadataPtrPtr)->GetType();
			}
		}
	}
	
	return ERigMetadataType::Invalid;
}

bool URigHierarchy::RemoveMetadata(FRigElementKey InItem, FName InMetadataName)
{
	return RemoveMetadataForElement(Find(InItem), InMetadataName);
}

bool URigHierarchy::RemoveAllMetadata(FRigElementKey InItem)
{
	return RemoveAllMetadataForElement(Find(InItem));
}

FName URigHierarchy::GetModulePathFName(FRigElementKey InItem) const
{
	return GetModuleFName(InItem);
}

FString URigHierarchy::GetModulePath(FRigElementKey InItem) const
{
	return GetModuleName(InItem);
}

FName URigHierarchy::GetModuleFName(FRigElementKey InItem) const
{
	if(!InItem.IsValid())
	{
		return NAME_None;
	}
	
	const FName Result = GetNameMetadata(InItem, ModuleMetadataName, NAME_None);
	if(!Result.IsNone())
	{
		return Result;
	}

	// fall back on the name of the item
	const FRigHierarchyModulePath ModulePath = InItem.Name.ToString();
	FString ModuleName;
	if(ModulePath.Split(&ModuleName, nullptr))
	{
		return *ModuleName;
	}

	return NAME_None;
}

FString URigHierarchy::GetModuleName(FRigElementKey InItem) const
{
	const FName ModulePathName = GetModuleFName(InItem);
	if(!ModulePathName.IsNone())
	{
		return ModulePathName.ToString();
	}
	return FString();
}

FString URigHierarchy::GetModulePrefix(FRigElementKey InItem) const
{
	return GetModuleName(InItem) + FRigHierarchyModulePath::ModuleNameSuffix;
}

FName URigHierarchy::GetNameSpaceFName(FRigElementKey InItem) const
{
	const FString NameSpaceString = GetNameSpace(InItem);
	if(NameSpaceString.IsEmpty())
	{
		return NAME_None;
	}
	return *NameSpaceString;
}

FString URigHierarchy::GetNameSpace(FRigElementKey InItem) const
{
	if(!InItem.IsValid())
	{
		return FString();
	}
	
	// fall back on the name of the item
	const FString NameString = GetModuleName(InItem);
	return NameString + FRigHierarchyModulePath::NamespaceSeparator_Deprecated;
}

TArray<const FRigBaseElement*> URigHierarchy::GetSelectedElements(ERigElementType InTypeFilter) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	TArray<const FRigBaseElement*> Selection;

	if(const URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get())
	{
		TArray<const FRigBaseElement*> SelectedElements = HierarchyForSelection->GetSelectedElements(InTypeFilter);
		for(const FRigBaseElement* SelectedElement : SelectedElements)
		{
			if(const FRigBaseElement* Element = Find(SelectedElement->GetKey()))
			{
				Selection.Add(Element);
			}
		}
		return Selection;
	}

	for (const FRigHierarchyKey& SelectedKey : OrderedSelection)
	{
		if(SelectedKey.IsElement())
		{
			if(SelectedKey.GetElement().IsTypeOf(InTypeFilter))
			{
				if(const FRigBaseElement* Element = FindChecked(SelectedKey.GetElement()))
				{
					ensure(IsElementSelected(Element));
					Selection.Add(Element);
				}
			}
		}
	}
	return Selection;
}

TArray<const FRigBaseComponent*> URigHierarchy::GetSelectedComponents() const
{
	LLM_SCOPE_BYTAG(ControlRig);
	TArray<const FRigBaseComponent*> Selection;

	if(const URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get())
	{
		TArray<const FRigBaseComponent*> SelectedComponents = HierarchyForSelection->GetSelectedComponents();
		for(const FRigBaseComponent* SelectedComponent : SelectedComponents)
		{
			if(const FRigBaseComponent* Component = FindComponent(SelectedComponent->GetKey()))
			{
				Selection.Add(Component);
			}
		}
		return Selection;
	}

	for (const FRigHierarchyKey& SelectedKey : OrderedSelection)
	{
		if(SelectedKey.IsComponent())
		{
			if(const FRigBaseComponent* Component = FindComponent(SelectedKey.GetComponent()))
			{
				ensure(Component->IsSelected());
				Selection.Add(Component);
			}
		}
	}
	return Selection;
}

TArray<FRigElementKey> URigHierarchy::GetSelectedKeys(ERigElementType InTypeFilter) const
{
	LLM_SCOPE_BYTAG(ControlRig);

	if (const URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get())
	{
		return HierarchyForSelection->GetSelectedKeys(InTypeFilter);
	}

	TArray<FRigElementKey> Selection;
	for (const FRigHierarchyKey& SelectedKey : OrderedSelection)
	{
		if (SelectedKey.IsElement())
		{
			if (SelectedKey.GetElement().IsTypeOf(InTypeFilter))
			{
				Selection.Add(SelectedKey.GetElement());
			}
		}
	}

	return Selection;
}

const TArray<FRigHierarchyKey>& URigHierarchy::GetSelectedHierarchyKeys() const
{
	LLM_SCOPE_BYTAG(ControlRig);
	
	if(const URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get())
	{
		return HierarchyForSelection->GetSelectedHierarchyKeys();
	}

	return OrderedSelection;
}

bool URigHierarchy::HasAnythingSelectedByPredicate(TFunctionRef<bool(const FRigElementKey&)> InPredicate) const
{
	if (const URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get())
	{
		return HierarchyForSelection->HasAnythingSelectedByPredicate(InPredicate);
	}

	return OrderedSelection.ContainsByPredicate([InPredicate](const FRigHierarchyKey& SelectedKey)
	{
		if(SelectedKey.IsElement())
		{
			return InPredicate(SelectedKey.GetElement());
		}
		return false;
	});
}

TArray<FRigElementKey> URigHierarchy::GetSelectedKeysByPredicate(TFunctionRef<bool(const FRigElementKey&)> InPredicate) const
{
	if(const URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get())
	{
		return HierarchyForSelection->GetSelectedKeysByPredicate(InPredicate);
	}

	TArray<FRigElementKey> Result;
	for(const FRigHierarchyKey& Key : OrderedSelection)
	{
		if(Key.IsElement())
		{
			if(InPredicate(Key.GetElement()))
			{
				Result.Add(Key.GetElement());
			}
		}
	}
	return Result;
}

FString URigHierarchy::JoinNameSpace_Deprecated(const FString& InLeft, const FString& InRight)
{
	if(InLeft.EndsWith(FRigHierarchyModulePath::NamespaceSeparator_Deprecated))
	{
		return InLeft + InRight;
	}
	return InLeft + FRigHierarchyModulePath::NamespaceSeparator_Deprecated + InRight;
}

FRigName URigHierarchy::JoinNameSpace_Deprecated(const FRigName& InLeft, const FRigName& InRight)
{
	return FRigName(JoinNameSpace_Deprecated(InLeft.ToString(), InRight.ToString()));
}

TPair<FString, FString> URigHierarchy::SplitNameSpace_Deprecated(const FString& InNameSpacedPath, bool bFromEnd)
{
	TPair<FString, FString> Result;
	SplitNameSpace_Deprecated(InNameSpacedPath, &Result.Key, &Result.Value, bFromEnd);
	return Result;
}

TPair<FRigName, FRigName> URigHierarchy::SplitNameSpace_Deprecated(const FRigName& InNameSpacedPath, bool bFromEnd)
{
	const TPair<FString, FString> Result = SplitNameSpace_Deprecated(InNameSpacedPath.GetName(), bFromEnd);
	return {FRigName(Result.Key), FRigName(Result.Value)};
}

bool URigHierarchy::SplitNameSpace_Deprecated(const FString& InNameSpacedPath, FString* OutNameSpace, FString* OutName, bool bFromEnd)
{
	return InNameSpacedPath.Split(FRigHierarchyModulePath::NamespaceSeparator_Deprecated, OutNameSpace, OutName, ESearchCase::CaseSensitive, bFromEnd ? ESearchDir::FromEnd : ESearchDir::FromStart);
}

bool URigHierarchy::SplitNameSpace_Deprecated(const FRigName& InNameSpacedPath, FRigName* OutNameSpace, FRigName* OutName, bool bFromEnd)
{
	FString NameSpace, Name;
	if(SplitNameSpace_Deprecated(InNameSpacedPath.GetName(), &NameSpace, &Name, bFromEnd))
	{
		if(OutNameSpace)
		{
			OutNameSpace->SetName(NameSpace);
		}
		if(OutName)
		{
			OutName->SetName(Name);
		}
		return true;
	}
	return false;
}

int32 URigHierarchy::SetMaxNameLength(int32 InMaxNameLength)
{
	MaxNameLength = InMaxNameLength + UE_RIGHIERARCHY_NUMERIC_SUFFIX_LEN;

	const FHierarchyElementsArray& Elements = GetElements();
	// ensure the new setting suffices current element names
	for(const FRigBaseElement* Element : Elements)
	{
		MaxNameLength = FMath::Max<int32>(MaxNameLength, Element->GetName().Len());
	}
	
	FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();

	// ensure the new setting suffices current component names
	for(FInstancedStruct& InstancedStruct : ElementComponents)
	{
		if(!InstancedStruct.IsValid())
		{
			continue;
		}

		FRigBaseComponent* Component = InstancedStruct.GetMutablePtr<FRigBaseComponent>();
		MaxNameLength = FMath::Max<int32>(MaxNameLength, Component->GetName().Len());
	}

	return MaxNameLength;
}

void URigHierarchy::SanitizeName(FRigName& InOutName, bool bAllowNameSpaces, int32 InMaxNameLength)
{
	// Sanitize the name
	FString SanitizedNameString = InOutName.GetName();
	bool bChangedSomething = false;
	for (int32 i = 0; i < SanitizedNameString.Len(); ++i)
	{
		TCHAR& C = SanitizedNameString[i];

		const bool bGoodChar = FChar::IsAlpha(C) ||					 // Any letter
			(C == '_') || (C == '-') || (C == '.') || (C == '|') ||	 // _  - .  | anytime
			(FChar::IsDigit(C)) ||									 // 0-9 anytime
			((i > 0) && (C== ' '));									 // Space after the first character to support virtual bones

		if (!bGoodChar)
		{
			if(bAllowNameSpaces && (C == FRigHierarchyModulePath::NamespaceSeparatorChar_Deprecated || C == FRigHierarchyModulePath::ModuleNameSuffixChar))
			{
				continue;
			}
			
			C = '_';
			bChangedSomething = true;
		}
	}

	if (SanitizedNameString.Len() > InMaxNameLength)
	{
		SanitizedNameString.LeftChopInline(SanitizedNameString.Len() - InMaxNameLength);
		bChangedSomething = true;
	}

	if(bChangedSomething)
	{
		InOutName.SetName(SanitizedNameString);
	}
}

FRigName URigHierarchy::GetSanitizedName(const FRigName& InName, bool bAllowNameSpaces) const
{
	FRigName Name = InName;
	SanitizeName(Name, bAllowNameSpaces, MaxNameLength);
	return Name;
}

FRigName URigHierarchy::GetSanitizedName(const FRigName& InName, bool bAllowNameSpaces, int32 InMaxNameLength)
{
	FRigName Name = InName;
	SanitizeName(Name, bAllowNameSpaces, InMaxNameLength);
	return Name;
}

bool URigHierarchy::IsNameAvailable(const FRigName& InPotentialNewName, ERigElementType InType, FString* OutErrorMessage) const
{
	// check for fixed keywords
	const FRigElementKey PotentialKey(InPotentialNewName.GetFName(), InType);
	if(PotentialKey == URigHierarchy::GetDefaultParentKey())
	{
		return false;
	}

	if (GetIndex(PotentialKey) != INDEX_NONE)
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("Name already used.");
		}
		return false;
	}

	const FRigName UnsanitizedName = InPotentialNewName;
	if (UnsanitizedName.Len() > GetMaxNameLength())
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("Name too long.");
		}
		return false;
	}

	if (UnsanitizedName.IsNone())
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("None is not a valid name.");
		}
		return false;
	}

	bool bAllowNameSpaces = bAllowNameSpaceWhenSanitizingName;

	// try to find a control rig this belongs to
	const UControlRig* ControlRig = Cast<UControlRig>(GetOuter());
	if(ControlRig == nullptr)
	{
		if(const UBlueprint* Blueprint = GetTypedOuter<UBlueprint>())
		{
			if(const UClass* Class = Blueprint->GeneratedClass)
			{
				ControlRig = Cast<UControlRig>(Class->GetDefaultObject());
			}
		}
	}

	// allow namespaces on default control rigs (non-module and non-modular)
	if(ControlRig)
	{
		if(!ControlRig->IsRigModule() &&
			!ControlRig->GetClass()->IsChildOf(UModularRig::StaticClass()))
		{
			bAllowNameSpaces = true;
		}
	}
	else
	{
		bAllowNameSpaces = true;
	}

	FRigName SanitizedName = UnsanitizedName;
	SanitizeName(SanitizedName, bAllowNameSpaces, GetMaxNameLength());

	if (SanitizedName != UnsanitizedName)
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("Name contains invalid characters.");
		}
		return false;
	}

	return true;
}

bool URigHierarchy::IsDisplayNameAvailable(const FRigElementKey& InParentElement,
	const FRigName& InPotentialNewDisplayName, FString* OutErrorMessage) const
{
	if(InParentElement.IsValid())
	{
		const TArray<FRigElementKey> ChildKeys = GetChildren(InParentElement);
		if(ChildKeys.ContainsByPredicate([&InPotentialNewDisplayName, this](const FRigElementKey& InChildKey) -> bool
		{
			if(const FRigBaseElement* BaseElement = Find(InChildKey))
			{
				if(BaseElement->GetDisplayName() == InPotentialNewDisplayName.GetFName())
				{
					return true;
				}
			}
			return false;
		}))
		{
			if (OutErrorMessage)
			{
				*OutErrorMessage = TEXT("Name already used.");
			}
			return false;
		}
	}

	const FRigName UnsanitizedName = InPotentialNewDisplayName;
	if (UnsanitizedName.Len() > GetMaxNameLength())
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("Name too long.");
		}
		return false;
	}

	if (UnsanitizedName.IsNone())
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("None is not a valid name.");
		}
		return false;
	}

	FRigName SanitizedName = UnsanitizedName;
	SanitizeName(SanitizedName, true, GetMaxNameLength());

	if (SanitizedName != UnsanitizedName)
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("Name contains invalid characters.");
		}
		return false;
	}

	return true;
}

bool URigHierarchy::IsComponentNameAvailable(const FRigElementKey& InElementKey, const FRigName& InPotentialNewName, FString* OutErrorMessage) const
{
	const int32 Count = NumComponents(InElementKey);
	for(int32 Index = 0; Index < Count; Index++)
	{
		if(InPotentialNewName.GetFName() == GetComponentName(InElementKey, Index))
		{
			return false;
		}
	}
	return true;
}

FRigName URigHierarchy::GetSafeNewName(const FRigName& InPotentialNewName, ERigElementType InType, bool bAllowNameSpace) const
{
	FRigName SanitizedName = InPotentialNewName;
	SanitizeName(SanitizedName, bAllowNameSpace, GetMaxNameLength());

	bAllowNameSpaceWhenSanitizingName = bAllowNameSpace;
	if(ExecuteContext)
	{
		const FControlRigExecuteContext& CRContext = ExecuteContext->GetPublicData<FControlRigExecuteContext>();
		if(CRContext.IsRigModule())
		{
			FString LastSegmentName;
			const FRigHierarchyModulePath ModulePath = SanitizedName.ToString();
			if(ModulePath.Split(nullptr, &LastSegmentName))
			{
				SanitizedName = LastSegmentName;
			}
			SanitizedName = CRContext.GetRigModulePrefix() + SanitizedName.GetName();
			bAllowNameSpaceWhenSanitizingName = true;
		}
	}

	if (SanitizedName.Len() > GetMaxNameLength() - UE_RIGHIERARCHY_NUMERIC_SUFFIX_LEN)
	{
		SanitizedName.SetName(SanitizedName.GetName().LeftChop(SanitizedName.Len() - (GetMaxNameLength() - UE_RIGHIERARCHY_NUMERIC_SUFFIX_LEN)));
	}

	// See FRigHierarchySkipNameCheck: the caller guarantees uniqueness, so the sibling scan
	// below would be pure cost.
	if(bSkipNameUniquenessCheck)
	{
		bAllowNameSpaceWhenSanitizingName = false;
		return SanitizedName;
	}

	const FName UniqueName = FRigName(GetUniqueName(*SanitizedName.GetName(), [this, InType](const FName& InName) -> bool
	{
		return IsNameAvailable(InName, InType);
	}));

	bAllowNameSpaceWhenSanitizingName = false;
	return FRigName(UniqueName);
}

FRigName URigHierarchy::GetSafeNewDisplayName(const FRigElementKey& InParentElement, const FRigName& InPotentialNewDisplayName) const
{
	if(InPotentialNewDisplayName.IsNone())
	{
		return FRigName();
	}

	FRigName SanitizedName = InPotentialNewDisplayName;
	SanitizeName(SanitizedName, true, GetMaxNameLength());

	// See FRigHierarchySkipDisplayNameCheck: the caller guarantees uniqueness, so the sibling scan
	// below would be pure cost.
	if(bSkipDisplayNameUniquenessCheck)
	{
		return SanitizedName;
	}

	// this can be nullptr - and that's ok.
	const FRigBaseElement* ParentElement = Find(InParentElement);

	TArray<FRigElementKey> KeysToCheck;

	const TArray<FRigControlElement*>& ControlElements = GetElementsPerType<FRigControlElement>();

	// two paths: if the children are up2date, rely on the previously cached children.
	if(ChildElementCacheTopologyVersion == GetTopologyVersion())
	{
		if(InParentElement.IsValid())
		{
			const TConstArrayView<FRigBaseElement*> Children = GetChildren(ParentElement);
			for(const FRigBaseElement* ChildElement : Children)
			{
				if(ChildElement->IsA<FRigControlElement>())
				{
					KeysToCheck.Add(ChildElement->GetKey());
				}
			}
		}
		else
		{
			// get all of the root control elements
			for(const FRigControlElement* Element : ControlElements)
			{
				if(GetNumberOfParents(Element) == 0)
				{
					KeysToCheck.Add(Element->GetKey());
				}
			}
		}
	}
	else
	{
		// if we enter here we need to find the children for us. first we'll visit all elements
		// and will check for a name collision there. if there is a collision we can rely on the code
		// path based on the KeysToCheck
		bool bHasNameCollision = false;
		KeysToCheck.Reserve(10);

		for(const FRigControlElement* Element : ControlElements)
		{
			if(GetFirstParent(Element) == ParentElement)
			{
				if (const FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
				{
					const FControlSettingsTopology& ControlSettings = GetControlSettingsTopology(ControlElement);
					if(ControlSettings.DisplayName == SanitizedName.GetFName())
					{
						bHasNameCollision = true;
					}
				}
				KeysToCheck.Add(Element->GetKey());
			}
		}

		// early exit - we haven't hit any name collision anywhere
		if(!bHasNameCollision)
		{
			return SanitizedName;
		}
	}

	if (SanitizedName.Len() > GetMaxNameLength() - 4)
	{
		SanitizedName.SetName(SanitizedName.GetName().LeftChop(SanitizedName.Len() - (GetMaxNameLength() - 4)));
	}

	TArray<FString> DisplayNames;
	Algo::Transform(KeysToCheck, DisplayNames, [this](const FRigElementKey& InKey) -> FString
	{
		if(const FRigControlElement* ControlElement = Find<FRigControlElement>(InKey))
		{
			return ControlElement->GetDisplayName().ToString();
		}
		return FString();
	});

	const FName UniqueName = FRigName(GetUniqueName(*SanitizedName.GetName(), [this, &DisplayNames](const FName& InName) -> bool
	{
		return !DisplayNames.Contains(InName);
	}));

	return UniqueName;
}

FRigName URigHierarchy::GetSafeNewComponentName(const FRigElementKey& InElementKey, const FRigName& InPotentialNewName) const
{
	if(InPotentialNewName.IsNone())
	{
		return FRigName();
	}

	FRigName SanitizedName = InPotentialNewName;
	SanitizeName(SanitizedName, true, GetMaxNameLength());

	if (SanitizedName.Len() > GetMaxNameLength() - 4)
	{
		SanitizedName.SetName(SanitizedName.GetName().LeftChop(SanitizedName.Len() - (GetMaxNameLength() - 4)));
	}

	const FName UniqueName = FRigName(GetUniqueName(*SanitizedName.GetName(), [this, InElementKey](const FName& InName) -> bool
	{
		return IsComponentNameAvailable(InElementKey, InName);
	}));

	return FRigName(UniqueName);
}

FText URigHierarchy::GetDisplayNameForUI(const FRigBaseElement* InElement, EElementNameDisplayMode InNameMode) const
{
	check(InElement);

#if WITH_EDITOR
	
	const FName& OriginalDisplayName = InElement->GetDisplayName();
	FName DisplayName = OriginalDisplayName;
	
	if(CVarControlRigEnableOverrides.GetValueOnAnyThread())
	{
		if(const FRigControlElement* ControlElement = Cast<FRigControlElement>(InElement))
		{
			if(UControlRig* ControlRig = GetTypedOuter<UControlRig>())
			{
				static const FString DisplayNamePath =
					FString(GET_MEMBER_NAME_STRING_CHECKED(FRigControlElement, TopologyControlSettings)) +
					FControlRigOverrideValue::PathSeparator +
					GET_MEMBER_NAME_STRING_CHECKED(FControlSettingsTopology, DisplayName);
				for(const UControlRigOverrideAsset* OverrideAsset : ControlRig->OverrideAssets)
				{
					if(OverrideAsset)
					{
						if(const FControlRigOverrideValue* Override = OverrideAsset->Overrides.Find(DisplayNamePath, ControlElement->GetFName()))
						{
							ensureMsgf(Override->GetLeafProperty()->IsA<FNameProperty>(), TEXT("Encountered an override property that's not a FName."));
							if(const FName* DisplayNameFromOverride = Override->GetData<FName>())
							{
								if(!DisplayNameFromOverride->IsNone())
								{
									DisplayName = *DisplayNameFromOverride;
								}
							}
						}
					}
				}
			}
		}
	}
	
	FString DisplayNameString = DisplayName.ToString();
	
	const FRigHierarchyModulePath ModulePath(DisplayNameString);
	ModulePath.Split(nullptr, &DisplayNameString);

	if(InNameMode == EElementNameDisplayMode::AssetDefault)
	{
		InNameMode = EElementNameDisplayMode::Auto;

		if(const UControlRig* ControlRig = Cast<UControlRig>(GetOuter()))
		{
			InNameMode = ControlRig->HierarchySettings.ElementNameDisplayMode;
		}
	}

	bool bIncludeModuleName;
	switch(InNameMode)
	{
		case EElementNameDisplayMode::Auto:
		{
			bIncludeModuleName = !HasUniqueShortName(InElement);
			break;
		}
		case EElementNameDisplayMode::ForceShort:
		{
			bIncludeModuleName = false;
			break;
		}
		case EElementNameDisplayMode::ForceLong:
		default:
		{
			bIncludeModuleName = true;
			break;
		}
	}
	if(bIncludeModuleName)
	{
		const FName ModuleName = GetNameMetadata(InElement->Key, ModuleMetadataName, NAME_None);
		if(!ModuleName.IsNone())
		{
			static const FText ModulePathDisplayFormat = NSLOCTEXT("URigHierarchy", "ModulePathDisplayFormat", "{0} / {1}");
			return FText::Format(ModulePathDisplayFormat, FText::FromName(ModuleName), FText::FromString(DisplayNameString));
		}
	}

	return FText::FromString(*DisplayNameString);
#else

	return FText::FromName(InElement->GetFName());

#endif
}

FText URigHierarchy::GetDisplayNameForUI(const FRigElementKey& InKey, EElementNameDisplayMode InNameMode) const
{
	if(const FRigBaseElement* Element = Find(InKey))
	{
		return GetDisplayNameForUI(Element, InNameMode);
	}
	return FText();
}

int32 URigHierarchy::GetPoseVersion(const FRigElementKey& InKey) const
{
	const FRigTransformElement* TransformElement = Find<FRigTransformElement>(InKey);
	return GetPoseVersion(TransformElement);
}

int32 URigHierarchy::GetPoseVersion(const FRigTransformElement* InTransformElement) const
{
	return InTransformElement && InTransformElement->Index > INDEX_NONE ? GetPoseVersion(InTransformElement->Index) : INDEX_NONE;
}

FEdGraphPinType URigHierarchy::GetControlPinType(FRigControlElement* InControlElement) const
{
	check(InControlElement);
	return GetControlPinType(GetControlType(InControlElement));
}

FEdGraphPinType URigHierarchy::GetControlPinType(ERigControlType ControlType)
{
	LLM_SCOPE_BYTAG(ControlRig);

	// local copy of UEdGraphSchema_K2::PC_ ... static members
	static const FName PC_Boolean(TEXT("bool"));
	static const FName PC_Float(TEXT("float"));
	static const FName PC_Int(TEXT("int"));
	static const FName PC_Struct(TEXT("struct"));
	static const FName PC_Real(TEXT("real"));

	FEdGraphPinType PinType;

	switch(ControlType)
	{
		case ERigControlType::Bool:
		{
			PinType.PinCategory = PC_Boolean;
			break;
		}
		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
		{
			PinType.PinCategory = PC_Real;
			PinType.PinSubCategory = PC_Float;
			break;
		}
		case ERigControlType::Integer:
		{
			PinType.PinCategory = PC_Int;
			break;
		}
		case ERigControlType::Vector2D:
		{
			PinType.PinCategory = PC_Struct;
			PinType.PinSubCategoryObject = TBaseStructure<FVector2D>::Get();
			break;
		}
		case ERigControlType::Position:
		case ERigControlType::Scale:
		{
			PinType.PinCategory = PC_Struct;
			PinType.PinSubCategoryObject = TBaseStructure<FVector>::Get();
			break;
		}
		case ERigControlType::Rotator:
		{
			PinType.PinCategory = PC_Struct;
			PinType.PinSubCategoryObject = TBaseStructure<FRotator>::Get();
			break;
		}
		case ERigControlType::Transform:
		case ERigControlType::TransformNoScale:
		case ERigControlType::EulerTransform:
		{
			PinType.PinCategory = PC_Struct;
			PinType.PinSubCategoryObject = TBaseStructure<FTransform>::Get();
			break;
		}
	}

	return PinType;
}

FString URigHierarchy::GetControlPinDefaultValue(FRigControlElement* InControlElement, bool bForEdGraph, ERigControlValueType InValueType) const
{
	check(InControlElement);
	LLM_SCOPE_BYTAG(ControlRig);

	const FControlSettingsTopology& TopologyControlSettings = GetControlSettingsTopology(InControlElement);

	FRigControlValue Value = GetControlValue(InControlElement, InValueType);
	switch(TopologyControlSettings.ControlType)
	{
		case ERigControlType::Bool:
		{
			return Value.ToString<bool>();
		}
		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
		{
			return Value.ToString<float>();
		}
		case ERigControlType::Integer:
		{
			return Value.ToString<int32>();
		}
		case ERigControlType::Vector2D:
		{
			const FVector3f Vector = Value.Get<FVector3f>();
			const FVector2D Vector2D(Vector.X, Vector.Y);

			if(bForEdGraph)
			{
				return Vector2D.ToString();
			}

			FString Result;
			TBaseStructure<FVector2D>::Get()->ExportText(Result, &Vector2D, nullptr, nullptr, PPF_None, nullptr);
			return Result;
		}
		case ERigControlType::Position:
		case ERigControlType::Scale:
		{
			if(bForEdGraph)
			{
				// NOTE: We can not use ToString() here since the FDefaultValueHelper::IsStringValidVector used in
				// EdGraphSchema_K2 expects a string with format '#,#,#', while FVector:ToString is returning the value
				// with format 'X=# Y=# Z=#'				
				const FVector Vector(Value.Get<FVector3f>());
				return FString::Printf(TEXT("%3.3f,%3.3f,%3.3f"), Vector.X, Vector.Y, Vector.Z);
			}
			return Value.ToString<FVector>();
		}
		case ERigControlType::Rotator:
		{
				if(bForEdGraph)
				{
					// NOTE: se explanations above for Position/Scale
					const FRotator Rotator = FRotator::MakeFromEuler((FVector)Value.GetRef<FVector3f>());
					return FString::Printf(TEXT("%3.3f,%3.3f,%3.3f"), Rotator.Pitch, Rotator.Yaw, Rotator.Roll);
				}
				return Value.ToString<FRotator>();
		}
		case ERigControlType::Transform:
		case ERigControlType::TransformNoScale:
		case ERigControlType::EulerTransform:
		{
			const FTransform Transform = Value.GetAsTransform(
				TopologyControlSettings.ControlType,
				TopologyControlSettings.PrimaryAxis);
				
			if(bForEdGraph)
			{
				return Transform.ToString();
			}

			FString Result;
			TBaseStructure<FTransform>::Get()->ExportText(Result, &Transform, nullptr, nullptr, PPF_None, nullptr);
			return Result;
		}
		default:
		{
			ensureMsgf(false, TEXT("Unhandled ERigControlType value %d in GetControlPinDefaultValue"), (int32)TopologyControlSettings.ControlType);
			break;
		}
	}
	return FString();
}

TArray<FRigElementKey> URigHierarchy::GetChildren(FRigElementKey InKey, bool bRecursive) const
{
	LLM_SCOPE_BYTAG(ControlRig);

	if (bRecursive)
	{
		return ConvertElementsToKeys(GetChildren(Find(InKey), true));
	}
	else
	{
		return ConvertElementsToKeys(GetChildren(Find(InKey)));
	}
}

FRigBaseElementChildrenArray URigHierarchy::GetActiveChildren(const FRigBaseElement* InElement, bool bRecursive, bool bInitial) const
{
	TArray<FRigBaseElement*> Children;

	TArray<const FRigBaseElement*> ToProcess;
	ToProcess.Push(InElement);

	while (!ToProcess.IsEmpty())
	{
		const FRigBaseElement* CurrentParent = ToProcess.Pop();
		TArray<FRigBaseElement*> CurrentChildren;
		if (CurrentParent)
		{
			CurrentChildren = GetChildren(CurrentParent);
			if (CurrentParent->GetKey() == URigHierarchy::GetWorldSpaceReferenceKey())
			{
				CurrentChildren.Append(GetFilteredElements<FRigBaseElement>([this, bInitial](const FRigBaseElement* Element)
				{
					return !Element->GetKey().IsTypeOf(ERigElementType::Reference) && GetActiveParent(Element, bInitial) == nullptr;
				}));
			}
		}
		else
		{
			CurrentChildren = GetFilteredElements<FRigBaseElement>([this, bInitial](const FRigBaseElement* Element)
			{
				return !Element->GetKey().IsTypeOf(ERigElementType::Reference) && GetActiveParent(Element, bInitial) == nullptr;
			});
		}
		const FRigElementKey ParentKey = CurrentParent ? CurrentParent->GetKey() : URigHierarchy::GetWorldSpaceReferenceKey();
		for (const FRigBaseElement* Child : CurrentChildren)
		{
			const FRigBaseElement* ThisParent = GetActiveParent(Child, bInitial);
			const FRigElementKey ThisParentKey = ThisParent ? ThisParent->GetKey() : URigHierarchy::GetWorldSpaceReferenceKey();
			if (ThisParentKey == ParentKey)
			{
				Children.Add(const_cast<FRigBaseElement*>(Child));
				if (bRecursive)
				{
					ToProcess.Push(Child);
				}
			}
		}
	}
	
	return FRigBaseElementChildrenArray(Children);
}

TArray<int32> URigHierarchy::GetChildren(int32 InIndex, bool bRecursive) const
{
	LLM_SCOPE_BYTAG(ControlRig);

	const FHierarchyElementsArray& Elements = GetElements();

	if (!ensure(Elements.IsValidIndex(InIndex)))
	{
		return {};
	}
	
	TArray<int32> ChildIndices;
	ConvertElementsToIndices(GetChildren(Elements[InIndex]), ChildIndices);

	if (bRecursive)
	{
		// Go along the children array and add all children. Once we stop adding children, the traversal index
		// will reach the end and we're done.
		for(int32 TraversalIndex = 0; TraversalIndex != ChildIndices.Num(); TraversalIndex++)
		{
			ConvertElementsToIndices(GetChildren(Elements[ChildIndices[TraversalIndex]]), ChildIndices);
		}
	}
	return ChildIndices;
}

TConstArrayView<FRigBaseElement*> URigHierarchy::GetChildren(const FRigBaseElement* InElement) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InElement)
	{
		EnsureCachedChildrenAreCurrent();

		if (InElement->ChildCacheIndex != INDEX_NONE)
		{
			const FChildElementOffsetAndCount& OffsetAndCount = ChildElementOffsetAndCountCache[InElement->ChildCacheIndex];
			return TConstArrayView<FRigBaseElement*>(&ChildElementCache[OffsetAndCount.Offset], OffsetAndCount.Count);
		}
	}
	return {};
}

TArrayView<FRigBaseElement*> URigHierarchy::GetChildren(const FRigBaseElement* InElement)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InElement)
	{
		EnsureCachedChildrenAreCurrent();

		if (InElement->ChildCacheIndex != INDEX_NONE)
		{
			const FChildElementOffsetAndCount& OffsetAndCount = ChildElementOffsetAndCountCache[InElement->ChildCacheIndex];
			return TArrayView<FRigBaseElement*>(&ChildElementCache[OffsetAndCount.Offset], OffsetAndCount.Count);
		}
	}
	return {};
}

FRigBaseElementChildrenArray URigHierarchy::GetChildren(const FRigBaseElement* InElement, bool bRecursive) const
{
	LLM_SCOPE_BYTAG(ControlRig);

	FRigBaseElementChildrenArray Children;

	Children.Append(GetChildren(InElement));

	if (bRecursive)
	{
		// Go along the children array and add all children. Once we stop adding children, the traversal index
		// will reach the end and we're done.
		for(int32 TraversalIndex = 0; TraversalIndex != Children.Num(); TraversalIndex++)
		{
			Children.Append(GetChildren(Children[TraversalIndex]));
		}
	}
	
	return Children;
}

TArray<FRigElementKey> URigHierarchy::GetParents(FRigElementKey InKey, bool bRecursive) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	const FRigBaseElementParentArray& Parents = GetParents(Find(InKey), bRecursive);
	TArray<FRigElementKey> Keys;
	for(const FRigBaseElement* Parent : Parents)
	{
		Keys.Add(Parent->Key);
	}
	return Keys;
}

TArray<int32> URigHierarchy::GetParents(int32 InIndex, bool bRecursive) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	const FRigBaseElementParentArray& Parents = GetParents(Get(InIndex), bRecursive);
	TArray<int32> Indices;
	for(const FRigBaseElement* Parent : Parents)
	{
		Indices.Add(Parent->Index);
	}
	return Indices;
}

FRigBaseElementParentArray URigHierarchy::GetParents(const FRigBaseElement* InElement, bool bRecursive) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	FRigBaseElementParentArray Parents;

	if(const FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(InElement))
	{
		if(SingleParentElement->HasParent())
		{
			Parents.Add(const_cast<FRigTransformElement*>(SingleParentElement->GetParent()));
		}
	}
	else if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InElement))
	{
		const TArray<FRigElementParentConstraintTopology>& ParentConstraints = GetRigElementParentConstraintsTopology(MultiParentElement);
		Parents.Reserve(ParentConstraints.Num());
		for(const FRigElementParentConstraintTopology& ParentConstraint : ParentConstraints)
		{
			Parents.Add(const_cast<FRigTransformElement*>(ParentConstraint.GetParent()));
		}
	}

	if(bRecursive)
	{
		const int32 CurrentNumberParents = Parents.Num();
		for(int32 ParentIndex = 0;ParentIndex < CurrentNumberParents; ParentIndex++)
		{
			const FRigBaseElementParentArray GrandParents = GetParents(Parents[ParentIndex], bRecursive);
			for (FRigBaseElement* GrandParent : GrandParents)
			{
				Parents.AddUnique(GrandParent);
			}
		}
	}

	return Parents;
}

FRigElementKey URigHierarchy::GetDefaultParent(FRigElementKey InKey) const
{
	if (DefaultParentCacheTopologyVersion != GetTopologyVersion())
	{
		DefaultParentPerElement.Reset();
		DefaultParentCacheTopologyVersion = GetTopologyVersion();
	}
	
	FRigElementKey DefaultParent;
	if(const FRigElementKey* DefaultParentPtr = DefaultParentPerElement.Find(InKey))
	{
		DefaultParent = *DefaultParentPtr;
	}
	else
	{
		DefaultParent = GetFirstParent(InKey);
		DefaultParentPerElement.Add(InKey, DefaultParent);
	}
	return DefaultParent;
}

FRigElementKey URigHierarchy::GetFirstParent(FRigElementKey InKey) const
{
	if(FRigBaseElement* FirstParent = GetFirstParent(Find(InKey)))
	{
		return FirstParent->Key;
	}
	return FRigElementKey();
}

int32 URigHierarchy::GetFirstParent(int32 InIndex) const
{
	if(FRigBaseElement* FirstParent = GetFirstParent(Get(InIndex)))
	{
		return FirstParent->Index;
	}
	return INDEX_NONE;
}

FRigBaseElement* URigHierarchy::GetFirstParent(const FRigBaseElement* InElement) const
{
	if (InElement == nullptr)
	{
		return nullptr;
	}
	if (InElement->IsTypeOf(ERigElementType::TransformTypes))
	{
		if (InElement->IsTypeOf(ERigElementType::MultiParentTypes))
		{
			const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InElement);
			const TArray<FRigElementParentConstraintTopology>& ParentConstraints = GetRigElementParentConstraintsTopology(MultiParentElement);
			if (ParentConstraints.Num() > 0)
			{
				return const_cast<FRigTransformElement*>(ParentConstraints[0].GetParent());
			}
		}
		else // Single parent elements
		{
			const FRigSingleParentElement* SingleParentElement = CastChecked<const FRigSingleParentElement>(InElement);
			if (SingleParentElement->HasParent())
			{
				return const_cast<FRigTransformElement*>(SingleParentElement->GetParent());
			}
		}
	}

	return nullptr;
}

int32 URigHierarchy::GetNumberOfParents(FRigElementKey InKey) const
{
	return GetNumberOfParents(Find(InKey));
}

int32 URigHierarchy::GetNumberOfParents(int32 InIndex) const
{
	return GetNumberOfParents(Get(InIndex));
}

int32 URigHierarchy::GetNumberOfParents(const FRigBaseElement* InElement) const
{
	if(InElement == nullptr)
	{
		return 0;
	}

	if (InElement->IsTypeOf(ERigElementType::TransformTypes))
	{
		if (InElement->IsTypeOf(ERigElementType::MultiParentTypes))
		{
			const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InElement);
			const TArray<FRigElementParentConstraintTopology>& ParentConstraints = GetRigElementParentConstraintsTopology(MultiParentElement);
			return ParentConstraints.Num();
		}
		else
		{
			return CastChecked<const FRigSingleParentElement>(InElement)->HasParent() ? 1 : 0;
		}
	}

	return 0;
}

FRigElementWeight URigHierarchy::GetParentWeight(FRigElementKey InChild, FRigElementKey InParent, bool bInitial) const
{
	return GetParentWeight(Find(InChild), Find(InParent), bInitial);
}

FRigElementWeight URigHierarchy::GetParentWeight(const FRigBaseElement* InChild, const FRigBaseElement* InParent, bool bInitial) const
{
	if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		const int32 ParentIndex = GetRigElementParentConstraintIndexInElement(MultiParentElement, InParent->GetKey());
		if(ParentIndex != INDEX_NONE)
		{
			return GetParentWeight(InChild, ParentIndex, bInitial);
		}
	}
	return FRigElementWeight(FLT_MAX);
}

FRigElementWeight URigHierarchy::GetParentWeight(const FRigBaseElement* InChild, int32 InParentIndex, bool bInitial) const
{
	if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		const TArray<FRigElementParentConstraintData>& ParentConstraintsData = GetRigElementParentConstraintsData(MultiParentElement);
		if(ParentConstraintsData.IsValidIndex(InParentIndex))
		{
			if(bInitial)
			{
				return ParentConstraintsData[InParentIndex].GetInitialWeight();
			}
			else
			{
				return ParentConstraintsData[InParentIndex].GetCurrentWeight();
			}
		}
	}
	return FRigElementWeight(FLT_MAX);
}

TArray<FRigElementWeight> URigHierarchy::GetParentWeightArray(FRigElementKey InChild, bool bInitial) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	return GetParentWeightArray(Find(InChild), bInitial);
}

TArray<FRigElementWeight> URigHierarchy::GetParentWeightArray(const FRigBaseElement* InChild, bool bInitial) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	
	TArray<FRigElementWeight> Weights;
	if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		const TArray<FRigElementParentConstraintData>& ParentConstraintsData = GetRigElementParentConstraintsData(MultiParentElement);
		for(int32 ParentIndex = 0; ParentIndex < ParentConstraintsData.Num(); ParentIndex++)
		{
			if(bInitial)
			{
				Weights.Add(ParentConstraintsData[ParentIndex].GetInitialWeight());
			}
			else
			{
				Weights.Add(ParentConstraintsData[ParentIndex].GetCurrentWeight());
			}
		}
	}
	return Weights;
}

FRigElementKey URigHierarchy::GetActiveParent(const FRigElementKey& InKey, bool bReferenceKey, bool bInitial) const
{
	if(FRigBaseElement* Parent = GetActiveParent(Find(InKey), bInitial))
	{
		if (bReferenceKey && Parent->GetKey() == GetDefaultParent(InKey))
		{
			return URigHierarchy::GetDefaultParentKey();
		}
		return Parent->Key;
	}

	if (bReferenceKey)
	{
		return URigHierarchy::GetWorldSpaceReferenceKey();
	}

	return FRigElementKey();
}

int32 URigHierarchy::GetActiveParent(int32 InIndex, bool bInitial) const
{
	if(FRigBaseElement* Parent = GetActiveParent(Get(InIndex), bInitial))
	{
		return Parent->Index;
	}
	return INDEX_NONE;
}

FRigBaseElement* URigHierarchy::GetActiveParent(const FRigBaseElement* InElement, bool bInitial) const
{
	if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InElement))
	{
		const TArray<FRigElementWeight> ParentWeights = GetParentWeightArray(InElement, bInitial);
		if (ParentWeights.Num() > 0)
		{
			const FRigBaseElementParentArray ParentKeys = GetParents(InElement);
			check(ParentKeys.Num() == ParentWeights.Num());

			auto FindParentAffecting = [this, &ParentKeys, &ParentWeights](const FRigElementWeight& InChannels) -> FRigBaseElement*
			{
				for (int32 ParentIndex = 0; ParentIndex < ParentKeys.Num(); ParentIndex++)
				{
					const FRigElementWeight& ParentWeight = ParentWeights[ParentIndex];
					const bool bAffectsChannels =
						(InChannels.AffectsLocation() && ParentWeight.AffectsLocation()) ||
						(InChannels.AffectsRotation() && ParentWeight.AffectsRotation()) ||
						(InChannels.AffectsScale() && ParentWeight.AffectsScale());

					if (!bAffectsChannels)
					{
						continue;
					}
					if (GetElements().IsValidIndex(ParentKeys[ParentIndex]->GetIndex()))
					{
						return GetElements()[ParentKeys[ParentIndex]->GetIndex()];
					}
				}
				return nullptr;
			};

			// an element that only switches some of its channels (see GetSpaceSwitchChannels) keeps
			// its remaining channels on the parent it was switched away from, so the space the user
			// picked is the one driving the switchable channels.
			if (FRigBaseElement* ActiveParent = FindParentAffecting(GetSpaceSwitchChannels(InElement)))
			{
				return ActiveParent;
			}

			const FRigElementWeight AllChannels(1.f);
			return FindParentAffecting(AllChannels);
		}
		return nullptr;
	}

	return GetFirstParent(InElement);
}

FRigBaseElementParentArray URigHierarchy::GetActiveParents(const FRigBaseElement* InElement, bool bInitial) const
{
	if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InElement))
	{
		TArray<FRigBaseElement*> Parents;
		const TArray<FRigElementWeight> ParentWeights = GetParentWeightArray(InElement, bInitial);
		if (ParentWeights.Num() > 0)
		{
			const FRigBaseElementParentArray ParentKeys = GetParents(InElement);
			check(ParentKeys.Num() == ParentWeights.Num());
			for (int32 ParentIndex = 0; ParentIndex < ParentKeys.Num(); ParentIndex++)
			{
				if (ParentWeights[ParentIndex].IsAlmostZero())
				{
					continue;
				}
				if (GetElements().IsValidIndex(ParentKeys[ParentIndex]->GetIndex()))
				{
					Parents.Add(GetElements()[ParentKeys[ParentIndex]->GetIndex()]);
				}
			}
		}
		return FRigBaseElementParentArray(Parents);
	}

	if (FRigBaseElement* Parent = GetFirstParent(InElement))
	{
		return {Parent};
	}
	
	return {};
}

FName URigHierarchy::GetDisplayLabelForParent(const FRigElementKey& InChildKey, const FRigElementKey& InParentKey) const
{
	if(InParentKey == GetDefaultParentKey())
	{
		return DefaultParentKeyLabel.Resolve();
	}
	if(InParentKey == GetWorldSpaceReferenceKey())
	{
		return WorldSpaceKeyLabel.Resolve();
	}

	if(!InChildKey.IsValid() || !InParentKey.IsValid())
	{
		return NAME_None;
	}

	if(const FRigControlElement* ControlElement = Find<FRigControlElement>(InChildKey))
	{
		if(const FRigElementKeyWithLabel* AvailableSpace = GetControlAvailableSpaces(ControlElement).FindByKey(InParentKey))
		{
			if(!AvailableSpace->Label.IsNone())
			{
				return AvailableSpace->Label;
			}
		}
	}
	if(const FRigMultiParentElement* MultiParentElement = Find<FRigMultiParentElement>(InChildKey))
	{
		const int32 ParentIndex = GetRigElementParentConstraintIndexInElement(MultiParentElement, InParentKey);
		if (ParentIndex != INDEX_NONE)
		{
			if(GetDefaultParent(InChildKey) == InParentKey)
			{
				return DefaultParentKeyLabel.Resolve();
			}
			
			const TArray<FRigElementParentConstraintTopology>& ParentConstraints = GetRigElementParentConstraintsTopology(MultiParentElement);
			const FName& Label = ParentConstraints[ParentIndex].GetDisplayLabel();
			if(!Label.IsNone())
			{
				return Label;
			}
		}
	}

	return InParentKey.Name;
}

bool URigHierarchy::SetParentWeight(FRigElementKey InChild, FRigElementKey InParent, FRigElementWeight InWeight, bool bInitial, bool bAffectChildren)
{
	return SetParentWeight(Find(InChild), Find(InParent), InWeight, bInitial, bAffectChildren);
}

bool URigHierarchy::SetParentWeight(FRigBaseElement* InChild, const FRigBaseElement* InParent, FRigElementWeight InWeight, bool bInitial, bool bAffectChildren)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		const int32 ParentIndex = GetRigElementParentConstraintIndexInElement(MultiParentElement, InParent->GetKey());
		if (ParentIndex != INDEX_NONE)
		{
			return SetParentWeight(InChild, ParentIndex, InWeight, bInitial, bAffectChildren);
		}
	}
	return false;
}

bool URigHierarchy::SetParentWeight(FRigBaseElement* InChild, int32 InParentIndex, FRigElementWeight InWeight, bool bInitial, bool bAffectChildren)
{
	LLM_SCOPE_BYTAG(ControlRig);
	using namespace ERigTransformType;

	if(FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		TArray<FRigElementParentConstraintData>& ParentConstraintsData = GetRigElementParentConstraintsData(MultiParentElement);
		if(ParentConstraintsData.IsValidIndex(InParentIndex))
		{
			if(const FRigControlElement* ControlElement = Cast<FRigControlElement>(MultiParentElement))
			{
				// animation channels cannot change their parent weights, 
				// they are not 3d things - so multi parenting doesn't matter for transforms.
				if(ControlElement->IsAnimationChannel())
				{
					return false;
				}
			}
			
			FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

			InWeight.Location = FMath::Max(InWeight.Location, 0.f);
			InWeight.Rotation = FMath::Max(InWeight.Rotation, 0.f);
			InWeight.Scale = FMath::Max(InWeight.Scale, 0.f);

			const FRigElementWeight& TargetWeight = ParentConstraintsData[InParentIndex].GetWeight(bInitial);
			if(FMath::IsNearlyZero(InWeight.Location - TargetWeight.Location) &&
				FMath::IsNearlyZero(InWeight.Rotation - TargetWeight.Rotation) &&
				FMath::IsNearlyZero(InWeight.Scale - TargetWeight.Scale))
			{
				return false;
			}

			// if we are setting a weight affecting the hierarchy
			// we need to guard against cycles
			if (!bInitial && !InWeight.IsAlmostZero())
			{
				const TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetRigElementParentConstraintsTopology(MultiParentElement);
				if (!CanSwitchToParent(
					InChild->GetKey(),
					ParentConstraintsTopology[InParentIndex].GetParentElementKey()))
				{
					return false;
				}
			}
			
			const ERigTransformType::Type LocalType = bInitial ? InitialLocal : CurrentLocal;
			const ERigTransformType::Type GlobalType = SwapLocalAndGlobal(LocalType);

			const ERigTransformType::Type TransformType = bAffectChildren ? LocalType : GlobalType;
			
			GetParentTransform(MultiParentElement, TransformType);
			if (FRigControlElement* ControlElement = Cast<FRigControlElement>(MultiParentElement))
			{
				GetControlOffsetTransform(ControlElement, TransformType);
			}
			GetTransform(MultiParentElement, TransformType);
			MarkElementTransformDirty(HierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, SwapLocalAndGlobal(TransformType));

			ParentConstraintsData[InParentIndex].SetWeight(InWeight, bInitial);

			if(FRigControlElement* ControlElement = Cast<FRigControlElement>(MultiParentElement))
			{
				MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, GlobalType);
			}

			PropagateDirtyFlags(MultiParentElement, ERigTransformType::IsInitial(LocalType), bAffectChildren);
			EnsureCacheValidity();
			IncrementParentWeightVersion();
			
#if WITH_EDITOR
			if (!bPropagatingChange)
			{
				TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);

				ForEachListeningHierarchy([this, LocalType, InChild, InParentIndex, InWeight, bInitial, bAffectChildren](const FRigHierarchyListener& Listener)
				{
					if(!bForcePropagation && !Listener.ShouldReactToChange(LocalType))
					{
						return;
					}

					if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
					{
						if(FRigBaseElement* ListeningElement = ListeningHierarchy->Find(InChild->GetKey()))
						{
							ListeningHierarchy->SetParentWeight(ListeningElement, InParentIndex, InWeight, bInitial, bAffectChildren);
						}
					}
				});
			}
#endif

			Notify(ERigHierarchyNotification::ParentWeightsChanged, MultiParentElement);
			return true;
		}
	}
	return false;
}

bool URigHierarchy::SetParentWeightArray(FRigElementKey InChild, TArray<FRigElementWeight> InWeights, bool bInitial,
	bool bAffectChildren)
{
	return SetParentWeightArray(Find(InChild), InWeights, bInitial, bAffectChildren);
}

bool URigHierarchy::SetParentWeightArray(FRigBaseElement* InChild, const TArray<FRigElementWeight>& InWeights,
	bool bInitial, bool bAffectChildren)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InWeights.Num() == 0)
	{
		return false;
	}
	
	TArrayView<const FRigElementWeight> View(InWeights.GetData(), InWeights.Num());
	return SetParentWeightArray(InChild, View, bInitial, bAffectChildren);
}

bool URigHierarchy::SetParentWeightArray(FRigBaseElement* InChild,  const TArrayView<const FRigElementWeight>& InWeights,
	bool bInitial, bool bAffectChildren)
{
	LLM_SCOPE_BYTAG(ControlRig);
	using namespace ERigTransformType;

	if(FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		if(const FRigControlElement* ControlElement = Cast<FRigControlElement>(MultiParentElement))
		{
			// animation channels cannot change their parent weights, 
			// they are not 3d things - so multi parenting doesn't matter for transforms.
			if(ControlElement->IsAnimationChannel())
			{
				return false;
			}
		}

		TArray<FRigElementParentConstraintData>& ParentConstraintsData = GetRigElementParentConstraintsData(MultiParentElement);
		const TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetRigElementParentConstraintsTopology(MultiParentElement);
		check(ParentConstraintsTopology.Num() == ParentConstraintsData.Num());
		if(ParentConstraintsData.Num() == InWeights.Num())
		{
			TArray<FRigElementWeight> InputWeights;
			InputWeights.Reserve(InWeights.Num());

			bool bFoundDifference = false;
			for(int32 WeightIndex=0; WeightIndex < InWeights.Num(); WeightIndex++)
			{
				FRigElementWeight InputWeight = InWeights[WeightIndex];
				InputWeight.Location = FMath::Max(InputWeight.Location, 0.f);
				InputWeight.Rotation = FMath::Max(InputWeight.Rotation, 0.f);
				InputWeight.Scale = FMath::Max(InputWeight.Scale, 0.f);
				InputWeights.Add(InputWeight);

				const FRigElementWeight& TargetWeight = bInitial?
					ParentConstraintsData[WeightIndex].GetInitialWeight() :
					ParentConstraintsData[WeightIndex].GetCurrentWeight();

				if(!FMath::IsNearlyZero(InputWeight.Location - TargetWeight.Location) ||
					!FMath::IsNearlyZero(InputWeight.Rotation - TargetWeight.Rotation) ||
					!FMath::IsNearlyZero(InputWeight.Scale - TargetWeight.Scale))
				{
					bFoundDifference = true;
				}
			}

			if(!bFoundDifference)
			{
				return false;
			}
			
			FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

			const ERigTransformType::Type LocalType = bInitial ? InitialLocal : CurrentLocal;
			const ERigTransformType::Type GlobalType = SwapLocalAndGlobal(LocalType);
			const ERigTransformType::Type TransformType = bAffectChildren ? LocalType : GlobalType;
			const ERigTransformType::Type OpposedType = ERigTransformType::SwapLocalAndGlobal(TransformType);

			GetTransform(MultiParentElement, TransformType);
			MarkElementTransformDirty(HierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, OpposedType);

			// Propagate before switching parent to make sure all children have a clean state
			PropagateDirtyFlags(MultiParentElement, bInitial, bAffectChildren, true, false);

			// first set all the zero weights
			for(int32 WeightIndex=0; WeightIndex < InWeights.Num(); WeightIndex++)
			{
				if (!InWeights[WeightIndex].IsAlmostZero())
				{
					continue;
				}
				
				ParentConstraintsData[WeightIndex].SetWeight(InputWeights[WeightIndex], bInitial);
			}

			IncrementParentWeightVersion();

			// now set all the non-zero weights
			for(int32 WeightIndex=0; WeightIndex < InWeights.Num(); WeightIndex++)
			{
				if (InWeights[WeightIndex].IsAlmostZero())
				{
					continue;
				}

				if (!bInitial)
				{
					if (!CanSwitchToParent(InChild->GetKey(), ParentConstraintsTopology[WeightIndex].GetParentElementKey()))
					{
						return false;
					}
				}

				ParentConstraintsData[WeightIndex].SetWeight(InputWeights[WeightIndex], bInitial);
			}

			if(FRigControlElement* ControlElement = Cast<FRigControlElement>(MultiParentElement))
			{
				// marking Global dirty without cleaning Local first would leave both flags dirty
				// and break the single-source-of-truth invariant the resolution paths rely on.
				GetControlOffsetTransform(ControlElement, LocalType);
				MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, GlobalType);
				GetControlShapeTransform(ControlElement, LocalType);
				MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, GlobalType);
			}

			PropagateDirtyFlags(MultiParentElement, ERigTransformType::IsInitial(LocalType), bAffectChildren);
			EnsureCacheValidity();
			IncrementParentWeightVersion();
			
#if WITH_EDITOR
			if (!bPropagatingChange)
			{
				TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
				ForEachListeningHierarchy([this, LocalType, InChild, InWeights, bInitial, bAffectChildren](const FRigHierarchyListener& Listener)
     			{
					if(!bForcePropagation && !Listener.ShouldReactToChange(LocalType))
					{
						return;
					}

					if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
					{
						if(FRigBaseElement* ListeningElement = ListeningHierarchy->Find(InChild->GetKey()))
						{
							ListeningHierarchy->SetParentWeightArray(ListeningElement, InWeights, bInitial, bAffectChildren);
						}
					}
				});
			}
#endif

			Notify(ERigHierarchyNotification::ParentWeightsChanged, MultiParentElement);

			return true;
		}
	}
	return false;
}

bool URigHierarchy::CanCauseCycle(FRigElementKey InChild, FRigElementKey InParent, const IRigDependenciesProvider& InDependencyProvider,
	FString* OutFailureReason) const
{
	InParent = PreprocessParentElementKeyForSpaceSwitching(InChild, InParent);

	const FRigBaseElement* Child = Find(InChild);
	if(Child == nullptr)
	{
		if(OutFailureReason)
		{
			OutFailureReason->Appendf(TEXT("Child Element %s cannot be found."), *InChild.ToString());
		}
		return false;
	}

	const FRigBaseElement* Parent = Find(InParent);
	if(Parent == nullptr)
	{
		// if we don't specify anything and the element is parented directly to the world,
		// performing this switch means unparenting it from world (since there is no default parent)
		if(!InParent.IsValid() && GetFirstParent(InChild) == GetWorldSpaceReferenceKey())
		{
			return false;
		}
		
		if(OutFailureReason)
		{
			OutFailureReason->Appendf(TEXT("Parent Element %s cannot be found."), *InParent.ToString());
		}
		return false;
	}

	const FRigTransformElement* TransformChild = Cast<FRigTransformElement>(Child);
	if(TransformChild == nullptr)
	{
		if(OutFailureReason)
		{
			OutFailureReason->Appendf(TEXT("Child Element %s is not a transform element."), *InChild.ToString());
		}
		return false;
	}

	const FRigTransformElement* TransformParent = Cast<FRigTransformElement>(Parent);
	if(TransformParent == nullptr)
	{
		if(OutFailureReason)
		{
			OutFailureReason->Appendf(TEXT("Parent Element %s is not a transform element"), *InParent.ToString());
		}
		return false;
	}

	return CanCauseCycle(TransformChild, TransformParent, InDependencyProvider, OutFailureReason);
}

bool URigHierarchy::CanCauseCycle(const FRigTransformElement* InChild, const FRigTransformElement* InParent,
	const IRigDependenciesProvider& InDependencyProvider, FString* OutFailureReason) const
{
	if (!InChild || !InParent)
	{
		return false;
	}
	
	// see if this is already parented to the target parent
	if(GetParents(InChild).Contains(InParent))
	{
		return false;
	}

	constexpr bool bConsiderInactiveParents = true;
	FRigHierarchyDependencyChain DependencyChain;
	if(IsParentedTo(const_cast<FRigTransformElement*>(InParent), const_cast<FRigTransformElement*>(InChild), InDependencyProvider, &DependencyChain, bConsiderInactiveParents))
	{
#if WITH_EDITOR
		if (!DependencyChain.IsEmpty() && InDependencyProvider.IsInteractiveDialogEnabled() && DismissDependencyDelegate.IsBound())
		{
			// for dependencies which are not just pure elements - we should ask the user to potentially dismiss it 
			if (DependencyChain.ContainsByPredicate([](const TPair<FRigHierarchyRecord,FRigHierarchyRecord>& Dependency) -> bool
			{
				return !Dependency.Key.IsElement(); 
			}))
			{
				if (CVarControlRigHierarchyTreatAvailableSpaceSafe.GetValueOnAnyThread())
				{
					// if this is a defined space for something - allow it even if there's a cycle.
					// we assume that spaces defined by riggers are safe to use.
					if (const FRigControlElement* Control = Cast<FRigControlElement>(InChild))
					{
						if (GetControlAvailableSpaces(Control).ContainsByPredicate([InParent](const FRigElementKeyWithLabel& Space) -> bool
						{
							return Space.Key == InParent->GetKey();
						}))
						{
							return false;
						}
					}
				}			
				if (CVarControlRigHierarchyAllowToIgnoreCycles.GetValueOnAnyThread() && IsInGameThread())
				{
					// if the user decides to dismiss this dependency - we'll ignore the cycle and will still allow the action.
					if (DismissDependencyDelegate.Execute(this, InChild->GetKey(), InParent->GetKey(), DependencyChain))
					{
						return false;
					}
				}
			}
		}

		if(OutFailureReason)
		{
			if (DependencyChain.IsEmpty())
			{
				OutFailureReason->Appendf(TEXT("Relating '%s' to '%s' would cause a cycle."), *InChild->GetKey().ToString(), *InParent->GetKey().ToString());
			}
			else
			{
				const FString Message = GetMessageFromDependencyChain(DependencyChain);
				OutFailureReason->Appendf(TEXT("Relating '%s' to '%s' would cause a cycle.\n\n%s"), *InChild->GetKey().ToString(), *InParent->GetKey().ToString(), *Message);
			}
		}
#endif
		return true;
	}

	return false;
}

bool URigHierarchy::CanSwitchToParent(FRigElementKey InChild, FRigElementKey InParent, const IRigDependenciesProvider& InDependencyProvider, FString* OutFailureReason) const
{
	InParent = PreprocessParentElementKeyForSpaceSwitching(InChild, InParent);
	
	const FRigBaseElement* Child = Find(InChild);
	if(Child == nullptr)
	{
		if(OutFailureReason)
		{
			OutFailureReason->Appendf(TEXT("Child Element %s cannot be found."), *InChild.ToString());
		}
		return false;
	}

	const FRigBaseElement* Parent = Find(InParent);
	if(Parent == nullptr)
	{
		// if we don't specify anything and the element is parented directly to the world,
		// performing this switch means unparenting it from world (since there is no default parent)
		if(!InParent.IsValid() && GetFirstParent(InChild) == GetWorldSpaceReferenceKey())
		{
			return true;
		}
		
		if(OutFailureReason)
		{
			OutFailureReason->Appendf(TEXT("Parent Element %s cannot be found."), *InParent.ToString());
		}
		return false;
	}

	const FRigMultiParentElement* MultiParentChild = Cast<FRigMultiParentElement>(Child);
	if(MultiParentChild == nullptr)
	{
		if(OutFailureReason)
		{
			OutFailureReason->Appendf(TEXT("Child Element %s does not allow space switching (it's not a multi parent element)."), *InChild.ToString());
		}
	}

	const FRigTransformElement* TransformParent = Cast<FRigTransformElement>(Parent);
	if(TransformParent == nullptr)
	{
		if(OutFailureReason)
		{
			OutFailureReason->Appendf(TEXT("Parent Element %s is not a transform element"), *InParent.ToString());
		}
	}

	return !CanCauseCycle(MultiParentChild, TransformParent, InDependencyProvider, OutFailureReason);
}

bool URigHierarchy::SwitchToParent(FRigElementKey InChild, FRigElementKey InParent, bool bInitial, bool bAffectChildren, const IRigDependenciesProvider& InDependencyProvider, FString* OutFailureReason)
{
	InParent = PreprocessParentElementKeyForSpaceSwitching(InChild, InParent);
	return SwitchToParent(Find(InChild), Find(InParent), bInitial, bAffectChildren, InDependencyProvider, OutFailureReason);
}

bool URigHierarchy::SwitchToParent(FRigBaseElement* InChild, FRigBaseElement* InParent, bool bInitial,
	bool bAffectChildren, const IRigDependenciesProvider& InDependencyProvider, FString* OutFailureReason)
{
	FRigHierarchyEnableControllerBracket EnableController(this, true);

	if (!InChild)
	{
		return false;
	}

	// Exit early if switching to the same parent
	const FRigElementKey ChildKey = InChild->GetKey();
	const FRigElementKey ParentKey = InParent ? InParent->GetKey() : GetDefaultParent(ChildKey);
	const FRigElementKey ActiveParentKey = GetActiveParent(ChildKey, true, bInitial);
	if(ActiveParentKey == ParentKey ||
		(ActiveParentKey == URigHierarchy::GetDefaultParentKey() && GetDefaultParent(ChildKey) == ParentKey))
	{
		return true;
	}

	if(InParent)
	{
		if(!CanSwitchToParent(InChild->GetKey(), InParent->GetKey(), InDependencyProvider, OutFailureReason))
		{
			return false;
		}
	}

	if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		int32 ParentIndex = INDEX_NONE;
		if(InParent)
		{
			const TMap<FRigElementKey, int32>& IndexLookup = GetRigElementParentConstraintsIndexLookup(MultiParentElement);
			if(const int32* ParentIndexPtr = IndexLookup.Find(InParent->GetKey()))
			{
				ParentIndex = *ParentIndexPtr;
			}
			else
			{
				if(URigHierarchyController* Controller = GetController(true))
				{
					const bool bUpdateChild = !IsTopologyExclusivelyOwned();
					if(Controller->AddParent(ChildKey, ParentKey, 0.f, true, NAME_None, false))
					{
						const FRigMultiParentElement* RefreshedMultiParent = CastChecked<FRigMultiParentElement>(Find(ChildKey));
						const TMap<FRigElementKey, int32>& RefreshedLookup = GetRigElementParentConstraintsIndexLookup(RefreshedMultiParent);
						ParentIndex = RefreshedLookup.FindChecked(ParentKey);
						if (bUpdateChild)
						{
							InChild = Find(ChildKey);
							MultiParentElement = Cast<FRigMultiParentElement>(InChild);
						}
					}
				}
			}
		}
		return SwitchToParent(InChild, ParentIndex, bInitial, bAffectChildren);
	}
	return false;
}

bool URigHierarchy::SwitchToParent(FRigBaseElement* InChild, int32 InParentIndex, bool bInitial, bool bAffectChildren)
{
	const FRigElementWeight SwitchableChannels = GetSpaceSwitchChannels(InChild);
	auto SetSwitchableChannels = [&SwitchableChannels](FRigElementWeight& InOutWeight, float InValue)
	{
		InOutWeight.Location = SwitchableChannels.AffectsLocation() ? InValue : InOutWeight.Location;
		InOutWeight.Rotation = SwitchableChannels.AffectsRotation() ? InValue : InOutWeight.Rotation;
		InOutWeight.Scale = SwitchableChannels.AffectsScale() ? InValue : InOutWeight.Scale;
	};

	TArray<FRigElementWeight> Weights = GetParentWeightArray(InChild, bInitial);
	for(FRigElementWeight& Weight : Weights)
	{
		SetSwitchableChannels(Weight, 0.f);
	}

	if(Weights.IsValidIndex(InParentIndex))
	{
		SetSwitchableChannels(Weights[InParentIndex], 1.f);
	}

	return SetParentWeightArray(InChild, Weights, bInitial, bAffectChildren);
}

FRigElementWeight URigHierarchy::GetSpaceSwitchChannels(const FRigBaseElement* InElement) const
{
	const FRigElementWeight AllChannels(1.f);

	const FRigControlElement* ControlElement = Cast<FRigControlElement>(InElement);
	if(ControlElement == nullptr)
	{
		return AllChannels;
	}

	switch(GetControlType(ControlElement))
	{
		// these control values carry no translation whatsoever, so a switch of the location
		// channel cannot be compensated in the control's local pose - the value written to
		// compensate it is dropped on the next SetControlValue and the control collapses onto
		// the new parent. Their location keeps following whichever parent placed them.
		case ERigControlType::Rotator:
		{
			return FRigElementWeight(0.f, 1.f, 0.f);
		}
		case ERigControlType::Scale:
		case ERigControlType::ScaleFloat:
		{
			return FRigElementWeight(0.f, 0.f, 1.f);
		}
		default:
		{
			return AllChannels;
		}
	}
}

bool URigHierarchy::SwitchToDefaultParent(FRigElementKey InChild, bool bInitial, bool bAffectChildren)
{
	return SwitchToParent(InChild, GetDefaultParentKey(), bInitial, bAffectChildren);
}

bool URigHierarchy::SwitchToDefaultParent(FRigBaseElement* InChild, bool bInitial, bool bAffectChildren)
{
	// we assume that the first stored parent is the default parent
	check(InChild);
	return SwitchToParent(InChild->GetKey(), GetDefaultParentKey(), bInitial, bAffectChildren);
}

bool URigHierarchy::SwitchToWorldSpace(FRigBaseElement* InChild, bool bInitial, bool bAffectChildren)
{
	check(InChild);
	return SwitchToParent(InChild->GetKey(), GetWorldSpaceReferenceKey(), bInitial, bAffectChildren);
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
bool URigHierarchy::SwitchToWorldSpace(FRigElementKey InChild, bool bInitial, bool bAffectChildren)
{
	if (URigHierarchyController* Controller = GetController(true))
	{
		return Controller->SwitchToWorldSpace(InChild, bInitial, bAffectChildren);
	}
	return false;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

FRigElementKey URigHierarchy::GetOrAddWorldSpaceReference()
{
	FRigHierarchyEnableControllerBracket EnableController(this, true);

	const FRigElementKey WorldSpaceReferenceKey = GetWorldSpaceReferenceKey();

	FRigBaseElement* Parent = Find(WorldSpaceReferenceKey);
	if(Parent)
	{
		return Parent->GetKey();
	}

	if(URigHierarchyController* Controller = GetController(true))
	{
		return Controller->AddReference(
			WorldSpaceReferenceKey.Name,
			FRigElementKey(),
			FRigReferenceGetWorldTransformDelegate::CreateUObject(this, &URigHierarchy::GetWorldTransformForReference),
			false);
	}

	return FRigElementKey();
}

FRigElementKey URigHierarchy::GetDefaultParentKey()
{
	static const FName DefaultParentName = TEXT("DefaultParent");
	return FRigElementKey(DefaultParentName, ERigElementType::Reference); 
}

FRigElementKey URigHierarchy::GetWorldSpaceReferenceKey()
{
	static const FName WorldSpaceReferenceName = TEXT("WorldSpace");
	return FRigElementKey(WorldSpaceReferenceName, ERigElementType::Reference); 
}

TArray<FRigElementKey> URigHierarchy::GetAnimationChannels(FRigElementKey InKey, bool bOnlyDirectChildren) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	return ConvertElementsToKeys(GetAnimationChannels(Find<FRigControlElement>(InKey), bOnlyDirectChildren));
}

TArray<int32> URigHierarchy::GetAnimationChannels(int32 InIndex, bool bOnlyDirectChildren) const
{
	return ConvertElementsToIndices(GetAnimationChannels(Get<FRigControlElement>(InIndex), bOnlyDirectChildren));
}

TArray<FRigControlElement*> URigHierarchy::GetAnimationChannels(const FRigControlElement* InElement, bool bOnlyDirectChildren) const
{
	if(InElement == nullptr)
	{
		return {};
	}

	const TConstArrayView<FRigBaseElement*> AllChildren = GetChildren(InElement);
	const TArray<FRigBaseElement*> FilteredChildren = AllChildren.FilterByPredicate([](const FRigBaseElement* Element) -> bool
	{
		if(const FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
		{
			return ControlElement->IsAnimationChannel();
		}
		return false;
	});

	TArray<FRigControlElement*> AnimationChannels = ConvertElements<FRigControlElement>(FilteredChildren);
	if(!bOnlyDirectChildren)
	{
		AnimationChannels.Append(GetFilteredElements<FRigControlElement>(
			[InElement, this](const FRigControlElement* PotentialAnimationChannel) -> bool
			{
				if(PotentialAnimationChannel->IsAnimationChannel())
				{
					if(GetControlAvailableSpaces(PotentialAnimationChannel).FindByKey(InElement->Key))
					{
						return true;
					}
				}
				return false;
			},
		true /* traverse */
		));
	}
	
	return AnimationChannels;
}

TArray<FRigElementKey> URigHierarchy::GetAllKeys(bool bTraverse, ERigElementType InElementType) const
{
	LLM_SCOPE_BYTAG(ControlRig);

	return GetKeysByPredicate([InElementType](const FRigBaseElement& InElement)
	{
		return InElement.IsTypeOf(InElementType);
	}, bTraverse);
}

TArray<FRigElementKey> URigHierarchy::GetKeysByPredicate(
	TFunctionRef<bool(const FRigBaseElement&)> InPredicateFunc,
	bool bTraverse
	) const
{
	auto ElementTraverser = [&](TFunctionRef<void(const FRigBaseElement&)> InProcessFunc)
	{
		if(bTraverse)
		{
			const FHierarchyElementsArray& Elements = GetElements();
			// TBitArray reserves 4, we'll do 16 so we can remember at least 512 elements before
			// we need to hit the heap.
			TBitArray<TInlineAllocator<16>> ElementVisited(false, Elements.Num());

			const TArray<FRigBaseElement*> RootElements = GetRootElements();
			for (FRigBaseElement* Element : RootElements)
			{
				Traverse(Element, true, [&ElementVisited, InProcessFunc, InPredicateFunc](const FRigBaseElement* InElement, bool& bContinue)
				{
					bContinue = !ElementVisited[InElement->GetIndex()];

					if(bContinue)
					{
						if(InPredicateFunc(*InElement))
						{
							InProcessFunc(*InElement);
						}
						ElementVisited[InElement->GetIndex()] = true;
					}
				});
			}
		}
		else
		{
			const FHierarchyElementsArray& Elements = GetElements();
			for (int32 ElementIndex = 0; ElementIndex < Elements.Num(); ElementIndex++)
			{
				const FRigBaseElement* Element = Elements[ElementIndex];
				if(InPredicateFunc(*Element))
				{
					InProcessFunc(*Element);
				}
			}
		}
	};
	
	// First count up how many elements we matched and only reserve that amount. There's very little overhead
	// since we're just running over the same data, so it should still be hot when we do the second pass.
	int32 NbElements = 0;
	ElementTraverser([&NbElements](const FRigBaseElement&) { NbElements++; });
	
	TArray<FRigElementKey> Keys;
	Keys.Reserve(NbElements);
	ElementTraverser([&Keys](const FRigBaseElement& InElement) { Keys.Add(InElement.GetKey()); });

	return Keys;
}

void URigHierarchy::Traverse(FRigBaseElement* InElement, bool bTowardsChildren,
                             const TFunction<void(FRigBaseElement*, bool&)>& PerElementFunction, bool bIgnoreInactiveRelations, bool bInitial) const
{
	bool bContinue = true;
	PerElementFunction(InElement, bContinue);

	if(bContinue)
	{
		if(bTowardsChildren)
		{
			TArray<FRigBaseElement*> Children;
			if (bIgnoreInactiveRelations)
			{
				Children = GetActiveChildren(InElement, false, bInitial);
			}
			else
			{
				Children = GetChildren(InElement);
			}
			
			for (FRigBaseElement* Child : Children)
			{
				Traverse(Child, true, PerElementFunction, bIgnoreInactiveRelations, bInitial);
			}
		}
		else
		{
			FRigBaseElementParentArray Parents = GetParents(InElement);
			if (bIgnoreInactiveRelations)
			{
				Parents = GetActiveParents(InElement, bInitial);
				
			}
			else
			{
				Parents = GetParents(InElement);
			}
			for (FRigBaseElement* Parent : Parents)
			{
				Traverse(Parent, false, PerElementFunction, bIgnoreInactiveRelations, bInitial);
			}
		}
	}
}

void URigHierarchy::Traverse(const TFunction<void(FRigBaseElement*, bool& /* continue */)>& PerElementFunction, bool bTowardsChildren, bool bIgnoreInactiveRelations, bool bInitial) const
{
	const FHierarchyElementsArray& Elements = GetElements();

	if(bTowardsChildren)
	{
		for (FRigBaseElement* Element : Elements)
		{
			if (GetNumberOfParents(Element) == 0)
			{
				Traverse(Element, bTowardsChildren, PerElementFunction, bIgnoreInactiveRelations, bInitial);
			}
        }
	}
	else
	{
		for (FRigBaseElement* Element : Elements)
		{
			if (GetChildren(Element).Num() == 0)
			{
				Traverse(Element, bTowardsChildren, PerElementFunction, bIgnoreInactiveRelations, bInitial);
			}
		}
	}
}

const FRigElementKey& URigHierarchy::GetResolvedTarget(const FRigElementKey& InConnectorKey) const
{
	if (InConnectorKey.Type == ERigElementType::Connector)
	{
		if(ElementKeyRedirector)
		{
			if(const FRigElementKeyRedirector::FCachedKeyArray* Targets = ElementKeyRedirector->Find(InConnectorKey))
			{
				if(!Targets->IsEmpty())
				{
					return (*Targets)[0].GetKey();
				}
			}
		}
	}
	return InConnectorKey;
}

TArray<FRigElementKey> URigHierarchy::GetResolvedTargets(const FRigElementKey& InConnectorKey) const
{
	if (InConnectorKey.Type == ERigElementType::Connector)
	{
		if(ElementKeyRedirector)
		{
			if(const FRigElementKeyRedirector::FCachedKeyArray* Targets = ElementKeyRedirector->Find(InConnectorKey))
			{
				if(!Targets->IsEmpty())
				{
					TArray<FRigElementKey> TargetKeys;
					TargetKeys.Reserve(Targets->Num());
					for(const FCachedRigElement& Cache : *Targets)
					{
						TargetKeys.Add(Cache.GetKey());
					}
					return TargetKeys;
				}
			}
		}
	}
	return {InConnectorKey};
}

bool URigHierarchy::Undo()
{
#if WITH_EDITOR
	
	if(TransformUndoStack.IsEmpty())
	{
		return false;
	}

	const FRigTransformStackEntry Entry = TransformUndoStack.Pop();
	ApplyTransformFromStack(Entry, true);
	UndoRedoEvent.Broadcast(this, Entry.Key, Entry.TransformType, Entry.OldTransform, true);
	TransformRedoStack.Push(Entry);
	TransformStackIndex = TransformUndoStack.Num();
	return true;
	
#else
	
	return false;
	
#endif
}

bool URigHierarchy::Redo()
{
#if WITH_EDITOR

	if(TransformRedoStack.IsEmpty())
	{
		return false;
	}

	const FRigTransformStackEntry Entry = TransformRedoStack.Pop();
	ApplyTransformFromStack(Entry, false);
	UndoRedoEvent.Broadcast(this, Entry.Key, Entry.TransformType, Entry.NewTransform, false);
	TransformUndoStack.Push(Entry);
	TransformStackIndex = TransformUndoStack.Num();
	return true;
	
#else
	
	return false;
	
#endif
}

bool URigHierarchy::SetTransformStackIndex(int32 InTransformStackIndex)
{
#if WITH_EDITOR

	while(TransformUndoStack.Num() > InTransformStackIndex)
	{
		if(TransformUndoStack.Num() == 0)
		{
			return false;
		}

		if(!Undo())
		{
			return false;
		}
	}
	
	while(TransformUndoStack.Num() < InTransformStackIndex)
	{
		if(TransformRedoStack.Num() == 0)
		{
			return false;
		}

		if(!Redo())
		{
			return false;
		}
	}

	return InTransformStackIndex == TransformStackIndex;

#else
	
	return false;
	
#endif
}

#if WITH_EDITOR

void URigHierarchy::PreEditUndo()
{
	Super::PreEditUndo();

	SelectedKeysBeforeUndo = GetSelectedHierarchyKeys();
}

void URigHierarchy::PostEditUndo()
{
	Super::PostEditUndo();

	const int32 DesiredStackIndex = TransformStackIndex;
	TransformStackIndex = TransformUndoStack.Num();
	if (DesiredStackIndex != TransformStackIndex)
	{
		SetTransformStackIndex(DesiredStackIndex);
	}

	if(URigHierarchyController* Controller = GetController(false))
	{
		Controller->SetHierarchy(this);
	}

	// Notify listeners that the hierarchy structure may have changed (elements added/removed
	// by the undo/redo operation). This allows the editor to rebuild SocketStates,
	// propagate to instances, and trigger a construction event.
	Notify(ERigHierarchyNotification::HierarchyReset, {});

	NotifyPostUndoSelectionChanges();
}

#endif

void URigHierarchy::SendEvent(const FRigEventContext& InEvent, bool bAsynchronous)
{
	if(EventDelegate.IsBound())
	{
		TWeakObjectPtr<URigHierarchy> WeakThis = this;
		FRigEventDelegate& Delegate = EventDelegate;

		if (bAsynchronous)
		{

			ExecuteOnGameThread(UE_SOURCE_LOCATION, [WeakThis, Delegate, InEvent]()
			{
				if (URigHierarchy* StrongThis = WeakThis.Get())
				{
					Delegate.Broadcast(StrongThis, InEvent);
				}
			});
		}
		else
		{
			Delegate.Broadcast(this, InEvent);
		}
	}

}

void URigHierarchy::SendAutoKeyEvent(FRigElementKey InElement, float InOffsetInSeconds, bool bAsynchronous)
{
	FRigEventContext Context;
	Context.Event = ERigEvent::RequestAutoKey;
	Context.Key = InElement;
	Context.LocalTime = InOffsetInSeconds;
	if(UControlRig* Rig = Cast<UControlRig>(GetOuter()))
	{
		Context.LocalTime += Rig->AbsoluteTime;
	}
	SendEvent(Context, bAsynchronous);
}

bool URigHierarchy::IsControllerAvailable() const
{
	return bIsControllerAvailable;
}

URigHierarchyController* URigHierarchy::GetController(bool bCreateIfNeeded)
{
	if(!IsControllerAvailable())
	{
		return nullptr;
	}
	if(HierarchyController)
	{
		return HierarchyController;
	}
	else if(bCreateIfNeeded)
	{
		 {
			 FGCScopeGuard Guard;
			 LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
			 HierarchyController = NewObject<URigHierarchyController>(this, TEXT("HierarchyController"), RF_Transient);
			 // In case we create this object from async loading thread
			 HierarchyController->ClearInternalFlags(EInternalObjectFlags::Async);

			 HierarchyController->SetHierarchy(this);
			 return HierarchyController;
		 }
	}
	return nullptr;
}

UModularRigRuleManager* URigHierarchy::GetRuleManager(bool bCreateIfNeeded)
{
	if(RuleManager)
	{
		return RuleManager;
	}
	else if(bCreateIfNeeded)
	{
		{
			FGCScopeGuard Guard;
			LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
			RuleManager = NewObject<UModularRigRuleManager>(this, TEXT("RuleManager"), RF_Transient);
			// In case we create this object from async loading thread
			RuleManager->ClearInternalFlags(EInternalObjectFlags::Async);

			RuleManager->SetHierarchy(this);
			return RuleManager;
		}
	}
	return nullptr;
}

uint32 URigHierarchy::GetTopologyVersion() const
{
	return RigHierarchyTopology->GetTopologyVersion();
}

void URigHierarchy::SetTopologyVersion(uint32 InValue)
{
	// EBumpFlags::None: this method's contract is to set the version to exactly InValue.
	// Any bump on guard exit would leave the version at InValue + N, breaking callers that pin a specific value.
	FRigHierarchyMutationGuard MutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::None);
	RigHierarchyTopology->ResetTopologyVersion(InValue);
}

bool URigHierarchy::IsTopologyExclusivelyOwned() const
{
	// A null topology counts as not-exclusively-owned so callers take the recreate/copy
	// path instead of dereferencing it.
	return RigHierarchyTopology.IsValid() && RigHierarchyTopology->GetSharedInstanceCount() == 1;
}

void URigHierarchy::IncrementTopologyVersion()
{
	checkf(IsTopologyExclusivelyOwned(), TEXT("%s: Topology is shared -- a caller in the call tree is missing CopyTopologyOnWriteIfRequired() before mutating the hierarchy."), *FString(__FUNCTION__));

	RigHierarchyTopology->IncrementTopologyVersion();
	DeprecatedKeyLookup.Reset();
}

uint32 URigHierarchy::GetStorageLayoutVersion() const
{
	return GetRigHierarchyTopology().GetStorageLayoutVersion();
}

void URigHierarchy::IncrementStorageLayoutVersion()
{
	checkf(IsTopologyExclusivelyOwned(), TEXT("%s: Topology is shared -- caller must CopyTopologyOnWriteIfRequired() first."), *FString(__FUNCTION__));
	RigHierarchyTopology->IncrementStorageLayoutVersion();
}

//////////////////////////////////////////////////////////////////////////////
// FRigHierarchyMutationGuard
//////////////////////////////////////////////////////////////////////////////

FRigHierarchyMutationGuard::FRigHierarchyMutationGuard(URigHierarchy* InHierarchy, EBumpFlags InBumpFlags)
	: Hierarchy(InHierarchy)
	, Lock(InHierarchy->ElementsLock)
	, BumpFlags(InBumpFlags)
	, bTopologyCopied(false)
{
	bTopologyCopied = Hierarchy->CopyTopologyOnWriteIfRequired();
}

FRigHierarchyMutationGuard::~FRigHierarchyMutationGuard()
{
	// Body runs before member destructors, so Lock is still held while we bump.
	if (EnumHasAnyFlags(BumpFlags, EBumpFlags::Topology))
	{
		Hierarchy->IncrementTopologyVersion();
	}
	if (EnumHasAnyFlags(BumpFlags, EBumpFlags::StorageLayout))
	{
		Hierarchy->IncrementStorageLayoutVersion();
	}
	// Lock destructor runs after this body, releasing the lock last.
}

//////////////////////////////////////////////////////////////////////////////
// FRigHierarchyNotifyDeferral
//////////////////////////////////////////////////////////////////////////////

FRigHierarchyNotifyDeferral::FRigHierarchyNotifyDeferral(URigHierarchy* InHierarchy)
	: Hierarchy(InHierarchy)
{
	++Hierarchy->NotifyDeferralDepth;
}

FRigHierarchyNotifyDeferral::~FRigHierarchyNotifyDeferral()
{
	const bool bWasOutermost = (--Hierarchy->NotifyDeferralDepth == 0);
	if (bWasOutermost)
	{
		Hierarchy->SendDeferredNotifications();
	}
}

void URigHierarchy::IncrementParentWeightVersion()
{
	RigHierarchyStorage.GetParentWeightVersion().IncrementVersion();
}

void URigHierarchy::CopyTopologyFrom(const URigHierarchy* InHierarchy, bool bFullCopy)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::CopyTopologyFrom);
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Topology);
	check(InHierarchy);

	if (bFullCopy)
	{
		if (InHierarchy == this)
		{
			// COW privatization must always allocate a fresh copy so this hierarchy becomes the sole owner.
			TSharedPtr<FRigHierarchyTopology, RigHierarchyTopologySPMode> NewTopology = MakeShared<FRigHierarchyTopology, RigHierarchyTopologySPMode>();
			NewTopology->CopyFrom(this, InHierarchy, InHierarchy->GetRigHierarchyTopology());
			FRigHierarchyTopology* const OldTopo = RigHierarchyTopology.Get();
			// Capture refcount BEFORE we let go of OldTopo. After the reassignment, our reference
			// is gone, so oldRefsAfter = (refsBefore - 1) is how many OTHER holders still see OldTopo.
			const int32 OldRefsBefore = RigHierarchyTopology.GetSharedReferenceCount();
			RigHierarchyTopology->ReleaseSharedInstance();
			RigHierarchyTopology = MoveTemp(NewTopology);
			COW_TRACE("Privatized oldTopo=0x%p newTopo=0x%p oldRefsAfter=%d owner=%s",
				OldTopo,
				RigHierarchyTopology.Get(),
				OldRefsBefore - 1,
				*GetPathName());
		}
		else
		{
			checkf(IsTopologyExclusivelyOwned(),
				TEXT("CopyTopologyFrom: full copy requires unique topology -- caller must not share topology before calling with bFullCopy=true."));
			RigHierarchyTopology->CopyFrom(this, InHierarchy, InHierarchy->GetRigHierarchyTopology());
		}
	}
	else
	{
		// Share the TSharedPtr unconditionally -- O(1) refcount bump. Do not guard with IsEqualTo:
		// content-equal topologies must consolidate to one allocation so that a subsequent
		// COW write produces a single private copy rather than two diverging ones.
		check(InHierarchy != this);
		RigHierarchyTopology->ReleaseSharedInstance();
		RigHierarchyTopology = InHierarchy->RigHierarchyTopology;
		RigHierarchyTopology->AcquireSharedInstance();
		COW_TRACE("Shared topo=0x%p refs=%d from=%s to=%s",
			RigHierarchyTopology.Get(),
			RigHierarchyTopology.GetSharedReferenceCount(),
			*InHierarchy->GetPathName(),
			*GetPathName());
	}
}

void URigHierarchy::CopyStorageFrom(const URigHierarchy* InHierarchy)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::CopyStorageFrom);
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);
	check(InHierarchy);
	if (InHierarchy == this)
	{
		return;
	}

	const FRigHierarchyElementsInfo& SourceElementsInfo = InHierarchy->GetRigHierarchyTopology().GetElementsInfo();
	RigHierarchyStorage.CopyFrom(SourceElementsInfo, InHierarchy->GetRigHierarchyStorage());
}

FRigPose URigHierarchy::GetPose(
	bool bInitial,
	ERigElementType InElementType,
	const FRigElementKeyCollection& InItems,
	bool bIncludeTransientControls
) const
{
	return GetPose(bInitial, InElementType, TArrayView<const FRigElementKey>(InItems.Keys.GetData(), InItems.Num()), bIncludeTransientControls);
}

FRigPose URigHierarchy::GetPose(bool bInitial, ERigElementType InElementType,
	const TArrayView<const FRigElementKey>& InItems, bool bIncludeTransientControls) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	FRigPose Pose;
	Pose.HierarchyTopologyVersion = GetTopologyVersion();
	Pose.PoseHash = Pose.HierarchyTopologyVersion;

	int32 ExpectedNumElements = 0;
	for (uint32 TypeBit = (uint32)ERigElementType::First;
	     TypeBit <= (uint32)ERigElementType::Last;
	     TypeBit <<= 1)
	{
		if (((uint32)ERigElementType::All & TypeBit) == 0) { continue; }
		if (((uint32)InElementType & TypeBit) != 0)
		{
			ExpectedNumElements += GetRigHierarchyTopology().GetNumElementsOfType((ERigElementType)TypeBit);
		}
	}

	const FHierarchyElementsArray& Elements = GetElements();
	if(ExpectedNumElements == 0)
	{
		ExpectedNumElements = Elements.Num();
	}
	Pose.Elements.Reserve(ExpectedNumElements);

	const uint32 TopologyVersionHash = GetTopologyVersionHash();

	for (int32 ElementIndex = 0; ElementIndex < Elements.Num(); ElementIndex++)
	{
		FRigBaseElement* Element = Elements[ElementIndex];

		// filter by type
		if (((uint8)InElementType & (uint8)Element->GetType()) == 0)
		{
			continue;
		}

		// filter by optional collection
		if(InItems.Num() > 0)
		{
			if(!InItems.Contains(Element->GetKey()))
			{
				continue;
			}
		}
		
		FRigPoseElement PoseElement;
		PoseElement.Index.Set(this, Element, TopologyVersionHash);
		
		if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Element))
		{
			PoseElement.LocalTransform = GetTransform(TransformElement, bInitial ? ERigTransformType::InitialLocal : ERigTransformType::CurrentLocal);
			PoseElement.GlobalTransform = GetTransform(TransformElement, bInitial ? ERigTransformType::InitialGlobal : ERigTransformType::CurrentGlobal);
			PoseElement.ActiveParent = GetActiveParent(Element->GetKey());

			if(FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
			{
				if (bUsePreferredEulerAngles)
				{
					PoseElement.PreferredEulerAngle = GetControlPreferredEulerAngles(ControlElement,
					   GetControlPreferredEulerRotationOrder(ControlElement), bInitial);
				}

				const FControlSettingsTopology& ControlSettings = GetControlSettingsTopology(ControlElement);
				if(!bIncludeTransientControls && ControlSettings.bIsTransientControl)
				{
					continue;
				}
			}
		}
		else if(FRigCurveElement* CurveElement = Cast<FRigCurveElement>(Element))
		{
			PoseElement.CurveValue = GetCurveValue(CurveElement);
		}
		else
		{
			continue;
		}
		Pose.Elements.Add(PoseElement);
		Pose.PoseHash = HashCombine(Pose.PoseHash, GetTypeHash(PoseElement.Index.GetKey()));
	}
	return Pose;
}

void URigHierarchy::SetPose(
	const FRigPose& InPose,
	ERigTransformType::Type InTransformType,
	ERigElementType InElementType,
	const FRigElementKeyCollection& InItems,
	float InWeight
)
{
	SetPose(InPose, InTransformType, InElementType, TArrayView<const FRigElementKey>(InItems.Keys.GetData(), InItems.Num()), InWeight);
}

void URigHierarchy::SetPose(const FRigPose& InPose, ERigTransformType::Type InTransformType,
	ERigElementType InElementType, const TArrayView<const FRigElementKey>& InItems, float InWeight)
{
	LLM_SCOPE_BYTAG(ControlRig);
	const float U = FMath::Clamp(InWeight, 0.f, 1.f);
	if(U < SMALL_NUMBER)
	{
		return;
	}

	const bool bBlend = U < 1.f - SMALL_NUMBER;
	const bool bLocal = IsLocal(InTransformType);
	static constexpr bool bAffectChildren = true;

	for(const FRigPoseElement& PoseElement : InPose)
	{
		FCachedRigElement Index = PoseElement.Index;

		// filter by type
		if (((uint8)InElementType & (uint8)Index.GetKey().Type) == 0)
		{
			continue;
		}

		// filter by optional collection
		if(InItems.Num() > 0)
		{
			if(!InItems.Contains(Index.GetKey()))
			{
				continue;
			}
		}

		if(Index.UpdateCache(this))
		{
			FRigBaseElement* Element = Get(Index.GetIndex());
			if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Element))
			{
				// only nulls and controls can switch parent (cf. FRigUnit_SwitchParent)
				const bool bCanSwitch = TransformElement->IsA<FRigMultiParentElement>() && PoseElement.ActiveParent.IsValid();
					
				const FTransform& PoseTransform = bLocal ? PoseElement.LocalTransform : PoseElement.GlobalTransform;
				if (bBlend)
				{
					const FTransform PreviousTransform = GetTransform(TransformElement, InTransformType);
					const FTransform TransformToSet = FControlRigMathLibrary::LerpTransform(PreviousTransform, PoseTransform, U);
					if (bCanSwitch)
					{
						SwitchToParent(Element->GetKey(), PoseElement.ActiveParent);
					}
					SetTransform(TransformElement, TransformToSet, InTransformType, bAffectChildren);
				}
				else
				{
					if (bCanSwitch)
					{
						SwitchToParent(Element->GetKey(), PoseElement.ActiveParent);
					}
					SetTransform(TransformElement, PoseTransform, InTransformType, bAffectChildren);
				}
			}
			else if(FRigCurveElement* CurveElement = Cast<FRigCurveElement>(Element))
			{
				SetCurveValue(CurveElement, PoseElement.CurveValue);
			}
		}
	}
}

void URigHierarchy::LinkPoseAdapter(TSharedPtr<FRigHierarchyPoseAdapter> InPoseAdapter)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::LinkPoseAdapter);
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	if (PoseAdapter == InPoseAdapter)
	{
		return;
	}
	if(PoseAdapter)
	{
		PoseAdapter->PreUnlinked(this);
		PoseAdapter->bLinked = false;
		PoseAdapter->WeakHierarchy.Reset();;
		PoseAdapter->LastStorageLayoutVersion = TNumericLimits<uint32>::Max();
		PoseAdapter.Reset();
	}

	if(InPoseAdapter)
	{
		PoseAdapter = InPoseAdapter;
		PoseAdapter->PostLinked(this);
		PoseAdapter->bLinked = true;
		PoseAdapter->WeakHierarchy = this;
		PoseAdapter->LastStorageLayoutVersion = GetStorageLayoutVersion();
	}
}

void URigHierarchy::Notify(ERigHierarchyNotification InNotifType, const FRigNotificationSubject& InSubject)
{
	if(bSuspendNotifications)
	{
		return;
	}

	if (!IsValidChecked(this))
	{
		return;
	}

	// Defer notifications fired inside a FRigHierarchyNotifyDeferral scope until
	// the outermost deferral exits. Prevents lock-order-inversion when the
	// deferral wraps a FRigHierarchyMutationGuard that holds ElementsLock.
	if (NotifyDeferralDepth > 0)
	{
		QueueNotification(InNotifType, InSubject);
		return;
	}

	// if we are running a VM right now
	{
		UE::TScopeLock Lock(ExecuteContextLock);
		if(ExecuteContext != nullptr)
		{
			const bool bRaisedDuringConstructionEvent =
				ExecuteContext->GetPublicData<FControlRigExecuteContext>().IsRunningAConstructionEvent();
			QueueNotification(InNotifType, InSubject, bRaisedDuringConstructionEvent);
			return;
		}
	}
	

	if(QueuedNotifications.IsEmpty())
	{
		ModifiedEvent.Broadcast(InNotifType, this, InSubject);
		if(ModifiedEventDynamic.IsBound())
		{
			ModifiedEventDynamic.Broadcast(InNotifType, this, InSubject.ElementKey);
		}
	}
	else
	{
		QueueNotification(InNotifType, InSubject);
		SendQueuedNotifications();
	}

#if WITH_EDITOR

	// certain events needs to be forwarded to the listening hierarchies.
	// this mainly has to do with topological change within the hierarchy.
	switch (InNotifType)
	{
		case ERigHierarchyNotification::ElementAdded:
		case ERigHierarchyNotification::ElementRemoved:
		case ERigHierarchyNotification::ElementRenamed:
		case ERigHierarchyNotification::ParentChanged:
		case ERigHierarchyNotification::ParentWeightsChanged:
		{
			if (InSubject.ElementKey.IsValid())
			{
				ForEachListeningHierarchy([this, InNotifType, ElementKey = InSubject.ElementKey](const FRigHierarchyListener& Listener)
				{
					if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
					{
						if(const FRigBaseElement* ListeningElement = ListeningHierarchy->Find(ElementKey))
						{
							ListeningHierarchy->Notify(InNotifType, ListeningElement);
						}
					}
				});
			}
			break;
		}
		case ERigHierarchyNotification::ComponentAdded:
		case ERigHierarchyNotification::ComponentRemoved:
		case ERigHierarchyNotification::ComponentRenamed:
		case ERigHierarchyNotification::ComponentReparented:
		{
			if (InSubject.ComponentKey.Name != NAME_None)
			{
				ForEachListeningHierarchy([this, InNotifType, ComponentKey = InSubject.ComponentKey](const FRigHierarchyListener& Listener)
				{
					if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
					{
						if(const FRigBaseComponent* ListeningComponent = ListeningHierarchy->FindComponent(ComponentKey))
						{
							ListeningHierarchy->Notify(InNotifType, ListeningComponent);
						}
					}
				});
			}
			break;
		}
		default:
		{
			break;
		}
	}

#endif
}

void URigHierarchy::QueueNotification(ERigHierarchyNotification InNotification, const FRigNotificationSubject& InSubject, bool bInRaisedDuringConstructionEvent)
{
	FQueuedNotification Entry;
	Entry.Type = InNotification;
	Entry.bRaisedDuringConstructionEvent = bInRaisedDuringConstructionEvent;
	if(InSubject.ComponentKey.Name != NAME_None)
	{
		Entry.Key = InSubject.ComponentKey.ElementKey;
		Entry.ComponentName = InSubject.ComponentKey.Name;
	}
	else
	{
		Entry.Key = InSubject.ElementKey;
		Entry.ComponentName = NAME_None;
	}
	QueuedNotifications.Enqueue(Entry);
}

void URigHierarchy::SendQueuedNotifications()
{
	if(bSuspendNotifications)
	{
		QueuedNotifications.Empty();
		return;
	}

	if(QueuedNotifications.IsEmpty())
	{
		return;
	}

	{
		UE::TScopeLock Lock(ExecuteContextLock);
    	if(ExecuteContext != nullptr)
    	{
    		return;
    	}
	}
	
	// enable access to the controller during this method
	FRigHierarchyEnableControllerBracket EnableController(this, true);

	// we'll collect all notifications and will clean them up
	// to guard against notification storms.
	TArray<FQueuedNotification> AllNotifications;
	FQueuedNotification EntryFromQueue;
	while(QueuedNotifications.Dequeue(EntryFromQueue))
	{
		AllNotifications.Add(EntryFromQueue);
	}
	QueuedNotifications.Empty();

	// now we'll filter the notifications. we'll go through them in
	// reverse and will skip any aggregates (like change color multiple times on the same thing)
	// as well as collapse pairs such as select and deselect
	TArray<FQueuedNotification> FilteredNotifications;
	TArray<FQueuedNotification> UniqueNotifications;
	for(int32 Index = AllNotifications.Num() - 1; Index >= 0; Index--)
	{
		const FQueuedNotification& Entry = AllNotifications[Index];

		bool bSkipNotification = false;
		switch(Entry.Type)
		{
			case ERigHierarchyNotification::HierarchyReset:
			case ERigHierarchyNotification::ElementRemoved:
			case ERigHierarchyNotification::ElementRenamed:
			case ERigHierarchyNotification::ComponentRemoved:
			case ERigHierarchyNotification::ComponentRenamed:
			case ERigHierarchyNotification::ComponentReparented:
			{
				// we don't allow these to happen during the run of a VM, with the exception of the
				// construction events - dynamic hierarchy nodes such as Spawn Bone, Remove Element
				// and Reset Hierarchy only run there, so their notifications are expected.
				if(!Entry.bRaisedDuringConstructionEvent)
				{
					if(const URigHierarchyController* Controller = GetController())
					{
						static constexpr TCHAR InvalidNotificationReceivedMessage[] =
							TEXT("Found invalid queued notification %s - %s. Skipping notification.");
						const FString NotificationText = StaticEnum<ERigHierarchyNotification>()->GetNameStringByValue((int64)Entry.Type);

						Controller->ReportErrorf(InvalidNotificationReceivedMessage, *NotificationText, *Entry.Key.ToString());
					}
				}
				bSkipNotification = true;
				break;
			}
			case ERigHierarchyNotification::ControlSettingChanged:
			case ERigHierarchyNotification::ControlVisibilityChanged:
			case ERigHierarchyNotification::ControlDrivenListChanged:
			case ERigHierarchyNotification::ControlShapeTransformChanged:
			case ERigHierarchyNotification::ParentChanged:
			case ERigHierarchyNotification::ParentWeightsChanged:
			{
				// these notifications are aggregates - they don't need to happen
				// more than once during an update
				bSkipNotification = UniqueNotifications.Contains(Entry);
				break;
			}
			case ERigHierarchyNotification::ElementSelected:
			case ERigHierarchyNotification::ElementDeselected:
			{
				FQueuedNotification OppositeEntry;
				OppositeEntry.Type = (Entry.Type == ERigHierarchyNotification::ElementSelected) ?
					ERigHierarchyNotification::ElementDeselected :
					ERigHierarchyNotification::ElementSelected;
				OppositeEntry.Key = Entry.Key;

				// we don't need to add this if we already performed the selection or
				// deselection of the same item before
				bSkipNotification = UniqueNotifications.Contains(Entry) ||
					UniqueNotifications.Contains(OppositeEntry);
				break;
			}
			case ERigHierarchyNotification::Max:
			{
				bSkipNotification = true;
				break;
			}
			case ERigHierarchyNotification::ElementAdded:
			case ERigHierarchyNotification::ComponentAdded:
			case ERigHierarchyNotification::ComponentContentChanged:
			case ERigHierarchyNotification::InteractionBracketOpened:
			case ERigHierarchyNotification::InteractionBracketClosed:
			default:
			{
				break;
			}
		}

		UniqueNotifications.AddUnique(Entry);
		if(!bSkipNotification)
		{
			FilteredNotifications.Add(Entry);
		}

		// if we ever hit a reset then we don't need to deal with
		// any previous notifications.
		if(Entry.Type == ERigHierarchyNotification::HierarchyReset)
		{
			break;
		}
	}

	if(FilteredNotifications.IsEmpty())
	{
		return;
	}

	ModifiedEvent.Broadcast(ERigHierarchyNotification::InteractionBracketOpened, this, {});
	if(ModifiedEventDynamic.IsBound())
	{
		ModifiedEventDynamic.Broadcast(ERigHierarchyNotification::InteractionBracketOpened, this, FRigElementKey());
	}

	// finally send all of the notifications
	// (they have been added in the reverse order to the array)
	for(int32 Index = FilteredNotifications.Num() - 1; Index >= 0; Index--)
	{
		const FQueuedNotification& Entry = FilteredNotifications[Index];
		// Always carry the keys so destructive notifications survive even when the entity
		// has been freed between enqueue and drain (Find returns nullptr, listeners read keys).
		FRigNotificationSubject Subject = (Entry.ComponentName != NAME_None)
			? FRigNotificationSubject(FRigComponentKey(Entry.Key, Entry.ComponentName))
			: FRigNotificationSubject(Entry.Key);
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		Subject.Component = FindComponent({Entry.Key, Entry.ComponentName});
		if(Subject.Component == nullptr)
		{
			Subject.Element = Find(Entry.Key);
		}
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		ModifiedEvent.Broadcast(Entry.Type, this, Subject);

		// the dynamic multicast only supports element notifs
		if(Entry.ComponentName == NAME_None && Subject.ElementKey.IsValid() && ModifiedEventDynamic.IsBound())
		{
			ModifiedEventDynamic.Broadcast(Entry.Type, this, Subject.ElementKey);
		}
	}

	ModifiedEvent.Broadcast(ERigHierarchyNotification::InteractionBracketClosed, this, {});
	if(ModifiedEventDynamic.IsBound())
	{
		ModifiedEventDynamic.Broadcast(ERigHierarchyNotification::InteractionBracketClosed, this, FRigElementKey());
	}
}

void URigHierarchy::SendDeferredNotifications()
{
	if (QueuedNotifications.IsEmpty())
	{
		return;
	}

	// Snapshot before broadcasting, so listener callbacks that trigger another
	// guarded mutation enqueue into a fresh queue (drained on their own
	// deferral exit) instead of mutating the array we are iterating.
	TArray<FQueuedNotification> Drained;
	FQueuedNotification Entry;
	while (QueuedNotifications.Dequeue(Entry))
	{
		Drained.Add(Entry);
	}

	for (const FQueuedNotification& E : Drained)
	{
		// Always carry the keys so destructive notifications survive even when the entity
		// has been freed between enqueue and drain (Find returns nullptr, listeners read keys).
		FRigNotificationSubject Subject = (E.ComponentName != NAME_None)
			? FRigNotificationSubject(FRigComponentKey(E.Key, E.ComponentName))
			: FRigNotificationSubject(E.Key);
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		Subject.Component = FindComponent({E.Key, E.ComponentName});
		if (Subject.Component == nullptr)
		{
			Subject.Element = Find(E.Key);
		}
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		// Recurse through Notify. NotifyDeferralDepth is now 0, so this hits
		// the direct-broadcast branch (ModifiedEvent, dynamic event,
		// listening-hierarchy forwarding, WITH_EDITOR forwarding).
		Notify(E.Type, Subject);
	}
}

FTransform URigHierarchy::GetTransform(const FRigTransformElement* InTransformElement, FRigHierarchyStorage& InRigHierarchyStorage, const ERigTransformType::Type InTransformType) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InTransformElement == nullptr)
	{
		return FTransform::Identity;
	}

#if WITH_EDITOR
	{
		if(bRecordInstructionsAtRuntime)
		{
			UE::TScopeLock Lock(ExecuteContextLock);
			if (ExecuteContext != nullptr)
			{
				const FControlRigExecuteContext& PublicData = ExecuteContext->GetPublicData<FControlRigExecuteContext>();
				const FName VMName = PublicData.GetRigModuleInstance() ? PublicData.GetRigModuleInstance()->Name : NAME_None;

				const FInstructionRecord Record(PublicData.GetInstructionIndex(),
					ExecuteContext->GetSlice().GetIndex(),
					InTransformElement->GetIndex(),
					VMName);

				PublicData.AddReadInstructionRecord(Record);
			}			
		}
	}
	
	TGuardValue<bool> RecordTransformsPerInstructionGuard(bRecordInstructionsAtRuntime, false);
	
#endif

	if(InTransformElement->GetDirtyState().IsDirty(InRigHierarchyStorage, InTransformType))
	{
		const ERigTransformType::Type OpposedType = SwapLocalAndGlobal(InTransformType);
		ensure(!InTransformElement->GetDirtyState().IsDirty(InRigHierarchyStorage, OpposedType));

		if(IsLocal(InTransformType))
		{
			// if we have a zero scale provided - and the parent also contains a zero scale,
			// we'll keep the local translation and scale since otherwise we'll loose the values.
			// we cannot compute the local from the global if the scale is 0 - since the local scale
			// may be anything - any translation or scale multiplied with the parent's zero scale is zero. 
			// Captureless lambda -- no closure on the stack. All state passed as args (already
			// live in the caller's registers). Eliminates the ~24 B closure that would otherwise
			// sit on the stack throughout the GetTransform parent-walk recursion.
			auto CompensateZeroScale = [](const URigHierarchy* InSelf, FRigHierarchyStorage& InStorage, const FRigTransformElement* InElement, ERigTransformType::Type InType, FTransform& Transform)
			{
				const FVector Scale = Transform.GetScale3D();
				if(FMath::IsNearlyZero(Scale.X) || FMath::IsNearlyZero(Scale.Y) || FMath::IsNearlyZero(Scale.Z))
				{
					const FTransform ParentTransform =
						InSelf->GetParentTransform(InElement, ERigTransformType::SwapLocalAndGlobal(InType));
					const FVector ParentScale = ParentTransform.GetScale3D();
					if(FMath::IsNearlyZero(ParentScale.X) || FMath::IsNearlyZero(ParentScale.Y) || FMath::IsNearlyZero(ParentScale.Z))
					{
						const FTransform& InputTransform = InElement->GetTransform().Get(InStorage, InType);
						Transform.SetTranslation(InputTransform.GetTranslation());
						Transform.SetScale3D(InputTransform.GetScale3D());
					}
				}
			};
			
			if(const FRigControlElement* ControlElement = Cast<FRigControlElement>(InTransformElement))
			{
				FTransform NewTransform = ComputeLocalControlValue(ControlElement, ControlElement->GetTransform().Get(InRigHierarchyStorage, OpposedType), MakeGlobal(InTransformType));
				CompensateZeroScale(this, InRigHierarchyStorage, ControlElement, InTransformType, NewTransform);

				SetElementTransform(InRigHierarchyStorage, ControlElement, ERigTransformStorageType::Pose, InTransformType, NewTransform);
				MarkElementTransformClean(InRigHierarchyStorage, ControlElement, ERigTransformStorageType::Pose, InTransformType);

				/** from mikez we do not want geting a pose to set these preferred angles
				switch(GetControlType(ControlElement))
				{
					case ERigControlType::Rotator:
					case ERigControlType::EulerTransform:
					case ERigControlType::Transform:
					case ERigControlType::TransformNoScale:
					{
						ControlElement->PreferredEulerAngles.SetRotator(NewTransform.Rotator(), IsInitial(InTransformType), true);
						break;
					}
					default:
					{
						break;
					}
				}*/
			}
			else if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InTransformElement))
			{
				FRigElementParentConstraints ParentConstraints = GetRigElementParentConstraints(MultiParentElement);
				// this is done for nulls and any element that can have more than one parent which
				// is not a control
				const FTransform& GlobalTransform = MultiParentElement->GetTransform().Get(InRigHierarchyStorage, MakeGlobal(InTransformType));
				FTransform LocalTransform = InverseSolveParentConstraints(
					GlobalTransform,
					ParentConstraints, MakeGlobal(InTransformType), FTransform::Identity);
				CompensateZeroScale(this, InRigHierarchyStorage, MultiParentElement, InTransformType, LocalTransform);

				SetElementTransform(InRigHierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, InTransformType, LocalTransform);
				MarkElementTransformClean(InRigHierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, InTransformType);
			}
			else
			{
				const FTransform ParentTransform = GetParentTransform(InTransformElement, MakeGlobal(InTransformType));

				FTransform NewTransform = InTransformElement->GetTransform().Get(InRigHierarchyStorage, OpposedType).GetRelativeTransform(ParentTransform);
				NewTransform.NormalizeRotation();
				CompensateZeroScale(this, InRigHierarchyStorage, InTransformElement, InTransformType, NewTransform);

				SetElementTransform(InRigHierarchyStorage, InTransformElement, ERigTransformStorageType::Pose, InTransformType, NewTransform);
				MarkElementTransformClean(InRigHierarchyStorage, InTransformElement, ERigTransformStorageType::Pose, InTransformType);
			}
		}
		else
		{
			if(const FRigControlElement* ControlElement = Cast<FRigControlElement>(InTransformElement))
			{
				FRigElementParentConstraints ParentConstraints = GetRigElementParentConstraints(ControlElement);
				// using GetControlOffsetTransform to check dirty flag before accessing the transform
				// note: no need to do the same for Pose.Local because there is already an ensure:
				// "ensure(!InTransformElement->Pose.IsDirty(OpposedType));" above
				const FTransform NewTransform = SolveParentConstraints(
					ParentConstraints, InTransformType,
					GetControlOffsetTransform(ControlElement, OpposedType), true,
					ControlElement->GetTransform().Get(InRigHierarchyStorage, OpposedType), true);

				SetElementTransform(InRigHierarchyStorage, ControlElement, ERigTransformStorageType::Pose, InTransformType, NewTransform);
				MarkElementTransformClean(InRigHierarchyStorage, ControlElement, ERigTransformStorageType::Pose, InTransformType);
			}
			else if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InTransformElement))
			{
				 FRigElementParentConstraints ParentConstraints = GetRigElementParentConstraints(MultiParentElement);
				// this is done for nulls and any element that can have more than one parent which
				// is not a control
				const FTransform NewTransform = SolveParentConstraints(
					ParentConstraints, InTransformType,
					FTransform::Identity, false,
					MultiParentElement->GetTransform().Get(InRigHierarchyStorage, OpposedType), true);

				SetElementTransform(InRigHierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, InTransformType, NewTransform);
				MarkElementTransformClean(InRigHierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, InTransformType);
			}
			else
			{
				const FTransform ParentTransform = GetParentTransform(InTransformElement, MakeGlobal(InTransformType));

				FTransform NewTransform = InTransformElement->GetTransform().Get(InRigHierarchyStorage, OpposedType) * ParentTransform;
				NewTransform.NormalizeRotation();

				SetElementTransform(InRigHierarchyStorage, InTransformElement, ERigTransformStorageType::Pose, InTransformType, NewTransform);
				MarkElementTransformClean(InRigHierarchyStorage, InTransformElement, ERigTransformStorageType::Pose, InTransformType);
			}
		}

		EnsureCacheValidity();
	}
	return InTransformElement->GetTransform().Get(InRigHierarchyStorage, InTransformType);
}

void URigHierarchy::SetTransform(FRigTransformElement* InTransformElement, const FTransform& InTransform, const ERigTransformType::Type InTransformType, bool bAffectChildren, bool bSetupUndo, bool bForce, bool bPrintPythonCommands)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InTransformElement == nullptr)
	{
		return;
	}

	if(IsGlobal(InTransformType))
	{
		if(FRigControlElement* ControlElement = Cast<FRigControlElement>(InTransformElement))
		{
			FTransform LocalTransform = ComputeLocalControlValue(ControlElement, InTransform, InTransformType);
			const FControlSettingsTopology& ControlSettings = GetControlSettingsTopology(ControlElement);
			ControlSettings.ApplyLimits(LocalTransform);
			SetTransform(ControlElement, LocalTransform, MakeLocal(InTransformType), bAffectChildren, false, false, bPrintPythonCommands);
			return;
		}
	}

#if WITH_EDITOR

	// lock execute context scope
	{
		if(bRecordInstructionsAtRuntime)
		{
			UE::TScopeLock Lock(ExecuteContextLock);
			if (ExecuteContext)
			{
				const FControlRigExecuteContext& PublicData = ExecuteContext->GetPublicData<FControlRigExecuteContext>();
				const FRigVMSlice& Slice = ExecuteContext->GetSlice();
				const FName VMName = PublicData.GetRigModuleInstance() ? PublicData.GetRigModuleInstance()->Name : NAME_None;
				const FInstructionRecord Record(PublicData.GetInstructionIndex(), Slice.GetIndex(), InTransformElement->GetIndex(), VMName);
				PublicData.AddWrittenInstructionRecord(Record);

				// if we are setting a control / null parent after a child here - let's let the user know
				if(InTransformElement->IsA<FRigControlElement>() || InTransformElement->IsA<FRigNullElement>())
				{
					if(const UWorld* World = GetWorld())
					{
						// only fire these notes if we are inside the asset editor
						if(World->WorldType == EWorldType::EditorPreview)
						{
							for (FRigBaseElement* Child : GetChildren(InTransformElement))
							{
								const bool bChildFound = PublicData.GetInstructionRecords().WrittenRecords.ContainsByPredicate([Child](const FInstructionRecord& Record) -> bool
								{
									return Record.ElementIndex == Child->GetIndex();
								});

								if(bChildFound)
								{
									const FControlRigExecuteContext& CRContext = ExecuteContext->GetPublicData<FControlRigExecuteContext>();
									if(CRContext.GetLog())
									{
										static constexpr TCHAR MessageFormat[] = TEXT("Setting transform of parent (%s) after setting child (%s).\nThis may lead to unexpected results.");
										const FString& Message = FString::Printf(
											MessageFormat,
											*InTransformElement->GetName(),
											*Child->GetName());
										CRContext.Report(
											EMessageSeverity::Info,
											ExecuteContext->GetPublicData<>().GetFunctionName(),
											ExecuteContext->GetPublicData<>().GetInstructionIndex(),
											Message);
									}
								}
							}
						}
					}
				}
			}
		}
	}
	
	TGuardValue<bool> RecordTransformsPerInstructionGuard(bRecordInstructionsAtRuntime, false);
	
#endif

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	// M5: Compute PreviousTransform once. When the element is clean, read directly from storage
	// (avoids the full GetTransform recomputation path that was previously called redundantly at
	// line 5453). When dirty, GetTransform is still needed to materialise the current value before
	// it is overwritten.
	const bool bIsDirty = InTransformElement->GetDirtyState().IsDirty(HierarchyStorage, InTransformType);
	FTransform PreviousTransform = FTransform::Identity;
	if (!bIsDirty)
	{
		PreviousTransform = InTransformElement->GetTransform().Get(HierarchyStorage, InTransformType);
		if(!bForce && FRigComputedTransform::Equals(PreviousTransform, InTransform))
		{
			return;
		}
	}
	else
	{
		PreviousTransform = GetTransform(InTransformElement, InTransformType);
	}
	PropagateDirtyFlags(InTransformElement, ERigTransformType::IsInitial(InTransformType), bAffectChildren);

	const ERigTransformType::Type OpposedType = SwapLocalAndGlobal(InTransformType);
	SetElementTransform(HierarchyStorage, InTransformElement, ERigTransformStorageType::Pose, InTransformType, InTransform);
	MarkElementTransformClean(HierarchyStorage, InTransformElement, ERigTransformStorageType::Pose, InTransformType);
	MarkElementTransformDirty(HierarchyStorage, InTransformElement, ERigTransformStorageType::Pose, OpposedType);

	IncrementPoseVersion(InTransformElement->Index);

	if(FRigControlElement* ControlElement = Cast<FRigControlElement>(InTransformElement))
	{
		MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, MakeGlobal(InTransformType));

		if(bUsePreferredEulerAngles && ERigTransformType::IsLocal(InTransformType))
		{
			const bool bInitial = ERigTransformType::IsInitial(InTransformType);
			const FVector Angle = GetControlAnglesFromQuat(ControlElement, InTransform.GetRotation(), true);
			ControlElement->PreferredEulerAngles.SetAngles(Angle, bInitial, ControlElement->PreferredEulerAngles.RotationOrder, true);
		}
	}

	EnsureCacheValidity();
	
#if WITH_EDITOR
	if(bSetupUndo || IsTracingChanges())
	{
		PushTransformToStack(
			InTransformElement->GetKey(),
			ERigTransformStackEntryType::TransformPose,
			InTransformType,
			PreviousTransform,
			InTransformElement->GetTransform().Get(HierarchyStorage, InTransformType),
			bAffectChildren,
			bSetupUndo);
	}

	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);

		ForEachListeningHierarchy([this, InTransformElement, &InTransform, InTransformType, bAffectChildren, bForce](const FRigHierarchyListener& Listener)
		{
			if(!bForcePropagation && !Listener.ShouldReactToChange(InTransformType))
			{
				return;
			}

			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{			
				if(FRigTransformElement* ListeningElement = Cast<FRigTransformElement>(ListeningHierarchy->Find(InTransformElement->GetKey())))
				{
					// bSetupUndo = false such that all listening hierarchies performs undo at the same time the root hierarchy undos
					ListeningHierarchy->SetTransform(ListeningElement, InTransform, InTransformType, bAffectChildren, false, bForce);
				}
			}
		});
	}

	if (bPrintPythonCommands)
	{
		const FString PageTitle = GetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			FString MethodName;
			switch (InTransformType)
			{
				case ERigTransformType::InitialLocal: 
				case ERigTransformType::CurrentLocal:
				{
					MethodName = TEXT("set_local_transform");
					break;
				}
				case ERigTransformType::InitialGlobal: 
				case ERigTransformType::CurrentGlobal:
				{
					MethodName = TEXT("set_global_transform");
					break;
				}
			}

			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy.%s(%s, %s, %s, %s)"),
				*MethodName,
				*InTransformElement->GetKey().ToPythonString(),
				*RigVMPythonUtils::TransformToPythonString(InTransform),
				(InTransformType == ERigTransformType::InitialGlobal || InTransformType == ERigTransformType::InitialLocal) ? TEXT("True") : TEXT("False"),
				(bAffectChildren) ? TEXT("True") : TEXT("False")));
		}
	}
#endif
}

FTransform URigHierarchy::GetControlOffsetTransform(const FRigControlElement* InControlElement,
	const ERigTransformType::Type InTransformType) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InControlElement == nullptr)
	{
		return FTransform::Identity;
	}

#if WITH_EDITOR

	// lock execute context scope
	{
		if(bRecordInstructionsAtRuntime) 
		{
			UE::TScopeLock Lock(ExecuteContextLock);
			if (ExecuteContext)
			{
				const FControlRigExecuteContext& PublicData = ExecuteContext->GetPublicData<FControlRigExecuteContext>();
				const FName VMName = PublicData.GetRigModuleInstance() ? PublicData.GetRigModuleInstance()->Name : NAME_None;

				const FInstructionRecord Record(PublicData.GetInstructionIndex(),
					ExecuteContext->GetSlice().GetIndex(),
					InControlElement->GetIndex(),
					VMName);

				PublicData.AddReadInstructionRecord(Record);
			}
		}
	}
	
	TGuardValue<bool> RecordTransformsPerInstructionGuard(bRecordInstructionsAtRuntime, false);
	
#endif
	
	if(InControlElement->GetOffsetDirtyState().IsDirty(RigHierarchyStorage, InTransformType))
	{
		const ERigTransformType::Type OpposedType = SwapLocalAndGlobal(InTransformType);
		const ERigTransformType::Type GlobalType = MakeGlobal(InTransformType);
		ensure(!InControlElement->GetOffsetDirtyState().IsDirty(RigHierarchyStorage, OpposedType));

		FRigElementParentConstraints ParentConstraints = GetRigElementParentConstraints(InControlElement);

		if(IsLocal(InTransformType))
		{
			const FTransform& GlobalTransform = InControlElement->GetOffsetTransform().Get(RigHierarchyStorage, GlobalType);
			const FTransform LocalTransform = InverseSolveParentConstraints(
				GlobalTransform,
				ParentConstraints, GlobalType, FTransform::Identity);
			SetElementTransform(RigHierarchyStorage, InControlElement, ERigTransformStorageType::Offset, InTransformType, LocalTransform);
			MarkElementTransformClean(RigHierarchyStorage, InControlElement, ERigTransformStorageType::Offset, InTransformType);

			if(bEnableCacheValidityCheck)
			{
				const FTransform ComputedTransform = SolveParentConstraints(
					ParentConstraints, MakeGlobal(InTransformType),
					LocalTransform, true,
					FTransform::Identity, false);

				const TArray<FString>& TransformTypeStrings = GetTransformTypeStrings();

				checkf(FRigComputedTransform::Equals(GlobalTransform, ComputedTransform),
					TEXT("Element '%s' Offset %s Cached vs Computed doesn't match. ('%s' <-> '%s')"),
					*InControlElement->GetName(),
					*TransformTypeStrings[(int32)InTransformType],
					*GlobalTransform.ToString(), *ComputedTransform.ToString());
			}
		}
		else
		{
			const FTransform& LocalTransform = InControlElement->GetOffsetTransform().Get(RigHierarchyStorage, OpposedType);
			const FTransform GlobalTransform = SolveParentConstraints(
				ParentConstraints, InTransformType,
				LocalTransform, true,
				FTransform::Identity, false);
			SetElementTransform(RigHierarchyStorage, InControlElement, ERigTransformStorageType::Offset, InTransformType, GlobalTransform);
			MarkElementTransformClean(RigHierarchyStorage, InControlElement, ERigTransformStorageType::Offset, InTransformType);

			if(bEnableCacheValidityCheck)
			{
				const FTransform ComputedTransform = InverseSolveParentConstraints(
					GlobalTransform,
					ParentConstraints, GlobalType, FTransform::Identity);

				const TArray<FString>& TransformTypeStrings = GetTransformTypeStrings();

				checkf(FRigComputedTransform::Equals(LocalTransform, ComputedTransform),
					TEXT("Element '%s' Offset %s Cached vs Computed doesn't match. ('%s' <-> '%s')"),
					*InControlElement->GetName(),
					*TransformTypeStrings[(int32)InTransformType],
					*LocalTransform.ToString(), *ComputedTransform.ToString());
			}
		}

		EnsureCacheValidity();
	}
	return InControlElement->GetOffsetTransform().Get(RigHierarchyStorage, InTransformType);
}

void URigHierarchy::SetControlOffsetTransform(FRigControlElement* InControlElement, const FTransform& InTransform,
                                              const ERigTransformType::Type InTransformType, bool bAffectChildren, bool bSetupUndo, bool bForce, bool bPrintPythonCommands)
{
	if(InControlElement == nullptr)
	{
		return;
	}

#if WITH_EDITOR

	// lock execute context scope
	{
		if(bRecordInstructionsAtRuntime)
		{
			UE::TScopeLock Lock(ExecuteContextLock);
			if (ExecuteContext)
			{
				const FControlRigExecuteContext& PublicData = ExecuteContext->GetPublicData<FControlRigExecuteContext>();
				const FName VMName = PublicData.GetRigModuleInstance() ? PublicData.GetRigModuleInstance()->Name : NAME_None;
				const FInstructionRecord Record(PublicData.GetInstructionIndex(), ExecuteContext->GetSlice().GetIndex(), InControlElement->GetIndex(), VMName);
				PublicData.AddWrittenInstructionRecord(Record);
			}
		}
	}
	
	TGuardValue<bool> RecordTransformsPerInstructionGuard(bRecordInstructionsAtRuntime, false);
	
#endif

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	if(!InControlElement->GetOffsetDirtyState().IsDirty(HierarchyStorage, InTransformType))
	{
		const FTransform PreviousTransform = InControlElement->GetOffsetTransform().Get(HierarchyStorage, InTransformType);
		if(!bForce && FRigComputedTransform::Equals(PreviousTransform, InTransform))
		{
			return;
		}
	}
	
	const FTransform PreviousTransform = GetControlOffsetTransform(InControlElement, InTransformType);
	PropagateDirtyFlags(InControlElement, ERigTransformType::IsInitial(InTransformType), bAffectChildren);

	GetTransform(InControlElement, MakeLocal(InTransformType));
	MarkElementTransformDirty(HierarchyStorage, InControlElement, ERigTransformStorageType::Pose, MakeGlobal(InTransformType));

	const ERigTransformType::Type OpposedType = SwapLocalAndGlobal(InTransformType);
	SetElementTransform(HierarchyStorage, InControlElement, ERigTransformStorageType::Offset, InTransformType, InTransform);
	MarkElementTransformClean(HierarchyStorage, InControlElement, ERigTransformStorageType::Offset, InTransformType);
	MarkElementTransformDirty(HierarchyStorage, InControlElement, ERigTransformStorageType::Offset, OpposedType);
	MarkElementTransformDirty(HierarchyStorage, InControlElement, ERigTransformStorageType::Shape, MakeGlobal(InTransformType));

	EnsureCacheValidity();

	if (ERigTransformType::IsInitial(InTransformType))
	{
		// control's offset transform is considered a special type of transform
		// whenever its initial value is changed, we want to make sure the current is kept in sync
		// such that the viewport can reflect this change
		SetControlOffsetTransform(InControlElement, InTransform, ERigTransformType::MakeCurrent(InTransformType), bAffectChildren, false, bForce);
	}
	

#if WITH_EDITOR
	if(bSetupUndo || IsTracingChanges())
	{
		PushTransformToStack(
            InControlElement->GetKey(),
            ERigTransformStackEntryType::ControlOffset,
            InTransformType,
            PreviousTransform,
            InControlElement->GetOffsetTransform().Get(HierarchyStorage, InTransformType),
            bAffectChildren,
            bSetupUndo);
	}

	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
		ForEachListeningHierarchy([this, InControlElement, &InTransform, InTransformType, bAffectChildren, bForce](const FRigHierarchyListener& Listener)
		{
			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{	
				if(FRigControlElement* ListeningElement = Cast<FRigControlElement>(ListeningHierarchy->Find(InControlElement->GetKey())))
				{
					// bSetupUndo = false such that all listening hierarchies performs undo at the same time the root hierarchy undos
					ListeningHierarchy->SetControlOffsetTransform(ListeningElement, InTransform, InTransformType, bAffectChildren, false, bForce);
				}
			}
		});
	}

	if (bPrintPythonCommands)
	{
		const FString PageTitle = GetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy.set_control_offset_transform(%s, %s, %s, %s)"),
				*InControlElement->GetKey().ToPythonString(),
				*RigVMPythonUtils::TransformToPythonString(InTransform),
				(ERigTransformType::IsInitial(InTransformType)) ? TEXT("True") : TEXT("False"),
				(bAffectChildren) ? TEXT("True") : TEXT("False")));
		}
	}
#endif
}

FTransform URigHierarchy::GetControlShapeTransform(FRigControlElement* InControlElement,
	const ERigTransformType::Type InTransformType) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InControlElement == nullptr)
	{
		return FTransform::Identity;
	}
	
	FRigHierarchyStorage& HierarchyStorage = RigHierarchyStorage;

	if(InControlElement->GetShapeDirtyState().IsDirty(HierarchyStorage, InTransformType))
	{
		const ERigTransformType::Type OpposedType = SwapLocalAndGlobal(InTransformType);
		const ERigTransformType::Type GlobalType = MakeGlobal(InTransformType);
		ensure(!InControlElement->GetShapeDirtyState().IsDirty(HierarchyStorage, OpposedType));

		const FTransform ParentTransform = GetTransform(InControlElement, GlobalType);
		FTransform ShapeTransform = IsLocal(InTransformType) 
			? InControlElement->GetShapeTransform().Get(HierarchyStorage, OpposedType).GetRelativeTransform(ParentTransform)
			: (InControlElement->GetShapeTransform().Get(HierarchyStorage, OpposedType) * ParentTransform);
		ShapeTransform.NormalizeRotation();

		SetElementTransform(HierarchyStorage, InControlElement, ERigTransformStorageType::Shape, InTransformType, ShapeTransform);
		MarkElementTransformClean(HierarchyStorage, InControlElement, ERigTransformStorageType::Shape, InTransformType);

		EnsureCacheValidity();
	}
	return InControlElement->GetShapeTransform().Get(HierarchyStorage, InTransformType);
}

void URigHierarchy::SetControlShapeTransform(FRigControlElement* InControlElement, const FTransform& InTransform,
	const ERigTransformType::Type InTransformType, bool bSetupUndo, bool bForce, bool bPrintPythonCommands)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InControlElement == nullptr)
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	if(!InControlElement->GetShapeDirtyState().IsDirty(HierarchyStorage, InTransformType))
	{
		const FTransform PreviousTransform = InControlElement->GetShapeTransform().Get(HierarchyStorage, InTransformType);
		if(!bForce && FRigComputedTransform::Equals(PreviousTransform, InTransform))
		{
			return;
		}
	}

	const FTransform PreviousTransform = GetControlShapeTransform(InControlElement, InTransformType);
	const ERigTransformType::Type OpposedType = SwapLocalAndGlobal(InTransformType);
	SetElementTransform(HierarchyStorage, InControlElement, ERigTransformStorageType::Shape, InTransformType, InTransform);
	MarkElementTransformClean(HierarchyStorage, InControlElement, ERigTransformStorageType::Shape, InTransformType);
	MarkElementTransformDirty(HierarchyStorage, InControlElement, ERigTransformStorageType::Shape, OpposedType);

	if (IsInitial(InTransformType))
	{
		// control's shape transform, similar to offset transform, is considered a special type of transform
		// whenever its initial value is changed, we want to make sure the current is kept in sync
		// such that the viewport can reflect this change
		SetControlShapeTransform(InControlElement, InTransform, ERigTransformType::MakeCurrent(InTransformType), false, bForce);
	}
	
	EnsureCacheValidity();
	
#if WITH_EDITOR
	if(bSetupUndo || IsTracingChanges())
	{
		PushTransformToStack(
            InControlElement->GetKey(),
            ERigTransformStackEntryType::ControlShape,
            InTransformType,
            PreviousTransform,
            InControlElement->GetShapeTransform().Get(HierarchyStorage, InTransformType),
            false,
            bSetupUndo);
	}
#endif

	if(IsLocal(InTransformType))
	{
		Notify(ERigHierarchyNotification::ControlShapeTransformChanged, InControlElement);
	}

#if WITH_EDITOR
	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
		ForEachListeningHierarchy([this, InControlElement, &InTransform, InTransformType, bForce](const FRigHierarchyListener& Listener)
		{
			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{	
				if(FRigControlElement* ListeningElement = Cast<FRigControlElement>(ListeningHierarchy->Find(InControlElement->GetKey())))
				{
					// bSetupUndo = false such that all listening hierarchies performs undo at the same time the root hierarchy undos
					ListeningHierarchy->SetControlShapeTransform(ListeningElement, InTransform, InTransformType, false, bForce);
				}
			}
		});
	}

	if (bPrintPythonCommands)
	{
		const FString PageTitle = GetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy.set_control_shape_transform(%s, %s, %s)"),
				*InControlElement->GetKey().ToPythonString(),
				*RigVMPythonUtils::TransformToPythonString(InTransform),
				ERigTransformType::IsInitial(InTransformType) ? TEXT("True") : TEXT("False")));
		}
	}
#endif
}

void URigHierarchy::SetElementControlSettings(FRigControlElement* InControlElement, const FRigControlSettings& InSettings, bool bSetupUndo, bool bForce, bool bPrintPythonCommands)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InControlElement == nullptr)
	{
		return;
	}

	const FRigControlSettings PreviousSettings = MakeControlSettings(InControlElement);
	if(!bForce && PreviousSettings == InSettings)
	{
		return;
	}

	if(bSetupUndo && !HasAnyFlags(RF_Transient))
	{
		Modify();
	}

	FRigControlElement* ControlElement = InControlElement;
	{
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::None);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			ControlElement = CastChecked<FRigControlElement>(Find(InControlElement->GetKey()));
		}
		FControlSettingsTopology& TopologyControlSettings = GetMutableHierarchyControlSettingsTopology(ControlElement);
		FControlSettingsData& ControlSettingsData = GetControlSettingsData(ControlElement);

		// Bump TopologyVersion only if the structural half actually differs.
		// Without this check, runtime-only edits (e.g. visibility) would invalidate
		// the lazy topology hash for nothing.
		if (!TopologyControlSettings.HasEqualTopologyData(InSettings))
		{
			TopologyControlSettings.CopyFrom(InSettings);
			TopologyMutationGuard.SetBumpFlags(FRigHierarchyMutationGuard::EBumpFlags::Topology);
		}
		ControlSettingsData.CopyFrom(InSettings);
	}
	Notify(ERigHierarchyNotification::ControlSettingChanged, ControlElement);
	
#if WITH_EDITOR
	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
		ForEachListeningHierarchy([this, InControlElement, &InSettings, bForce](const FRigHierarchyListener& Listener)
		{
			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{	
				if(FRigControlElement* ListeningElement = Cast<FRigControlElement>(ListeningHierarchy->Find(InControlElement->GetKey())))
				{
					// bSetupUndo = false such that all listening hierarchies performs undo at the same time the root hierarchy undos
					ListeningHierarchy->SetElementControlSettings(ListeningElement, InSettings, false, bForce);
				}
			}
		});
	}

	if (bPrintPythonCommands)
	{
		const FString PageTitle = GetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			const FString SettingsName = TEXT("control_settings");
			TArray<FString> Commands = ControlSettingsToPythonCommands(InSettings, SettingsName);

			for (const FString& Command : Commands)
			{
				RigVMPythonUtils::Print(PageTitle, Command);
			}
			
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy.set_control_settings(%s, %s)"),
				*InControlElement->GetKey().ToPythonString(),
				*SettingsName));
		}
	}
#endif
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
void URigHierarchy::SetControlSettings(FRigControlElement* InControlElement, FRigControlSettings InSettings, bool bSetupUndo, bool bForce, bool bPrintPythonCommands)
{
	SetElementControlSettings(InControlElement, InSettings, bSetupUndo, bForce, bPrintPythonCommands);
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void URigHierarchy::SetControlData(FRigControlElement* InControlElement, const FControlSettingsData& InData, bool bSetupUndo, bool bPrintPythonCommands)
{
	LLM_SCOPE_BYTAG(ControlRig);
	check(InControlElement != nullptr);

#if WITH_EDITOR
	if (bSetupUndo && !GetControlSettingsTopology(InControlElement).bIsTransientControl)
	{
		Modify();
	}
#endif

	FControlSettingsData& CurrentData = GetControlSettingsData(InControlElement);

	// Preserve internal/transient fields not visible to Blueprint callers.
	const TArray<FRigElementKey> PreviouslyDriven = CurrentData.PreviouslyDrivenControls;
	const FTransform ShapeTransform = CurrentData.ShapeSettings.ShapeTransform;

	CurrentData = InData;

	CurrentData.PreviouslyDrivenControls = PreviouslyDriven;
	CurrentData.ShapeSettings.ShapeTransform = ShapeTransform;

	Notify(ERigHierarchyNotification::ControlSettingChanged, InControlElement);

#if WITH_EDITOR
	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);

		ForEachListeningHierarchy([this, InControlElement, &InData](const FRigHierarchyListener& Listener)
		{
			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{
				if (FRigControlElement* ListeningElement = Cast<FRigControlElement>(ListeningHierarchy->Find(InControlElement->GetKey())))
				{
					ListeningHierarchy->SetControlData(ListeningElement, InData, false, false);
				}
			}
		});
	}

	if (bPrintPythonCommands)
	{
		const FString PageTitle = GetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			const FString DataName = TEXT("control_data");
			const TArray<FString> Commands = ControlDataToPythonCommands(InData, DataName);

			for (const FString& Command : Commands)
			{
				RigVMPythonUtils::Print(PageTitle, Command);
			}
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.set_control_data(%s, %s)"),
				*InControlElement->GetKey().ToPythonString(),
				*DataName));
		}
	}
#endif
}

FRigControlSettings URigHierarchy::MakeControlSettings(const FRigControlElement* InControlElement) const
{
	FRigControlSettings Settings;

	GetControlSettingsTopology(InControlElement).CopyTo(Settings);
	GetControlSettingsData(InControlElement).CopyTo(Settings);

	return Settings;
}

FRigControlSettings URigHierarchy::GetControlSettings(const FRigElementKey& InKey) const
{
	if (const FRigControlElement* ControlElement = Find<FRigControlElement>(InKey))
	{
		return MakeControlSettings(ControlElement);
	}
	return FRigControlSettings();
}

FTransform URigHierarchy::GetParentTransform(const FRigBaseElement* InElement, const ERigTransformType::Type InTransformType) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(const FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(InElement))
	{
		if (SingleParentElement->HasParent())
		{
			const FRigTransformElement* ParentTransformElement = Cast<const FRigTransformElement>(SingleParentElement->GetParent());
			if (ensure(ParentTransformElement != nullptr))
			{
				return GetTransform(ParentTransformElement, InTransformType);
			}
		}
	}
	else if(const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InElement))
	{
		FRigElementParentConstraints ParentConstraints = GetRigElementParentConstraints(MultiParentElement);
		const FTransform OutputTransform = SolveParentConstraints(
			ParentConstraints,
			InTransformType,
			FTransform::Identity,
			false,
			FTransform::Identity,
			false
		);
		EnsureCacheValidity();
		return OutputTransform;
	}
	return FTransform::Identity;
}

FRigControlValue URigHierarchy::GetControlValue(FRigControlElement* InControlElement, ERigControlValueType InValueType, bool bUsePreferredAngles) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	using namespace ERigTransformType;

	FRigControlValue Value;

	if(InControlElement != nullptr)
	{
		auto GetValueFromPreferredEulerAngles = [this, InControlElement, &Value, InValueType, bUsePreferredAngles]() -> bool
		{
			if (!bUsePreferredAngles)
			{
				return false;
			}
			
			const bool bInitial = InValueType == ERigControlValueType::Initial;
			const ERigTransformType::Type TransformType = bInitial ? InitialLocal : CurrentLocal;
			switch(GetControlType(InControlElement))
			{
				case ERigControlType::Rotator:
				{
					Value = MakeControlValueFromRotator(InControlElement->PreferredEulerAngles.GetRotator(bInitial)); 
					return true;
				}
				case ERigControlType::EulerTransform:
				{
					FEulerTransform EulerTransform(GetTransform(InControlElement, TransformType));
					EulerTransform.Rotation = InControlElement->PreferredEulerAngles.GetRotator(bInitial);
					Value = MakeControlValueFromEulerTransform(EulerTransform); 
					return true;
				}
				default:
				{
					break;
				}
			}
			return false;
		};
		
		const FControlSettingsTopology& TopologyControlSettings = GetControlSettingsTopology(InControlElement);
		switch(InValueType)
		{
			case ERigControlValueType::Current:
			{
				if(GetValueFromPreferredEulerAngles())
				{
					break;
				}
					
				Value.SetFromTransform(
                    GetTransform(InControlElement, CurrentLocal),
					TopologyControlSettings.ControlType,
					TopologyControlSettings.PrimaryAxis
                );
				break;
			}
			case ERigControlValueType::Initial:
			{
				if(GetValueFromPreferredEulerAngles())
				{
					break;
				}

				Value.SetFromTransform(
                    GetTransform(InControlElement, InitialLocal),
					TopologyControlSettings.ControlType,
					TopologyControlSettings.PrimaryAxis
                );
				break;
			}
			case ERigControlValueType::Minimum:
			{
				return TopologyControlSettings.MinimumValue;
			}
			case ERigControlValueType::Maximum:
			{
				return TopologyControlSettings.MaximumValue;
			}
		}
	}
	return Value;
}

TArray<FRigElementKeyWithLabel>& URigHierarchy::GetControlAvailableSpaces(const FRigControlElement* InControlElement)
{
	FControlSettingsData& ControlSettingsData = GetControlSettingsData(InControlElement);
	return ControlSettingsData.Customization.AvailableSpaces;
}

void URigHierarchy::SetPreferredEulerAnglesFromValue(FRigControlElement* InControlElement,
	const FRigControlValue& InValue,
	const ERigControlValueType& InValueType,
	const bool bFixEulerFlips) const
{
	const bool bInitial = InValueType == ERigControlValueType::Initial;

	FRigPreferredEulerAngles& PreferredEulerAngles = InControlElement->PreferredEulerAngles;
	const EEulerRotationOrder RotationOrder = PreferredEulerAngles.RotationOrder;
	
	const FControlSettingsTopology& TopologyControlSettings = GetControlSettingsTopology(InControlElement);
	switch(TopologyControlSettings.ControlType)
	{
	case ERigControlType::Rotator:
		{
			const FVector3f EulerXYZf = InValue.Get<FVector3f>();
			const FVector EulerXYZ(EulerXYZf.X, EulerXYZf.Y, EulerXYZf.Z);
			if (TopologyControlSettings.bUsePreferredRotationOrder)
			{
				const FVector Angle = AnimationCore::ChangeEulerRotationOrder(EulerXYZ, EEulerRotationOrder::XYZ, RotationOrder);
				PreferredEulerAngles.SetAngles(Angle, bInitial, RotationOrder, bFixEulerFlips);
			}
			else
			{
				PreferredEulerAngles.SetRotator(FRotator::MakeFromEuler(EulerXYZ), bInitial, bFixEulerFlips);
			}
			break;
		}
	case ERigControlType::EulerTransform:
		{
			FEulerTransform EulerTransform = GetEulerTransformFromControlValue(InValue);
			FQuat Quat = EulerTransform.GetRotation();
			const FVector Angle = GetControlAnglesFromQuat(InControlElement, Quat, bFixEulerFlips);
			PreferredEulerAngles.SetAngles(Angle, bInitial, RotationOrder, bFixEulerFlips);
			break;
		}
	case ERigControlType::Transform:
		{
			FTransform Transform = GetTransformFromControlValue(InValue);
			FQuat Quat = Transform.GetRotation();
			const FVector Angle = GetControlAnglesFromQuat(InControlElement, Quat, bFixEulerFlips);
			PreferredEulerAngles.SetAngles(Angle, bInitial, RotationOrder, bFixEulerFlips);
			break;
		}
	case ERigControlType::TransformNoScale:
		{
			FTransform Transform = GetTransformNoScaleFromControlValue(InValue);
			FQuat Quat = Transform.GetRotation();
			const FVector Angle = GetControlAnglesFromQuat(InControlElement, Quat, bFixEulerFlips);
			PreferredEulerAngles.SetAngles(Angle, bInitial, RotationOrder, bFixEulerFlips);
			break;
		}
	default:
		{
			break;
		}
	}
};

void URigHierarchy::SetControlValue(FRigControlElement* InControlElement, const FRigControlValue& InValue, ERigControlValueType InValueType, bool bSetupUndo, bool bForce, bool bPrintPythonCommands, bool bFixEulerFlips)
{
	LLM_SCOPE_BYTAG(ControlRig);
	
	using namespace ERigTransformType;

	if(InControlElement != nullptr)
	{
		const FControlSettingsTopology& TopologyControlSettings = GetControlSettingsTopology(static_cast<const FRigControlElement*>(InControlElement));
		switch(InValueType)
		{
			case ERigControlValueType::Current:
			{
				FRigControlValue Value = InValue;
				TopologyControlSettings.ApplyLimits(Value);

				TGuardValue<bool> DontSetPreferredEulerAngle(bUsePreferredEulerAngles, false);
				SetTransform(
					InControlElement,
					Value.GetAsTransform(
						TopologyControlSettings.ControlType,
						TopologyControlSettings.PrimaryAxis
					),
					CurrentLocal,
					true,
					bSetupUndo,
					bForce,
					bPrintPythonCommands
				);
				if (bFixEulerFlips)
				{
					SetPreferredEulerAnglesFromValue(InControlElement, Value, InValueType, bFixEulerFlips);
				}
				break;
			}
			case ERigControlValueType::Initial:
			{
				FRigControlValue Value = InValue;
				TopologyControlSettings.ApplyLimits(Value);

				TGuardValue<bool> DontSetPreferredEulerAngle(bUsePreferredEulerAngles, false);
				SetTransform(
					InControlElement,
					Value.GetAsTransform(
						TopologyControlSettings.ControlType,
						TopologyControlSettings.PrimaryAxis
					),
					InitialLocal,
					true,
					bSetupUndo,
					bForce,
					bPrintPythonCommands
				);

				if (bFixEulerFlips)
				{
					SetPreferredEulerAnglesFromValue(InControlElement, Value, InValueType, bFixEulerFlips);
				}
				break;
			}
			case ERigControlValueType::Minimum:
			case ERigControlValueType::Maximum:
			{
				if(bSetupUndo)
				{
					Modify();
				}

				{
					// Min/Max live on FControlSettingsTopology and are construction-time configuration:
					// HasEqualTopologyData treats a Min/Max diff as a topology change, so the bump is required for consistency.
					FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
					if (TopologyMutationGuard.WasTopologyCopied())
					{
						InControlElement = CastChecked<FRigControlElement>(Find(InControlElement->GetKey()));
					}

					FControlSettingsTopology& TopologySettings = GetMutableHierarchyControlSettingsTopology(InControlElement);

					if(InValueType == ERigControlValueType::Minimum)
					{
						TopologySettings.MinimumValue = InValue;

						// Make sure the maximum value respects the new minimum value
						TArray<FRigControlLimitEnabled> NoMaxLimits = TopologySettings.LimitEnabled;
						for (FRigControlLimitEnabled& NoMaxLimit : NoMaxLimits)
						{
							NoMaxLimit.bMaximum = false;
						}
						TopologySettings.MaximumValue.ApplyLimits(NoMaxLimits, TopologySettings.ControlType, TopologySettings.MinimumValue, TopologySettings.MaximumValue);
					}
					else
					{
						TopologySettings.MaximumValue = InValue;

						// Make sure the minimum value respects the new maximum value
						TArray<FRigControlLimitEnabled> NoMinLimits = TopologySettings.LimitEnabled;
						for (FRigControlLimitEnabled& NoMinLimit : NoMinLimits)
						{
							NoMinLimit.bMinimum = false;
						}
						TopologySettings.MinimumValue.ApplyLimits(NoMinLimits, TopologySettings.ControlType, TopologySettings.MinimumValue, TopologySettings.MaximumValue);
					}
				}

				Notify(ERigHierarchyNotification::ControlSettingChanged, InControlElement);

#if WITH_EDITOR
				if (!bPropagatingChange)
				{
					TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
					ForEachListeningHierarchy([this, InControlElement, &InValue, InValueType, bForce](const FRigHierarchyListener& Listener)
					{
						if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
						{
							if(FRigControlElement* ListeningElement = Cast<FRigControlElement>(ListeningHierarchy->Find(InControlElement->GetKey())))
							{
								ListeningHierarchy->SetControlValue(ListeningElement, InValue, InValueType, false, bForce);
							}
						}
					});
				}

				if (bPrintPythonCommands)
				{
					const FString PageTitle = GetPythonLogPageTitle();

					if (!PageTitle.IsEmpty())
					{
						RigVMPythonUtils::Print(PageTitle,
							FString::Printf(TEXT("hierarchy.set_control_value(%s, %s, %s)"),
							*InControlElement->GetKey().ToPythonString(),
							*InValue.ToPythonString(GetControlType(InControlElement)),
							*RigVMPythonUtils::EnumValueToPythonString<ERigControlValueType>((int64)InValueType)));
					}
				}
#endif
				break;
			}
		}	
	}
}

void URigHierarchy::SetControlVisibility(FRigControlElement* InControlElement, bool bVisibility)
{
	if(InControlElement == nullptr)
	{
		return;
	}

	const FControlSettingsTopology& ControlSettings = GetControlSettingsTopology(InControlElement);
	FRigControlShapeData& ControlShapeData = GetControlSettingsShapeData(InControlElement);
	if(ControlShapeData.SetVisible(ControlSettings, bVisibility))
	{
		Notify(ERigHierarchyNotification::ControlVisibilityChanged, InControlElement);
	}

#if WITH_EDITOR
	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
		ForEachListeningHierarchy([this, InControlElement, bVisibility](const FRigHierarchyListener& Listener)
		{
			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{
				if(FRigControlElement* ListeningElement = Cast<FRigControlElement>(ListeningHierarchy->Find(InControlElement->GetKey())))
				{
					ListeningHierarchy->SetControlVisibility(ListeningElement, bVisibility);
				}
			}
		});
	}
#endif
}

void URigHierarchy::SetElementConnectorSettings(FRigConnectorElement* InConnectorElement, const FRigConnectorSettings& InSettings,
	bool bSetupUndo, bool bForce, bool bPrintPythonCommands)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InConnectorElement == nullptr)
	{
		return;
	}

	const FRigConnectorSettings PreviousSettings = InConnectorElement->Settings;
	if(!bForce && PreviousSettings == InSettings)
	{
		return;
	}

	if (InSettings.Type == EConnectorType::Primary)
	{
		if (InSettings.bOptional)
		{
			return;
		}
	}

	if(bSetupUndo && !HasAnyFlags(RF_Transient))
	{
		Modify();
	}

	FRigConnectorSettings Settings = InSettings;
	Settings.bIsArray = InConnectorElement->IsPrimary() ? false : InSettings.bIsArray;

	FRigConnectorElement* ConnectorElement = InConnectorElement;
	{
		// ConnectorElement->Settings is element-resident topology state and is hashed by ComputeElementHash;
		// the bump invalidates the cached topology hash so COW-sharing decisions see the change.
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			ConnectorElement = CastChecked<FRigConnectorElement>(Find(InConnectorElement->GetKey()));
		}
		ConnectorElement->Settings = Settings;
	}
	Notify(ERigHierarchyNotification::ConnectorSettingChanged, ConnectorElement);
	
#if WITH_EDITOR
	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
		ForEachListeningHierarchy([this, InConnectorElement, &InSettings, bForce](const FRigHierarchyListener& Listener)
		{
			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{	
				if(FRigConnectorElement* ListeningElement = Cast<FRigConnectorElement>(ListeningHierarchy->Find(InConnectorElement->GetKey())))
				{
					// bSetupUndo = false such that all listening hierarchies performs undo at the same time the root hierarchy undos
					ListeningHierarchy->SetElementConnectorSettings(ListeningElement, InSettings, false, bForce);
				}
			}
		});
	}

	if (bPrintPythonCommands)
	{
		const FString PageTitle = GetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			const FString SettingsName = TEXT("connector_settings");
			TArray<FString> Commands = ConnectorSettingsToPythonCommands(
				ConnectorElement->Settings,
				SettingsName);

			for (const FString& Command : Commands)
			{
				RigVMPythonUtils::Print(PageTitle, Command);
			}
			
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy.set_connector_settings(%s, %s)"),
				*InConnectorElement->GetKey().ToPythonString(),
				*SettingsName));
		}
	}
#endif
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
void URigHierarchy::SetConnectorSettings(FRigConnectorElement* InConnectorElement, FRigConnectorSettings InSettings,
	bool bSetupUndo, bool bForce, bool bPrintPythonCommands)
{
	SetElementConnectorSettings(InConnectorElement, InSettings, bSetupUndo, bForce, bPrintPythonCommands);
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

float URigHierarchy::GetCurveValue(FRigCurveElement* InCurveElement) const
{
	const FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	if(InCurveElement == nullptr || !InCurveElement->IsValueSet(HierarchyStorage))
	{
		return 0.f;
	}
	return InCurveElement->Get(HierarchyStorage);
}


bool URigHierarchy::IsCurveValueSet(FRigCurveElement* InCurveElement) const
{
	const FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	return InCurveElement && InCurveElement->IsValueSet(HierarchyStorage);
}


void URigHierarchy::SetCurveValue(FRigCurveElement* InCurveElement, float InValue, bool bSetupUndo, bool bForce)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InCurveElement == nullptr)
	{
		return;
	}

	// we need to record the no matter what since this may be in consecutive frames.
	// if the client code desires to set the value we need to remember it as changed,
	// even if the value matches with a previous set. the ChangedCurveIndices array
	// represents a list of values that were changed by the client.
	if (bRecordCurveChanges)
	{
		RigHierarchyStorage.AddChangedCurveIndex(InCurveElement->GetIndex());
	}

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	const bool bPreviousIsValueSet = InCurveElement->IsValueSet(HierarchyStorage);
	const float PreviousValue = InCurveElement->Get(HierarchyStorage);
	if(!bForce && InCurveElement->IsValueSet(HierarchyStorage) && FMath::IsNearlyZero(PreviousValue - InValue))
	{
		return;
	}

	InCurveElement->Set(HierarchyStorage, InValue, bRecordCurveChanges);

#if WITH_EDITOR
	if(bSetupUndo || IsTracingChanges())
	{
		PushCurveToStack(InCurveElement->GetKey(), PreviousValue, InCurveElement->Get(HierarchyStorage), bPreviousIsValueSet, true, bSetupUndo);
	}

	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
		ForEachListeningHierarchy([this, InCurveElement, &InValue, bForce](const FRigHierarchyListener& Listener)
		{
			if(!Listener.Hierarchy.IsValid())
			{
				return;
			}

			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{
				if(FRigCurveElement* ListeningElement = Cast<FRigCurveElement>(ListeningHierarchy->Find(InCurveElement->GetKey())))
				{
					// bSetupUndo = false such that all listening hierarchies performs undo at the same time the root hierarchy undoes
					ListeningHierarchy->SetCurveValue(ListeningElement, InValue, false, bForce);
				}
			}
		});
	}
#endif
}


void URigHierarchy::UnsetCurveValue(FRigCurveElement* InCurveElement, bool bSetupUndo, bool bForce)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(InCurveElement == nullptr)
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	const bool bPreviousIsValueSet = InCurveElement->IsValueSet(HierarchyStorage);
	if(!bForce && !InCurveElement->IsValueSet(HierarchyStorage))
	{
		return;
	}

	InCurveElement->SetValueIsSet(HierarchyStorage, false);
	RigHierarchyStorage.RemoveChangedCurveIndex(InCurveElement->GetIndex());

#if WITH_EDITOR
	if(bSetupUndo || IsTracingChanges())
	{
		PushCurveToStack(InCurveElement->GetKey(), InCurveElement->Get(HierarchyStorage), InCurveElement->Get(HierarchyStorage), bPreviousIsValueSet, false, bSetupUndo);
	}

	if (!bPropagatingChange)
	{
		TGuardValue<bool> bPropagatingChangeGuardValue(bPropagatingChange, true);
			
		ForEachListeningHierarchy([this, InCurveElement, bForce](const FRigHierarchyListener& Listener)
		{
			if(!Listener.Hierarchy.IsValid())
			{
				return;
			}

			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{
				if(FRigCurveElement* ListeningElement = Cast<FRigCurveElement>(ListeningHierarchy->Find(InCurveElement->GetKey())))
				{
					// bSetupUndo = false such that all listening hierarchies performs undo at the same time the root hierarchy undoes
					ListeningHierarchy->UnsetCurveValue(ListeningElement, false, bForce);
				}
			}
		});
	}
#endif
}


FName URigHierarchy::GetPreviousName(const FRigElementKey& InKey) const
{
	return GetPreviousHierarchyName(InKey);
}

FName URigHierarchy::GetPreviousHierarchyName(const FRigHierarchyKey& InKey) const
{
	if(const FRigHierarchyKey* OldKeyPtr = PreviousHierarchyNameMap.Find(InKey))
	{
		return OldKeyPtr->GetFName();
	}
	return NAME_None;
}

FRigElementKey URigHierarchy::GetPreviousParent(const FRigElementKey& InKey) const
{
	return GetPreviousHierarchyParent(InKey).GetElement();
}

FRigHierarchyKey URigHierarchy::GetPreviousHierarchyParent(const FRigHierarchyKey& InKey) const
{
	if(const FRigHierarchyKey* OldParentPtr = PreviousHierarchyParentMap.Find(InKey))
	{
		return *OldParentPtr;
	}
	return FRigHierarchyKey();
}

bool URigHierarchy::IsParentedTo(FRigBaseElement* InChild, FRigBaseElement* InParent, const IRigDependenciesProvider& InDependencyProvider, FRigHierarchyDependencyChain* OutDependencyChain, bool bConsiderInactiveParents) const
{
	FRigHierarchyDependencyChain DependencyChain;

	THierarchyCache<TMap<TTuple<int32, int32>, bool>> TempDependencyCache;
	THierarchyCache<TMap<TTuple<int32, int32>, bool>>* DependencyCachePtr = &TempDependencyCache;
	
	if (OutDependencyChain == nullptr)
	{
		DependencyChain.Reserve(64);
		OutDependencyChain = &DependencyChain;

		// The element dependency cache uses active parents only, so it 
		// cannot be used here if all parents should be considered
		if (!bConsiderInactiveParents)
		{
			DependencyCachePtr = &ElementDependencyCache;
		}
	}
	check(OutDependencyChain != nullptr);

	{
		UE::TScopeLock Lock(IsDependentOnLock);
		if (!IsDependentOn(InChild, InParent, InDependencyProvider, DependencyCachePtr, *OutDependencyChain, bConsiderInactiveParents))
		{
			return false;
		}
	}

	return true;
}

bool URigHierarchy::IsDependentOn(
	const FRigBaseElement* InDependent,
	const FRigBaseElement* InDependency,
	const IRigDependenciesProvider& InDependencyProvider,
	THierarchyCache<TMap<TTuple<int32, int32>, bool>>* InElementDependencyCache,
	FRigHierarchyDependencyChain& OutDependencyChain,
	bool bConsiderInactiveParents) const
{
	if((InDependent == nullptr) || (InDependency == nullptr))
	{
		return false;
	}

	if(InDependent == InDependency)
	{
		return true;
	}

	const int32 DependentElementIndex = InDependent->GetIndex();
	const int32 DependencyElementIndex = InDependency->GetIndex();
	const TTuple<int32,int32> CacheKey(DependentElementIndex, DependencyElementIndex);

	const FRigHierarchyRecord DependentRecord(FRigHierarchyRecord::EType_RigElement, DependentElementIndex, NAME_None);

	if (OutDependencyChain.ContainsByPredicate([DependentRecord](const TPair<FRigHierarchyRecord, FRigHierarchyRecord>& InPair) -> bool 
	{
		return InPair.Value == DependentRecord;
	}))
	{
		return false;
	}
	
	if (InElementDependencyCache)
	{
		const uint32 ElementDependencyVersion = HashCombine(GetTopologyVersion(), GetParentWeightVersion()); 
		if(!InElementDependencyCache->IsValid(ElementDependencyVersion))
		{
			InElementDependencyCache->Set(TMap<TTuple<int32, int32>, bool>(), ElementDependencyVersion);
		}

		// we'll only update the caches if we are following edges on the actual topology
		if(const bool* bCachedResult = InElementDependencyCache->Get().Find(CacheKey))
		{
			return *bCachedResult;
		}

		// check if the reverse dependency check has been stored before - if the dependency is dependent
		// then we don't need to recurse any further.
		const TTuple<int32,int32> ReverseCacheKey(DependencyElementIndex, DependentElementIndex);
		if(const bool* bReverseCachedResult = InElementDependencyCache->Get().Find(ReverseCacheKey))
		{
			if(*bReverseCachedResult)
			{
				return false;
			}
		}
	}
	
	// collect all possible parents of the dependent
	if (const FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(InDependent))
	{
		if (SingleParentElement->HasParent())
		{
			if (const FRigBaseElement* ParentElement = SingleParentElement->GetParent())
			{
				const FRigHierarchyRecord DependencyRecord(FRigHierarchyRecord::EType_RigElement, ParentElement->GetIndex(), NAME_None);
				OutDependencyChain.Emplace(DependencyRecord, DependentRecord);

                if (IsDependentOn(ParentElement, InDependency, InDependencyProvider, InElementDependencyCache, OutDependencyChain, bConsiderInactiveParents))
				{
					// we'll only update the caches if we are following edges on the actual topology
					if (InElementDependencyCache)
					{
						InElementDependencyCache->Get().FindOrAdd(CacheKey, true);
					}
					return true;
				}
				OutDependencyChain.Pop();
			}
		}
	}
	else if (const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InDependent))
	{
		const FRigElementParentConstraints ParentConstraints = GetRigElementParentConstraints(MultiParentElement);
		for (int32 Index = 0; Index < ParentConstraints.Num(); Index++)
		{
			const FRigElementParentConstraintRef& ParentConstraint = ParentConstraints[Index];

			const FRigBaseElement* ParentElement = ParentConstraint.GetParent();
            if (!ParentElement || (!bConsiderInactiveParents && ParentConstraint.GetWeight().IsAlmostZero()))
			{
				continue;
			}

			const FRigHierarchyRecord DependencyRecord(FRigHierarchyRecord::EType_RigElement, ParentElement->GetIndex(), NAME_None);
			OutDependencyChain.Emplace(DependencyRecord, DependentRecord);

            if (IsDependentOn(ParentElement, InDependency, InDependencyProvider, InElementDependencyCache, OutDependencyChain, bConsiderInactiveParents))
			{
				// we'll only update the caches if we are following edges on the actual topology
				if (InElementDependencyCache)
				{
					InElementDependencyCache->Get().FindOrAdd(CacheKey, true);
				}
				return true;
			}

			OutDependencyChain.Pop();
		}
	}

	struct Local
	{
		static bool FoundDependencyInProvider(
			const URigHierarchy* InHierarchy,
			const FRigBaseElement* InDependency,
			const IRigDependenciesProvider& InDependencyProvider,
			THierarchyCache<TMap<TTuple<int32, int32>, bool>>* InElementDependencyCache,
			const TTuple<int32, int32>& CacheKey,
			const FRigHierarchyRecord& InDependentRecord,
			FRigHierarchyDependencyChain& OutDependencyChain,
			bool bConsiderInactiveParents)
		{
			const TRigHierarchyDependencyMap& DependencyMap = InDependencyProvider.GetRigHierarchyDependencies();

			if (const TSet<FRigHierarchyRecord>* DependencyRecordsPtr = DependencyMap.Find(InDependentRecord))
			{
				const FHierarchyElementsArray& InElements = InHierarchy->GetElements();
				const TSet<FRigHierarchyRecord>& DependencyRecords = *DependencyRecordsPtr;
				for (const FRigHierarchyRecord& DependencyRecord : DependencyRecords)
				{
					if (DependencyRecord.IsElement())
					{
						ensure(InElements.IsValidIndex(DependencyRecord.Index));

						OutDependencyChain.Emplace(DependencyRecord, InDependentRecord);

                        if (InHierarchy->IsDependentOn(InElements[DependencyRecord.Index], InDependency, InDependencyProvider, InElementDependencyCache, OutDependencyChain, bConsiderInactiveParents))
						{
							// we'll only update the caches if we are following edges on the actual topology
							if (InElementDependencyCache)
							{
								InElementDependencyCache->Get().FindOrAdd(CacheKey, true);
							}
							return true;
						}

						OutDependencyChain.Pop();
					}
					else if (DependencyRecord.IsInstruction() || DependencyRecord.IsVariable())
					{
						if (OutDependencyChain.ContainsByPredicate([DependencyRecord](const TPair<FRigHierarchyRecord, FRigHierarchyRecord>& InPair) -> bool
							{
								return InPair.Key == DependencyRecord;
							}))
						{
							return false;
						}

						OutDependencyChain.Emplace(DependencyRecord, InDependentRecord);

						if (FoundDependencyInProvider(InHierarchy, InDependency, InDependencyProvider, InElementDependencyCache, CacheKey, DependencyRecord, OutDependencyChain, bConsiderInactiveParents))
						{
							return true;
						}

						OutDependencyChain.Pop();
					}
				}
			}
			return false;
		}
	};

	// check the optional dependency map
	if (Local::FoundDependencyInProvider(this, InDependency, InDependencyProvider, InElementDependencyCache, CacheKey, DependentRecord, OutDependencyChain, bConsiderInactiveParents))
	{
		// we'll only update the caches if we are following edges on the actual topology
		if(InElementDependencyCache)
		{
			InElementDependencyCache->Get().FindOrAdd(CacheKey, true);
		}
		return true;		
	}

	// we'll only update the caches if we are following edges on the actual topology
	if(InElementDependencyCache)
	{
		InElementDependencyCache->Get().FindOrAdd(CacheKey, false);
	}

	return false;
}

int32 URigHierarchy::GetLocalIndex(const FRigBaseElement* InElement) const
{
	if(InElement == nullptr)
	{
		return INDEX_NONE;
	}
	
	if(const FRigBaseElement* ParentElement = GetFirstParent(InElement))
	{
		TConstArrayView<FRigBaseElement*> Children = GetChildren(ParentElement);
		return Children.Find(const_cast<FRigBaseElement*>(InElement));
	}

	return GetRootElements().Find(const_cast<FRigBaseElement*>(InElement));
}

bool URigHierarchy::IsTracingChanges() const
{
#if WITH_EDITOR
	return (CVarControlRigHierarchyTraceAlways->GetInt() != 0) || (TraceFramesLeft > 0);
#else
	return false;
#endif
}

#if WITH_EDITOR

void URigHierarchy::ResetTransformStack()
{
	LLM_SCOPE_BYTAG(ControlRig);
	TransformUndoStack.Reset();
	TransformRedoStack.Reset();
	TransformStackIndex = TransformUndoStack.Num();

	if(IsTracingChanges())
	{
		TracePoses.Reset();
		StorePoseForTrace(TEXT("BeginOfFrame"));
	}
}

void URigHierarchy::StorePoseForTrace(const FString& InPrefix)
{
	LLM_SCOPE_BYTAG(ControlRig);
	check(!InPrefix.IsEmpty());
	
	FName InitialKey = *FString::Printf(TEXT("%s_Initial"), *InPrefix);
	FName CurrentKey = *FString::Printf(TEXT("%s_Current"), *InPrefix);
	TracePoses.FindOrAdd(InitialKey) = GetPose(true);
	TracePoses.FindOrAdd(CurrentKey) = GetPose(false);
}

void URigHierarchy::CheckTraceFormatIfRequired()
{
	if(sRigHierarchyLastTrace != CVarControlRigHierarchyTracePrecision->GetInt())
	{
		sRigHierarchyLastTrace = CVarControlRigHierarchyTracePrecision->GetInt();
	}
}

template <class CharType>
struct TRigHierarchyJsonPrintPolicy
	: public TPrettyJsonPrintPolicy<CharType>
{
	static inline void WriteDouble(  FArchive* Stream, double Value )
	{
		URigHierarchy::CheckTraceFormatIfRequired();
		TJsonPrintPolicy<CharType>::WriteString(Stream, FString::Printf(TEXT("%.*f"), sRigHierarchyLastTrace, Value));
	}
};

void URigHierarchy::DumpTransformStackToFile(FString* OutFilePath)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(IsTracingChanges())
	{
		StorePoseForTrace(TEXT("EndOfFrame"));
	}

	FString PathName = GetPathName();
	PathName.Split(TEXT(":"), nullptr, &PathName);
	PathName.ReplaceCharInline('.', '/');

	FString Suffix;
	if(TraceFramesLeft > 0)
	{
		Suffix = FString::Printf(TEXT("_Trace_%03d"), TraceFramesCaptured);
	}

	FString FileName = FString::Printf(TEXT("%sControlRig/%s%s.json"), *FPaths::ProjectLogDir(), *PathName, *Suffix);
	FString FullFilename = FPlatformFileManager::Get().GetPlatformFile().ConvertToAbsolutePathForExternalAppForWrite(*FileName);

	TSharedPtr<FJsonObject> JsonData = MakeShareable(new FJsonObject);
	JsonData->SetStringField(TEXT("PathName"), GetPathName());

	TSharedRef<FJsonObject> JsonTracedPoses = MakeShareable(new FJsonObject);
	for(const TPair<FName, FRigPose>& Pair : TracePoses)
	{
		TSharedRef<FJsonObject> JsonTracedPose = MakeShareable(new FJsonObject);
		if (FJsonObjectConverter::UStructToJsonObject(FRigPose::StaticStruct(), &Pair.Value, JsonTracedPose, 0, 0))
		{
			JsonTracedPoses->SetObjectField(Pair.Key.ToString(), JsonTracedPose);
		}
	}
	JsonData->SetObjectField(TEXT("TracedPoses"), JsonTracedPoses);

	TArray<TSharedPtr<FJsonValue>> JsonTransformStack;
	for (const FRigTransformStackEntry& TransformStackEntry : TransformUndoStack)
	{
		TSharedRef<FJsonObject> JsonTransformStackEntry = MakeShareable(new FJsonObject);
		if (FJsonObjectConverter::UStructToJsonObject(FRigTransformStackEntry::StaticStruct(), &TransformStackEntry, JsonTransformStackEntry, 0, 0))
		{
			JsonTransformStack.Add(MakeShareable(new FJsonValueObject(JsonTransformStackEntry)));
		}
	}
	JsonData->SetArrayField(TEXT("TransformStack"), JsonTransformStack);

	FString JsonText;
	const TSharedRef< TJsonWriter< TCHAR, TRigHierarchyJsonPrintPolicy<TCHAR> > > JsonWriter = TJsonWriterFactory< TCHAR, TRigHierarchyJsonPrintPolicy<TCHAR> >::Create(&JsonText);
	if (FJsonSerializer::Serialize(JsonData.ToSharedRef(), JsonWriter))
	{
		if ( FFileHelper::SaveStringToFile(JsonText, *FullFilename) )
		{
			UE_LOGF(LogControlRig, Display, "Saved hierarchy trace to %ls", *FullFilename);

			if(OutFilePath)
			{
				*OutFilePath = FullFilename;
			}
		}
	}

	TraceFramesLeft = FMath::Max(0, TraceFramesLeft - 1);
	TraceFramesCaptured++;
}

void URigHierarchy::TraceFrames(int32 InNumFramesToTrace)
{
	LLM_SCOPE_BYTAG(ControlRig);
	
	TraceFramesLeft = InNumFramesToTrace;
	TraceFramesCaptured = 0;
	ResetTransformStack();
}

#endif

FRigElementParentConstraints URigHierarchy::GetRigElementParentConstraints(const FRigMultiParentElement* InMultiParentElement) const
{
	return const_cast<URigHierarchy*>(this)->GetRigElementParentConstraints(const_cast<FRigMultiParentElement*>(InMultiParentElement));
}

FRigElementParentConstraints URigHierarchy::GetRigElementParentConstraints(FRigMultiParentElement* InMultiParentElement)
{
	return FRigElementParentConstraints(GetRigElementParentConstraintsTopology(InMultiParentElement), GetRigElementParentConstraintsData(InMultiParentElement), InMultiParentElement->GetParentIndexLookup());
}

const TArray<FRigElementParentConstraintTopology>& URigHierarchy::GetRigElementParentConstraintsTopology(const FRigMultiParentElement* InMultiParentElement) const
{
	return InMultiParentElement->GetParentConstraintsTopology();
}

TArray<FRigElementParentConstraintTopology>& URigHierarchy::GetRigElementParentConstraintsTopology(FRigMultiParentElement* InMultiParentElement)
{
	return InMultiParentElement->GetParentConstraintsTopology();
}

const TArray<FRigElementParentConstraintData>& URigHierarchy::GetRigElementParentConstraintsData(const FRigMultiParentElement* InMultiParentElement) const
{
	const FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	return HierarchyStorage.GetRigElementParentConstraintsData(InMultiParentElement->GetConstraintsDataStorageIndex());
}

TArray<FRigElementParentConstraintData>& URigHierarchy::GetRigElementParentConstraintsData(FRigMultiParentElement* InMultiParentElement)
{
	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	return HierarchyStorage.GetRigElementParentConstraintsData(InMultiParentElement->GetConstraintsDataStorageIndex());
}

const TMap<FRigElementKey, int32>& URigHierarchy::GetRigElementParentConstraintsIndexLookup(const FRigMultiParentElement* InMultiParentElement) const
{
	return InMultiParentElement->GetParentIndexLookup();
}

TMap<FRigElementKey, int32>& URigHierarchy::GetRigElementParentConstraintsIndexLookup(FRigMultiParentElement* InMultiParentElement)
{
	return InMultiParentElement->GetParentIndexLookup();
}

int32 URigHierarchy::GetRigElementParentConstraintIndexInElement(const FRigElementKey& InMultiParentElementKey, const FRigElementKey& InParentElementKey) const
{
	if (const FRigMultiParentElement* MultiParentElement = Find<FRigMultiParentElement>(InMultiParentElementKey))
	{
		return GetRigElementParentConstraintIndexInElement(MultiParentElement, InParentElementKey);
	}
	return INDEX_NONE;
}

int32 URigHierarchy::GetRigElementParentConstraintIndexInElement(const FRigMultiParentElement* InMultiParentElement, const FRigElementKey& InParentElementKey) const
{
	check(InMultiParentElement != nullptr);

	const TMap<FRigElementKey, int32>& IndexLookup = GetRigElementParentConstraintsIndexLookup(InMultiParentElement);
	if (const int32* ParentIndexPtr = IndexLookup.Find(InParentElementKey))
	{
		return *ParentIndexPtr;
	}
	return INDEX_NONE;
}

bool URigHierarchy::IsSelected(const FRigBaseElement* InElement) const
{
	if(InElement == nullptr)
	{
		return false;
	}
	if(const URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get())
	{
		return HierarchyForSelection->IsSelected(InElement->GetKey());
	}

	const bool bIsSelected = OrderedSelection.Contains(InElement->GetKey());
	ensure(bIsSelected == IsElementSelected(InElement));
	return bIsSelected;
}

bool URigHierarchy::IsComponentSelected(const FRigBaseComponent* InComponent) const
{
	if(InComponent == nullptr)
	{
		return false;
	}
	if(const URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get())
	{
		return HierarchyForSelection->IsComponentSelected(InComponent->GetKey());
	}

	const bool bIsSelected = OrderedSelection.Contains(InComponent->GetKey());
	ensure(bIsSelected == InComponent->IsSelected());
	return bIsSelected;
}

void URigHierarchy::InvalidateCachedChildren()
{
	ChildElementOffsetAndCountCache.Reset();
	ChildElementCache.Reset();
	ChildElementCacheTopologyVersion = std::numeric_limits<uint32>::max();
}

void URigHierarchy::EnsureCachedChildrenAreCurrent() const
{
	LLM_SCOPE_BYTAG(ControlRig);

	if(ChildElementCacheTopologyVersion != GetTopologyVersion())
	{
		const_cast<URigHierarchy*>(this)->UpdateCachedChildren();
	}
}
	
void URigHierarchy::UpdateCachedChildren()
{
	UE::TScopeLock Lock(ElementsLock);
	
	const FHierarchyElementsArray& Elements = GetElements();

	// First we tally up how many children each element has, then we allocate for the total
	// count and do the same loop again.
	TArray<int32> ChildrenCount;
	ChildrenCount.SetNumZeroed(Elements.Num());

	// Bit array that denotes elements that have parents. We'll use this to quickly iterate
	// for the second pass.
	TBitArray<> ElementHasParent(false, Elements.Num());

	FRigHierarchyTopology& Topology = GetRigHierarchyTopology();
	for (int32 ElementIndex = 0; ElementIndex < Elements.Num(); ElementIndex++)
	{
		const FRigBaseElement* Element = Elements[ElementIndex];

		if (Element->IsTypeOf(ERigElementType::TransformTypes))
		{
			if (Element->IsTypeOf(ERigElementType::MultiParentTypes))
			{
				const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(Element);
				const TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetRigElementParentConstraintsTopology(MultiParentElement);
				for (const FRigElementParentConstraintTopology& ParentConstraint : ParentConstraintsTopology)
				{
					if (const FRigBaseElement* Parent = ParentConstraint.GetParent())
					{
						if (int32 ParentIndex = Parent->GetIndex(); ParentIndex != INDEX_NONE)
						{
							ChildrenCount[ParentIndex]++;
							ElementHasParent[ElementIndex] = true;
						}
					}
				}
			}
			else if(const FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(Element))
			{
				if (const FRigTransformElement* ParentElement = SingleParentElement->GetParent())
				{
					ChildrenCount[ParentElement->Index]++;
					ElementHasParent[ElementIndex] = true;
				}
			}
		}
	}

	// Tally up how many elements have children.
	const int32 NumElementsWithChildren = Algo::CountIf(ChildrenCount, [](int32 InCount) { return InCount > 0; });

	ChildElementOffsetAndCountCache.Reset(NumElementsWithChildren);

	// Tally up how many children there are in total and set the index on each of the elements as we go.
	int32 TotalChildren = 0;
	for (int32 ElementIndex = 0; ElementIndex < Elements.Num(); ElementIndex++)
	{
		const int32 ElementChildrenCount = ChildrenCount[ElementIndex];
		if (ElementChildrenCount > 0)
		{
			Elements[ElementIndex]->ChildCacheIndex = ChildElementOffsetAndCountCache.Num();
			ChildElementOffsetAndCountCache.Add({TotalChildren, ElementChildrenCount });
			TotalChildren += ElementChildrenCount;
		}
		else
		{
			// This element has no children, mark it as having no entry in the child table.
			Elements[ElementIndex]->ChildCacheIndex = INDEX_NONE;
		}
	}

	// Now run through all elements that are known to have parents and start filling up the children array.
	ChildElementCache.Reset();
	ChildElementCache.SetNumZeroed(TotalChildren);

	// Recycle this array to indicate where we are with each set of children, as a local offset into each
	// element's children sub-array.
	ChildrenCount.Reset();
	ChildrenCount.SetNumZeroed(Elements.Num());	

	auto SetChildElement = [this, &ChildrenCount](
		const FRigTransformElement* InParentElement,
		FRigBaseElement* InChildElement)
	{
		const int32 ParentElementIndex = InParentElement->Index;
		const int32 CacheOffset = ChildElementOffsetAndCountCache[InParentElement->ChildCacheIndex].Offset;

		ChildElementCache[CacheOffset + ChildrenCount[ParentElementIndex]] = InChildElement;
		ChildrenCount[ParentElementIndex]++;
	};
	
	for (TConstSetBitIterator<> ElementIt(ElementHasParent); ElementIt; ++ElementIt)
	{
		FRigBaseElement* Element = Elements[ElementIt.GetIndex()];

		if (Element->IsTypeOf(ERigElementType::MultiParentTypes))
		{
			const FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(Element);
			const TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetRigElementParentConstraintsTopology(MultiParentElement);
			for (const FRigElementParentConstraintTopology& ParentConstraint : ParentConstraintsTopology)
			{
				if (const FRigTransformElement* ParentElement = ParentConstraint.GetParent())
				{
					SetChildElement(ParentElement, Element);
				}
			}
		}
		else
		{
			const FRigTransformElement* ParentElement = CastChecked<FRigSingleParentElement>(Element)->GetParent();
			ensureMsgf(ParentElement != nullptr,
				TEXT("Single-parent element '%s' has a non-transform parent -- cache will be incomplete."),
				*Element->GetKey().ToString());
			if (ParentElement != nullptr)
			{
				SetChildElement(ParentElement, Element);
			}
		}
	}

	// Mark the cache up-to-date.
	ChildElementCacheTopologyVersion = GetTopologyVersion();
}

	
FRigElementKey URigHierarchy::PreprocessParentElementKeyForSpaceSwitching(const FRigElementKey& InChildKey, const FRigElementKey& InParentKey) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	
	if(InParentKey == GetWorldSpaceReferenceKey())
	{
		return const_cast<URigHierarchy*>(this)->GetOrAddWorldSpaceReference();
	}
	else if(InParentKey == GetDefaultParentKey())
	{
		const FRigElementKey DefaultParent = GetDefaultParent(InChildKey);
		if(DefaultParent == GetWorldSpaceReferenceKey())
		{
			return FRigElementKey();
		}
		else
		{
			return DefaultParent;
		}
	}

	return InParentKey;
}

FName URigHierarchy::GetSafeNewName(const FName& InDesiredName, ERigElementType InElementType, bool bAllowNameSpace) const
{
	FRigName Name(InDesiredName);

	// remove potential namespaces from it
	if (!bAllowNameSpace)
	{
		const FRigHierarchyModulePath ModulePath(InDesiredName);
		if (ModulePath.IsValid())
		{
			Name.SetFName(ModulePath.GetElementFName());
		}
	}

	return GetSafeNewName(Name, InElementType, bAllowNameSpace).GetFName();
}

FRigBaseElement* URigHierarchy::CreateElement(ERigElementType InElementType, const FName& InName, const FRigElementKey& InParentKey, bool bInUpdateAllElementsStorage)
{
	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::TopologyAndStorageLayout);

	FRigBaseElement* NewElement = nullptr;

	FRigHierarchyTopology& Topology = GetRigHierarchyTopology();
	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	const FName SafeName = GetSafeNewName(InName, InElementType);

	int32 ElementIndex = INDEX_NONE;
	switch(InElementType)
	{
		case ERigElementType::Bone:
		{
			NewElement = Topology.AllocateElement<FRigBoneElement>(SafeName);
			ElementIndex = Topology.AddElement(NewElement, InParentKey);
			break;
		}
		case ERigElementType::Null:
		{
			NewElement = Topology.AllocateElement<FRigNullElement>(SafeName);
			ElementIndex = Topology.AddElement(NewElement, InParentKey);
			break;
		}
		case ERigElementType::Control:
		{
			NewElement = Topology.AllocateElement<FRigControlElement>(SafeName);
			ElementIndex = Topology.AddElement(NewElement, InParentKey);
			break;
		}
		case ERigElementType::Curve:
		{
			NewElement = Topology.AllocateElement<FRigCurveElement>(SafeName);
			ElementIndex = Topology.AddElement(NewElement, InParentKey);
			break;
		}
		case ERigElementType::Reference:
		{
			NewElement = Topology.AllocateElement<FRigReferenceElement>(SafeName);
			ElementIndex = Topology.AddElement(NewElement, InParentKey);
			break;
		}
		case ERigElementType::Connector:
		{
			NewElement = Topology.AllocateElement<FRigConnectorElement>(SafeName);
			ElementIndex = Topology.AddElement(NewElement, InParentKey);
			break;
		}
		case ERigElementType::Socket:
		{
			NewElement = Topology.AllocateElement<FRigSocketElement>(SafeName);
			ElementIndex = Topology.AddElement(NewElement, InParentKey);
			break;
		}
		default:
		{
			checkNoEntry();
		}
	}

	if (NewElement != nullptr)
	{
		AllocateDefaultElementStorage(NewElement, bInUpdateAllElementsStorage);
	}

	return NewElement;
}

namespace UE::ControlRig::ElementInitializationHelpers
{
	/**
	 * Returns the spawn currently executing, or none where this run cannot name one.
	 *
	 * The path is the construction entry, then the invoke site of each callable entered, then the spawning
	 * instruction. Those three terms must stay identical to the chain built in RigPromiseByteCodeDerivation.cpp,
	 * so that a stored promise still matches the elements it describes.
	 */
	static TOptional<FRigSpawnKey> FindExecutingSpawnKey(const FRigVMExtendedExecuteContext& InContext)
	{
		if (InContext.EntriesBeingExecuted.IsEmpty())
		{
			return TOptional<FRigSpawnKey>();
		}

		// Require a root entry, so a nested entry reached through a Run-Event node records no key. It carries no
		// invoke site, so its path would equal that of every other call site of the same entry. The derivation
		// skips InvokeEntry too, so a change must move both sides.
		if (!InContext.bCurrentlyRunningRootEntry)
		{
			return TOptional<FRigSpawnKey>();
		}

		const URigVM* const VM = InContext.GetVM();
		if (!VM)
		{
			return TOptional<FRigSpawnKey>();
		}

		const FRigVMByteCode& ByteCode = VM->GetByteCode();
		const int32 EntryIndex = InContext.EntriesBeingExecuted.Last();
		if (EntryIndex < 0 || EntryIndex >= ByteCode.NumEntries())
		{
			return TOptional<FRigSpawnKey>();
		}

		const FRigVMExecuteCallstack& Callstack = InContext.GetCallstack();

		TArray<int32, TInlineAllocator<8>> Instructions;
		Instructions.Reserve(Callstack.Num() + 2);
		Instructions.Add(ByteCode.GetEntry(EntryIndex).InstructionIndex);

		for (int32 FrameIndex = 0; FrameIndex < Callstack.Num(); FrameIndex++)
		{
			Instructions.Add(Callstack[FrameIndex].InstructionIndex);
		}

		Instructions.Add(InContext.GetInstructionIndex());

		// The name of the module which is executing, taken from the prefix the context carries.
		// GetModuleFName derives its answer from the element instead, so the two are not guaranteed to match.
		const FString& ModulePrefix = InContext.GetPublicData<FControlRigExecuteContext>().GetRigModulePrefix();

		FRigSpawnKey Spawn;
		Spawn.ModuleName = ModulePrefix.IsEmpty() ? NAME_None : FName(*ModulePrefix.LeftChop(1));
		Spawn.CallPath = FRigSpawnCallPath(Instructions);

		return Spawn;
	}
}

int32 URigHierarchy::InitializeElement(FRigBaseElement* InElement, const FName & InName, const FRigElementKey & InParentKey, bool bInMaintainGlobalTransform)
{
	using namespace UE::ControlRig::ElementInitializationHelpers;

	if (InElement == nullptr || !InElement->GetKey().IsValid())
	{
		return INDEX_NONE;
	}

	InElement->CreatedAtInstructionIndex = ExecuteContext ? ExecuteContext->GetPublicData<>().GetInstructionIndex() : INDEX_NONE;

	// IsProcedural() states that a context is installed, which is what makes reading it below safe.
	if (UE::ControlRig::Promises::ArePromisesEnabled() &&
		InElement->IsProcedural() &&
		UE::ControlRig::Promises::IsPromisableElementType(InElement->GetType()))
	{
		if (const TOptional<FRigSpawnKey> Spawn = FindExecutingSpawnKey(*ExecuteContext))
		{
			// Copy-on-write must not run here. It would invalidate InElement and the caller's pointer to it. 
			if (ensureMsgf(IsTopologyExclusivelyOwned(), TEXT("Adding a spawn key needs an exclusively owned topology. Call CopyTopologyOnWriteIfRequired() first.")))
			{
				InElement->SpawnKeyIndex = GetRigHierarchyTopology().FindOrAddSpawnKeyIndex(Spawn.GetValue());
			}
		}
	}

	FRigName DesiredName = InName;
	URigHierarchy::SanitizeName(DesiredName, true, GetMaxNameLength());

	const FRigHierarchyModulePath ModulePath(InName.ToString());
	if (ModulePath.IsValid())
	{
		DesiredName = ModulePath.GetElementFName();
	}

	if (!InName.IsNone() &&
		!InElement->GetFName().IsEqual(DesiredName.GetFName(), ENameCase::CaseSensitive))
	{
		SetNameMetadata(InElement->Key, URigHierarchy::DesiredNameMetadataName, DesiredName.GetFName());
		SetRigElementKeyMetadata(InElement->Key, URigHierarchy::DesiredKeyMetadataName, FRigElementKey(DesiredName.GetFName(), InElement->Key.Type));
	}

	if (HasExecuteContext())
	{
		const FControlRigExecuteContext& CRContext = ExecuteContext->GetPublicData<FControlRigExecuteContext>();
		if (!CRContext.GetRigModulePrefix().IsEmpty())
		{
			if (InElement->GetName().StartsWith(CRContext.GetRigModulePrefix(), ESearchCase::IgnoreCase))
			{
				SetNameMetadata(InElement->Key, URigHierarchy::ModuleMetadataName, *CRContext.GetRigModulePrefix().LeftChop(1));

				if (ElementKeyRedirector)
				{
					ElementKeyRedirector->Add(FRigElementKey(DesiredName.GetFName(), InElement->Key.Type), { InElement->Key }, this);
				}
			}
		}
	}

	if (InParentKey.IsValid())
	{
		if (FRigBaseElement* Parent = Get(GetIndex(InParentKey)))
		{
			ensure(Parent != nullptr);
			const TGuardValue<bool> NotificationGuard(bSuspendNotifications, true);
			constexpr bool bSuspendParentCycleCheck = true;
			// InElement comes straight from CreateElement, so it cannot have children yet and the
			// cycle check needs no child lookup to establish that.
			constexpr bool bChildIsNewlyCreated = true;
			SetParent(InElement, Parent, bInMaintainGlobalTransform, bSuspendParentCycleCheck, bChildIsNewlyCreated);
		}
	}

	return InElement->GetIndex();
}

bool URigHierarchy::RemoveElement(FRigBaseElement* InElement)
{
	if (!ensure(InElement != nullptr))
	{
		return false;
	}

	// make sure this element is part of this hierarchy
	ensure(FindChecked(InElement->Key) == InElement);

	// deselect if needed
	if (IsElementSelected(InElement))
	{
		SetElementSelected(InElement, false);
	}

	// Captured for the post-destroy Notify below; InElement is freed inside the guard scope.
	const FRigElementKey RemovedKey = InElement->GetKey();

	// SetElementSelected only clears the storage bit, while OrderedSelection is a parallel store
	// that only SelectHierarchyKey keeps in sync. A key left behind here outlives the element, and
	// SetHierarchySelection then fails for good as it tries to deselect that stale entry - which
	// makes callers such as SRigHierarchy::OnSelectionChanged bail before syncing anything.
	// GetElement() resolves to the owning element for component keys, so this covers those too.
	OrderedSelection.RemoveAll([&RemovedKey](const FRigHierarchyKey& SelectedKey)
	{
		return SelectedKey.GetElement() == RemovedKey;
	});

	// if this is a transform element - make sure to allow dependents to store their global transforms
	// Remove the element as the parent of its dependents before the guard below. Collect the dependents by key,
	// since each RemoveParent can copy the topology, which moves every element to new memory.
	{
		// Defer the notifications until ElementsLock is released, so a listener cannot change an element between the scan and the removal.
		// Hold ElementsLock from the scan to the removal, so a reader that takes ElementsLock does not see the hierarchy between the two.
		// One thread changes a hierarchy at a time, so NotifyDeferralDepth and QueuedNotifications do not need ElementsLock.
		FRigHierarchyNotifyDeferral NotifyDeferral(this);
		UE::TScopeLock Lock(ElementsLock);

		TArray<FRigElementKey> DependentKeys;
		// Find the element again under ElementsLock, since the topology can have been replaced before the lock was taken
		if (const FRigTransformElement* TransformElement = Get<FRigTransformElement>(GetIndex(RemovedKey, false)))
		{
			for (const FRigTransformElement::FElementToDirty& ElementToDirty : TransformElement->ElementsToDirty)
			{
				if (const FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(ElementToDirty.Element))
				{
					if (SingleParentElement->GetParentKey() == RemovedKey)
					{
						DependentKeys.Add(SingleParentElement->GetKey());
					}
				}
				else if (FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(ElementToDirty.Element))
				{
					const TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetRigElementParentConstraintsTopology(MultiParentElement);
					for (const FRigElementParentConstraintTopology& ParentConstraint : ParentConstraintsTopology)
					{
						if (ParentConstraint.GetParentElementKey() == RemovedKey)
						{
							DependentKeys.Add(MultiParentElement->GetKey());
							break;
						}
					}
				}
			}
		}

		// Find both elements for each call, since an earlier RemoveParent can have copied the topology.
		// Skip the key redirector, so each key finds the element that holds it.
		for (const FRigElementKey& DependentKey : DependentKeys)
		{
			FRigBaseElement* const DependentElement = Get(GetIndex(DependentKey, false));
			FRigBaseElement* const ParentElement = Get(GetIndex(RemovedKey, false));
			if (DependentElement && ParentElement)
			{
				RemoveParent(DependentElement, ParentElement, true);
			}
		}

		{
			FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::TopologyAndStorageLayout);

			// Find the element inside the guard, since the RemoveParent calls above or the guard itself can have copied the topology.
			// Skip the key redirector, so RemovedKey finds the element that holds it.
			InElement = Get(GetIndex(RemovedKey, false));
			check(InElement);
			FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();

			if (FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InElement))
			{
				TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetRigElementParentConstraintsTopology(MultiParentElement);
				for (FRigElementParentConstraintTopology& ParentConstraint : ParentConstraintsTopology)
				{
					if (FRigBaseElement* Parent = ParentConstraint.GetParent())
					{
						HierarchyTopology.RemoveElementToDirty(Parent, InElement);
					}
				}
			}

			for (FRigBaseElement* Element : HierarchyTopology.GetElements())
			{
				if (FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
				{
					FControlSettingsData& ControlData = GetControlSettingsData(ControlElement);

					const int32 ExistingSpaceIndex = ControlData.Customization.AvailableSpaces.IndexOfByKey(InElement->GetKey());
					if (ExistingSpaceIndex != INDEX_NONE)
					{
						ControlData.Customization.AvailableSpaces.RemoveAt(ExistingSpaceIndex);
					}
					ControlData.Customization.RemovedSpaces.Remove(InElement->GetKey());
					ControlData.DrivenControls.Remove(InElement->GetKey());
				}
			}

			HierarchyTopology.RemoveElement(InElement);
			COW_TRACE("Mutated topo=0x%p op=Remove key=%s owner=%s",
				RigHierarchyTopology.Get(),
				*RemovedKey.ToString(),
				*GetPathName());

			FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
			InElement->ReleaseStorage(HierarchyTopology, HierarchyStorage);

			// Free the element while topology is still uniquely owned. Notify fires after
			// the guard releases, so a listener that aliases this topology can no longer
			// race against FreeElement.
			DestroyElement_Internal(InElement, true, false, false);
		}
	}

	Notify(ERigHierarchyNotification::ElementRemoved, FRigNotificationSubject(RemovedKey));
	if (Num() == 0)
	{
		Notify(ERigHierarchyNotification::HierarchyReset, {});
	}

	EnsureCacheValidity();

	return true;
}

bool URigHierarchy::SetParent(FRigBaseElement* InChild, FRigBaseElement* InParent, bool bMaintainGlobalTransform, bool bInSuspendParentCycleCheck, bool bInChildIsNewlyCreated)
{
	if (InChild == nullptr || InParent == nullptr)
	{
		return false;
	}
	return AddParent(InChild, InParent, 1.f, bMaintainGlobalTransform, true, NAME_None, bInSuspendParentCycleCheck, bInChildIsNewlyCreated);
}

bool URigHierarchy::AddParent(FRigBaseElement* InChild, FRigBaseElement* InParent, float InWeight, bool bMaintainGlobalTransform, bool bRemoveAllParents, const FName& InDisplayLabel, bool bInSuspendParentCycleCheck, bool bInChildIsNewlyCreated)
{
	if (InChild == nullptr || InParent == nullptr)
	{
		return false;
	}

	// Self-parent would put the element in its own ElementsToDirty list -- PropagateDirtyFlags
	// recurses on each child via that list; a self-loop blows the stack on the bComputeOpposed
	// path, which the dirty-bit guard does not cover.
	// UE_LOG runs in Test cooks even though ensureMsgf is gated out there.
	if (InChild == InParent)
	{
		UE_LOGF(LogControlRig, Warning, "URigHierarchy::AddParent: parent == child (key=%ls) on hierarchy %ls -- rejecting self-dependency.", *InChild->GetKey().ToString(), *GetPathName());
		return false;
	}

	FRigHierarchyNotifyDeferral NotifyDeferral(this);

	// single parent children can't be parented multiple times
	if (FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(InChild))
	{
		if (SingleParentElement->GetParentKey() == InParent->GetKey())
		{
			return false;
		}
		bRemoveAllParents = true;
	}
	else if (FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		const TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetRigElementParentConstraintsTopology(MultiParentElement);
		for (const FRigElementParentConstraintTopology& ParentConstraint : ParentConstraintsTopology)
		{
			if (ParentConstraint.GetParentElementKey() == InParent->GetKey())
			{
				return false; // A constraint for the same parent already exist
			}
		}
	}

	// we can only parent things to controls which are not animation channels (animation channels are not 3D things)
	if (FRigControlElement* ParentControlElement = Cast<FRigControlElement>(InParent))
	{
		if (ParentControlElement->IsAnimationChannel())
		{
			return false;
		}
	}

	// we can only reparent animation channels - we cannot add a parent to them
	if (FRigControlElement* ChildControlElement = Cast<FRigControlElement>(InChild))
	{
		if (ChildControlElement->IsAnimationChannel())
		{
			bMaintainGlobalTransform = false;
			InWeight = 1.f;
			bRemoveAllParents = true;
		}

		const FControlSettingsTopology& ChildControlSettings = GetControlSettingsTopology(ChildControlElement);
		if (ChildControlSettings.bRestrictSpaceSwitching)
		{
			if (GetControlAvailableSpaces(ChildControlElement).FindByKey(InParent->GetKey()) != nullptr)
			{
				return false;
			}
		}
	}

	// A childless child cannot be an ancestor of InParent, so there is no cycle to look for.
	//
	// bInChildIsNewlyCreated is tested ahead of GetChildren because GetChildren rebuilds the entire
	// child cache whenever the topology version has moved, which it has after every preceding add.
	// Establishing that the child is childless therefore used to cost more than the cycle walk it
	// avoids, and made a bulk import quadratic in its element count. bInSuspendParentCycleCheck
	// alone cannot stand in for childlessness: bulk imports also reparent pre-existing elements
	// (bReplaceExistingBones, paste), which can have children and do need the walk.
	if (!(bInSuspendParentCycleCheck && (bInChildIsNewlyCreated || GetChildren(InChild).IsEmpty())))
	{
		FRigHierarchyDependencyChain* DummyDependencyChain = nullptr;
		constexpr bool bConsiderInactiveParents = true;
		if (IsParentedTo(InParent, InChild, FEmptyRigDependenciesProvider(), DummyDependencyChain, bConsiderInactiveParents))
		{
			if (const URigHierarchyController* Controller = GetController())
			{
				Controller->ReportErrorf(TEXT("Cannot parent '%s' to '%s' - would cause a cycle."), *InChild->Key.ToString(), *InParent->Key.ToString());
			}
			return false;
		}
	}

	EnsureCacheValidity();

	bool bSuccess = false;
	{
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			InChild = Find(InChild->GetKey());
			InParent = Find(InParent->GetKey());
			check(InChild != nullptr && InParent != nullptr);
		}
		FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();
		FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

		if (bRemoveAllParents)
		{
			RemoveAllParents(InChild, bMaintainGlobalTransform);
		}

		if (InWeight > SMALL_NUMBER || bRemoveAllParents)
		{
			if (FRigTransformElement* TransformElement = Cast<FRigTransformElement>(InChild))
			{
				if (bMaintainGlobalTransform)
				{
					GetTransform(TransformElement, ERigTransformType::CurrentGlobal);
					GetTransform(TransformElement, ERigTransformType::InitialGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, TransformElement, ERigTransformStorageType::Pose, ERigTransformType::CurrentLocal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, TransformElement, ERigTransformStorageType::Pose, ERigTransformType::InitialLocal);
				}
				else
				{
					GetTransform(TransformElement, ERigTransformType::CurrentLocal);
					GetTransform(TransformElement, ERigTransformType::InitialLocal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, TransformElement, ERigTransformStorageType::Pose, ERigTransformType::CurrentGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, TransformElement, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal);
				}
			}

			if (FRigControlElement* ControlElement = Cast<FRigControlElement>(InChild))
			{
				GetControlShapeTransform(ControlElement, ERigTransformType::CurrentLocal);
				GetControlShapeTransform(ControlElement, ERigTransformType::InitialLocal);
			}
		}

		FRigTransformElement* ParentTransformElement = Cast<FRigTransformElement>(InParent);
		if (ParentTransformElement == nullptr)
		{
			return false;
		}

		FRigElementKey ParentElementKey = ParentTransformElement->GetKey();

		if (FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(InChild))
		{
			HierarchyTopology.SetElementParent(SingleParentElement, ParentTransformElement);

			if (Cast<FRigSocketElement>(SingleParentElement))
			{
				SetRigElementKeyMetadata(SingleParentElement->GetKey(), FRigSocketElement::DesiredParentMetaName, ParentElementKey);
				Notify(ERigHierarchyNotification::SocketDesiredParentChanged, SingleParentElement);
			}

			if (!bMaintainGlobalTransform)
			{
				PropagateDirtyFlags(SingleParentElement, true, true);
				PropagateDirtyFlags(SingleParentElement, false, true);
			}

			bSuccess = true;
		}
		else if (FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
		{
			if (FRigControlElement* ControlElement = Cast<FRigControlElement>(InChild))
			{
				FControlSettingsTopology& ControlSettings = GetMutableHierarchyControlSettingsTopology(ControlElement);
				if (!ControlSettings.DisplayName.IsNone())
				{
					// avoid self name collision
					FName DesiredDisplayName = NAME_None;
					Swap(DesiredDisplayName, ControlSettings.DisplayName);

					ControlSettings.DisplayName = GetSafeNewDisplayName(InParent->GetKey(), DesiredDisplayName);
				}
			}

			const int32 ConstraintIndexInElement = HierarchyTopology.AddElementConstraint(MultiParentElement, ParentTransformElement, InDisplayLabel);

			TArray<FRigElementParentConstraintData>& ParentConstraintsData = GetRigElementParentConstraintsData(MultiParentElement);
			const int32 ConstraintDataIndex = ParentConstraintsData.Add(FRigElementParentConstraintData(InWeight));
			check(ConstraintIndexInElement == ConstraintDataIndex);

			if (InWeight > SMALL_NUMBER)
			{
				if (FRigControlElement* ControlElement = Cast<FRigControlElement>(MultiParentElement))
				{
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, ERigTransformType::CurrentGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, ERigTransformType::InitialGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::CurrentGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::InitialGlobal);
				}
			}

			if (InWeight > SMALL_NUMBER)
			{
				if (!bMaintainGlobalTransform)
				{
					PropagateDirtyFlags(MultiParentElement, true, true);
					PropagateDirtyFlags(MultiParentElement, false, true);
				}
			}

			if (FRigControlElement* ChildControlElement = Cast<FRigControlElement>(InChild))
			{
				const FTransform LocalTransform = GetTransform(ChildControlElement, ERigTransformType::InitialLocal);
				SetControlPreferredEulerAngles(ChildControlElement, LocalTransform, true);
				ChildControlElement->PreferredEulerAngles.Current = ChildControlElement->PreferredEulerAngles.Initial;
			}

			bSuccess = true;
		}
	}

	if (bSuccess)
	{
		COW_TRACE("Mutated topo=0x%p op=Reparent key=%s owner=%s",
			RigHierarchyTopology.Get(),
			*InChild->GetKey().ToString(),
			*GetPathName());
		Notify(ERigHierarchyNotification::ParentChanged, InChild);
		EnsureCacheValidity();
		return true;
	}

	return false;
}

bool URigHierarchy::RemoveParent(FRigBaseElement* InChild, FRigBaseElement* InParent, bool bMaintainGlobalTransform)
{
	if (InChild == nullptr || InParent == nullptr)
	{
		return false;
	}

	FRigTransformElement* ParentTransformElement = Cast<FRigTransformElement>(InParent);
	if (ParentTransformElement == nullptr)
	{
		return false;
	}

	FRigHierarchyNotifyDeferral NotifyDeferral(this);

	bool bSuccess = false;
	{
		// Read the keys before the guard, so a topology copy cannot free the elements they are read from
		const FRigElementKey ChildKey = InChild->GetKey();
		const FRigElementKey ParentKey = ParentTransformElement->GetKey();

		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			InChild = Get(GetIndex(ChildKey, false));
			ParentTransformElement = Get<FRigTransformElement>(GetIndex(ParentKey, false));
			check(InChild && ParentTransformElement);
		}
		FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();
		FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

		// single parent children can't be parented multiple times
		if (FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(InChild))
		{
			if (SingleParentElement->GetParentKey() == ParentTransformElement->GetKey())
			{
				const ERigTransformType::Type TransformType = bMaintainGlobalTransform ? ERigTransformType::CurrentGlobal : ERigTransformType::CurrentLocal;
				const ERigTransformType::Type TransformTypeSwapCurrentInitial = ERigTransformType::SwapCurrentAndInitial(TransformType);

				GetTransform(SingleParentElement, TransformType);
				GetTransform(SingleParentElement, TransformTypeSwapCurrentInitial);
				URigHierarchy::MarkElementTransformDirty(HierarchyStorage, SingleParentElement, ERigTransformStorageType::Pose, ERigTransformType::SwapLocalAndGlobal(TransformType));
				URigHierarchy::MarkElementTransformDirty(HierarchyStorage, SingleParentElement, ERigTransformStorageType::Pose, ERigTransformType::SwapLocalAndGlobal(TransformTypeSwapCurrentInitial));

				const FRigElementKey PreviousParentKey = SingleParentElement->GetParentKey();
				PreviousHierarchyParentMap.FindOrAdd(SingleParentElement->GetKey()) = PreviousParentKey;

				// remove the previous parent
				HierarchyTopology.RemoveElementParent(SingleParentElement, ParentTransformElement);

				if (Cast<FRigSocketElement>(SingleParentElement))
				{
					RemoveMetadata(SingleParentElement->GetKey(), FRigSocketElement::DesiredParentMetaName);
					Notify(ERigHierarchyNotification::SocketDesiredParentChanged, SingleParentElement);
				}

				if (!bMaintainGlobalTransform)
				{
					PropagateDirtyFlags(SingleParentElement, true, true);
					PropagateDirtyFlags(SingleParentElement, false, true);
				}

				bSuccess = true;
			}
		}

		// single parent children can't be parented multiple times
		else if (FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
		{
			FRigElementParentConstraints ParentConstraints = GetRigElementParentConstraints(MultiParentElement);

			int32 ParentIndex = INDEX_NONE;
			for (int32 ConstraintIndex = 0; ConstraintIndex < ParentConstraints.Num(); ConstraintIndex++)
			{
				if (ParentConstraints[ConstraintIndex].GetParent() == ParentTransformElement)
				{
					ParentIndex = ConstraintIndex;
					break;
				}
			}

			if (ParentConstraints.IsValidIndex(ParentIndex))
			{
				const ERigTransformType::Type TransformType = bMaintainGlobalTransform ? ERigTransformType::CurrentGlobal : ERigTransformType::CurrentLocal;
				const ERigTransformType::Type TransformTypeSwapCurrentInitial = ERigTransformType::SwapCurrentAndInitial(TransformType);

				GetTransform(MultiParentElement, TransformType);
				GetTransform(MultiParentElement, TransformTypeSwapCurrentInitial);
				URigHierarchy::MarkElementTransformDirty(HierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, ERigTransformType::SwapLocalAndGlobal(TransformType));
				URigHierarchy::MarkElementTransformDirty(HierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, ERigTransformType::SwapLocalAndGlobal(TransformTypeSwapCurrentInitial));

				// remove the previous parent
				HierarchyTopology.RemoveElementConstraint(MultiParentElement, ParentTransformElement, ParentIndex);

				TArray<FRigElementParentConstraintData>& ParentConstraintsData = GetRigElementParentConstraintsData(MultiParentElement);
				ParentConstraintsData.RemoveAt(ParentIndex, EAllowShrinking::No);

				if (FRigControlElement* ControlElement = Cast<FRigControlElement>(MultiParentElement))
				{
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, ERigTransformType::CurrentGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, ERigTransformType::InitialGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::CurrentGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::InitialGlobal);
				}

				if (!bMaintainGlobalTransform)
				{
					PropagateDirtyFlags(MultiParentElement, true, true);
					PropagateDirtyFlags(MultiParentElement, false, true);
				}

				bSuccess = true;
			}
		}
	}

	if (bSuccess)
	{
		COW_TRACE("Mutated topo=0x%p op=Unparent key=%s owner=%s",
			RigHierarchyTopology.Get(),
			*InChild->GetKey().ToString(),
			*GetPathName());
		Notify(ERigHierarchyNotification::ParentChanged, InChild);
		// Skip EnsureCacheValidity(): SetParent runs in the middle of multi-step mutations
		// (notifications, parent updates) where the cache hash is intentionally dirty.
		//EnsureCacheValidity();
		return true;
	}

	return false;
}

bool URigHierarchy::RemoveAllParents(FRigBaseElement* InChild, bool bMaintainGlobalTransform)
{
	if (InChild == nullptr)
	{
		return false;
	}

	FRigHierarchyNotifyDeferral NotifyDeferral(this);

	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::None);
	if (TopologyMutationGuard.WasTopologyCopied())
	{
		InChild = Find(InChild->GetKey());
		if (InChild == nullptr)
		{
			return false;
		}
	}

	if (FRigSingleParentElement* SingleParentElement = Cast<FRigSingleParentElement>(InChild))
	{
		if (SingleParentElement->HasParent())
		{
			return RemoveParent(SingleParentElement, SingleParentElement->GetParent(), bMaintainGlobalTransform);
		}
	}
	else if (FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(InChild))
	{
		bool bSuccess = true;

		TArray<FRigElementParentConstraintTopology>& ParentConstraints = GetRigElementParentConstraintsTopology(MultiParentElement);
		const int32 NumConstraints = ParentConstraints.Num();
		for (int32 Index = NumConstraints - 1; Index >= 0; Index--)
		{
			FRigElementParentConstraintTopology& ParentConstraint = ParentConstraints[Index];
			if (!RemoveParent(MultiParentElement, ParentConstraint.GetParent(), bMaintainGlobalTransform))
			{
				bSuccess = false;
			}
		}

		return bSuccess;
	}
	return false;
}

bool URigHierarchy::AddAvailableSpace(FRigControlElement* InControlElement, const FRigTransformElement* InSpaceElement, const FName& InDisplayLabel)
{
	if (InControlElement == nullptr || InSpaceElement == nullptr)
	{
		return false;
	}

	// we cannot use animation channels as spaces / channel hosts
	if (const FRigControlElement* SpaceControlElement = Cast<FRigControlElement>(InSpaceElement))
	{
		if (SpaceControlElement->IsAnimationChannel())
		{
			return false;
		}
	}

	// in case of animation channels - we can only relate them to controls
	if (InControlElement->IsAnimationChannel())
	{
		if (!InSpaceElement->IsA<FRigControlElement>())
		{
			return false;
		}
	}

	// the default parent cannot be added to the available spaces list
	if (GetParents(InControlElement).Contains(InSpaceElement))
	{
		return false;
	}

	const TArray<FRigElementKeyWithLabel>& CurrentSpaces = GetControlSettingsData(InControlElement).Customization.AvailableSpaces;
	if (CurrentSpaces.FindByKey(InSpaceElement->GetKey()))
	{
		return false;
	}

	FRigControlSettings Settings = MakeControlSettings(InControlElement);
	Settings.Customization.AvailableSpaces.Emplace(InSpaceElement->GetKey(), InDisplayLabel);
	SetElementControlSettings(InControlElement, Settings, false, false, false);

	return true;
}

bool URigHierarchy::RemoveAvailableSpace(FRigControlElement* InControlElement, const FRigTransformElement* InSpaceElement)
{
	if (InControlElement == nullptr || InSpaceElement == nullptr)
	{
		return false;
	}

	const TArray<FRigElementKeyWithLabel>& CurrentSpaces = GetControlSettingsData(InControlElement).Customization.AvailableSpaces;
	const int32 ExistingSpaceIndex = CurrentSpaces.IndexOfByKey(InSpaceElement->GetKey());
	if (ExistingSpaceIndex == INDEX_NONE)
	{
		return false;
	}

	FRigControlSettings Settings = MakeControlSettings(InControlElement);
	Settings.Customization.AvailableSpaces.RemoveAt(ExistingSpaceIndex);
	SetElementControlSettings(InControlElement, Settings, false, false, false);

	return true;
}

bool URigHierarchy::SetAvailableSpaceIndex(FRigControlElement* InControlElement, const FRigTransformElement* InSpaceElement, int32 InIndex)
{
	if (InControlElement == nullptr || InSpaceElement == nullptr)
	{
		return false;
	}

	const TArray<FRigElementKeyWithLabel>& InAvailableSpaces = GetControlSettingsData(InControlElement).Customization.AvailableSpaces;

	bool bAddedAvailableSpace = false;
	if (InAvailableSpaces.FindByKey(InSpaceElement->GetKey()) == nullptr)
	{
		bAddedAvailableSpace = AddAvailableSpace(InControlElement, InSpaceElement);
		if (!bAddedAvailableSpace)
		{
			return false;
		}
	}

	FRigControlSettings Settings = MakeControlSettings(InControlElement);
	TArray<FRigElementKeyWithLabel>& AvailableSpaces = Settings.Customization.AvailableSpaces;

	const int32 ExistingSpaceIndex = AvailableSpaces.IndexOfByKey(InSpaceElement->GetKey());
	if (ExistingSpaceIndex == InIndex)
	{
		return bAddedAvailableSpace;
	}

	const FRigElementKeyWithLabel AvailableSpaceToMove = AvailableSpaces[ExistingSpaceIndex];
	AvailableSpaces.RemoveAt(ExistingSpaceIndex);

	InIndex = FMath::Max(InIndex, 0);
	if (InIndex >= AvailableSpaces.Num())
	{
		AvailableSpaces.Add(AvailableSpaceToMove);
	}
	else
	{
		AvailableSpaces.Insert(AvailableSpaceToMove, InIndex);
	}

	SetElementControlSettings(InControlElement, Settings, false, false, false);
	return true;
}

bool URigHierarchy::SetAvailableSpaceLabel(FRigControlElement* InControlElement, const FRigTransformElement* InSpaceElement, const FName& InDisplayLabel)
{
	if (InControlElement == nullptr || InSpaceElement == nullptr)
	{
		return false;
	}

	FRigControlSettings Settings = MakeControlSettings(InControlElement);
	TArray<FRigElementKeyWithLabel>& AvailableSpaces = Settings.Customization.AvailableSpaces;

	// first let's see if this is an available space that's registered in the control's settings
	if (FRigElementKeyWithLabel* AvailableSpace = AvailableSpaces.FindByKey(InSpaceElement->GetKey()))
	{
		if (AvailableSpace->Label.IsEqual(InDisplayLabel))
		{
			return false;
		}
		AvailableSpace->Label = InDisplayLabel;

		SetElementControlSettings(InControlElement, Settings, false, false, false);
		return true;
	}

	bool bChanged = false;
	{
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::None);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			InControlElement = CastChecked<FRigControlElement>(Find(InControlElement->GetKey()));
		}

		// now we'll need to take a look at the parent constraints of the control
		TMap<FRigElementKey, int32>& IndexLookup = GetRigElementParentConstraintsIndexLookup(InControlElement);
		const int32* ParentConstraintIndexPtr = IndexLookup.Find(InSpaceElement->GetKey());
		if (ParentConstraintIndexPtr == nullptr)
		{
			return false;
		}

		if (GetDefaultParent(InControlElement->GetKey()) == InSpaceElement->GetKey())
		{
			return false;
		}

		const int32 ParentConstraintIndex = *ParentConstraintIndexPtr;
		TArray<FRigElementParentConstraintTopology>& ParentConstraints = GetRigElementParentConstraintsTopology(InControlElement);
		FRigElementParentConstraintTopology& ParentConstraint = ParentConstraints[ParentConstraintIndex];
		if (ParentConstraint.GetDisplayLabel().IsEqual(InDisplayLabel))
		{
			return false;
		}
		ParentConstraint.SetDisplayLabel(InDisplayLabel);
		// DisplayLabel is hashed as part of the parent-constraint topology; upgrade the guard so the bump
		// invalidates the cached topology hash. Done after the early returns so no-op calls don't bump.
		TopologyMutationGuard.SetBumpFlags(FRigHierarchyMutationGuard::EBumpFlags::Topology);
		bChanged = true;
	}

	if (bChanged)
	{
		Notify(ERigHierarchyNotification::ControlSettingChanged, InControlElement);
		return true;
	}

	return false;
}

void URigHierarchy::AddElementToDirty(FRigBaseElement* InParent, FRigBaseElement* InElementToAdd, int32 InHierarchyDistance)
{
	checkf(IsTopologyExclusivelyOwned(), TEXT("%s: Topology is shared -- a caller in the call tree is missing CopyTopologyOnWriteIfRequired() before mutating the hierarchy."), *FString(__FUNCTION__));

	FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();
	HierarchyTopology.AddElementToDirty(InParent, InElementToAdd, InHierarchyDistance);
}

bool URigHierarchy::IsElementSelected(const FRigBaseElement* InElement) const
{
	const FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	return HierarchyStorage.IsElementSelected(InElement->GetIndex());
}

void URigHierarchy::SetElementSelected(FRigBaseElement* InElement, bool bInSelected)
{
	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	HierarchyStorage.SetElementSelected(InElement->GetIndex(), bInSelected);
}

void URigHierarchy::SetRigReferenceGetWorldTransformDelegate(const FRigReferenceElement* InReferenceElement, const FRigReferenceGetWorldTransformDelegate& InGetWorldTransformDelegate)
{
	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	HierarchyStorage.SetRigReferenceGetWorldTransformDelegate(InReferenceElement->GetSubIndex(), InGetWorldTransformDelegate);
}

FTransform URigHierarchy::GetReferenceWorldTransform(const FRigVMExecuteContext* InContext, const FRigReferenceElement* InReferenceElement, bool bInitial) const
{
	const FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	const FRigReferenceGetWorldTransformDelegate& GetWorldTransformDelegate = HierarchyStorage.GetRigReferenceGetWorldTransformDelegate(InReferenceElement->GetSubIndex());
	if (GetWorldTransformDelegate.IsBound())
	{
		return GetWorldTransformDelegate.Execute(InContext, InReferenceElement->GetKey(), bInitial);
	}
	return FTransform::Identity;
}


void URigHierarchy::DestroyElement(FRigBaseElement*& InElement, bool bDestroyComponents, bool bDestroyElementStorage, bool bDestroyMetadata)
{
	DestroyElement_Internal(InElement, bDestroyComponents, bDestroyElementStorage, bDestroyMetadata);
}

void URigHierarchy::DestroyElement_Internal(FRigBaseElement*& InElement, bool bDestroyComponents, bool bDestroyElementStorage, bool bDestroyMetadata)
{
	LLM_SCOPE_BYTAG(ControlRig);
	if (!ensure(InElement != nullptr))
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	TGuardValue<const FRigBaseElement*> DestroyGuard(ElementBeingDestroyed, InElement);

	if (bDestroyComponents)
	{
		DestroyComponents(InElement);
	}
	if (bDestroyElementStorage)
	{
		DeallocateElementStorage(InElement);
	}
	if (bDestroyMetadata)
	{
		RemoveAllMetadataForElement(InElement);
	}

	GetRigHierarchyTopology().FreeElement(InElement);
	InElement = nullptr;
}

bool URigHierarchy::RenameElement(FRigBaseElement* InElement, const FName& InName, bool bClearSelection, bool bSetupUndoRedo)
{
	if (InElement == nullptr)
	{
		return false;
	}

	if (InElement->GetFName().IsEqual(InName, ENameCase::CaseSensitive))
	{
		return false;
	}

	{
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			InElement = FindChecked(InElement->GetKey());
		}

		const FRigElementKey OldKey = InElement->GetKey();
		TArray<FRigComponentKey> OldComponentKeys = GetComponentKeys(InElement);

		{
			// create a temp copy of the map and remove the current item's key
			TMap<FRigElementKey, int32> TemporaryMap = GetElementIndexLookup();
			TemporaryMap.Remove(OldKey);

			TGuardValue<TMap<FRigElementKey, int32>> MapGuard(GetElementIndexLookupMutable(), TemporaryMap);
			InElement->Key.Name = GetSafeNewName(InName, InElement->GetType());
			InElement->CachedNameString.Reset();
		}

		const FRigElementKey NewKey = InElement->GetKey();
		COW_TRACE("Mutated topo=0x%p op=Rename oldKey=%s newKey=%s owner=%s",
			RigHierarchyTopology.Get(),
			*OldKey.ToString(),
			*NewKey.ToString(),
			*GetPathName());

		FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();

		TMap<FRigComponentKey, int32>& ComponentIndexLookup = HierarchyTopology.GetComponentIndexLookup();

		GetElementIndexLookupMutable().Remove(OldKey);
		GetElementIndexLookupMutable().Add(NewKey, InElement->Index);

		for (const FRigComponentKey& ComponentKey : OldComponentKeys)
		{
			ComponentIndexLookup.Remove(ComponentKey);
		}

		TArray<TPair<FRigHierarchyKey, FRigHierarchyKey>> ChangedHierarchyKeys;
		const int32 NumElementComponents = NumComponents(InElement);
		ChangedHierarchyKeys.Reserve(NumElementComponents + 1);
		ChangedHierarchyKeys.Emplace(OldKey, NewKey);

		for (int32 ComponentIndex = 0; ComponentIndex < NumElementComponents; ComponentIndex++)
		{
			FRigBaseComponent* Component = GetComponent(InElement, ComponentIndex);
			if (ensure(Component))
			{
				const FRigComponentKey OldComponentKey = Component->GetKey();
				Component->Key.ElementKey = NewKey;
				ComponentIndexLookup.Add(Component->GetKey(), Component->GetIndexInHierarchy());
				ChangedHierarchyKeys.Emplace(OldComponentKey, Component->GetKey());
			}
		}

		// update all multi parent elements' index lookups
		for (FRigBaseElement* Element : GetElements())
		{
			if (FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(Element))
			{
				TMap<FRigElementKey, int32>& IndexLookup = GetRigElementParentConstraintsIndexLookup(MultiParentElement);
				if (const int32* ExistingIndexPtr = IndexLookup.Find(OldKey))
				{
					const int32 ExistingIndex = *ExistingIndexPtr;
					IndexLookup.Remove(OldKey);
					IndexLookup.Add(NewKey, ExistingIndex);
				}
			}

			if (FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
			{
				FControlSettingsData& ControlData = GetControlSettingsData(ControlElement);

				for (FRigElementKeyWithLabel& Favorite : ControlData.Customization.AvailableSpaces)
				{
					if (Favorite.Key == OldKey)
					{
						Favorite.Key.Name = NewKey.Name;
					}
				}

				for (FRigElementKey& DrivenControl : ControlData.DrivenControls)
				{
					if (DrivenControl == OldKey)
					{
						DrivenControl.Name = NewKey.Name;
					}
				}
			}
		}

		PreviousHierarchyNameMap.FindOrAdd(NewKey) = OldKey;

		UpdateComponentsOnHierarchyKeyChange(ChangedHierarchyKeys, bSetupUndoRedo);
	}

	Notify(ERigHierarchyNotification::ElementRenamed, InElement);

	return true;
}

bool URigHierarchy::ReorderElement(FRigBaseElement* InElement, int32 InIndex)
{
	if (InElement == nullptr)
	{
		return false;
	}

	InIndex = FMath::Max<int32>(InIndex, 0);

	{
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::TopologyAndStorageLayout);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			InElement = FindChecked(InElement->GetKey());
		}

		TArray<FRigBaseElement*> LocalElements;
		if (const FRigBaseElement* ParentElement = GetFirstParent(InElement))
		{
			LocalElements.Append(GetChildren(ParentElement));
		}
		else
		{
			const TArray<FRigBaseElement*> RootElements = GetRootElements();
			LocalElements.Append(RootElements);
		}

		const int32 CurrentIndex = LocalElements.Find(InElement);
		if (CurrentIndex == INDEX_NONE || CurrentIndex == InIndex)
		{
			TopologyMutationGuard.SetBumpFlags(FRigHierarchyMutationGuard::EBumpFlags::None);
			return false;
		}

		TArray<int32> GlobalIndices;
		GlobalIndices.Reserve(LocalElements.Num());
		for (const FRigBaseElement* Element : LocalElements)
		{
			GlobalIndices.Add(Element->GetIndex());
		}

		LocalElements.RemoveAt(CurrentIndex);
		if (InIndex >= LocalElements.Num())
		{
			LocalElements.Add(InElement);
		}
		else
		{
			LocalElements.Insert(InElement, InIndex);
		}

		FHierarchyElementsArray& Elements = GetElementsMutable();

		InIndex = FMath::Min<int32>(InIndex, LocalElements.Num() - 1);
		const int32 LowerBound = FMath::Min<int32>(InIndex, CurrentIndex);
		const int32 UpperBound = FMath::Max<int32>(InIndex, CurrentIndex);

		// Grow PoseVersionPerElement over the moved range when it tracks any element,
		// so every moved element's pose version has a slot to move to.
		const bool bTracksPoseVersions = !PoseVersionPerElement.IsEmpty();
		if (bTracksPoseVersions)
		{
			int32 MaxGlobalIndex = INDEX_NONE;
			for (int32 LocalIndex = LowerBound; LocalIndex <= UpperBound; LocalIndex++)
			{
				MaxGlobalIndex = FMath::Max<int32>(MaxGlobalIndex, GlobalIndices[LocalIndex]);
			}

			if (!PoseVersionPerElement.IsValidIndex(MaxGlobalIndex))
			{
				PoseVersionPerElement.SetNumZeroed(MaxGlobalIndex + 1);
			}
		}

		// Read each moved element's metadata index, selection state and pose version at its previous
		// global index before the loop below overwrites those slots, so all three stay with the element.
		FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
		TArray<int32>& MetadataIndexLookup = HierarchyStorage.GetElementMetadataIndexLookup();
		TArray<int32> MovedMetadataStorageIndices;
		TBitArray<> MovedSelectedStates;
		TArray<int32> MovedPoseVersions;
		MovedMetadataStorageIndices.Reserve(UpperBound - LowerBound + 1);
		MovedPoseVersions.Reserve(UpperBound - LowerBound + 1);
		for (int32 LocalIndex = LowerBound; LocalIndex <= UpperBound; LocalIndex++)
		{
			const int32 PreviousGlobalIndex = LocalElements[LocalIndex]->GetIndex();
			MovedMetadataStorageIndices.Add(MetadataIndexLookup[PreviousGlobalIndex]);
			MovedSelectedStates.Add(HierarchyStorage.IsElementSelected(PreviousGlobalIndex));
			MovedPoseVersions.Add(bTracksPoseVersions ? PoseVersionPerElement[PreviousGlobalIndex] : 0);
		}

		for (int32 LocalIndex = LowerBound; LocalIndex <= UpperBound; LocalIndex++)
		{
			const int32 GlobalIndex = GlobalIndices[LocalIndex];
			FRigBaseElement* Element = LocalElements[LocalIndex];
			Elements[GlobalIndex] = Element;
			Element->Index = GlobalIndex;
			GetElementIndexLookupMutable().FindOrAdd(Element->Key) = GlobalIndex;

			const int32 MovedIndex = LocalIndex - LowerBound;
			MetadataIndexLookup[GlobalIndex] = MovedMetadataStorageIndices[MovedIndex];
			HierarchyStorage.SetElementSelected(GlobalIndex, MovedSelectedStates[MovedIndex]);
			if (bTracksPoseVersions)
			{
				PoseVersionPerElement[GlobalIndex] = MovedPoseVersions[MovedIndex];
			}
		}
		COW_TRACE("Mutated topo=0x%p op=Reorder key=%s newLocalIndex=%d owner=%s",
			RigHierarchyTopology.Get(),
			*InElement->GetKey().ToString(),
			InIndex,
			*GetPathName());
	}

	Notify(ERigHierarchyNotification::ElementReordered, InElement);

	return true;
}

void URigHierarchy::SetUsePreferredRotationOrder(FRigControlElement* InControlElement, bool bVal)
{

	if (InControlElement == nullptr)
	{
		return;
	}
	if (GetControlSettingsTopology(InControlElement).bUsePreferredRotationOrder == bVal)
	{
		return;
	}

	const FRigElementKey Key = InControlElement->GetKey();

	// bUsePreferredRotationOrder is element-resident topology state and is hashed by GetTypeHash(FControlSettingsTopology);
	// the guard runs CopyTopologyOnWrite + ElementsLock acquisition + (on dtor) IncrementTopologyVersion in correct order.
	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
	if (TopologyMutationGuard.WasTopologyCopied())
	{
		InControlElement = Find<FRigControlElement>(Key);
		if (InControlElement == nullptr)
		{
			return;
		}
	}
	GetMutableHierarchyControlSettingsTopology(InControlElement).bUsePreferredRotationOrder = bVal;
}

void URigHierarchy::SetControlSettingsPreferredRotationOrder(FRigControlElement* InControlElement, EEulerRotationOrder InRotationOrder)
{
	if (InControlElement == nullptr)
	{
		return;
	}
	if (GetControlSettingsTopology(InControlElement).PreferredRotationOrder == InRotationOrder)
	{
		return;
	}

	const FRigElementKey Key = InControlElement->GetKey();

	// PreferredRotationOrder is element-resident topology state and is hashed by GetTypeHash(FControlSettingsTopology);
	// the guard runs CopyTopologyOnWrite + ElementsLock acquisition + (on dtor) IncrementTopologyVersion in correct order.
	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
	if (TopologyMutationGuard.WasTopologyCopied())
	{
		InControlElement = Find<FRigControlElement>(Key);
		if (InControlElement == nullptr)
		{
			return;
		}
	}
	GetMutableHierarchyControlSettingsTopology(InControlElement).PreferredRotationOrder = InRotationOrder;
}

FName URigHierarchy::SetDisplayName(FRigControlElement* InControlElement, const FName& InDisplayName, bool bRenameElement)
{
	if (InControlElement == nullptr)
	{
		return NAME_None;
	}

	if (GetControlSettingsTopology(InControlElement).DisplayName.IsEqual(InDisplayName, ENameCase::CaseSensitive))
	{
		return NAME_None;
	}

	FName DisplayName;
	{
		// DisplayName is element-resident topology state and is hashed by GetTypeHash(FControlSettingsTopology);
		// the bump invalidates the cached topology hash so COW-sharing decisions see the change.
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			InControlElement = CastChecked<FRigControlElement>(Find(InControlElement->GetKey()));
		}

		FControlSettingsTopology& TopologyControlSettings = GetMutableHierarchyControlSettingsTopology(InControlElement);

		FRigElementKey ParentElementKey;
		if (const FRigBaseElement* ParentElement = GetFirstParent(InControlElement))
		{
			ParentElementKey = ParentElement->GetKey();
		}

		// avoid self name collision
		TopologyControlSettings.DisplayName = NAME_None;

		// Generate new display name
		DisplayName = GetSafeNewDisplayName(ParentElementKey, InDisplayName);
		TopologyControlSettings.DisplayName = DisplayName;
	}

	Notify(ERigHierarchyNotification::ControlSettingChanged, InControlElement);

	if (bRenameElement)
	{
		RenameElement(InControlElement, DisplayName, false);
	}
#if WITH_EDITOR
	else
	{
		// if we are merely setting the display name - we want to update all listening hierarchies
		// Iterate a snapshot: SetDisplayName below reaches into the listening hierarchy's controller
		TArray<URigHierarchy::FRigHierarchyListener> Listeners;
		{
			UE::TScopeLock<FTransactionallySafeCriticalSection> Lock(ListeningHierarchiesLock);
			Listeners = ListeningHierarchies;
		}

		for (const URigHierarchy::FRigHierarchyListener& Listener : Listeners)
		{
			if (URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
			{
				if (URigHierarchyController* ListeningController = ListeningHierarchy->GetController())
				{
					const TGuardValue<bool> Guard(ListeningController->bSuspendAllNotifications, true);
					ListeningController->SetDisplayName(InControlElement->GetKey(), InDisplayName, bRenameElement, false, false);
				}
			}
		}
	}
#endif
	return DisplayName;
}

FRigBaseComponent* URigHierarchy::MakeComponent(const UScriptStruct* InComponentStruct, const FName& InName, FRigBaseElement* InElement)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Components);
	check(InComponentStruct);
	check(InComponentStruct->IsChildOf(FRigBaseComponent::StaticStruct()));
	check(InElement != nullptr);

	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
	if (TopologyMutationGuard.WasTopologyCopied())
	{
		InElement = FindChecked(InElement->GetKey());
	}

	FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();


	const FRigName UniqueName = GetSafeNewComponentName(InElement->GetKey(), InName);

	const int32 CreatedAtInstructionIndex = ExecuteContext ? ExecuteContext->GetPublicData<>().GetInstructionIndex() : INDEX_NONE;
	FRigBaseComponentTopologyData* ComponentTopologyData = HierarchyTopology.MakeComponent(InElement, UniqueName, UE::ControlRig::Private::GetPersistentHash(InComponentStruct), CreatedAtInstructionIndex);

	const int32 ComponentIndex = ComponentTopologyData->GetIndexInHierarchy();

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	FRigHierarchyStorage::FComponentsStorage& ElementComponents = HierarchyStorage.GetComponentsStorage();

	if (!ElementComponents.IsValidIndex(ComponentIndex))
	{
		ElementComponents.SetNum(ComponentIndex + 1);
	}
	ElementComponents[ComponentIndex] = FInstancedStruct(InComponentStruct);

	FRigBaseComponent* Component = ElementComponents[ComponentIndex].GetMutablePtr<FRigBaseComponent>();
	Component->Key = ComponentTopologyData->GetKey();
	Component->IndexInHierarchy = ComponentIndex;
	Component->IndexInElement = ComponentTopologyData->GetIndexInElement();
	Component->SpawnIndex = ComponentTopologyData->GetSpawnIndex();

	TMap<FRigComponentKey, int32>& ComponentIndexLookup = GetComponentIndexLookup();
	ComponentIndexLookup.Add(Component->GetKey(), Component->GetIndexInHierarchy());
	COW_TRACE("Mutated topo=0x%p op=AddComponent key=%s owner=%s",
		RigHierarchyTopology.Get(),
		*Component->GetKey().ToString(),
		*GetPathName());

	return Component;
}

void URigHierarchy::DestroyComponent(FRigBaseComponent*& InComponent)
{
	// InComponent points into HierarchyStorage (not topology), so no re-lookup needed after COW.
	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);

	FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();

	FRigBaseComponentTopologyData* TopologyComponent = HierarchyTopology.FindComponent(InComponent->GetKey());
	check(TopologyComponent != nullptr);

	const FRigComponentKey RemovedKey = InComponent->GetKey();
	const int32 ComponentIndexInHierarchy = InComponent->GetIndexInHierarchy();
	check(TopologyComponent->GetKey() == InComponent->GetKey());
	check(TopologyComponent->GetIndexInHierarchy() == ComponentIndexInHierarchy);

	check(HierarchyTopology.DestroyComponent(TopologyComponent) == true);
	COW_TRACE("Mutated topo=0x%p op=RemoveComponent key=%s owner=%s",
		RigHierarchyTopology.Get(),
		*RemovedKey.ToString(),
		*GetPathName());

	FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();
	TMap<FRigComponentKey, int32>& ComponentIndexLookup = GetComponentIndexLookup();

	for (int32 ComponentIndex = 0; ComponentIndex < ElementComponents.Num(); ComponentIndex++)
	{
		FInstancedStruct& InstancedStruct = ElementComponents[ComponentIndex];
		const FRigBaseComponent* Component = InstancedStruct.GetMutablePtr<FRigBaseComponent>();
		if (Component == InComponent)
		{
			if (FRigBaseElement* Element = Find(Component->GetElementKey()))
			{
				FRigElementComponentIndices& ElementComponentIndices = GetElementComponentIndices(Element);
				ElementComponentIndices.Remove(ComponentIndex);

				const int32 NumComponents = ElementComponentIndices.Num();
				for (int32 IndexInElement = 0; IndexInElement < NumComponents; IndexInElement++)
				{
					if (FRigBaseComponent* RemainingComponent = GetComponent(ElementComponentIndices[IndexInElement]))
					{
						RemainingComponent->IndexInElement = IndexInElement;
					}
				}
			}
			ComponentIndexLookup.Remove(InComponent->GetKey());
			InstancedStruct.Reset();
			InComponent = nullptr;
			break;
		}
	}
}

void URigHierarchy::DestroyComponents(FRigBaseElement* InElement)
{
	if (InElement->ComponentStorageIndex == INDEX_NONE)
	{
		return;
	}

	// Snapshot before iterating: DestroyComponent modifies the element's index list, which
	// would corrupt range-for iteration over the live reference.
	const FRigElementComponentIndices ComponentIndicesCopy = GetElementComponentIndices(InElement);
	for (const int32 ComponentIndex : ComponentIndicesCopy)
	{
		if (FRigBaseComponent* Component = GetComponent(ComponentIndex))
		{
			DestroyComponent(Component);
		}
	}
	// Release the ComponentIndicesStorage slot now that all components have been cleaned up.
	// Must happen after the loop -- doing it in RemoveElement (before DestroyComponents runs)
	// sets ComponentStorageIndex to INDEX_NONE, causing GetElementComponentIndices to allocate
	// a fresh empty slot and skip all components, leaving their FInstancedStruct intact.
	GetRigHierarchyTopology().ReleaseElementComponentIndices(InElement);
}

bool URigHierarchy::RenameComponent(FRigBaseComponent* InComponent, const FName& InName, bool bClearSelection, bool bSetupUndoRedo)
{
	if (InComponent == nullptr)
	{
		return false;
	}

	if (InComponent->GetFName().IsEqual(InName, ENameCase::CaseSensitive))
	{
		return false;
	}

	const FRigComponentKey OldKey = InComponent->GetKey();

	{
		// InComponent points into HierarchyStorage (not topology), so no re-lookup needed after COW.
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);

		FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();

		TMap<FRigComponentKey, int32>& ComponentIndexLookup = HierarchyTopology.GetComponentIndexLookup();

		{
			// create a temp copy of the map and remove the current item's key
			TMap<FRigComponentKey, int32> TemporaryMap = ComponentIndexLookup;
			TemporaryMap.Remove(OldKey);

			TGuardValue<TMap<FRigComponentKey, int32>> MapGuard(ComponentIndexLookup, TemporaryMap);
			InComponent->Key.Name = GetSafeNewComponentName(OldKey.ElementKey, InName);
			InComponent->CachedNameString.Reset();
		}

		const FRigComponentKey NewKey = InComponent->GetKey();

		ComponentIndexLookup.Remove(OldKey);
		ComponentIndexLookup.Add(NewKey, InComponent->IndexInHierarchy);
		COW_TRACE("Mutated topo=0x%p op=RenameComponent oldKey=%s newKey=%s owner=%s",
			RigHierarchyTopology.Get(),
			*OldKey.ToString(),
			*NewKey.ToString(),
			*GetPathName());
		PreviousHierarchyNameMap.FindOrAdd(NewKey) = OldKey;

		UpdateComponentsOnHierarchyKeyChange({ {OldKey, NewKey} }, bSetupUndoRedo);
	}

	Notify(ERigHierarchyNotification::ComponentRenamed, InComponent);

	return true;
}

bool URigHierarchy::ReparentComponent(FRigBaseComponent* InComponent, FRigBaseElement* InParentElement, bool bClearSelection, bool bSetupUndoRedo)
{
	if (InComponent == nullptr)
	{
		return false;
	}

	if (InComponent->GetElementKey() == InParentElement->GetKey())
	{
		return false;
	}

	const FRigElementKey NewParentKey = InParentElement->GetKey();

	if (!CanAddComponent(NewParentKey, InComponent))
	{
		return false;
	}

	{
		FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			InParentElement = FindChecked(InParentElement->GetKey());
		}

		FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();

		const FRigComponentKey OldKey = InComponent->GetKey();

		if (FRigBaseElement* OldParentElement = Find(OldKey.ElementKey))
		{
			FRigElementComponentIndices& OldParentComponentIndices = GetElementComponentIndices(OldParentElement);
			OldParentComponentIndices.Remove(InComponent->IndexInHierarchy);
		}

		InComponent->Key.Name = GetSafeNewComponentName(NewParentKey, InComponent->Key.Name);
		InComponent->Key.ElementKey = NewParentKey;
		InComponent->CachedNameString.Reset();

		check(InParentElement);
		FRigElementComponentIndices& ComponentIndices = GetElementComponentIndices(InParentElement);
		check(!ComponentIndices.Contains(InComponent->IndexInHierarchy));
		ComponentIndices.Add(InComponent->IndexInHierarchy);

		for (int32 IndexInElement = 0; IndexInElement < ComponentIndices.Num(); IndexInElement++)
		{
			if (FRigBaseComponent* RemainingComponent = GetComponent(ComponentIndices[IndexInElement]))
			{
				RemainingComponent->IndexInElement = IndexInElement;
			}
		}

		const FRigComponentKey NewKey = InComponent->GetKey();

		TMap<FRigComponentKey, int32>& ComponentIndexLookup = HierarchyTopology.GetComponentIndexLookup();

		ComponentIndexLookup.Remove(OldKey);
		ComponentIndexLookup.Add(NewKey, InComponent->IndexInHierarchy);
		COW_TRACE("Mutated topo=0x%p op=ReparentComponent oldKey=%s newKey=%s owner=%s",
			RigHierarchyTopology.Get(),
			*OldKey.ToString(),
			*NewKey.ToString(),
			*GetPathName());

		FRigBaseComponentTopologyData& TopologyData = HierarchyTopology.GetComponentsArray()[InComponent->IndexInHierarchy];
		TopologyData.Key = NewKey;
		TopologyData.CachedNameString.Reset();

		PreviousHierarchyParentMap.Add(NewKey, FRigHierarchyKey(OldKey.ElementKey, true));

		UpdateComponentsOnHierarchyKeyChange({ {OldKey, NewKey} }, bSetupUndoRedo);
	}

	Notify(ERigHierarchyNotification::ComponentReparented, InComponent);

	return true;
}

void URigHierarchy::UpdateComponentsOnHierarchyKeyChange(const TArray<TPair<FRigHierarchyKey, FRigHierarchyKey>>& InKeyMap, bool bSetupUndoRedo)
{
	// let all components know that their content may have changed
	const int32 NumHierarchyComponents = NumComponents();
	for (int32 ComponentIndex = 0; ComponentIndex < NumHierarchyComponents; ComponentIndex++)
	{
		FRigBaseComponent* CurrentComponent = GetComponent(ComponentIndex);
		if (CurrentComponent->IsProcedural())
		{
			continue;
		}

		const FRigComponentState OldState = CurrentComponent->GetState();
		FStructOnScope StructOnScope(CurrentComponent->GetScriptStruct());
		FRigBaseComponent* TempComponent = reinterpret_cast<FRigBaseComponent*>(StructOnScope.GetStructMemory());
		TempComponent->SetState(OldState);

		for (const TPair<FRigHierarchyKey, FRigHierarchyKey>& Pair : InKeyMap)
		{
			TempComponent->OnRigHierarchyKeyChanged(Pair.Key, Pair.Value);
		}

		const FRigComponentState NewState = TempComponent->GetState();
		if (NewState != OldState)
		{
			CurrentComponent->SetState(NewState);
		}
	}
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
void URigHierarchy::ShrinkComponentStorage()
{
	if (!IsShrinkComponentStorageNeeded())
	{
		return;
	}
	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);
	PerformShrinkComponentStorage();
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void URigHierarchy::PerformShrinkComponentStorage()
{
	FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();

	checkf(IsTopologyExclusivelyOwned(), TEXT("PerformShrinkComponentStorage called on shared topology -- caller must CopyTopologyOnWriteIfRequired() first."));
	TMap<FRigComponentKey, int32>& ComponentIndexLookup = GetComponentIndexLookup();
	const FHierarchyElementsArray& Elements = GetElements();

	for(FRigBaseElement* Element : Elements)
	{
		if (Element->ComponentStorageIndex != INDEX_NONE)
		{
			GetElementComponentIndices(Element).Reset();
		}
	}

	ElementComponents.RemoveAll([](const FInstancedStruct& InstancedStruct) -> bool
	{
		return !InstancedStruct.IsValid();
	});

	ComponentIndexLookup.Reset();

	for(int32 ComponentIndex = 0; ComponentIndex < ElementComponents.Num(); ComponentIndex ++)
	{
		FInstancedStruct& InstancedStruct = ElementComponents[ComponentIndex];
		FRigBaseComponent* Component = InstancedStruct.GetMutablePtr<FRigBaseComponent>();
		Component->IndexInHierarchy = ComponentIndex;

		if (FRigBaseElement* Element = Find(Component->GetElementKey()))
		{
			Component->IndexInElement = GetElementComponentIndices(Element).Add(ComponentIndex);
		}
		ComponentIndexLookup.Add(Component->GetKey(), ComponentIndex);
	}
}

void URigHierarchy::PropagateDirtyFlags(FRigTransformElement* InTransformElement, bool bInitial, bool bAffectChildren, bool bComputeOpposed, bool bMarkDirty) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(URigHierarchy::PropagateDirtyFlags);
	PropagateDirtyFlagsImpl(InTransformElement, bInitial, bAffectChildren, bComputeOpposed, bMarkDirty);
}

void URigHierarchy::PropagateDirtyFlagsImpl(FRigTransformElement* InTransformElement, bool bInitial, bool bAffectChildren, bool bComputeOpposed, bool bMarkDirty) const
{
	if (!bEnableDirtyPropagation)
	{
		return;
	}

	check(InTransformElement);

	const ERigTransformType::Type LocalType = bInitial ? ERigTransformType::InitialLocal : ERigTransformType::CurrentLocal;
	// GlobalType inlined into the ternary -- it has no other use, no need to spill to a frame slot.
	const ERigTransformType::Type TypeToCompute = bAffectChildren
		? LocalType
		: (bInitial ? ERigTransformType::InitialGlobal : ERigTransformType::CurrentGlobal);
	const ERigTransformType::Type TypeToDirty = SwapLocalAndGlobal(TypeToCompute);

	for (const FRigTransformElement::FElementToDirty& ElementToDirty : InTransformElement->ElementsToDirty)
	{
		FRigControlElement* ControlElement = Cast<FRigControlElement>(ElementToDirty.Element);

		// Pass RigHierarchyStorage directly (no local ref alias) so the compiler does not
		// reserve a frame slot for the reference across the recursion.
		if (IsElementDirtyForPropagation(RigHierarchyStorage, ElementToDirty.Element, ControlElement, TypeToDirty))
		{
			continue;
		}

		if (bComputeOpposed)
		{
			if (ControlElement != nullptr)
			{
				GetControlOffsetTransform(ControlElement, LocalType);
			}
			GetTransform(ElementToDirty.Element, TypeToCompute); // make sure the local / global transform is up 2 date

			if (bAffectChildren)
			{
				PropagateDirtyFlagsImpl(ElementToDirty.Element, bInitial, bAffectChildren, true, false);
			}
		}

		if (bMarkDirty)
		{
			MarkElementDirtyForPropagation(RigHierarchyStorage, ElementToDirty.Element, ControlElement, TypeToDirty);

			if (bAffectChildren)
			{
				PropagateDirtyFlagsImpl(ElementToDirty.Element, bInitial, bAffectChildren, false, true);
			}
		}
	}
}

void URigHierarchy::CleanupInvalidCaches()
{
	// Skip while still loading. Blueprint class regeneration (IControlRigEditorAssetInterface::
	// OnRegeneratedClass) calls this during FinalizeBlueprint, inside FlushAsyncLoading, before
	// this hierarchy's PostLoad has run. Copying a not-yet-PostLoaded source reads unfinalized
	// keys (a dangling key when a dynamic import failed to resolve). PostLoad re-invokes this
	// after ConditionalPostLoad clears RF_NeedPostLoad, so the cleanup is deferred, not lost.
	if (HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
	{
		return;
	}
	
	// create a copy of this hierarchy and pre compute all transforms
	bool bHierarchyWasCreatedDuringCleanup = false;
	if(!IsValid(HierarchyForCacheValidation))
	{
		// Give the validation hierarchy a unique name for debug purposes and to avoid possible memory reuse
		static TAtomic<uint32> HierarchyNameIndex = 0;
		static constexpr TCHAR Format[] = TEXT("CacheValidationHierarchy_%u");
		const FString ValidationHierarchyName = FString::Printf(Format, uint32(++HierarchyNameIndex));
		
		HierarchyForCacheValidation = NewObject<URigHierarchy>(this, *ValidationHierarchyName, RF_Transient);
		HierarchyForCacheValidation->bEnableCacheValidityCheck = false;
		bHierarchyWasCreatedDuringCleanup = true;
	}
	// For HierarchyForCacheValidation we have to do FULL copies
	constexpr const bool bFullCopy = true;
	HierarchyForCacheValidation->CopyHierarchy(this, bFullCopy);

	struct Local
	{
		static bool NeedsCheck(const FRigHierarchyStorage& HierarchyStorage, const FRigLocalAndGlobalDirtyState& InDirtyState)
		{
			return !InDirtyState.Local.Get(HierarchyStorage) && !InDirtyState.Global.Get(HierarchyStorage);
		}
	};

	FRigHierarchyStorage& ValidationStorage = HierarchyForCacheValidation->GetRigHierarchyStorage();

	// Phase 1: operate entirely on the validation copy -- iterate its elements, check and
	// mark dirty in its storage. ValidationStorage starts as an exact copy of HierarchyStorage
	// so NeedsCheck gives the same result; all writes stay in the validation copy, leaving
	// HierarchyStorage unmodified so Phase 3 can read the real hierarchy's dirty state.
	const FHierarchyElementsArray& ValidationElements = HierarchyForCacheValidation->GetElements();
	for(int32 ElementIndex = 0; ElementIndex < ValidationElements.Num(); ElementIndex++)
	{
		FRigBaseElement* BaseElement = ValidationElements[ElementIndex];
		if(FRigControlElement* ControlElement = Cast<FRigControlElement>(BaseElement))
		{
			if(Local::NeedsCheck(ValidationStorage, ControlElement->GetOffsetDirtyState().Initial))
			{
				MarkElementTransformDirty(ValidationStorage, ControlElement, ERigTransformStorageType::Offset, ERigTransformType::InitialGlobal);
			}

			if(Local::NeedsCheck(ValidationStorage, ControlElement->GetDirtyState().Initial))
			{
				MarkElementTransformDirty(ValidationStorage, ControlElement, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal);
			}

			if(Local::NeedsCheck(ValidationStorage, ControlElement->GetShapeDirtyState().Initial))
			{
				MarkElementTransformDirty(ValidationStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::InitialGlobal);
			}
			continue;
		}

		if(FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(BaseElement))
		{
			if(Local::NeedsCheck(ValidationStorage, MultiParentElement->GetDirtyState().Initial))
			{
				MarkElementTransformDirty(ValidationStorage, MultiParentElement, ERigTransformStorageType::Pose, ERigTransformType::InitialLocal);
			}
			continue;
		}

		if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(BaseElement))
		{
			if(Local::NeedsCheck(ValidationStorage, TransformElement->GetDirtyState().Initial))
			{
				MarkElementTransformDirty(ValidationStorage, TransformElement, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal);
			}
		}
	}

	// recompute
	HierarchyForCacheValidation->ComputeAllTransforms();

	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
	const FHierarchyElementsArray& Elements = GetElements();

	// we need to check the elements for integrity (global vs local) to be correct.
	for(int32 ElementIndex = 0; ElementIndex < Elements.Num(); ElementIndex++)
	{
		FRigBaseElement* BaseElement = Elements[ElementIndex];

		if(FRigControlElement* ControlElement = Cast<FRigControlElement>(BaseElement))
		{
			FRigControlElement* OtherControlElement = HierarchyForCacheValidation->FindChecked<FRigControlElement>(ControlElement->GetKey());
			
			if(Local::NeedsCheck(HierarchyStorage, ControlElement->GetOffsetDirtyState().Initial))
			{
				const FTransform CachedGlobalTransform = ControlElement->GetOffsetTransform().Get(HierarchyStorage, ERigTransformType::InitialGlobal);
				const FTransform ComputedGlobalTransform = HierarchyForCacheValidation->GetControlOffsetTransform(OtherControlElement, ERigTransformType::InitialGlobal);

				if(!FRigComputedTransform::Equals(ComputedGlobalTransform, CachedGlobalTransform, 0.01f))
				{
					MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, ERigTransformType::InitialGlobal);
				}
			}

			if(Local::NeedsCheck(HierarchyStorage, ControlElement->GetDirtyState().Initial))
			{
				const FTransform CachedGlobalTransform = ControlElement->GetTransform().Get(HierarchyStorage, ERigTransformType::InitialGlobal);
				const FTransform ComputedGlobalTransform = HierarchyForCacheValidation->GetTransform(OtherControlElement, ERigTransformType::InitialGlobal);
				
				if(!FRigComputedTransform::Equals(ComputedGlobalTransform, CachedGlobalTransform, 0.01f))
				{
					MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal);
				}
			}

			if(Local::NeedsCheck(HierarchyStorage, ControlElement->GetShapeDirtyState().Initial))
			{
				const FTransform CachedGlobalTransform = ControlElement->GetShapeTransform().Get(HierarchyStorage, ERigTransformType::InitialGlobal);
				const FTransform ComputedGlobalTransform = HierarchyForCacheValidation->GetControlShapeTransform(OtherControlElement, ERigTransformType::InitialGlobal);
				
				if(!FRigComputedTransform::Equals(ComputedGlobalTransform, CachedGlobalTransform, 0.01f))
				{
					MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::InitialGlobal);
				}
			}
			continue;
		}

		if(FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(BaseElement))
		{
			FRigMultiParentElement* OtherMultiParentElement = HierarchyForCacheValidation->FindChecked<FRigMultiParentElement>(MultiParentElement->GetKey());

			if(Local::NeedsCheck(HierarchyStorage, MultiParentElement->GetDirtyState().Initial))
			{
				const FTransform CachedGlobalTransform = MultiParentElement->GetTransform().Get(HierarchyStorage, ERigTransformType::InitialGlobal);
				const FTransform ComputedGlobalTransform = HierarchyForCacheValidation->GetTransform(OtherMultiParentElement, ERigTransformType::InitialGlobal);
				
				if(!FRigComputedTransform::Equals(ComputedGlobalTransform, CachedGlobalTransform, 0.01f))
				{
					// for nulls we perceive the local transform as less relevant
					MarkElementTransformDirty(HierarchyStorage, MultiParentElement, ERigTransformStorageType::Pose, ERigTransformType::InitialLocal);
				}
			}
			continue;
		}

		if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(BaseElement))
		{
			FRigTransformElement* OtherTransformElement = HierarchyForCacheValidation->FindChecked<FRigTransformElement>(TransformElement->GetKey());

			if(Local::NeedsCheck(HierarchyStorage, TransformElement->GetDirtyState().Initial))
			{
				const FTransform CachedGlobalTransform = TransformElement->GetTransform().Get(HierarchyStorage, ERigTransformType::InitialGlobal);
				const FTransform ComputedGlobalTransform = HierarchyForCacheValidation->GetTransform(OtherTransformElement, ERigTransformType::InitialGlobal);
				
				if(!FRigComputedTransform::Equals(ComputedGlobalTransform, CachedGlobalTransform, 0.01f))
				{
					MarkElementTransformDirty(HierarchyStorage, TransformElement, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal);
				}
			}
		}
	}

	ResetPoseToInitial(ERigElementType::All);
	EnsureCacheValidity();

	if(bHierarchyWasCreatedDuringCleanup && HierarchyForCacheValidation)
	{
		HierarchyForCacheValidation->Rename(nullptr, GetTransientPackage(), REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional);
		HierarchyForCacheValidation->RemoveFromRoot();
		HierarchyForCacheValidation->MarkAsGarbage();
		HierarchyForCacheValidation = nullptr;
	}
}

const FTransform& URigHierarchy::GetElementTransform(const FRigHierarchyStorage& InHierarchyStorage, const FRigTransformElement* InElement, ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType)
{
	const FRigHierarchyStorage::FTransformsStorage& TransformsStorage = InHierarchyStorage.GetTransformsStorage();

	const int32 TransformIndex = InElement->GetTransformIndex(InStorageType, InTransformType);
	if (ensure(TransformsStorage.IsValidIndex(TransformIndex)))
	{
		return TransformsStorage[TransformIndex];
	}
	static const FTransform Identity = FTransform::Identity;
	return Identity;
}

void URigHierarchy::SetElementTransform(FRigHierarchyStorage& InHierarchyStorage, const FRigTransformElement* InElement, ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType, const FTransform& InTransform)
{
	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = InHierarchyStorage.GetTransformsStorage();

	const int32 TransformIndex = InElement->GetTransformIndex(InStorageType, InTransformType);
	if (TransformsStorage.IsValidIndex(TransformIndex))
	{
		TransformsStorage[TransformIndex] = InTransform;
	}
}

void URigHierarchy::SetElementCurrentTransformToInitial(FRigHierarchyStorage& InHierarchyStorage, const FRigTransformElement* InElement, ERigTransformStorageType::Type InStorageType, bool bSetDirtyState)
{
	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = InHierarchyStorage.GetTransformsStorage();

	const int32 CurrentLocalIndex = InElement->GetTransformIndex(InStorageType, ERigTransformType::CurrentLocal);
	const int32 CurrentGlobalIndex = InElement->GetTransformIndex(InStorageType, ERigTransformType::CurrentGlobal);
	const int32 InitialLocalIndex = InElement->GetTransformIndex(InStorageType, ERigTransformType::InitialLocal);
	const int32 InitialGlobalIndex = InElement->GetTransformIndex(InStorageType, ERigTransformType::InitialGlobal);

	if (ensure(TransformsStorage.IsValidIndex(CurrentLocalIndex) && TransformsStorage.IsValidIndex(CurrentGlobalIndex)
		&& TransformsStorage.IsValidIndex(InitialLocalIndex) && TransformsStorage.IsValidIndex(InitialGlobalIndex)))
	{
		TransformsStorage[CurrentLocalIndex] = TransformsStorage[InitialLocalIndex];
		TransformsStorage[CurrentGlobalIndex] = TransformsStorage[InitialGlobalIndex];

		if (bSetDirtyState)
		{
			FRigHierarchyStorage::FTransformsDirtyStateStorage& TransformsDirtyStateStorage = InHierarchyStorage.GetTransformsDirtyStateStorage();
			TransformsDirtyStateStorage[CurrentLocalIndex] = TransformsDirtyStateStorage[InitialLocalIndex];
			TransformsDirtyStateStorage[CurrentGlobalIndex] = TransformsDirtyStateStorage[InitialGlobalIndex];
		}
	}
}

void URigHierarchy::SetElementTransformDirtyState(FRigHierarchyStorage& InHierarchyStorage, const FRigTransformElement* InElement, ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType, bool bDirty)
{
	FRigHierarchyStorage::FTransformsDirtyStateStorage& TransformsDirtyStateStorage = InHierarchyStorage.GetTransformsDirtyStateStorage();

	const int32 TransformIndex = InElement->GetTransformIndex(InStorageType, InTransformType);
	if (ensure(TransformsDirtyStateStorage.IsValidIndex(TransformIndex)))
	{
		TransformsDirtyStateStorage[TransformIndex] = bDirty;
	}
}

void URigHierarchy::SetElementCurrentTransformDirtyStateToInitial(FRigHierarchyStorage& InHierarchyStorage, const FRigTransformElement* InElement, ERigTransformStorageType::Type InStorageType)
{
	FRigHierarchyStorage::FTransformsDirtyStateStorage& TransformsDirtyStateStorage = InHierarchyStorage.GetTransformsDirtyStateStorage();

	const int32 CurrentLocalIndex = InElement->GetTransformIndex(InStorageType, ERigTransformType::CurrentLocal);
	const int32 CurrentGlobalIndex = InElement->GetTransformIndex(InStorageType, ERigTransformType::CurrentGlobal);
	const int32 InitialLocalIndex = InElement->GetTransformIndex(InStorageType, ERigTransformType::InitialLocal);
	const int32 InitialGlobalIndex = InElement->GetTransformIndex(InStorageType, ERigTransformType::InitialGlobal);

	if (ensure(TransformsDirtyStateStorage.IsValidIndex(CurrentLocalIndex) && TransformsDirtyStateStorage.IsValidIndex(CurrentGlobalIndex)
		&& TransformsDirtyStateStorage.IsValidIndex(InitialLocalIndex) && TransformsDirtyStateStorage.IsValidIndex(InitialGlobalIndex)))
	{
		TransformsDirtyStateStorage[CurrentLocalIndex] = TransformsDirtyStateStorage[InitialLocalIndex];
		TransformsDirtyStateStorage[CurrentGlobalIndex] = TransformsDirtyStateStorage[InitialGlobalIndex];
	}
}

const FRigHierarchyStorage::FTransformsStorage& URigHierarchy::GetElementTransforms() const
{
	return RigHierarchyStorage.GetTransformsStorage();
}

FRigHierarchyStorage::FTransformsStorage& URigHierarchy::GetElementTransforms()
{
	return RigHierarchyStorage.GetTransformsStorage();
}

const FRigHierarchyStorage::FTransformsDirtyStateStorage& URigHierarchy::GetElementDirtyStates() const
{
	return RigHierarchyStorage.GetTransformsDirtyStateStorage();
}

FRigHierarchyStorage::FTransformsDirtyStateStorage& URigHierarchy::GetElementDirtyStates()
{
	return RigHierarchyStorage.GetTransformsDirtyStateStorage();
}

const FRigHierarchyStorage::FCurvesStorage& URigHierarchy::GetElementCurves() const
{
	return RigHierarchyStorage.GetCurvesStorage();
}
FRigHierarchyStorage::FCurvesStorage& URigHierarchy::GetElementCurves()
{
	return RigHierarchyStorage.GetCurvesStorage();
}

const FRigHierarchyStorage::FCurvesValueSetStorage& URigHierarchy::GetElementCurvesValueSetStorage() const
{
	return RigHierarchyStorage.GetCurvesValueSetStorage();
}
FRigHierarchyStorage::FCurvesValueSetStorage& URigHierarchy::GetElementCurvesValueSetStorage()
{
	return RigHierarchyStorage.GetCurvesValueSetStorage();
}

void URigHierarchy::AllocateDefaultElementStorage(FRigBaseElement* InElement, bool bUpdateAllElements)
{
	InElement->AllocateStorage(GetRigHierarchyTopology(), GetRigHierarchyStorage());
}

void URigHierarchy::DeallocateElementStorage(FRigBaseElement* InElement)
{
	InElement->ReleaseStorage(GetRigHierarchyTopology(), GetRigHierarchyStorage());
}

bool URigHierarchy::IsSortElementStorageNeeded() const
{
	return GetStorageLayoutVersion() != PostConstructionStorageLayoutVersion;
}

bool URigHierarchy::IsShrinkElementStorageNeeded() const
{
	return GetElementTransforms().NumFree() > 0 ||
		GetElementDirtyStates().NumFree() > 0 ||
		GetElementCurves().NumFree() > 0;
}

bool URigHierarchy::IsShrinkComponentStorageNeeded() const
{
	return GetElementComponents().ContainsByPredicate([](const FInstancedStruct& InstancedStruct) -> bool
	{
		return !InstancedStruct.IsValid();
	});
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
bool URigHierarchy::SortElementStorage()
{
	if (!IsSortElementStorageNeeded())
	{
		return false;
	}
	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::TopologyAndStorageLayout);
	const bool bResult = PerformSortElementStorage();
	if (!bResult)
	{
		TopologyMutationGuard.SetBumpFlags(FRigHierarchyMutationGuard::EBumpFlags::None);
	}
	return bResult;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

bool URigHierarchy::PerformSortElementStorage()
{
	const FHierarchyElementsArray& Elements = GetElements();
	if(Elements.IsEmpty())
	{
		return false;
	}

	const FRigHierarchyElementsInfo& ElementsInfo = GetRigHierarchyTopology().GetElementsInfo();
	const int32 NumCanonicalTransforms = ElementsInfo.GetNumTransforms();
	const bool bAllTransformsAllocated = (GetElementTransforms().Num() - GetElementTransforms().NumFree()) == NumCanonicalTransforms;

	// One mark covers all mem stack allocations: TransformIndexToAllocatedIndex (slow path only)
	// and ChangedElementBits (both paths).
	FMemMark Mark(FMemStack::Get());

	// Slow path only: build a compacted canonical-to-storage index mapping for transforms that
	// may have StorageIndex == INDEX_NONE. When all transforms are allocated the mapping is the
	// identity, so we skip it entirely and use GetTransformIndex() directly.
	TArray<int32, FAnimStackAllocator> TransformIndexToAllocatedIndex;
	int32 NumAllocatedTransforms = NumCanonicalTransforms;
	if (!bAllTransformsAllocated)
	{
		TransformIndexToAllocatedIndex.AddUninitialized(NumCanonicalTransforms);
		ForEachTransformElementStorage([&TransformIndexToAllocatedIndex, &ElementsInfo](
			FRigTransformElement* InTransformElement,
			ERigTransformType::Type InTransformType,
			ERigTransformStorageType::Type InStorageType,
			FRigComputedTransform* InComputedTransform,
			FRigTransformDirtyState* InDirtyState)
		{
			const int32 Index = ElementsInfo.GetTransformIndex(InTransformElement->GetType(), InTransformElement->GetSubIndex(), InStorageType, InTransformType);
			TransformIndexToAllocatedIndex[Index] = (InComputedTransform->GetStorageIndex() == INDEX_NONE) ? INDEX_NONE : 0;
		});
		NumAllocatedTransforms = 0;
		for (int32 Index = 0; Index < NumCanonicalTransforms; Index++)
		{
			if (TransformIndexToAllocatedIndex[Index] != INDEX_NONE)
			{
				TransformIndexToAllocatedIndex[Index] = NumAllocatedTransforms++;
			}
		}
	}

	bool bRequiresSort = false;
	ForEachTransformElementStorageStopable([
		&ElementsInfo,
		&TransformIndexToAllocatedIndex,
		bAllTransformsAllocated,
		&bRequiresSort
	](
		const FRigTransformElement* InTransformElement,
		ERigTransformType::Type InTransformType,
		ERigTransformStorageType::Type InStorageType,
		const FRigComputedTransform* InComputedTransform,
		const FRigTransformDirtyState* InDirtyState
	) -> bool {
		if (!bAllTransformsAllocated && InComputedTransform->GetStorageIndex() == INDEX_NONE)
		{
			return true;
		}
		const int32 CurrentTransformIndex = InComputedTransform->GetStorageIndex();
		check(CurrentTransformIndex == InDirtyState->GetStorageIndex());
		const int32 CanonicalIndex = bAllTransformsAllocated
			? ElementsInfo.GetTransformIndex(InTransformElement->GetType(), InTransformElement->GetSubIndex(), InStorageType, InTransformType)
			: TransformIndexToAllocatedIndex[ElementsInfo.GetTransformIndex(InTransformElement->GetType(), InTransformElement->GetSubIndex(), InStorageType, InTransformType)];
		bRequiresSort |= CurrentTransformIndex != CanonicalIndex;
		return !bRequiresSort;
	});

	if (!bRequiresSort)
	{
		return false;
	}

	checkf(IsTopologyExclusivelyOwned(), TEXT("PerformSortElementStorage called on shared topology -- caller must CopyTopologyOnWriteIfRequired() first."));
	FRigHierarchyTopology& HierarchyTopology = GetRigHierarchyTopology();
	FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();

	const int32 NumTopologyElements = HierarchyTopology.GetElements().Num();
	FRigHierarchyStorage::FTransformsStorage SortedElementTransforms;
	FRigHierarchyStorage::FTransformsDirtyStateStorage SortedElementDirtyStates;
	SortedElementTransforms.AddUninitialized(NumAllocatedTransforms);
	SortedElementDirtyStates.AddUninitialized(NumAllocatedTransforms);

	ForEachTransformElementStorage([
		&HierarchyStorage,
		&SortedElementTransforms,
		&SortedElementDirtyStates,
		&ElementsInfo,
		&TransformIndexToAllocatedIndex,
		bAllTransformsAllocated
	](
		const FRigTransformElement* InTransformElement,
		ERigTransformType::Type InTransformType,
		ERigTransformStorageType::Type InStorageType,
		FRigComputedTransform* InOutComputedTransform,
		FRigTransformDirtyState* InOutDirtyState
	) {
		if (!bAllTransformsAllocated && InOutComputedTransform->GetStorageIndex() == INDEX_NONE)
		{
			return;
		}
		const int32 CanonicalIndex = bAllTransformsAllocated
			? ElementsInfo.GetTransformIndex(InTransformElement->GetType(), InTransformElement->GetSubIndex(), InStorageType, InTransformType)
			: TransformIndexToAllocatedIndex[ElementsInfo.GetTransformIndex(InTransformElement->GetType(), InTransformElement->GetSubIndex(), InStorageType, InTransformType)];
		SortedElementTransforms[CanonicalIndex] = InOutComputedTransform->Get(HierarchyStorage);
		SortedElementDirtyStates[CanonicalIndex] = InOutDirtyState->Get(HierarchyStorage);
		InOutComputedTransform->StorageIndex = CanonicalIndex;
		InOutDirtyState->StorageIndex = CanonicalIndex;
	});

	FRigHierarchyStorage::FTransformsStorage& ElementTransforms = GetElementTransforms();
	FRigHierarchyStorage::FTransformsDirtyStateStorage& ElementDirtyStates = GetElementDirtyStates();
	Swap(ElementTransforms, SortedElementTransforms);
	Swap(ElementDirtyStates, SortedElementDirtyStates);

	return true;
}


PRAGMA_DISABLE_DEPRECATION_WARNINGS
bool URigHierarchy::ShrinkElementStorage()
{
	if (!IsShrinkElementStorageNeeded())
	{
		return false;
	}
	FRigHierarchyMutationGuard TopologyMutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::TopologyAndStorageLayout);
	const bool bResult = PerformShrinkElementStorage();
	if (!bResult)
	{
		TopologyMutationGuard.SetBumpFlags(FRigHierarchyMutationGuard::EBumpFlags::None);
	}
	return bResult;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

bool URigHierarchy::PerformShrinkElementStorage()
{
	FRigHierarchyStorage::FTransformsStorage& ElementTransforms = GetElementTransforms();
	FRigHierarchyStorage::FTransformsDirtyStateStorage& ElementDirtyStates = GetElementDirtyStates();
	FRigHierarchyStorage::FCurvesStorage& ElementCurves = GetElementCurves();
	FRigHierarchyStorage::FCurvesValueSetStorage& ElementCurvesValueSet = GetElementCurvesValueSetStorage();

	checkf(IsTopologyExclusivelyOwned(), TEXT("PerformShrinkElementStorage called on shared topology -- caller must CopyTopologyOnWriteIfRequired() first."));

	const TMap<int32, int32> TransformLookup = ElementTransforms.Shrink();
	const TMap<int32, int32> DirtyStateLookup = ElementDirtyStates.Shrink();
	const TMap<int32, int32> CurveLookup = ElementCurves.Shrink();
	ElementCurvesValueSet.Shrink(); // this storage uses the same indexes as the curve lookup
	check(ElementCurvesValueSet.Num() == ElementCurves.Num());

	TSet<FRigBaseElement*> ChangedElementsSet;

	if(!TransformLookup.IsEmpty() || !DirtyStateLookup.IsEmpty())
	{
		ForEachTransformElementStorage([&TransformLookup, &DirtyStateLookup, &ChangedElementsSet](
			FRigTransformElement* InTransformElement,
			ERigTransformType::Type InTransformType,
			ERigTransformStorageType::Type InStorageType,
			FRigComputedTransform* InComputedTransform,
			FRigTransformDirtyState* InDirtyState)
		{
			bool bChanged = false;
			if(const int32* NewTransformIndex = TransformLookup.Find(InComputedTransform->StorageIndex))
			{
				InComputedTransform->StorageIndex = *NewTransformIndex;
				bChanged = true;
			}
			if(const int32* NewDirtyStateIndex = DirtyStateLookup.Find(InDirtyState->StorageIndex))
			{
				InDirtyState->StorageIndex = *NewDirtyStateIndex;
				bChanged = true;
			}
			if (bChanged)
			{
				ChangedElementsSet.Add(InTransformElement);
			}
		});
	}

	if(!CurveLookup.IsEmpty())
	{
		for(FRigCurveElement* CurveElement : GetElementsPerTypeMutable<FRigCurveElement>())
		{
			if(const int32* NewIndex = CurveLookup.Find(CurveElement->StorageIndex))
			{
				CurveElement->StorageIndex = *NewIndex;
				ChangedElementsSet.Add(CurveElement);
			}
		}
	}

	return true;
}


void URigHierarchy::ForEachTransformElementStorage(
	TFunctionRef<void(FRigTransformElement*, ERigTransformType::Type, ERigTransformStorageType::Type, FRigComputedTransform*, FRigTransformDirtyState*)>
	InCallback)
{
	
	const FHierarchyElementsArray& Elements = GetElements();
	for(FRigBaseElement* Element : Elements)
	{
		if (Element->IsTypeOf(ERigElementType::TransformTypes))
		{
			if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Element))
			{
				InCallback(TransformElement, ERigTransformType::InitialLocal, ERigTransformStorageType::Pose, &TransformElement->PoseStorage.Initial.Local, &TransformElement->PoseDirtyState.Initial.Local);
				InCallback(TransformElement, ERigTransformType::InitialGlobal, ERigTransformStorageType::Pose, &TransformElement->PoseStorage.Initial.Global, &TransformElement->PoseDirtyState.Initial.Global);
				InCallback(TransformElement, ERigTransformType::CurrentLocal, ERigTransformStorageType::Pose, &TransformElement->PoseStorage.Current.Local, &TransformElement->PoseDirtyState.Current.Local);
				InCallback(TransformElement, ERigTransformType::CurrentGlobal, ERigTransformStorageType::Pose, &TransformElement->PoseStorage.Current.Global, &TransformElement->PoseDirtyState.Current.Global);

				if (Element->IsTypeOf(ERigElementType::Control))
				{
					if(FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
					{
						InCallback(ControlElement, ERigTransformType::InitialLocal, ERigTransformStorageType::Offset, &ControlElement->OffsetStorage.Initial.Local, &ControlElement->OffsetDirtyState.Initial.Local);
						InCallback(ControlElement, ERigTransformType::InitialGlobal, ERigTransformStorageType::Offset, &ControlElement->OffsetStorage.Initial.Global, &ControlElement->OffsetDirtyState.Initial.Global);
						InCallback(ControlElement, ERigTransformType::CurrentLocal, ERigTransformStorageType::Offset, &ControlElement->OffsetStorage.Current.Local, &ControlElement->OffsetDirtyState.Current.Local);
						InCallback(ControlElement, ERigTransformType::CurrentGlobal, ERigTransformStorageType::Offset, &ControlElement->OffsetStorage.Current.Global, &ControlElement->OffsetDirtyState.Current.Global);
						InCallback(ControlElement, ERigTransformType::InitialLocal, ERigTransformStorageType::Shape, &ControlElement->ShapeStorage.Initial.Local, &ControlElement->ShapeDirtyState.Initial.Local);
						InCallback(ControlElement, ERigTransformType::InitialGlobal, ERigTransformStorageType::Shape, &ControlElement->ShapeStorage.Initial.Global, &ControlElement->ShapeDirtyState.Initial.Global);
						InCallback(ControlElement, ERigTransformType::CurrentLocal, ERigTransformStorageType::Shape, &ControlElement->ShapeStorage.Current.Local, &ControlElement->ShapeDirtyState.Current.Local);
						InCallback(ControlElement, ERigTransformType::CurrentGlobal, ERigTransformStorageType::Shape, &ControlElement->ShapeStorage.Current.Global, &ControlElement->ShapeDirtyState.Current.Global);
					}
				}
			}
		}
	}
}

void URigHierarchy::ForEachTransformElementStorageStopable(
	TFunctionRef<bool(FRigTransformElement*, ERigTransformType::Type, ERigTransformStorageType::Type, FRigComputedTransform*, FRigTransformDirtyState*)> InCallback)
{

	const FHierarchyElementsArray& Elements = GetElements();
	for (FRigBaseElement* Element : Elements)
	{
		if (Element->IsTypeOf(ERigElementType::TransformTypes))
		{
			if (FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Element))
			{
				if (!InCallback(TransformElement, ERigTransformType::InitialLocal, ERigTransformStorageType::Pose, &TransformElement->PoseStorage.Initial.Local, &TransformElement->PoseDirtyState.Initial.Local)
					|| !InCallback(TransformElement, ERigTransformType::InitialGlobal, ERigTransformStorageType::Pose, &TransformElement->PoseStorage.Initial.Global, &TransformElement->PoseDirtyState.Initial.Global)
					|| !InCallback(TransformElement, ERigTransformType::CurrentLocal, ERigTransformStorageType::Pose, &TransformElement->PoseStorage.Current.Local, &TransformElement->PoseDirtyState.Current.Local)
					|| !InCallback(TransformElement, ERigTransformType::CurrentGlobal, ERigTransformStorageType::Pose, &TransformElement->PoseStorage.Current.Global, &TransformElement->PoseDirtyState.Current.Global))
				{
					break;
				}

				if (Element->IsTypeOf(ERigElementType::Control))
				{
					if (FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
					{
						if (!InCallback(ControlElement, ERigTransformType::InitialLocal, ERigTransformStorageType::Offset, &ControlElement->OffsetStorage.Initial.Local, &ControlElement->OffsetDirtyState.Initial.Local)
							|| !InCallback(ControlElement, ERigTransformType::InitialGlobal, ERigTransformStorageType::Offset, &ControlElement->OffsetStorage.Initial.Global, &ControlElement->OffsetDirtyState.Initial.Global)
							|| !InCallback(ControlElement, ERigTransformType::CurrentLocal, ERigTransformStorageType::Offset, &ControlElement->OffsetStorage.Current.Local, &ControlElement->OffsetDirtyState.Current.Local)
							|| !InCallback(ControlElement, ERigTransformType::CurrentGlobal, ERigTransformStorageType::Offset, &ControlElement->OffsetStorage.Current.Global, &ControlElement->OffsetDirtyState.Current.Global)
							|| !InCallback(ControlElement, ERigTransformType::InitialLocal, ERigTransformStorageType::Shape, &ControlElement->ShapeStorage.Initial.Local, &ControlElement->ShapeDirtyState.Initial.Local)
							|| !InCallback(ControlElement, ERigTransformType::InitialGlobal, ERigTransformStorageType::Shape, &ControlElement->ShapeStorage.Initial.Global, &ControlElement->ShapeDirtyState.Initial.Global)
							|| !InCallback(ControlElement, ERigTransformType::CurrentLocal, ERigTransformStorageType::Shape, &ControlElement->ShapeStorage.Current.Local, &ControlElement->ShapeDirtyState.Current.Local)
							|| !InCallback(ControlElement, ERigTransformType::CurrentGlobal, ERigTransformStorageType::Shape, &ControlElement->ShapeStorage.Current.Global, &ControlElement->ShapeDirtyState.Current.Global))
						{
							break;
						}
					}
				}
			}
		}
	}
}

TTuple<FRigComputedTransform*, FRigTransformDirtyState*> URigHierarchy::GetElementTransformStorage(const FRigElementKeyAndIndex& InKey,
	ERigTransformType::Type InTransformType, ERigTransformStorageType::Type InStorageType)
{
	FRigTransformElement* TransformElement = Get<FRigTransformElement>(InKey);
	if(TransformElement && TransformElement->GetKey() == InKey.Key)
	{
		FRigCurrentAndInitialTransform& Transform = TransformElement->PoseStorage;
		FRigCurrentAndInitialDirtyState& DirtyState = TransformElement->PoseDirtyState;
		if(InStorageType == ERigTransformStorageType::Offset || InStorageType == ERigTransformStorageType::Shape)
		{
			FRigControlElement* ControlElement = Cast<FRigControlElement>(TransformElement);
			if(ControlElement == nullptr)
			{
				return {nullptr, nullptr};
			}
			if(InStorageType == ERigTransformStorageType::Offset)
			{
				Transform = ControlElement->OffsetStorage;
				DirtyState = ControlElement->OffsetDirtyState;
			}
			else
			{
				Transform = ControlElement->ShapeStorage;
				DirtyState = ControlElement->ShapeDirtyState;
			}
		}
		
		switch(InTransformType)
		{
			case ERigTransformType::InitialLocal:
			{
				return {&Transform.Initial.Local, &DirtyState.Initial.Local};
			}
			case ERigTransformType::CurrentLocal:
			{
				return {&Transform.Current.Local, &DirtyState.Current.Local};
			}
			case ERigTransformType::InitialGlobal:
			{
				return {&Transform.Initial.Global, &DirtyState.Initial.Global};
			}
			case ERigTransformType::CurrentGlobal:
			{
				return {&Transform.Current.Global, &DirtyState.Current.Global};
			}
			default:
			{
				break;
			}
		}
	}
	return {nullptr, nullptr};
}

void URigHierarchy::PropagateMetadata(const FRigElementKey& InKey, const FName& InName, bool bNotify)
{
	if(const FRigBaseElement* Element = Find(InKey))
	{
		PropagateMetadata(Element, InName, bNotify);
	}
}

void URigHierarchy::PropagateMetadata(const FRigBaseElement* InElement, const FName& InName, bool bNotify)
{
#if WITH_EDITOR
	const bool bIsValidElement = InElement && RigHierarchyStorage.GetElementMetadataIndexLookup().IsValidIndex(InElement->Index);
	if (!bIsValidElement)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot propagate metadata. InElement is invalid."));
		return;
	}

	FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
	const int32 MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[InElement->Index];
	if (!ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
	{
		return;
	}

	FMetadataStorage& Storage = ElementMetadataStorage[MetadataStorageIndex];
	FRigBaseMetadata** MetadataPtrPtr = Storage.MetadataMap.Find(InName);
	if (!MetadataPtrPtr)
	{
		return;
	}

	FRigBaseMetadata* MetadataPtr = *MetadataPtrPtr;
	if(MetadataPtr == nullptr)
	{
		return;
	}

	ForEachListeningHierarchy([InElement, MetadataPtr, bNotify](const FRigHierarchyListener& Listener)
	{
		if(URigHierarchy* ListeningHierarchy = Listener.Hierarchy.Get())
		{
			if(FRigBaseElement* Element = ListeningHierarchy->Find(InElement->GetKey()))
			{
				if (FRigBaseMetadata* Metadata = ListeningHierarchy->FindOrCreateMetadataForElement(Element, MetadataPtr->GetName(), MetadataPtr->GetType(), bNotify))
				{
					Metadata->SetValueData(MetadataPtr->GetValueData(), MetadataPtr->GetValueSize());
					ListeningHierarchy->PropagateMetadata(Element, Metadata->GetName(), bNotify);
				}
			}
		}
	});
#endif
}

void URigHierarchy::CopyAllMetadataFromElement(FRigBaseElement* InTargetElement, const FRigBaseElement* InSourceElement)
{
	if (InTargetElement == nullptr || InSourceElement == nullptr)
	{
		return;
	}
	const FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
	const int32 MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[InSourceElement->Index];
	if (!ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
	{
		return;
	}
	const FMetadataStorage& SourceStorage = ElementMetadataStorage[MetadataStorageIndex];
	for (const TPair<FName, FRigBaseMetadata*>& SourceItem : SourceStorage.MetadataMap)
	{
		constexpr bool bNotify = false;
		if (FRigBaseMetadata* TargetMetadata = FindOrCreateMetadataForElement(InTargetElement, SourceItem.Key, SourceItem.Value->GetType(), bNotify))
		{
			TargetMetadata->SetValueData(SourceItem.Value->GetValueData(), SourceItem.Value->GetValueSize());
		}
	}
}

TMap<FRigElementKey, URigHierarchy::FMetadataStorage> URigHierarchy::CopyMetadata() const
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Metadata);
	const FHierarchyElementsArray& Elements = GetElements();
	const FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();

	TMap<FRigElementKey, FMetadataStorage> ElementMetadataToSave;
	for (const FRigBaseElement* Element: Elements)
	{
		const int32 MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[Element->Index];
		if (ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
		{
			const FMetadataStorage& SourceStorage = ElementMetadataStorage[MetadataStorageIndex];
			FMetadataStorage& TargetStorage = ElementMetadataToSave.FindOrAdd(Element->Key);
			for (const TPair<FName, FRigBaseMetadata*>& Pair : SourceStorage.MetadataMap)
			{
				FRigBaseMetadata* NewValue = FRigBaseMetadata::MakeMetadata(Pair.Key, Pair.Value->GetType());
				Pair.Value->GetValueProperty()->CopyCompleteValue(NewValue->GetValueData(), Pair.Value->GetValueData());
				TargetStorage.MetadataMap.Add(Pair.Key, NewValue);
			}
		}
	}
	return ElementMetadataToSave;
}

bool URigHierarchy::SetMetadata(const TMap<FRigElementKey, URigHierarchy::FMetadataStorage>& InMetadata)
{
	bool bResult = true;
	{
		TGuardValue<FRigHierarchyMetadataChangedDelegate> MetadataChangedDelegateGuard(MetadataChangedDelegate, FRigHierarchyMetadataChangedDelegate());
		RemoveAllMetadata();
	
		for (const TPair<FRigElementKey, FMetadataStorage>& Entry: InMetadata)
		{
			if (FRigBaseElement* Element = Find(Entry.Key))
			{
				for (const TTuple<FName, FRigBaseMetadata*>& MetadataElement : Entry.Value.MetadataMap)
				{
					if (FRigBaseMetadata* TargetMetadata = FindOrCreateMetadataForElement(Element, MetadataElement.Key, MetadataElement.Value->Type, false))
					{
						TargetMetadata->GetValueProperty()->CopyCompleteValue(TargetMetadata->GetValueData(), MetadataElement.Value->GetValueData());
					}
				}
			}
			else
			{
				bResult = false;
			}
		}
	}

	OnMetadataChanged(FRigElementKey(ERigElementType::All), NAME_None);

	return bResult;
}

void URigHierarchy::OnMetadataChanged(const FRigElementKey& InKey, const FName& InName)
{
	IncrementMetadataVersion();

	if (!bSuspendMetadataNotifications)
	{
		if(MetadataChangedDelegate.IsBound())
		{
			MetadataChangedDelegate.Broadcast(InKey, InName);
		}
	}
}

void URigHierarchy::OnMetadataTagChanged(const FRigElementKey& InKey, const FName& InTag, bool bAdded)
{
	IncrementMetadataTagVersion();

	if (!bSuspendMetadataNotifications)
	{
		if(MetadataTagChangedDelegate.IsBound())
		{
			MetadataTagChangedDelegate.Broadcast(InKey, InTag, bAdded);
		}
	}
}

FRigBaseMetadata* URigHierarchy::FindOrCreateMetadataForElement(FRigBaseElement* InElement, const FName& InName, ERigMetadataType InType, bool bInNotify)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Metadata);
	const bool bIsValidElement = InElement && RigHierarchyStorage.GetElementMetadataIndexLookup().IsValidIndex(InElement->Index);
	if (!bIsValidElement)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot find or create metadata. InElement is invalid."));
		return nullptr;
	}

	FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();

	int32& MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[InElement->Index];
	if (!ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
	{
		MetadataStorageIndex = ElementMetadataStorage.Add(FMetadataStorage());
	}

	FMetadataStorage& Storage = ElementMetadataStorage[MetadataStorageIndex];

	// If repeatedly accessing the same element, store it here for faster access to avoid map lookups.
	if (Storage.LastAccessMetadata && Storage.LastAccessName == InName && Storage.LastAccessMetadata->GetType() == InType)
	{
		return Storage.LastAccessMetadata;
	}

	FRigBaseMetadata* Metadata;
	if (FRigBaseMetadata** MetadataPtrPtr = Storage.MetadataMap.Find(InName))
	{
		if ((*MetadataPtrPtr)->GetType() == InType)
		{
			Metadata = *MetadataPtrPtr;
		}
		else
		{
			// The type changed, replace the existing metadata with a new one of the correct type.
			FRigBaseMetadata::DestroyMetadata(MetadataPtrPtr);
			Metadata = *MetadataPtrPtr = FRigBaseMetadata::MakeMetadata(InName, InType);
			
			if (bInNotify)
			{
				OnMetadataChanged(InElement->Key, InName);
			}
		}
	}
	else
	{
		// No metadata with that name existed on the element, create one from scratch.
		Metadata = FRigBaseMetadata::MakeMetadata(InName, InType);
		Storage.MetadataMap.Add(InName, Metadata);

		if (bInNotify)
		{
			OnMetadataChanged(InElement->Key, InName);
		}
	}
	
	Storage.LastAccessName = InName;
	Storage.LastAccessMetadata = Metadata;
	return Metadata;
}


FRigBaseMetadata* URigHierarchy::FindMetadataForElement(const FRigBaseElement* InElement, const FName& InName, ERigMetadataType InType)
{
	const bool bIsValidElement = InElement && RigHierarchyStorage.GetElementMetadataIndexLookup().IsValidIndex(InElement->Index);
	if (!bIsValidElement)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot find metadata. InElement is invalid."));
		return nullptr;
	}

	FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
	const int32 MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[InElement->Index];

	if (!ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
	{
		return nullptr;
	}

	FMetadataStorage& Storage = ElementMetadataStorage[MetadataStorageIndex];
	if (InName == Storage.LastAccessName && (InType == ERigMetadataType::Invalid || (Storage.LastAccessMetadata && Storage.LastAccessMetadata->GetType() == InType)))
	{
		return Storage.LastAccessMetadata;
	}
	
	FRigBaseMetadata** MetadataPtrPtr = Storage.MetadataMap.Find(InName);
	if (!MetadataPtrPtr)
	{
		Storage.LastAccessName = NAME_None;
		Storage.LastAccessMetadata = nullptr;
		return nullptr;
	}

	if (InType != ERigMetadataType::Invalid && (*MetadataPtrPtr)->GetType() != InType)
	{
		Storage.LastAccessName = NAME_None;
		Storage.LastAccessMetadata = nullptr;
		return nullptr;
	}

	Storage.LastAccessName = InName;
	Storage.LastAccessMetadata = *MetadataPtrPtr;

	return *MetadataPtrPtr;
}

const FRigBaseMetadata* URigHierarchy::FindMetadataForElement(const FRigBaseElement* InElement, const FName& InName, ERigMetadataType InType) const
{
	return const_cast<URigHierarchy*>(this)->FindMetadataForElement(InElement, InName, InType);
}

bool URigHierarchy::HasMetadata(const FRigBaseElement* InElement) const
{
	const bool bIsValidElement = InElement && RigHierarchyStorage.GetElementMetadataIndexLookup().IsValidIndex(InElement->Index);
	if (!bIsValidElement)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot test for metadata. InElement is invalid."));
		return false;
	}

	const FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
	const int32 MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[InElement->Index];
	return ElementMetadataStorage.IsValidIndex(MetadataStorageIndex) && !ElementMetadataStorage[MetadataStorageIndex].MetadataMap.IsEmpty();
}

bool URigHierarchy::RemoveMetadataForElement(FRigBaseElement* InElement, const FName& InName)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Metadata);
	const bool bIsValidElement = InElement && RigHierarchyStorage.GetElementMetadataIndexLookup().IsValidIndex(InElement->Index);
	if (!bIsValidElement)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot remove metadata. InElement is invalid."));
		return false;
	}

	FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
	int32& MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[InElement->Index];
	if (!ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
	{
		return false;
	}

	FMetadataStorage& Storage = ElementMetadataStorage[MetadataStorageIndex];
	FRigBaseMetadata** MetadataPtrPtr = Storage.MetadataMap.Find(InName);
	if (!MetadataPtrPtr)
	{
		return false;
	}

	FRigBaseMetadata::DestroyMetadata(MetadataPtrPtr);
	Storage.MetadataMap.Remove(InName);

	// If the storage is now empty, remove the element's storage, so we're not lugging it around
	// unnecessarily. Add the storage slot to the freelist so that the next element to add a new
	// metadata storage can just recycle that.
	if (Storage.MetadataMap.IsEmpty())
	{
		ElementMetadataStorage.Deallocate(MetadataStorageIndex, nullptr);
		MetadataStorageIndex = INDEX_NONE;
	}
	else if (Storage.LastAccessName == InName)
	{
		Storage.LastAccessMetadata = nullptr;
	}

	if(ElementBeingDestroyed != InElement)
	{
		OnMetadataChanged(InElement->Key, InName);
	}
	return true;
}


bool URigHierarchy::RemoveAllMetadataForElement(FRigBaseElement* InElement)
{
	const bool bIsValidElement = InElement && RigHierarchyStorage.GetElementMetadataIndexLookup().IsValidIndex(InElement->Index);
	if (!bIsValidElement)
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot remove all metadata. InElement is invalid."));
		return false;
	}

	FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
	int32& MetadataStorageIndex = RigHierarchyStorage.GetElementMetadataIndexLookup()[InElement->Index];

	if (!ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
	{
		return false;
	}

	FMetadataStorage& Storage = ElementMetadataStorage[MetadataStorageIndex];
	TArray<FName> Names;
	Storage.MetadataMap.GetKeys(Names);

	// Clear the storage for the next user.
	Storage.Reset();

	ElementMetadataStorage.Deallocate(MetadataStorageIndex, nullptr);
	MetadataStorageIndex = INDEX_NONE;

	if(ElementBeingDestroyed != InElement)
	{
		for (FName Name: Names)
		{
			OnMetadataChanged(InElement->Key, Name);
		}
	}
	
	return true; 
}

bool URigHierarchy::RemoveAllMetadata()
{
	bool bSuccess = true;

	{
		TGuardValue<FRigHierarchyMetadataChangedDelegate> MetadataChangedDelegateGuard(MetadataChangedDelegate, FRigHierarchyMetadataChangedDelegate());
		ForEach([this, &bSuccess](FRigBaseElement* Element)
		{
			bSuccess &= RemoveAllMetadataForElement(Element);
			return true;
		});
	}

	OnMetadataChanged(FRigElementKey(ERigElementType::All), NAME_None);
	
	return bSuccess;
}

void URigHierarchy::EnsureCacheValidityImpl()
{
	LLM_SCOPE_BYTAG(ControlRig);
	if(!bEnableCacheValidityCheck)
	{
		return;
	}
	TGuardValue<bool> Guard(bEnableCacheValidityCheck, false);

	static const TArray<FString>& TransformTypeStrings = GetTransformTypeStrings();

	// make sure that elements which are marked as dirty don't have fully cached children
	ForEach<FRigTransformElement>([this](FRigTransformElement* TransformElement)
    {
		FRigHierarchyStorage& HierarchyStorage = GetRigHierarchyStorage();
		for(int32 TransformTypeIndex = 0; TransformTypeIndex < (int32) ERigTransformType::NumTransformTypes; TransformTypeIndex++)
		{
			const ERigTransformType::Type GlobalType = (ERigTransformType::Type)TransformTypeIndex;
			const ERigTransformType::Type LocalType = ERigTransformType::SwapLocalAndGlobal(GlobalType);
			const FString& TransformTypeString = TransformTypeStrings[TransformTypeIndex];

			if(ERigTransformType::IsLocal(GlobalType))
			{
				continue;
			}

			if(!TransformElement->GetDirtyState().IsDirty(HierarchyStorage, GlobalType))
			{
				continue;
			}

			for(const FRigTransformElement::FElementToDirty& ElementToDirty : TransformElement->ElementsToDirty)
			{
				if(FRigMultiParentElement* MultiParentElementToDirty = Cast<FRigMultiParentElement>(ElementToDirty.Element))
				{
                    if(FRigControlElement* ControlElementToDirty = Cast<FRigControlElement>(ElementToDirty.Element))
                    {
                        if(ControlElementToDirty->GetOffsetDirtyState().IsDirty(HierarchyStorage, GlobalType))
                        {
                            checkf(ControlElementToDirty->GetDirtyState().IsDirty(HierarchyStorage, GlobalType) ||
                                    ControlElementToDirty->GetDirtyState().IsDirty(HierarchyStorage, LocalType),
                                    TEXT("Control '%s' %s Offset Cache is dirty, but the Pose is not."),
									*ControlElementToDirty->GetKey().ToString(),
									*TransformTypeString);
						}

                        if(ControlElementToDirty->GetDirtyState().IsDirty(HierarchyStorage, GlobalType))
                        {
                            checkf(ControlElementToDirty->GetShapeDirtyState().IsDirty(HierarchyStorage, GlobalType) ||
                                    ControlElementToDirty->GetShapeDirtyState().IsDirty(HierarchyStorage, LocalType),
                                    TEXT("Control '%s' %s Pose Cache is dirty, but the Shape is not."),
									*ControlElementToDirty->GetKey().ToString(),
									*TransformTypeString);
						}
                    }
                    else
                    {
                        checkf(MultiParentElementToDirty->GetDirtyState().IsDirty(HierarchyStorage, GlobalType) ||
                                MultiParentElementToDirty->GetDirtyState().IsDirty(HierarchyStorage, LocalType),
                                TEXT("MultiParent '%s' %s Parent Cache is dirty, but the Pose is not."),
								*MultiParentElementToDirty->GetKey().ToString(),
								*TransformTypeString);
                    }
				}
				else
				{
					checkf(ElementToDirty.Element->GetDirtyState().IsDirty(HierarchyStorage, GlobalType) ||
						ElementToDirty.Element->GetDirtyState().IsDirty(HierarchyStorage, LocalType),
						TEXT("SingleParent '%s' %s Pose is not dirty in Local or Global"),
						*ElementToDirty.Element->GetKey().ToString(),
						*TransformTypeString);
				}
			}
		}
		
        return true;
    });

	// store our own pose in a transient hierarchy used for cache validation
	if(HierarchyForCacheValidation == nullptr)
	{
		HierarchyForCacheValidation = NewObject<URigHierarchy>(this, NAME_None, RF_Transient);
		HierarchyForCacheValidation->bEnableCacheValidityCheck = false;
	}

	if(!HierarchyForCacheValidation->GetRigHierarchyTopology().IsEqualTo(GetRigHierarchyTopology()))
	{
		// For HierarchyForCacheValidation we have to do FULL copies
		constexpr bool bFullCopy = true;
		HierarchyForCacheValidation->CopyHierarchy(this, bFullCopy);
	}
	else
	{
		HierarchyForCacheValidation->CopyStorageFrom(this);
	}

	// traverse the copied hierarchy and compare cached vs computed values
	HierarchyForCacheValidation->Traverse([HierarchyForCacheValidation = HierarchyForCacheValidation](FRigBaseElement* Element, bool& bContinue)
	{
		bContinue = true;

		FRigHierarchyStorage& HierarchyStorage = HierarchyForCacheValidation->GetRigHierarchyStorage();
		if(FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
		{
			for(int32 TransformTypeIndex = 0; TransformTypeIndex < (int32) ERigTransformType::NumTransformTypes; TransformTypeIndex++)
			{
				const ERigTransformType::Type TransformType = (ERigTransformType::Type)TransformTypeIndex;
				const ERigTransformType::Type OpposedType = ERigTransformType::SwapLocalAndGlobal(TransformType);
				const FString& TransformTypeString = TransformTypeStrings[TransformTypeIndex];

				if(!ControlElement->GetOffsetDirtyState().IsDirty(HierarchyStorage, TransformType) && !ControlElement->GetOffsetDirtyState().IsDirty(HierarchyStorage, OpposedType))
				{
					const FTransform CachedTransform = HierarchyForCacheValidation->GetControlOffsetTransform(ControlElement, TransformType);
					HierarchyForCacheValidation->MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Offset, TransformType);
					const FTransform ComputedTransform = HierarchyForCacheValidation->GetControlOffsetTransform(ControlElement, TransformType);
					checkf(FRigComputedTransform::Equals(CachedTransform, ComputedTransform),
						TEXT("Element '%s' Offset %s Cached vs Computed doesn't match. ('%s' <-> '%s')"),
						*Element->GetName(),
						*TransformTypeString,
						*CachedTransform.ToString(),
						*ComputedTransform.ToString());
				}
			}
		}

		if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Element))
		{
			for(int32 TransformTypeIndex = 0; TransformTypeIndex < (int32) ERigTransformType::NumTransformTypes; TransformTypeIndex++)
			{
				const ERigTransformType::Type TransformType = (ERigTransformType::Type)TransformTypeIndex;
				const ERigTransformType::Type OpposedType = ERigTransformType::SwapLocalAndGlobal(TransformType);
				const FString& TransformTypeString = TransformTypeStrings[TransformTypeIndex];

				if(!TransformElement->GetDirtyState().IsDirty(HierarchyStorage, TransformType) && !TransformElement->GetDirtyState().IsDirty(HierarchyStorage, OpposedType))
				{
					const FTransform CachedTransform = HierarchyForCacheValidation->GetTransform(TransformElement, TransformType);
					HierarchyForCacheValidation->MarkElementTransformDirty(HierarchyStorage, TransformElement, ERigTransformStorageType::Pose, TransformType);
					const FTransform ComputedTransform = HierarchyForCacheValidation->GetTransform(TransformElement, TransformType);
					checkf(FRigComputedTransform::Equals(CachedTransform, ComputedTransform),
						TEXT("Element '%s' Pose %s Cached vs Computed doesn't match. ('%s' <-> '%s')"),
						*Element->GetName(),
						*TransformTypeString,
						*CachedTransform.ToString(), *ComputedTransform.ToString());
				}
			}
		}

		if(FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
		{
			for(int32 TransformTypeIndex = 0; TransformTypeIndex < (int32) ERigTransformType::NumTransformTypes; TransformTypeIndex++)
			{
				const ERigTransformType::Type TransformType = (ERigTransformType::Type)TransformTypeIndex;
				const ERigTransformType::Type OpposedType = ERigTransformType::SwapLocalAndGlobal(TransformType);
				const FString& TransformTypeString = TransformTypeStrings[TransformTypeIndex];

				if(!ControlElement->GetShapeDirtyState().IsDirty(HierarchyStorage, TransformType) && !ControlElement->GetShapeDirtyState().IsDirty(HierarchyStorage, OpposedType))
				{
					const FTransform CachedTransform = HierarchyForCacheValidation->GetControlShapeTransform(ControlElement, TransformType);
					MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, TransformType);
					const FTransform ComputedTransform = HierarchyForCacheValidation->GetControlShapeTransform(ControlElement, TransformType);
					checkf(FRigComputedTransform::Equals(CachedTransform, ComputedTransform),
						TEXT("Element '%s' Shape %s Cached vs Computed doesn't match. ('%s' <-> '%s')"),
						*Element->GetName(),
						*TransformTypeString,
						*CachedTransform.ToString(), *ComputedTransform.ToString());
				}
			}
		}
	});
}

FName URigHierarchy::GetUniqueName(const FName& InName, TFunction<bool(const FName&)> IsNameAvailablePredicate)
{
	static constexpr int32 InitialSuffix = 3; // offset since FName uses 0 as the indicator that there's no number suffix, plus we want to start with index 2.

	const int32 ExistingSuffix = InName.GetNumber();
	int32 NameSuffix = ExistingSuffix < InitialSuffix ? InitialSuffix : ExistingSuffix + 1;
	FName Name = InName;
	bool bIsFirstSuffix = true;

	while (!IsNameAvailablePredicate(Name))
	{
		if(bIsFirstSuffix)
		{
			Name = FName(Name, NameSuffix);
			bIsFirstSuffix = false;
		}
		else
		{
			Name.SetNumber(NameSuffix);
		}
		NameSuffix++;
	}
	return Name;
}

void URigHierarchy::UpdateVisibilityOnProxyControls()
{
	URigHierarchy* HierarchyForSelection = HierarchyForSelectionPtr.Get();
	if(HierarchyForSelection == nullptr)
	{
		HierarchyForSelection = this;
	}

	const UWorld* World = GetWorld();
	if (!World || World->IsPreviewWorld())
	{
		return;
	}

	const TArray<FRigControlElement*>& Controls = GetControlElements();
	constexpr bool bForceVisibility = true;
	
	// hide proxies based on selection if there's nothing selected
	if (HierarchyForSelection->OrderedSelection.IsEmpty())
	{
		constexpr bool bNotVisible = false;
		for (FRigBaseElement* Element: Controls)
		{
			if (FRigControlElement* Control = Cast<FRigControlElement>(Element))
			{
				const FControlSettingsTopology& Topology = GetControlSettingsTopology(Control);
				FControlSettingsData& Data = GetControlSettingsData(Control);

				if (Topology.AnimationType == ERigControlAnimationType::ProxyControl &&
					Data.ShapeSettings.ShapeVisibility == ERigControlVisibility::BasedOnSelection)
				{
					if (Data.ShapeSettings.SetVisible(Topology, bNotVisible, bForceVisibility))
					{
						Notify(ERigHierarchyNotification::ControlVisibilityChanged, Control);
					}
				}
			}
		}
		return;
	}

	// otherwise, create a local map of visible things, starting with the selection
	TSet<FRigHierarchyKey> VisibleElements(HierarchyForSelection->OrderedSelection);

	const FHierarchyElementsArray& Elements = GetElements();

	// if the control is visible - we should consider the
	// driven controls visible as well - so that other proxies
	// assigned to the same driven control also show up
	TSet<FRigControlElement*> ProxiesBasedOnSelection;
	for (FRigBaseElement* Element: Controls)
	{
		if (FRigControlElement* Control = Cast<FRigControlElement>(Element))
		{
			const FControlSettingsTopology& Topology = GetControlSettingsTopology(Control);
			const FControlSettingsData& Data = GetControlSettingsData(Control);

			if (Topology.AnimationType == ERigControlAnimationType::ProxyControl)
			{
				if (Data.ShapeSettings.ShapeVisibility == ERigControlVisibility::BasedOnSelection)
				{
					ProxiesBasedOnSelection.Add(Control);
				}

				if (VisibleElements.Contains(Control->GetKey()))
				{
					for (const FRigElementKey& DrivenControlKey : Data.DrivenControls)
					{
						VisibleElements.Add(DrivenControlKey);
					}
				}
			}
		}
	}

	for (FRigControlElement* Proxy : ProxiesBasedOnSelection)
	{
		const TArray<FRigElementKey>& ProxyDrivenControls = GetControlSettingsData(Proxy).DrivenControls;

		// a proxy control should be visible if itself or a driven control is selected / visible
		bool bVisible = VisibleElements.Contains(Proxy->GetKey());
		if (!bVisible)
		{
			if (ProxyDrivenControls.FindByPredicate([VisibleElements](const FRigElementKey& AffectedControl) -> bool
				{
					return VisibleElements.Contains(AffectedControl);
				}) != nullptr)
			{
				bVisible = true;
			}
		}

		if(bVisible)
		{
			VisibleElements.Add(Proxy->GetKey());
		}

		if(GetControlSettingsData(Proxy).ShapeSettings.SetVisible(GetControlSettingsTopology(Proxy), bVisible, bForceVisibility))
		{
			Notify(ERigHierarchyNotification::ControlVisibilityChanged, Proxy);
		}
	}
}

const TArray<FString>& URigHierarchy::GetTransformTypeStrings()
{
	static TArray<FString> TransformTypeStrings;
	if(TransformTypeStrings.IsEmpty())
	{
		for(int32 TransformTypeIndex = 0; TransformTypeIndex < (int32) ERigTransformType::NumTransformTypes; TransformTypeIndex++)
		{
			TransformTypeStrings.Add(StaticEnum<ERigTransformType::Type>()->GetDisplayNameTextByValue((int64)TransformTypeIndex).ToString());
		}
	}
	return TransformTypeStrings;
}

void URigHierarchy::PushTransformToStack(const FRigElementKey& InKey, ERigTransformStackEntryType InEntryType,
                                         ERigTransformType::Type InTransformType, const FTransform& InOldTransform, const FTransform& InNewTransform,
                                         bool bAffectChildren, bool bModify)
{
#if WITH_EDITOR

	if(GIsTransacting)
	{
		return;
	}

	static const FText TransformPoseTitle = NSLOCTEXT("RigHierarchy", "Set Pose Transform", "Set Pose Transform");
	static const FText ControlOffsetTitle = NSLOCTEXT("RigHierarchy", "Set Control Offset", "Set Control Offset");
	static const FText ControlShapeTitle = NSLOCTEXT("RigHierarchy", "Set Control Shape", "Set Control Shape");
	static const FText CurveValueTitle = NSLOCTEXT("RigHierarchy", "Set Curve Value", "Set Curve Value");
	
	FText Title;
	switch(InEntryType)
	{
		case ERigTransformStackEntryType::TransformPose:
		{
			Title = TransformPoseTitle;
			break;
		}
		case ERigTransformStackEntryType::ControlOffset:
		{
			Title = TransformPoseTitle;
			break;
		}
		case ERigTransformStackEntryType::ControlShape:
		{
			Title = TransformPoseTitle;
			break;
		}
		case ERigTransformStackEntryType::CurveValue:
		{
			Title = TransformPoseTitle;
			break;
		}
	}

	TGuardValue<bool> TransactingGuard(bTransactingForTransformChange, true);

	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bModify)
	{
		TransactionPtr = MakeShareable(new FScopedTransaction(Title));
	}

	if(bIsInteracting)
	{
		// look for an entry this interaction already pushed for the same element and transform, and fold the
		// new value into it - a slider drag or a gizmo move writes the same element hundreds of times and has
		// to end up as a single undo step. the search has to walk back rather than only test the top of the
		// stack, because an interaction in construction mode alternates between the current and the initial
		// transform of one element, so the matching entry is rarely the last one.
		const int32 MergeFloor = FMath::Clamp(TransformStackIndexAtInteractionStart, 0, TransformUndoStack.Num());

		int32 EntryToMergeInto = INDEX_NONE;
		for(int32 EntryIndex = TransformUndoStack.Num() - 1; EntryIndex >= MergeFloor; EntryIndex--)
		{
			const FRigTransformStackEntry& Entry = TransformUndoStack[EntryIndex];
			if(Entry.Key == InKey &&
				Entry.EntryType == InEntryType &&
				Entry.TransformType == InTransformType &&
				Entry.bAffectChildren == bAffectChildren)
			{
				EntryToMergeInto = EntryIndex;
				break;
			}
		}

		if(EntryToMergeInto != INDEX_NONE)
		{
			const FTransform OldTransform = TransformUndoStack[EntryToMergeInto].OldTransform;
			TransformUndoStack[EntryToMergeInto] =
				FRigTransformStackEntry(InKey, InEntryType, InTransformType, OldTransform, InNewTransform, bAffectChildren);
		}
		else
		{
			Modify();

			TransformUndoStack.Add(
				FRigTransformStackEntry(InKey, InEntryType, InTransformType, InOldTransform, InNewTransform, bAffectChildren));
			TransformStackIndex = TransformUndoStack.Num();
		}

		TransformRedoStack.Reset();
		return;
	}

	if(bModify)
	{
		Modify();
	}

	TArray<FString> Callstack;
	if(IsTracingChanges() && (CVarControlRigHierarchyTraceCallstack->GetInt() != 0))
	{
		FString JoinedCallStack;
		RigHierarchyCaptureCallStack(JoinedCallStack, 1);
		JoinedCallStack.ReplaceInline(TEXT("\r"), TEXT(""));

		FString Left, Right;
		do
		{
			if(!JoinedCallStack.Split(TEXT("\n"), &Left, &Right))
			{
				Left = JoinedCallStack;
				Right.Empty();
			}

			Left.TrimStartAndEndInline();
			if(Left.StartsWith(TEXT("0x")))
			{
				Left.Split(TEXT(" "), nullptr, &Left);
			}
			Callstack.Add(Left);
			JoinedCallStack = Right;
		}
		while(!JoinedCallStack.IsEmpty());
	}

	TransformUndoStack.Add(
		FRigTransformStackEntry(InKey, InEntryType, InTransformType, InOldTransform, InNewTransform, bAffectChildren, Callstack));
	TransformStackIndex = TransformUndoStack.Num();

	TransformRedoStack.Reset();
	
#endif
}

void URigHierarchy::PushCurveToStack(const FRigElementKey& InKey, float InOldCurveValue, float InNewCurveValue, bool bInOldIsCurveValueSet, bool bInNewIsCurveValueSet, bool bModify)
{
#if WITH_EDITOR

	FTransform OldTransform = FTransform::Identity;
	FTransform NewTransform = FTransform::Identity;

	OldTransform.SetTranslation(FVector(InOldCurveValue, bInOldIsCurveValueSet ? 1.f : 0.f, 0.f));
	NewTransform.SetTranslation(FVector(InNewCurveValue, bInNewIsCurveValueSet ? 1.f : 0.f, 0.f));

	PushTransformToStack(InKey, ERigTransformStackEntryType::CurveValue, ERigTransformType::CurrentLocal, OldTransform, NewTransform, false, bModify);

#endif
}

bool URigHierarchy::ApplyTransformFromStack(const FRigTransformStackEntry& InEntry, bool bUndo)
{
#if WITH_EDITOR

	bool bApplyInitialForCurrent = false;
	FRigBaseElement* Element = Find(InEntry.Key);
	if(Element == nullptr)
	{
		// this might be a transient control which had been removed.
		if(InEntry.Key.Type == ERigElementType::Control)
		{
			const FRigElementKey TargetKey = UControlRig::GetElementKeyFromTransientControl(InEntry.Key);
			Element = Find(TargetKey);
			bApplyInitialForCurrent = Element != nullptr;
		}

		if(Element == nullptr)
		{
			return false;
		}
	}

	const FTransform& Transform = bUndo ? InEntry.OldTransform : InEntry.NewTransform;
	
	switch(InEntry.EntryType)
	{
		case ERigTransformStackEntryType::TransformPose:
		{
			SetTransform(Cast<FRigTransformElement>(Element), Transform, InEntry.TransformType, InEntry.bAffectChildren, false);

			if(ERigTransformType::IsCurrent(InEntry.TransformType) && bApplyInitialForCurrent)
			{
				SetTransform(Cast<FRigTransformElement>(Element), Transform, ERigTransformType::MakeInitial(InEntry.TransformType), InEntry.bAffectChildren, false);
			}
			break;
		}
		case ERigTransformStackEntryType::ControlOffset:
		{
			SetControlOffsetTransform(Cast<FRigControlElement>(Element), Transform, InEntry.TransformType, InEntry.bAffectChildren, false); 
			break;
		}
		case ERigTransformStackEntryType::ControlShape:
		{
			SetControlShapeTransform(Cast<FRigControlElement>(Element), Transform, InEntry.TransformType, false); 
			break;
		}
		case ERigTransformStackEntryType::CurveValue:
		{
			const float CurveValue = Transform.GetTranslation().X;
			SetCurveValue(Cast<FRigCurveElement>(Element), CurveValue, false);
			break;
		}
	}

	return true;
#else
	return false;
#endif
}

void URigHierarchy::ComputeAllTransforms()
{
	const FHierarchyElementsArray& Elements = GetElements();
	for(int32 ElementIndex = 0; ElementIndex < Elements.Num(); ElementIndex++)
	{
		for(int32 TransformTypeIndex = 0; TransformTypeIndex < (int32) ERigTransformType::NumTransformTypes; TransformTypeIndex++)
		{
			const ERigTransformType::Type TransformType = (ERigTransformType::Type)TransformTypeIndex; 
			if(FRigControlElement* ControlElement = Get<FRigControlElement>(ElementIndex))
			{
				GetControlOffsetTransform(ControlElement, TransformType);
			}
			if(FRigTransformElement* TransformElement = Get<FRigTransformElement>(ElementIndex))
			{
				GetTransform(TransformElement, TransformType);
			}
			if(FRigControlElement* ControlElement = Get<FRigControlElement>(ElementIndex))
			{
				GetControlShapeTransform(ControlElement, TransformType);
			}
		}
	}
}

#if WITH_EDITOR
void URigHierarchy::NotifyPostUndoSelectionChanges()
{
	for (const FRigHierarchyKey& PreviouslySelectedKey : SelectedKeysBeforeUndo)
	{
		FRigBaseElement* Element = Find<FRigBaseElement>(PreviouslySelectedKey.GetElement());
		if (!Element) // Was element removed by the transaction?
		{
			continue;
		}

		if (!IsElementSelected(Element))
		{
			Notify(ERigHierarchyNotification::ElementDeselected, FRigNotificationSubject(Element));
		}
	}

	for (const FRigBaseElement* Element : GetSelectedElements(ERigElementType::All))
	{
		if (!SelectedKeysBeforeUndo.Contains(Element->Key))
		{
			Notify(ERigHierarchyNotification::ElementSelected, FRigNotificationSubject(Element));
		}
	}

	SelectedKeysBeforeUndo.Reset();
}

FString URigHierarchy::GetMessageFromDependencyChain(const FRigHierarchyDependencyChain& InDependencyChain) const
{
	TArray<FString> Messages;

	for (const TPair<FRigHierarchyRecord,FRigHierarchyRecord>& DependencyPair : InDependencyChain)
	{
		auto GetLabelForRecord = [this](const FRigHierarchyRecord& InRecord) -> FString
		{
			FString Label;
				
			switch (InRecord.Type)
			{
				case FRigHierarchyRecord::EType_RigElement:
				case FRigHierarchyRecord::EType_Metadata:
				{
					Label = GetKey(InRecord.Index).ToString();
					if (InRecord.IsMetadata())
					{
						Label += FString::Printf(TEXT(" Metadata(%s)"), *InRecord.Name.ToString());
					}
					return Label;
				}
				case FRigHierarchyRecord::EType_Variable:
				case FRigHierarchyRecord::EType_Instruction:
				{
					if (InRecord.IsVariable())
					{
						Label = TEXT("Variable");
					}
					else
					{
						Label = TEXT("Node");
					}

					UControlRig* ControlRig = Cast<UControlRig>(GetOuter());
					if (!ControlRig)
					{
						break;
					}

					UModularRig* ModularRig = Cast<UModularRig>(ControlRig);

					const URigVM* VM = nullptr;
					if (InRecord.Name.IsNone() || !ModularRig)
					{
						VM = ControlRig->GetVM();
					}
					else
					{
						const FRigModuleInstance* RigModule = ModularRig->FindModule(InRecord.Name);
						if (!RigModule)
						{
							break;
						}
						UControlRig* ModuleRig = RigModule->GetRig();
						if (!ModuleRig)
						{
							break;
						}
						VM = ModuleRig->GetVM();
					}

					check(VM);

					if (InRecord.IsVariable())
					{
						const TArray<FRigVMExternalVariableDef>& ExternalVariableDefs = VM->GetExternalVariableDefs();
						if (ExternalVariableDefs.IsValidIndex(InRecord.Index))
						{
							Label += FString::Printf(TEXT("(%s)"), *ExternalVariableDefs[InRecord.Index].GetName().ToString());
						}
					}
					else
					{
						if (!VM->GetByteCode().GetInstructions().IsValidIndex(InRecord.Index))
						{
							break;
						}

						const FRigVMInstruction Instruction = VM->GetByteCode().GetInstructions()[InRecord.Index];
						if (Instruction.OpCode != ERigVMOpCode::Execute)
						{
							break;
						}

						URigVMNode* Node = Cast<URigVMNode>(VM->GetByteCode().GetSubjectForInstruction(InRecord.Index));
						if (Node == nullptr)
						{
							break;
						}

						Label += FString::Printf(TEXT("(Instruction %03d, %s)"), InRecord.Index, *Node->GetNodeTitle());
					}

					break;
				}
				default:
				{
					Label = TEXT("Unknown");
					break;
				}
			}

			return Label;
		};

		const FString TargetLabel = GetLabelForRecord(DependencyPair.Value);
		const FString SourceLabel = GetLabelForRecord(DependencyPair.Key);
		Messages.Add(FString::Printf(TEXT("'%s' depends on '%s'."), *TargetLabel, *SourceLabel));
	}

	return FString::Join(Messages, TEXT("\n"));
}
#endif

bool URigHierarchy::IsAnimatable(const FRigElementKey& InKey) const
{
	if(const FRigControlElement* ControlElement = Find<FRigControlElement>(InKey))
	{
		return IsAnimatable(ControlElement);
	}
	return false;
}

bool URigHierarchy::IsAnimatable(const FRigControlElement* InControlElement) const
{
	if(InControlElement)
	{
		const FControlSettingsTopology& ControlSettings = GetControlSettingsTopology(InControlElement);
		if(!ControlSettings.IsAnimatable())
		{
			return false;
		}

		// animation channels are dependent on the control they are under.
		if(InControlElement->IsAnimationChannel())
		{
			if(const FRigControlElement* ParentControlElement = Cast<FRigControlElement>(GetFirstParent(InControlElement)))
			{
				return IsAnimatable(ParentControlElement);
			}
		}
		
		return true;
	}
	return false;
}

bool URigHierarchy::ShouldBeGrouped(const FRigElementKey& InKey) const
{
	if(const FRigControlElement* ControlElement = Find<FRigControlElement>(InKey))
	{
		return ShouldBeGrouped(ControlElement);
	}
	return false;
}

bool URigHierarchy::ShouldBeGrouped(const FRigControlElement* InControlElement) const
{
	if(InControlElement)
	{
		const FControlSettingsTopology& ControlSettings = GetControlSettingsTopology(InControlElement);
		if(!ControlSettings.ShouldBeGrouped())
		{
			return false;
		}

		if(!GetChildren(InControlElement).IsEmpty())
		{
			return false;
		}

		if(const FRigControlElement* ParentControlElement = Cast<FRigControlElement>(GetFirstParent(InControlElement)))
		{
			const FControlSettingsTopology& ParentControlSettings = GetControlSettingsTopology(ParentControlElement);
			return ParentControlSettings.AnimationType == ERigControlAnimationType::AnimationControl;
		}
	}
	return false;
}

FTransform URigHierarchy::GetWorldTransformForReference(const FRigVMExecuteContext* InContext, const FRigElementKey& InKey, bool bInitial)
{
	if(const USceneComponent* OuterSceneComponent = GetTypedOuter<USceneComponent>())
	{
		return OuterSceneComponent->GetComponentToWorld().Inverse();
	}
	return FTransform::Identity;
}

FTransform URigHierarchy::ComputeLocalControlValue(const FRigControlElement* ControlElement,
	const FTransform& InGlobalTransform, ERigTransformType::Type InTransformType) const
{
	check(ERigTransformType::IsGlobal(InTransformType));

	const FTransform OffsetTransform =
		GetControlOffsetTransform(ControlElement, ERigTransformType::MakeLocal(InTransformType));

	FRigElementParentConstraints ParentConstraints = GetRigElementParentConstraints(ControlElement);
	FTransform Result = InverseSolveParentConstraints(
		InGlobalTransform,
		ParentConstraints,
		InTransformType,
		OffsetTransform);

	return Result;
}

FTransform URigHierarchy::SolveParentConstraints(
	FRigElementParentConstraints& InConstraints,
	const ERigTransformType::Type InTransformType,
	const FTransform& InLocalOffsetTransform,
	bool bApplyLocalOffsetTransform,
	const FTransform& InLocalPoseTransform,
	bool bApplyLocalPoseTransform) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	FTransform Result = FTransform::Identity;
	const bool bInitial = IsInitial(InTransformType);

	// collect all of the weights
	FConstraintIndex FirstConstraint;
	FConstraintIndex SecondConstraint;
	FConstraintIndex NumConstraintsAffecting(0);
	FRigElementWeight TotalWeight(0.f);
	ComputeParentConstraintIndices(InConstraints, InTransformType, FirstConstraint, SecondConstraint, NumConstraintsAffecting, TotalWeight);

	// performance improvement for case of a single parent
	if(NumConstraintsAffecting.Location == 1 &&
		NumConstraintsAffecting.Rotation == 1 &&
		NumConstraintsAffecting.Scale == 1 &&
		FirstConstraint.Location == FirstConstraint.Rotation &&
		FirstConstraint.Location == FirstConstraint.Scale)
	{
		return LazilyComputeParentConstraint(InConstraints, FirstConstraint.Location, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);
	}

	if(NumConstraintsAffecting.Location == 0 ||
		NumConstraintsAffecting.Rotation == 0 ||
		NumConstraintsAffecting.Scale == 0)
	{
		if(bApplyLocalOffsetTransform)
		{
			Result = InLocalOffsetTransform;
		}
		
		if(bApplyLocalPoseTransform)
		{
			Result = InLocalPoseTransform * Result;
		}

		if(NumConstraintsAffecting.Location == 0 &&
			NumConstraintsAffecting.Rotation == 0 &&
			NumConstraintsAffecting.Scale == 0)
		{
			Result.NormalizeRotation();
			return Result;
		}
	}

	if(NumConstraintsAffecting.Location == 1)
	{
		check(FirstConstraint.Location != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraint = InConstraints[FirstConstraint.Location];
		const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
		const FTransform Transform = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Location, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);

		check(Weight.AffectsLocation());
		Result.SetLocation(Transform.GetLocation());
	}
	else if(NumConstraintsAffecting.Location == 2)
	{
		check(FirstConstraint.Location != INDEX_NONE);
		check(SecondConstraint.Location != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraintA = InConstraints[FirstConstraint.Location];
		const FRigElementParentConstraintRef& ParentConstraintB = InConstraints[SecondConstraint.Location];

		const FRigElementWeight& WeightA = ParentConstraintA.GetWeight(bInitial); 
		const FRigElementWeight& WeightB = ParentConstraintB.GetWeight(bInitial);
		check(WeightA.AffectsLocation());
		check(WeightB.AffectsLocation());
		const float Weight = GetWeightForLerp(WeightA.Location, WeightB.Location);

		const FTransform TransformA = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Location, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);
		const FTransform TransformB = LazilyComputeParentConstraint(InConstraints, SecondConstraint.Location, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);

		const FVector ParentLocationA = TransformA.GetLocation();
		const FVector ParentLocationB = TransformB.GetLocation();
		Result.SetLocation(FMath::Lerp<FVector>(ParentLocationA, ParentLocationB, Weight));
	}
	else if(NumConstraintsAffecting.Location > 2)
	{
		check(TotalWeight.Location > SMALL_NUMBER);
		
		FVector Location = FVector::ZeroVector;
		
		for(int32 ConstraintIndex = 0; ConstraintIndex < InConstraints.Num(); ConstraintIndex++)
		{
			const FRigElementParentConstraintRef& ParentConstraint = InConstraints[ConstraintIndex];
			const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
			if(!Weight.AffectsLocation())
			{
				continue;
			}

			const FTransform Transform = LazilyComputeParentConstraint(InConstraints, ConstraintIndex, InTransformType,
				InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);

			IntegrateParentConstraintVector(Location, Transform, Weight.Location / TotalWeight.Location, true);
		}

		Result.SetLocation(Location);
	}

	if(NumConstraintsAffecting.Rotation == 1)
	{
		check(FirstConstraint.Rotation != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraint = InConstraints[FirstConstraint.Rotation];
		const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
		const FTransform Transform = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Rotation, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);
		check(Weight.AffectsRotation());
		Result.SetRotation(Transform.GetRotation());
	}
	else if(NumConstraintsAffecting.Rotation == 2)
	{
		check(FirstConstraint.Rotation != INDEX_NONE);
		check(SecondConstraint.Rotation != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraintA = InConstraints[FirstConstraint.Rotation];
		const FRigElementParentConstraintRef& ParentConstraintB = InConstraints[SecondConstraint.Rotation];

		const FRigElementWeight& WeightA = ParentConstraintA.GetWeight(bInitial); 
		const FRigElementWeight& WeightB = ParentConstraintB.GetWeight(bInitial);
		check(WeightA.AffectsRotation());
		check(WeightB.AffectsRotation());
		const float Weight = GetWeightForLerp(WeightA.Rotation, WeightB.Rotation);

		const FTransform TransformA = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Rotation, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);
		const FTransform TransformB = LazilyComputeParentConstraint(InConstraints, SecondConstraint.Rotation, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);

		const FQuat ParentRotationA = TransformA.GetRotation();
		const FQuat ParentRotationB = TransformB.GetRotation();
		Result.SetRotation(FQuat::Slerp(ParentRotationA, ParentRotationB, Weight));
	}
	else if(NumConstraintsAffecting.Rotation > 2)
	{
		check(TotalWeight.Rotation > SMALL_NUMBER);
		
		int NumMixedRotations = 0;
		FQuat FirstRotation = FQuat::Identity;
		FQuat MixedRotation = FQuat(0.f, 0.f, 0.f, 0.f);

		for(int32 ConstraintIndex = 0; ConstraintIndex < InConstraints.Num(); ConstraintIndex++)
		{
			const FRigElementParentConstraintRef& ParentConstraint = InConstraints[ConstraintIndex];
			const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
			if(!Weight.AffectsRotation())
			{
				continue;
			}

			const FTransform Transform = LazilyComputeParentConstraint(InConstraints, ConstraintIndex, InTransformType,
				InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);

			IntegrateParentConstraintQuat(
				NumMixedRotations,
				FirstRotation,
				MixedRotation,
				Transform,
				Weight.Rotation / TotalWeight.Rotation);
		}

		Result.SetRotation(MixedRotation.GetNormalized());
	}

	if(NumConstraintsAffecting.Scale == 1)
	{
		check(FirstConstraint.Scale != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraint = InConstraints[FirstConstraint.Scale];
		const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
		
		const FTransform Transform = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Scale, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);

		check(Weight.AffectsScale());
		Result.SetScale3D(Transform.GetScale3D());
	}
	else if(NumConstraintsAffecting.Scale == 2)
	{
		check(FirstConstraint.Scale != INDEX_NONE);
		check(SecondConstraint.Scale != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraintA = InConstraints[FirstConstraint.Scale];
		const FRigElementParentConstraintRef& ParentConstraintB = InConstraints[SecondConstraint.Scale];

		const FRigElementWeight& WeightA = ParentConstraintA.GetWeight(bInitial); 
		const FRigElementWeight& WeightB = ParentConstraintB.GetWeight(bInitial);
		check(WeightA.AffectsScale());
		check(WeightB.AffectsScale());
		const float Weight = GetWeightForLerp(WeightA.Scale, WeightB.Scale);

		const FTransform TransformA = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Scale, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);
		const FTransform TransformB = LazilyComputeParentConstraint(InConstraints, SecondConstraint.Scale, InTransformType,
			InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);

		const FVector ParentScaleA = TransformA.GetScale3D();
		const FVector ParentScaleB = TransformB.GetScale3D();
		Result.SetScale3D(FMath::Lerp<FVector>(ParentScaleA, ParentScaleB, Weight));
	}
	else if(NumConstraintsAffecting.Scale > 2)
	{
		check(TotalWeight.Scale > SMALL_NUMBER);
		
		FVector Scale = FVector::ZeroVector;
		
		for(int32 ConstraintIndex = 0; ConstraintIndex < InConstraints.Num(); ConstraintIndex++)
		{
			const FRigElementParentConstraintRef& ParentConstraint = InConstraints[ConstraintIndex];
			const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
			if(!Weight.AffectsScale())
			{
				continue;
			}

			const FTransform Transform = LazilyComputeParentConstraint(InConstraints, ConstraintIndex, InTransformType,
				InLocalOffsetTransform, bApplyLocalOffsetTransform, InLocalPoseTransform, bApplyLocalPoseTransform);

			IntegrateParentConstraintVector(Scale, Transform, Weight.Scale / TotalWeight.Scale, false);
		}

		Result.SetScale3D(Scale);
	}

	Result.NormalizeRotation();
	return Result;
}

FTransform URigHierarchy::InverseSolveParentConstraints(
	const FTransform& InGlobalTransform,
	FRigElementParentConstraints& InConstraints,
	const ERigTransformType::Type InTransformType,
	const FTransform& InLocalOffsetTransform) const
{
	LLM_SCOPE_BYTAG(ControlRig);

	FTransform Result = FTransform::Identity;

	// this function is doing roughly the following 
	// ResultLocalTransform = InGlobalTransform.GetRelative(ParentGlobal)
	// InTransformType is only used to determine Initial vs Current
	const bool bInitial = IsInitial(InTransformType);
	check(ERigTransformType::IsGlobal(InTransformType));

	// collect all of the weights
	FConstraintIndex FirstConstraint;
	FConstraintIndex SecondConstraint;
	FConstraintIndex NumConstraintsAffecting(0);
	FRigElementWeight TotalWeight(0.f);
	ComputeParentConstraintIndices(InConstraints, InTransformType, FirstConstraint, SecondConstraint, NumConstraintsAffecting, TotalWeight);

	// performance improvement for case of a single parent
	if(NumConstraintsAffecting.Location == 1 &&
		NumConstraintsAffecting.Rotation == 1 &&
		NumConstraintsAffecting.Scale == 1 &&
		FirstConstraint.Location == FirstConstraint.Rotation &&
		FirstConstraint.Location == FirstConstraint.Scale)
	{
		const FTransform Transform = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Location, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);

		return InGlobalTransform.GetRelativeTransform(Transform);
	}

	if(NumConstraintsAffecting.Location == 0 ||
		NumConstraintsAffecting.Rotation == 0 ||
		NumConstraintsAffecting.Scale == 0)
	{
		Result = InGlobalTransform.GetRelativeTransform(InLocalOffsetTransform);
		
		if(NumConstraintsAffecting.Location == 0 &&
			NumConstraintsAffecting.Rotation == 0 &&
			NumConstraintsAffecting.Scale == 0)
		{
			Result.NormalizeRotation();
			return Result;
		}
	}

	if(NumConstraintsAffecting.Location == 1)
	{
		check(FirstConstraint.Location != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraint = InConstraints[FirstConstraint.Location];
		const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
		const FTransform Transform = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Location, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);

		check(Weight.AffectsLocation());
		Result.SetLocation(InGlobalTransform.GetRelativeTransform(Transform).GetLocation());
	}
	else if(NumConstraintsAffecting.Location == 2)
	{
		check(FirstConstraint.Location != INDEX_NONE);
		check(SecondConstraint.Location != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraintA = InConstraints[FirstConstraint.Location];
		const FRigElementParentConstraintRef& ParentConstraintB = InConstraints[SecondConstraint.Location];

		const FRigElementWeight& WeightA = ParentConstraintA.GetWeight(bInitial); 
		const FRigElementWeight& WeightB = ParentConstraintB.GetWeight(bInitial);
		check(WeightA.AffectsLocation());
		check(WeightB.AffectsLocation());
		const float Weight = GetWeightForLerp(WeightA.Location, WeightB.Location);

		const FTransform TransformA = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Location, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);
		const FTransform TransformB = LazilyComputeParentConstraint(InConstraints, SecondConstraint.Location, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);

		const FTransform MixedTransform = FControlRigMathLibrary::LerpTransform(TransformA, TransformB, Weight);
		Result.SetLocation(InGlobalTransform.GetRelativeTransform(MixedTransform).GetLocation());
	}
	else if(NumConstraintsAffecting.Location > 2)
	{
		check(TotalWeight.Location > SMALL_NUMBER);
		
		FVector Location = FVector::ZeroVector;
		int NumMixedRotations = 0;
		FQuat FirstRotation = FQuat::Identity;
		FQuat MixedRotation = FQuat(0.f, 0.f, 0.f, 0.f);
		FVector Scale = FVector::ZeroVector;

		for(int32 ConstraintIndex = 0; ConstraintIndex < InConstraints.Num(); ConstraintIndex++)
		{
			const FRigElementParentConstraintRef& ParentConstraint = InConstraints[ConstraintIndex];
			const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
			if(!Weight.AffectsLocation())
			{
				continue;
			}

			const FTransform Transform = LazilyComputeParentConstraint(InConstraints, ConstraintIndex, InTransformType,
				InLocalOffsetTransform, true, FTransform::Identity, false);

			const float NormalizedWeight = Weight.Location / TotalWeight.Location;
			IntegrateParentConstraintVector(Location, Transform, NormalizedWeight, true);
			IntegrateParentConstraintQuat(NumMixedRotations, FirstRotation, MixedRotation, Transform, NormalizedWeight);
			IntegrateParentConstraintVector(Scale, Transform, NormalizedWeight, false);
		}

		FTransform ParentTransform(MixedRotation.GetNormalized(), Location, Scale);
		Result.SetLocation(InGlobalTransform.GetRelativeTransform(ParentTransform).GetLocation());
	}

	if(NumConstraintsAffecting.Rotation == 1)
	{
		check(FirstConstraint.Rotation != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraint = InConstraints[FirstConstraint.Rotation];
		const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
		const FTransform Transform = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Rotation, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);
		check(Weight.AffectsRotation());
		Result.SetRotation(InGlobalTransform.GetRelativeTransform(Transform).GetRotation());
	}
	else if(NumConstraintsAffecting.Rotation == 2)
	{
		check(FirstConstraint.Rotation != INDEX_NONE);
		check(SecondConstraint.Rotation != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraintA = InConstraints[FirstConstraint.Rotation];
		const FRigElementParentConstraintRef& ParentConstraintB = InConstraints[SecondConstraint.Rotation];

		const FRigElementWeight& WeightA = ParentConstraintA.GetWeight(bInitial); 
		const FRigElementWeight& WeightB = ParentConstraintB.GetWeight(bInitial);
		check(WeightA.AffectsRotation());
		check(WeightB.AffectsRotation());
		const float Weight = GetWeightForLerp(WeightA.Rotation, WeightB.Rotation);

		const FTransform TransformA = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Rotation, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);
		const FTransform TransformB = LazilyComputeParentConstraint(InConstraints, SecondConstraint.Rotation, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);

		const FTransform MixedTransform = FControlRigMathLibrary::LerpTransform(TransformA, TransformB, Weight);
		Result.SetRotation(InGlobalTransform.GetRelativeTransform(MixedTransform).GetRotation());
	}
	else if(NumConstraintsAffecting.Rotation > 2)
	{
		check(TotalWeight.Rotation > SMALL_NUMBER);
		
		FVector Location = FVector::ZeroVector;
		int NumMixedRotations = 0;
		FQuat FirstRotation = FQuat::Identity;
		FQuat MixedRotation = FQuat(0.f, 0.f, 0.f, 0.f);
		FVector Scale = FVector::ZeroVector;

		for(int32 ConstraintIndex = 0; ConstraintIndex < InConstraints.Num(); ConstraintIndex++)
		{
			const FRigElementParentConstraintRef& ParentConstraint = InConstraints[ConstraintIndex];
			const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
			if(!Weight.AffectsRotation())
			{
				continue;
			}

			const FTransform Transform = LazilyComputeParentConstraint(InConstraints, ConstraintIndex, InTransformType,
				InLocalOffsetTransform, true, FTransform::Identity, false);

			const float NormalizedWeight = Weight.Rotation / TotalWeight.Rotation;
			IntegrateParentConstraintVector(Location, Transform, NormalizedWeight, true);
			IntegrateParentConstraintQuat(NumMixedRotations, FirstRotation, MixedRotation, Transform, NormalizedWeight);
			IntegrateParentConstraintVector(Scale, Transform, NormalizedWeight, false);
		}

		FTransform ParentTransform(MixedRotation.GetNormalized(), Location, Scale);
		Result.SetRotation(InGlobalTransform.GetRelativeTransform(ParentTransform).GetRotation());
	}

	if(NumConstraintsAffecting.Scale == 1)
	{
		check(FirstConstraint.Scale != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraint = InConstraints[FirstConstraint.Scale];
		const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
		
		const FTransform Transform = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Scale, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);

		check(Weight.AffectsScale());
		Result.SetScale3D(InGlobalTransform.GetRelativeTransform(Transform).GetScale3D());
	}
	else if(NumConstraintsAffecting.Scale == 2)
	{
		check(FirstConstraint.Scale != INDEX_NONE);
		check(SecondConstraint.Scale != INDEX_NONE);

		const FRigElementParentConstraintRef& ParentConstraintA = InConstraints[FirstConstraint.Scale];
		const FRigElementParentConstraintRef& ParentConstraintB = InConstraints[SecondConstraint.Scale];

		const FRigElementWeight& WeightA = ParentConstraintA.GetWeight(bInitial); 
		const FRigElementWeight& WeightB = ParentConstraintB.GetWeight(bInitial);
		check(WeightA.AffectsScale());
		check(WeightB.AffectsScale());
		const float Weight = GetWeightForLerp(WeightA.Scale, WeightB.Scale);

		const FTransform TransformA = LazilyComputeParentConstraint(InConstraints, FirstConstraint.Scale, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);
		const FTransform TransformB = LazilyComputeParentConstraint(InConstraints, SecondConstraint.Scale, InTransformType,
			InLocalOffsetTransform, true, FTransform::Identity, false);

		const FTransform MixedTransform = FControlRigMathLibrary::LerpTransform(TransformA, TransformB, Weight);
		Result.SetScale3D(InGlobalTransform.GetRelativeTransform(MixedTransform).GetScale3D());
	}
	else if(NumConstraintsAffecting.Scale > 2)
	{
		check(TotalWeight.Scale > SMALL_NUMBER);
		
		FVector Location = FVector::ZeroVector;
		int NumMixedRotations = 0;
		FQuat FirstRotation = FQuat::Identity;
		FQuat MixedRotation = FQuat(0.f, 0.f, 0.f, 0.f);
		FVector Scale = FVector::ZeroVector;
		
		for(int32 ConstraintIndex = 0; ConstraintIndex < InConstraints.Num(); ConstraintIndex++)
		{
			const FRigElementParentConstraintRef& ParentConstraint = InConstraints[ConstraintIndex];
			const FRigElementWeight& Weight = ParentConstraint.GetWeight(bInitial);
			if(!Weight.AffectsScale())
			{
				continue;
			}

			const FTransform Transform = LazilyComputeParentConstraint(InConstraints, ConstraintIndex, InTransformType,
				InLocalOffsetTransform, true, FTransform::Identity, false);

			const float NormalizedWeight = Weight.Scale / TotalWeight.Scale;
			IntegrateParentConstraintVector(Location, Transform, NormalizedWeight, true);
			IntegrateParentConstraintQuat(NumMixedRotations, FirstRotation, MixedRotation, Transform, NormalizedWeight);
			IntegrateParentConstraintVector(Scale, Transform, NormalizedWeight, false);
		}

		FTransform ParentTransform(MixedRotation.GetNormalized(), Location, Scale);
		Result.SetScale3D(InGlobalTransform.GetRelativeTransform(ParentTransform).GetScale3D());
	}

	Result.NormalizeRotation();
	return Result;
}

FTransform URigHierarchy::LazilyComputeParentConstraint(
	FRigElementParentConstraints& InConstraints,
	int32 InIndex,
	const ERigTransformType::Type InTransformType,
	const FTransform& InLocalOffsetTransform,
	bool bApplyLocalOffsetTransform,
	const FTransform& InLocalPoseTransform,
	bool bApplyLocalPoseTransform) const
{
	LLM_SCOPE_BYTAG(ControlRig);
	FRigElementParentConstraintRef Constraint = InConstraints[InIndex];
	if(Constraint.IsCacheDirty())
	{
		FTransform Transform = GetTransform(Constraint.GetParent(), InTransformType);
		if(bApplyLocalOffsetTransform)
		{
			Transform = InLocalOffsetTransform * Transform;
		}
		if(bApplyLocalPoseTransform)
		{
			Transform = InLocalPoseTransform * Transform;
		}

		Transform.NormalizeRotation();
		Constraint.UpdateCache(Transform);
	}
	return Constraint.GetCache();
}

void URigHierarchy::ComputeParentConstraintIndices(
	FRigElementParentConstraints& InConstraints,
	ERigTransformType::Type InTransformType,
	FConstraintIndex& OutFirstConstraint,
	FConstraintIndex& OutSecondConstraint,
	FConstraintIndex& OutNumConstraintsAffecting,
	FRigElementWeight& OutTotalWeight)
{
	const bool bInitial = IsInitial(InTransformType);
	
	// find all of the weights affecting this output
	for(int32 ConstraintIndex = 0; ConstraintIndex < InConstraints.Num(); ConstraintIndex++)
	{
		// LazilyComputeParentConstraint bakes InLocalOffsetTransform into the cached value, making
		// the cache context-dependent. SolveParentConstraints and InverseSolveParentConstraints call
		// it with different InLocalOffsetTransform values, so the cache cannot be shared between them.
		// Invalidate on every ComputeParentConstraintIndices entry to ensure LazilyComputeParentConstraint
		// always recomputes with the current caller's context.
		InConstraints[ConstraintIndex].SetCacheDirty(true);
		const FRigElementWeight& Weight = InConstraints[ConstraintIndex].GetWeight(bInitial);
		if(Weight.AffectsLocation())
		{
			OutNumConstraintsAffecting.Location++;
			OutTotalWeight.Location += Weight.Location;

			if(OutFirstConstraint.Location == INDEX_NONE)
			{
				OutFirstConstraint.Location = ConstraintIndex;
			}
			else if(OutSecondConstraint.Location == INDEX_NONE)
			{
				OutSecondConstraint.Location = ConstraintIndex;
			}
		}
		if(Weight.AffectsRotation())
		{
			OutNumConstraintsAffecting.Rotation++;
			OutTotalWeight.Rotation += Weight.Rotation;

			if(OutFirstConstraint.Rotation == INDEX_NONE)
			{
				OutFirstConstraint.Rotation = ConstraintIndex;
			}
			else if(OutSecondConstraint.Rotation == INDEX_NONE)
			{
				OutSecondConstraint.Rotation = ConstraintIndex;
			}
		}
		if(Weight.AffectsScale())
		{
			OutNumConstraintsAffecting.Scale++;
			OutTotalWeight.Scale += Weight.Scale;

			if(OutFirstConstraint.Scale == INDEX_NONE)
			{
				OutFirstConstraint.Scale = ConstraintIndex;
			}
			else if(OutSecondConstraint.Scale == INDEX_NONE)
			{
				OutSecondConstraint.Scale = ConstraintIndex;
			}
		}
	}
}
void URigHierarchy::IntegrateParentConstraintVector(
	FVector& OutVector,
	const FTransform& InTransform,
	float InWeight,
	bool bIsLocation)
{
	if(bIsLocation)
	{
		OutVector += InTransform.GetLocation() * InWeight;
	}
	else
	{
		OutVector += InTransform.GetScale3D() * InWeight;
	}
}

void URigHierarchy::IntegrateParentConstraintQuat(
	int32& OutNumMixedRotations,
	FQuat& OutFirstRotation,
	FQuat& OutMixedRotation,
	const FTransform& InTransform,
	float InWeight)
{
	LLM_SCOPE_BYTAG(ControlRig);
	FQuat ParentRotation = InTransform.GetRotation().GetNormalized();

	if(OutNumMixedRotations == 0)
	{
		OutFirstRotation = ParentRotation; 
	}
	else if ((ParentRotation | OutFirstRotation) <= 0.f)
	{
		InWeight = -InWeight;
	}

	OutMixedRotation.X += InWeight * ParentRotation.X;
	OutMixedRotation.Y += InWeight * ParentRotation.Y;
	OutMixedRotation.Z += InWeight * ParentRotation.Z;
	OutMixedRotation.W += InWeight * ParentRotation.W;
	OutNumMixedRotations++;
}

#if WITH_EDITOR
TArray<FString> URigHierarchy::ControlSettingsToPythonCommands(const FRigControlSettings& Settings, const FString& NameSettings)
{
	const UEnum* ControlTypeEnum = StaticEnum<ERigControlType>();
	const int32 ControlTypeIndex = ControlTypeEnum->GetIndexByValue(static_cast<int64>(Settings.ControlType));

	// Python doesn't export a Hidden enum entry, so the struct call leaves a Hidden control type out and the script imports it as text
	const bool bIsControlTypeHiddenFromPython = ControlTypeIndex != INDEX_NONE &&
		ControlTypeEnum->HasMetaData(TEXT("Hidden"), ControlTypeIndex);

	FRigControlSettings WrittenSettings = Settings;
	if (bIsControlTypeHiddenFromPython)
	{
		WrittenSettings.ControlType = FRigControlSettings().ControlType;
	}

	const ERigControlType SourceControlType = Settings.ControlType;
	const auto WriteControlValue = [SourceControlType](
		const UScriptStruct* InStruct,
		const void* InValue)
	{
		if (InStruct != FRigControlValue::StaticStruct())
		{
			return TOptional<FString>();
		}

		const FRigControlValue* ControlValue = static_cast<const FRigControlValue*>(InValue);
		return TOptional<FString>(ControlValue->ToPythonString(SourceControlType));
	};

	const FString SettingsString = RigVMPythonUtils::StructValueToPythonString(
		FRigControlSettings::StaticStruct(),
		&WrittenSettings,
		WriteControlValue);

	TArray<FString> Commands = {FString::Printf(TEXT("%s = %s"), *NameSettings, *SettingsString)};

	if (bIsControlTypeHiddenFromPython)
	{
		const FString ControlTypeText = FString::Printf(TEXT("(%s=%s)"),
			GET_MEMBER_NAME_STRING_CHECKED(FRigControlSettings, ControlType),
			*ControlTypeEnum->GetNameStringByIndex(ControlTypeIndex));

		Commands.Add(FString::Printf(TEXT("%s.import_text(%s)"),
			*NameSettings,
			*RigVMPythonUtils::StringToPythonString(ControlTypeText)));
	}

	return Commands;
}

TArray<FString> URigHierarchy::ControlDataToPythonCommands(const FControlSettingsData& InData, const FString& InNameData)
{
	const FString DataString = RigVMPythonUtils::StructValueToPythonString(
		FControlSettingsData::StaticStruct(),
		&InData);

	return {FString::Printf(TEXT("%s = %s"), *InNameData, *DataString)};
}

TArray<FString> URigHierarchy::ConnectorSettingsToPythonCommands(const FRigConnectorSettings& Settings, const FString& NameSettings)
{
	const FString SettingsString = RigVMPythonUtils::StructValueToPythonString(
		FRigConnectorSettings::StaticStruct(),
		&Settings);

	return {FString::Printf(TEXT("%s = %s"), *NameSettings, *SettingsString)};
}

namespace UE::ControlRig::Private
{
	/** Returns the FName of InEditorAsset sanitized as a RigVM name, or an empty string for a null asset. */
	static FString MakePythonLogPageTitle(const UObject* InEditorAsset)
	{
		if (!InEditorAsset)
		{
			return FString();
		}

		FString PageTitle = InEditorAsset->GetFName().ToString();
		RigVMStringUtils::SanitizeName(PageTitle, true, false, URigVMSchema::GetMaxNameLength());
		return PageTitle;
	}
}

FString URigHierarchy::GetAssetPythonLogPageTitle() const
{
	const UObject* EditorAsset = GetTypedOuter<UBlueprint>();
	if (!EditorAsset)
	{
		if (URigVMRuntimeAsset* RuntimeAsset = GetTypedOuter<URigVMRuntimeAsset>())
		{
			EditorAsset = RuntimeAsset->GetEditorAsset();
		}
	}

	return UE::ControlRig::Private::MakePythonLogPageTitle(EditorAsset);
}

FString URigHierarchy::GetPythonLogPageTitle() const
{
	const FString AssetPageTitle = GetAssetPythonLogPageTitle();
	if (!AssetPageTitle.IsEmpty())
	{
		return AssetPageTitle;
	}

	const UControlRig* Rig = Cast<UControlRig>(GetOuter());
	return Rig ? UE::ControlRig::Private::MakePythonLogPageTitle(Rig->GetAssetReference().GetEditorAsset()) : FString();
}

#endif

FRigElementKey URigHierarchy::PatchElementKeyInLookup(const FRigElementKey& InKey, const TMap<FRigHierarchyModulePath, FName>* InModulePathToName) const
{
	if(!InKey.IsValid())
	{
		return InKey;
	}
	if(const int32* Index = GetElementIndexLookup().Find(InKey))
	{
		return Get(*Index)->GetKey();
	}
	
	const FString NameString = InKey.Name.ToString();
	if(!NameString.Contains(FRigHierarchyModulePath::NamespaceSeparator_Deprecated))
	{
		return InKey;
	}

	const TMap<FRigHierarchyModulePath, FName>* ModulePathToName = InModulePathToName;
	if(ModulePathToName == nullptr)
	{
		const UModularRig* ModularRig = Cast<UModularRig>(GetOuter());
		if(ModularRig == nullptr)
		{
			return InKey;
		}
		ModulePathToName = &ModularRig->GetModularRigModel().PreviousModulePaths;
	}
	
	const FRigElementKey PatchedKey = InKey.ConvertToModuleNameFormat(ModulePathToName);
	if(PatchedKey == InKey)
	{
		return InKey;
	}

	if(const int32* PatchedIndex = GetElementIndexLookup().Find(PatchedKey))
	{
		DeprecatedKeyLookup.Add(InKey, *PatchedIndex);
	}

	return PatchedKey;
}

void URigHierarchy::PatchElementMetadata(const TMap<FRigHierarchyModulePath, FName>& InModulePathToName)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Metadata);
	bool bPerformedChange = false;

	FRigHierarchyStorage::FMetadataStorage& ElementMetadataStorage = RigHierarchyStorage.GetElementMetadataStorage();
	for(int32 Index = 0; Index < ElementMetadataStorage.Num(); Index++)
	{
		FMetadataStorage& MetadataStorage = ElementMetadataStorage[Index];
		if(MetadataStorage.MetadataMap.IsEmpty())
		{
			continue;
		}

		bool bContainsNamespace = false;
		for(const TPair<FName, FRigBaseMetadata*>& Pair : MetadataStorage.MetadataMap)
		{
			if(FRigHierarchyModulePath(Pair.Key).UsesNameSpaceFormat())
			{
				bContainsNamespace = true;
				break;
			}
		}
		
		if(bContainsNamespace)
		{
			TMap<FName, FRigBaseMetadata*> OldMetadataMap;
			Swap(OldMetadataMap, MetadataStorage.MetadataMap);

			for(const TPair<FName, FRigBaseMetadata*>& Pair : OldMetadataMap)
			{
				FRigHierarchyModulePath ModulePath(Pair.Key);
				if(ModulePath.ConvertToModuleNameFormatInline(&InModulePathToName))
				{
					MetadataStorage.MetadataMap.Add(*ModulePath.GetPath(), Pair.Value);
					bPerformedChange = true;
					continue;
				}
				MetadataStorage.MetadataMap.Add(Pair.Key, Pair.Value);
			}
		}

		for(const TPair<FName, FRigBaseMetadata*>& Pair : MetadataStorage.MetadataMap)
		{
			if(Pair.Key == ModuleMetadataName && Pair.Value->GetType() == ERigMetadataType::Name)
			{
				FRigNameMetadata* NameMetadata = static_cast<FRigNameMetadata*>(Pair.Value);
				const FName OldValueName = NameMetadata->GetValue();
				if(const FName* ModuleName = InModulePathToName.Find((OldValueName.ToString())))
				{
					NameMetadata->SetValue(*ModuleName);
					bPerformedChange = true;
				}
			}
			else if(Pair.Value->GetType() == ERigMetadataType::RigElementKey)
			{
				FRigElementKeyMetadata* KeyMetadata = static_cast<FRigElementKeyMetadata*>(Pair.Value);
				FRigElementKey ValueKey = KeyMetadata->GetValue();
				if(ValueKey.ConvertToModuleNameFormatInline(&InModulePathToName))
				{
					KeyMetadata->SetValue(ValueKey);
					bPerformedChange = true;
				}
			}
			else if(Pair.Value->GetType() == ERigMetadataType::RigElementKeyArray)
			{
				FRigElementKeyArrayMetadata* KeyArrayMetadata = static_cast<FRigElementKeyArrayMetadata*>(Pair.Value);
				TArray<FRigElementKey> ValueKeys = KeyArrayMetadata->GetValue();
				for(FRigElementKey& ValueKey : ValueKeys)
				{
					if(ValueKey.ConvertToModuleNameFormatInline(&InModulePathToName))
					{
						bPerformedChange = true;
					}
				}
				KeyArrayMetadata->SetValue(ValueKeys);
			}
		}
	}

	if(bPerformedChange)
	{
		IncrementMetadataVersion();
	}
}

void URigHierarchy::PatchModularRigComponentKeys(const TMap<FRigHierarchyModulePath, FName>& InModulePathToName)
{
	const FHierarchyElementsArray& Elements = GetElements();

	TMap<FRigHierarchyKey,FRigHierarchyKey> PatchedKeys;
	for(FRigBaseElement* Element : Elements)
	{
		FRigElementKey PatchedKey = Element->GetKey();
		if(PatchedKey.ConvertToModuleNameFormatInline(&InModulePathToName))
		{
			PatchedKeys.Add(Element->GetKey(), PatchedKey);
			continue;
		}

		// resolve the element key in reverse
		const FRigHierarchyModulePath ModulePath = Element->GetName();
		if(ModulePath.UsesModuleNameFormat())
		{
			FString ModuleName,ElementName;
			if(ModulePath.Split(&ModuleName, &ElementName))
			{
				if(const FRigHierarchyModulePath* OldModulePath = InModulePathToName.FindKey(*ModuleName))
				{
					const FString PathBasedName = JoinNameSpace_Deprecated(OldModulePath->GetPath(), ElementName);
					PatchedKeys.Add(FRigElementKey(*PathBasedName, Element->GetType()), Element->GetKey());
				}
			}
		}
	}

	bool bNeedsTopologyWrite = false;
	for (const FInstancedStruct& InstancedStruct : GetElementComponents())
	{
		if (!InstancedStruct.IsValid()) { continue; }
		const FRigBaseComponent* Component = InstancedStruct.GetPtr<FRigBaseComponent>();
		if (PatchElementKeyInLookup(Component->GetElementKey(), &InModulePathToName) != Component->GetElementKey())
		{
			bNeedsTopologyWrite = true;
			break;
		}
	}

	if (!bNeedsTopologyWrite)
	{
		return;
	}

	// Topology mutation: COW under lock + bump version so cached topology hashes invalidate.
	FRigHierarchyMutationGuard MutationGuard(this, FRigHierarchyMutationGuard::EBumpFlags::Topology);

	FRigHierarchyStorage::FComponentsStorage& ElementComponents = GetElementComponents();

	for(FInstancedStruct& InstancedStruct : ElementComponents)
	{
		if(!InstancedStruct.IsValid())
		{
			continue;
		}

		FRigBaseComponent* Component = InstancedStruct.GetMutablePtr<FRigBaseComponent>();
		const FRigElementKey PatchedKey = PatchElementKeyInLookup(Component->GetElementKey(), &InModulePathToName);
		if(PatchedKey != Component->GetElementKey())
		{
			Modify();

			const FRigComponentKey OldKey = Component->Key;
			Component->Key.ElementKey = PatchedKey;
			const FRigComponentKey& NewKey = Component->Key;
			PatchedKeys.Add(OldKey, NewKey);
			TMap<FRigComponentKey, int32>& ComponentIndexLookup = GetComponentIndexLookup();
			ComponentIndexLookup.Remove(OldKey);
			ComponentIndexLookup.Add(NewKey, Component->IndexInHierarchy);
		}
	}

	for(FInstancedStruct& InstancedStruct : ElementComponents)
	{
		if(!InstancedStruct.IsValid())
		{
			continue;
		}

		FRigBaseComponent* Component = InstancedStruct.GetMutablePtr<FRigBaseComponent>();
		for(const TPair<FRigHierarchyKey,FRigHierarchyKey>& Pair : PatchedKeys)
		{
			Component->OnRigHierarchyKeyChanged(Pair.Key, Pair.Value);
		}
	}
}

void URigHierarchy::PatchZeroWeightAnimationChannels()
{
	ForEach([this](FRigBaseElement* Element)
	{
		if (FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
		{
			TArray<FRigElementParentConstraintData>& ParentConstraintsData = GetRigElementParentConstraintsData(ControlElement);
			if (ControlElement->IsAnimationChannel() && !ParentConstraintsData.IsEmpty())
			{
				FRigElementParentConstraintData& FirstParentConstraint = ParentConstraintsData[0];
				FirstParentConstraint.SetInitialWeight(1.f);
				FirstParentConstraint.SetCurrentWeight(1.f);
			}
		}
		return true;
	});
}

void URigHierarchy::SetControlPreferredEulerAngles(FRigControlElement* InControlElement, const FTransform& InTransform, bool bIsInitial)
{
	if (InControlElement)
	{
		const FEulerTransform EulerTransform(InTransform);
		const FVector EulerXYZAngle(EulerTransform.Rotation.Roll, EulerTransform.Rotation.Pitch, EulerTransform.Rotation.Yaw);

		// switch from XYZ to the actual rotation order as FTransform doesn't have any notion of order
		const FControlSettingsTopology& ControlSettings = GetControlSettingsTopology(InControlElement);
		const EEulerRotationOrder RotationOrder = ControlSettings.PreferredRotationOrder;
		const FVector EulerAngle = GetUsePreferredRotationOrder(InControlElement) ?
			AnimationCore::ChangeEulerRotationOrder(EulerXYZAngle, EEulerRotationOrder::XYZ, RotationOrder) : EulerXYZAngle;
		
		switch(GetControlType(InControlElement))
		{
		case ERigControlType::Transform:
		case ERigControlType::Rotator:
		case ERigControlType::TransformNoScale:
		case ERigControlType::EulerTransform:
			SetControlSpecifiedEulerAngle(InControlElement, EulerAngle, bIsInitial);
			break;
		default:
			break;
		}
	}
}

// --- FRigHierarchyDebug ---

FString FRigHierarchyDebug::GetBoolStr(bool bInState)
{
	static const FString True("true ");
	static const FString False("false");
	return bInState ? True : False;
}

void FRigHierarchyDebug::DumpTransform(const URigHierarchy* InHierarchy, const FRigTransformElement* InElement, ERigTransformStorageType::Type InTransformType, const FRigCurrentAndInitialTransform& Transform, const FRigCurrentAndInitialDirtyState& DirtyState, FStringBuilderBase& OutData)
{
	const FRigHierarchyStorage& Storage = InHierarchy->GetRigHierarchyStorage();
	static const UEnum* TransformTypeEnum = StaticEnum<ERigTransformStorageType::Type>();
	FName TransformTypeName = TransformTypeEnum->GetNameByValue((int64)InTransformType);

	OutData.Appendf(TEXT("%06s\n"), *TransformTypeName.ToString());
	OutData.Appendf(TEXT("Initial Local  : Index : %03d - Dirty : %s - Value : %s\n"), Transform.Initial.Local.GetStorageIndex(), *GetBoolStr(DirtyState.Initial.Local.Get(Storage)), *Transform.Initial.Local.Get(Storage).ToString());
	OutData.Appendf(TEXT("Current Local  : Index : %03d - Dirty : %s - Value : %s\n"), Transform.Current.Local.GetStorageIndex(), *GetBoolStr(DirtyState.Current.Local.Get(Storage)), *Transform.Current.Local.Get(Storage).ToString());
	OutData.Appendf(TEXT("Initial Global : Index : %03d - Dirty : %s - Value : %s\n"), Transform.Initial.Global.GetStorageIndex(), *GetBoolStr(DirtyState.Initial.Global.Get(Storage)), *Transform.Initial.Global.Get(Storage).ToString());
	OutData.Appendf(TEXT("Current Global : Index : %03d - Dirty : %s - Value : %s\n"), Transform.Current.Global.GetStorageIndex(), *GetBoolStr(DirtyState.Current.Global.Get(Storage)), *Transform.Current.Global.Get(Storage).ToString());
}
void FRigHierarchyDebug::DumpElementData(const URigHierarchy* InHierarchy, const FRigBaseElement* InElement, FStringBuilderBase& OutData)
{
	static const UEnum* ERigElementTypeEnum = StaticEnum<ERigElementType>();
	FName TransformTypeName = ERigElementTypeEnum->GetNameByValue((int64)InElement->GetType());

	OutData.Appendf(TEXT("%s - Type : %s  - Index : %03d - SubIndex : %03d\n"), *InElement->GetName(), *TransformTypeName.ToString(), InElement->GetIndex(), InElement->GetSubIndex());
}

void FRigHierarchyDebug::DumpElement(const URigHierarchy* InHierarchy, const FRigBaseElement* InElement, FStringBuilderBase& OutData)
{
	switch (InElement->GetType())
	{
		case ERigElementType::Bone:
		{
			const FRigBoneElement* Element = Cast<FRigBoneElement>(InElement);
			DumpElementData(InHierarchy, Element, OutData);
			DumpTransform(InHierarchy, Element, ERigTransformStorageType::Pose, Element->GetTransform(), Element->GetDirtyState(), OutData);
			break;
		}
		case ERigElementType::Control:
		{
			const FRigControlElement* Element = Cast<FRigControlElement>(InElement);
			DumpElementData(InHierarchy, Element, OutData);
			DumpTransform(InHierarchy, Element, ERigTransformStorageType::Pose, Element->GetTransform(), Element->GetDirtyState(), OutData);
			DumpTransform(InHierarchy, Element, ERigTransformStorageType::Offset, Element->GetOffsetTransform(), Element->GetOffsetDirtyState(), OutData);
			DumpTransform(InHierarchy, Element, ERigTransformStorageType::Shape, Element->GetShapeTransform(), Element->GetShapeDirtyState(), OutData);
			DumpStruct(InHierarchy, Element, InHierarchy->MakeControlSettings(Element), OutData);
			break;
		}
		case ERigElementType::Null:
		{
			const FRigNullElement* Element = Cast<FRigNullElement>(InElement);
			DumpElementData(InHierarchy, Element, OutData);
			DumpTransform(InHierarchy, Element, ERigTransformStorageType::Pose, Element->GetTransform(), Element->GetDirtyState(), OutData);
			break;
		}
		case ERigElementType::Curve:
		{
			const FRigCurveElement* Element = Cast<FRigCurveElement>(InElement);
			DumpElementData(InHierarchy, Element, OutData);
			break;
		}
		case ERigElementType::Reference:
		{
			const FRigReferenceElement* Element = Cast<FRigReferenceElement>(InElement);
			DumpElementData(InHierarchy, Element, OutData);
			DumpTransform(InHierarchy, Element, ERigTransformStorageType::Pose, Element->GetTransform(), Element->GetDirtyState(), OutData);
			break;
		}
		case ERigElementType::Connector:
		{
			const FRigConnectorElement* Element = Cast<FRigConnectorElement>(InElement);
			DumpElementData(InHierarchy, Element, OutData);
			DumpStruct(InHierarchy, Element, Element->Settings, OutData);
			break;
		}
		case ERigElementType::Socket:
		{
			const FRigSocketElement* Element = Cast<FRigSocketElement>(InElement);
			DumpElementData(InHierarchy, Element, OutData);
			DumpTransform(InHierarchy, Element, ERigTransformStorageType::Pose, Element->GetTransform(), Element->GetDirtyState(), OutData);
			DumpStruct(InHierarchy, Element, Element->GetSocketState(InHierarchy), OutData);
			break;
		}
		default:
		{
			checkNoEntry();
			break;
		}
	}
}

FString FRigHierarchyDebug::DumpHierarchy(const URigHierarchy* InHierarchy)
{
	TStringBuilder<32768> OutData;

	OutData.Appendf(TEXT("\n"));
	OutData.Appendf(TEXT("*************************************\n"));

	const int32 NumElem = InHierarchy->Num();
	for (int32 Index = 0; Index < NumElem; Index++)
	{
		OutData.Appendf(TEXT("\n"));
		const FRigBaseElement* Element = InHierarchy->Get(Index);
		DumpElement(InHierarchy, Element, OutData);
	}

	return OutData.ToString();
}


// --- FRigHierarchyRedirectorGuard ---

FRigHierarchyRedirectorGuard::FRigHierarchyRedirectorGuard(UControlRig* InControlRig)
: Guard(InControlRig->GetHierarchy()->ElementKeyRedirector, &InControlRig->GetElementKeyRedirector())
{
}

FRigHierarchyMemoryWriter::FRigHierarchyMemoryWriter(TArray<uint8>& InOutBuffer, TArray<FName>& InOutNames, bool bIsPersistent)
: FMemoryWriter(InOutBuffer, bIsPersistent)
, Names(InOutNames)
{
}

FArchive& FRigHierarchyMemoryWriter::operator<<(FName& Value)
{
	if(const int32* ExistingIndexPtr = NameToIndex.Find(Value))
	{
		int32 ExistingIndex = *ExistingIndexPtr;
		*this << ExistingIndex;
	}
	else
	{
		int32 NewIndex = Names.Add(Value);
		NameToIndex.Add(Value, NewIndex);
		*this << NewIndex;
	}
	return *this;
}

FArchive& FRigHierarchyMemoryWriter::operator<<(FText& Value)
{
	FString ValueString = Value.ToString();
	*this << ValueString;
	return *this;
}

FRigHierarchyMemoryReader::FRigHierarchyMemoryReader(TArray<uint8>& InOutBuffer, TArray<FName>& InOutNames, bool bIsPersistent)
: FMemoryReader(InOutBuffer, bIsPersistent)
, Names(InOutNames)
{
}

FArchive& FRigHierarchyMemoryReader::operator<<(FName& Value)
{
	int32 NameIndex = INDEX_NONE;
	*this << NameIndex;
	check(Names.IsValidIndex(NameIndex));
	Value = Names[NameIndex];
	return *this;
}

FArchive& FRigHierarchyMemoryReader::operator<<(FText& Value)
{
	FString ValueString;
	*this << ValueString;
	Value = FText::FromString(ValueString);
	return *this;
}
