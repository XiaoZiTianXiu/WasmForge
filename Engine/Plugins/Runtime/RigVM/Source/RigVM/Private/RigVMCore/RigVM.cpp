// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMCore/RigVM.h"
#include "CoreGlobals.h"
#include "RigVMCore/RigVMNativized.h"
#include "UObject/Package.h"
#include "UObject/AnimObjectVersion.h"
#include "RigVMObjectVersion.h"
#include "UObject/UE5MainStreamObjectVersion.h"
#include "UObject/UE5ReleaseStreamObjectVersion.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "RigVMObjectVersion.h"
#include "HAL/PlatformTLS.h"
#include "Algo/BinarySearch.h"
#include "Async/ParallelFor.h"
#include "Engine/UserDefinedEnum.h"
#include "GenericPlatform/GenericPlatformSurvey.h"
#include "RigVMCore/RigVMStruct.h"
#include "RigVMPropertyUtils.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"
#include "UObject/ObjectSaveContext.h"
#include "RigVMHost.h"
#include "RigVMCore/RigVMTrait.h"
#include "RigVMStringUtils.h"
#include "Misc/MTAccessDetector.h"
#include "RigVMTrace.h"
#include "RigVMCore/RigVMScriptErrors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVM)

#if UE_RIGVM_DEBUG_EXECUTION
static TAutoConsoleVariable<int32> CVarControlRigDebugAllVMExecutions(
	TEXT("ControlRig.DebugAllVMExecutions"),
	0,
	TEXT("If nonzero we allow to copy the execution of a VM execution."),
	ECVF_Default);
#endif

static TAutoConsoleVariable<int32> CVarRigVMMaxInstructionsPerRun(
	TEXT("RigVM.MaxInstructionsPerRun"),
	10000000,
	TEXT("Absolute ceiling on instructions executed per VM run, shared across nested callables. Far above any real workload; a run that reaches it fails and stops. 0 disables the ceiling."));

static TAutoConsoleVariable<int32> CVarRigVMMaxCallableRecursionDepth(
	TEXT("RigVM.MaxCallableRecursionDepth"),
	64,
	TEXT("Maximum nested execution depth: callables, instruction ranges, lazy branches and nested entries all count. Kept low because each level costs several KB of a worker thread's 1 MB stack in shipping builds. 0 disables it."));

static TAutoConsoleVariable<int32> CVarRigVMMaxLoopSliceIndex(
	TEXT("RigVM.MaxLoopSliceIndex"),
	1 << 20,
	TEXT("A sliced block refuses a loop index at or above this value. Sliced memory grows to hold the index, so this bounds what one block can allocate. Far above any realistic loop. 0 disables it."));

static TAutoConsoleVariable<int32> CVarRigVMValidateBytecode(
	TEXT("RigVM.ValidateBytecode"),
	1,
	TEXT("Validate byte code structure and operand types when a VM initializes and when a host loads one. 0 skips both passes and a program that would fail them runs as it is. The byte code parser and the execution limits are not affected."));

static TAutoConsoleVariable<int32> CVarControlRigCacheMemoryHandlesBatchSize(
	TEXT("ControlRig.CacheMemoryHandlesBatchSize"),
	10,
	TEXT("If greather than zero, the cache of memory handles will be processed using a parallel_for of the specified batch size, else single thread processing."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarControlRigCacheMemoryHandlesParallelMinSize(
	TEXT("ControlRig.CacheMemoryHandlesParallelMinSize"),
	700,
	TEXT("If greather than zero, the cache of memory handles will be processed using a parallel_for if the amount of handles is greather than the specified number, else single thread processing."),
	ECVF_Default);

void FRigVMParameter::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FAnimObjectVersion::GUID);

	if (Ar.CustomVer(FAnimObjectVersion::GUID) < FAnimObjectVersion::StoreMarkerNamesOnSkeleton)
	{
		return;
	}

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

void FRigVMParameter::Save(FArchive& Ar)
{
	Ar << Type;
	Ar << Name;
	Ar << RegisterIndex;
	Ar << CPPType;
	Ar << ScriptStructPath;
}

void FRigVMParameter::Load(FArchive& Ar)
{
	Ar << Type;
	Ar << Name;
	Ar << RegisterIndex;
	Ar << CPPType;
	Ar << ScriptStructPath;

	ScriptStruct = nullptr;
}

UScriptStruct* FRigVMParameter::GetScriptStruct() const
{
	if (ScriptStruct == nullptr)
	{
		if (ScriptStructPath != NAME_None)
		{
			FRigVMParameter* MutableThis = (FRigVMParameter*)this;
			MutableThis->ScriptStruct = FindObject<UScriptStruct>(nullptr, *ScriptStructPath.ToString());
		}
	}
	return ScriptStruct;
}

#define UE_RIGVM_GET_READ_REGISTRY_CONTEXT() \
TUniquePtr<FRigVMRegistryReadLock> RegistryReadLock; \
if(!LocalizedRegistry.IsValid()) \
{ \
	RegistryReadLock = MakeUnique<FRigVMRegistryReadLock>(); \
} \
FRigVMRegistryHandle& RegistryHandle = RegistryReadLock.IsValid() ? *RegistryReadLock.Get() : LocalizedRegistry->GetHandle_NoLock();

URigVM::URigVM()
	: ByteCodePtr(&ByteCodeStorage)
    , FunctionNamesPtr(&FunctionNamesStorage)
    , FunctionsPtr(&FunctionsStorage)
    , FactoriesPtr(&FactoriesStorage)
{
}

URigVM::~URigVM()
{
	Reset_Internal();
}

void URigVM::Serialize(FArchive& Ar)
{
	const TGuardValue<bool> _(bIsSerializing, true);
	
	Ar.UsingCustomVersion(FAnimObjectVersion::GUID);
	Ar.UsingCustomVersion(FUE5MainStreamObjectVersion::GUID);
	Ar.UsingCustomVersion(FRigVMObjectVersion::GUID);

	if (Ar.CustomVer(FAnimObjectVersion::GUID) < FAnimObjectVersion::StoreMarkerNamesOnSkeleton)
	{
		return;
	}
	
	// call into the super class to serialize any uproperty
	if(Ar.IsObjectReferenceCollector() || Ar.IsCountingMemory())
	{
		Super::Serialize(Ar);
	}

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

void URigVM::Save(FArchive& Ar)
{
	const bool bIsSerializingToDisk = IsSerializingToDisk(Ar);
	
	UE_RIGVM_ARCHIVETRACE_SCOPE(Ar, FString::Printf(TEXT("URigVM(%s)"), *GetName()));

	// The Save function has to be in sync with CopyDataForSerialization
	Ar << CachedVMHash;
	UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("CachedVMHash"));
	Ar << CachedCanonicalVMHash;
	UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("CachedCanonicalVMHash"));

	Ar << ExternalPropertyPathDescriptions;
	UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("ExternalPropertyPathDescriptions"));
	Ar << FunctionNamesStorage;
	UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("FunctionNamesStorage"));
	Ar << ByteCodeStorage;
	UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("ByteCodeStorage"));
	Ar << Parameters;
	UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("Parameters"));

	Ar << LiteralMemoryStorage;
	UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("LiteralMemoryStorage"));
	Ar << DefaultWorkMemoryStorage;
	UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("DefaultWorkMemoryStorage"));

	TArray<const FRigVMFunction*> TempFunctionsStorage;
	TArray<FName> TempFunctionNamesStorage; 
	TArray<const FRigVMDispatchFactory*> TempFactoriesStorage;
	bool bUsingTemporaryLocalizedRegistry = false;

	UE::TScopeLock CreateLocalizedRegistryScopeLock(CreateLocalizedRegistryMutex);

	// if we are serializing to disk we should create the localized registry temporarily
	if (bIsSerializingToDisk && !LocalizedRegistry.IsValid())
	{
		TempFunctionsStorage = FunctionsStorage;
		TempFunctionNamesStorage = FunctionNamesStorage;
		TempFactoriesStorage = FactoriesStorage;

		// we can call the no-lock flavor here since we've established the scope lock above
		if (CreateLocalizedRegistryIfRequired_NoLock(true))
		{
			bUsingTemporaryLocalizedRegistry = true;
		}
	}

	if(bIsSerializingToDisk && LocalizedRegistry.IsValid())
	{
		FRigVMMemoryStorageStruct EmptyDebugMemoryStruct;
		Ar << EmptyDebugMemoryStruct;
		UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("DefaultDebugMemoryStorage"));

		bool bStoredLocalizedRegistry = true;
		Ar << bStoredLocalizedRegistry;

		const int64 ArchivePosBeforeSerializedRegistry = Ar.Tell();

		int64 ArchiveOffsetForSerializedRegistry = 0;
		Ar << ArchiveOffsetForSerializedRegistry;

		LocalizedRegistry->Serialize_NoLock(Ar, this);

		// store the archive positions after the registry so we
		// can skip it during load
		const int64 ArchivePosAfterSerializedRegistry = Ar.Tell();
		ArchiveOffsetForSerializedRegistry = ArchivePosAfterSerializedRegistry - ArchivePosBeforeSerializedRegistry;
		Ar.Seek(ArchivePosBeforeSerializedRegistry);
		Ar << ArchiveOffsetForSerializedRegistry;
		Ar.Seek(ArchivePosAfterSerializedRegistry);

		UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("LocalizedRegistry"));
	}
	else
	{
		Ar << DefaultDebugMemoryStorage_DEPRECATED;
		UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("DefaultDebugMemoryStorage"));

		bool bStoredLocalizedRegistry = false;
		Ar << bStoredLocalizedRegistry;
		UE_RIGVM_ARCHIVETRACE_ENTRY(Ar, TEXT("LocalizedRegistry"));
	}

	if (bUsingTemporaryLocalizedRegistry)
	{
		// remove the localized registry
		LocalizedRegistry.Reset();
		// swap the function / factory storage back
		FunctionsStorage = TempFunctionsStorage;
		FunctionNamesStorage = TempFunctionNamesStorage;
		FactoriesStorage = TempFactoriesStorage;
	}
}

void URigVM::Load(FArchive& Ar)
{
	Ar.UsingCustomVersion(FUE5ReleaseStreamObjectVersion::GUID);
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	Ar.UsingCustomVersion(FRigVMObjectVersion::GUID);
	
	Reset_Internal();

	if (Ar.CustomVer(FRigVMObjectVersion::GUID) < FRigVMObjectVersion::BeforeCustomVersionWasAdded)
	{
		int32 RigVMUClassBasedStorageDefine = 1;
		if (Ar.CustomVer(FUE5MainStreamObjectVersion::GUID) >= FUE5MainStreamObjectVersion::RigVMMemoryStorageObject)
		{
			Ar << RigVMUClassBasedStorageDefine;
		}

		if (Ar.CustomVer(FUE5MainStreamObjectVersion::GUID) < FUE5MainStreamObjectVersion::RigVMExternalExecuteContextStruct
			&& Ar.CustomVer(FUE5MainStreamObjectVersion::GUID) >= FUE5MainStreamObjectVersion::RigVMSerializeExecuteContextStruct)
		{
			FString ExecuteContextPath;
			Ar << ExecuteContextPath;
			// Context is now external to the VM, just serializing the string to keep compatibility
		}

		if (RigVMUClassBasedStorageDefine == 1)
		{
			FRigVMMemoryContainer TmpWorkMemoryStorage;
			FRigVMMemoryContainer TmpLiteralMemoryStorage;

			Ar << TmpWorkMemoryStorage;
			Ar << TmpLiteralMemoryStorage;
			Ar << FunctionNamesStorage;
			Ar << ByteCodeStorage;
			Ar << Parameters;

			if (Ar.CustomVer(FUE5MainStreamObjectVersion::GUID) < FUE5MainStreamObjectVersion::RigVMCopyOpStoreNumBytes)
			{
				Reset_Internal();
				return;
			}

			if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::VMStoringUserDefinedStructMap 
				&& Ar.CustomVer(FRigVMObjectVersion::GUID) < FRigVMObjectVersion::HostStoringUserDefinedData)
			{	
				// now serialized at Host
				TMap<FString, FSoftObjectPath> UserDefinedStructGuidToPathName;
				Ar << UserDefinedStructGuidToPathName;
			}
			if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::VMStoringUserDefinedEnumMap
				&& Ar.CustomVer(FRigVMObjectVersion::GUID) < FRigVMObjectVersion::HostStoringUserDefinedData)
			{
				// now serialized at Host
				TMap<FString, FSoftObjectPath> UserDefinedEnumToPathName;
				Ar << UserDefinedEnumToPathName;
			}
		}

		// we only deal with virtual machines now that use the new memory infrastructure.
		ensure(UE_RIGVM_UCLASS_BASED_STORAGE_DISABLED == 0);
		if (RigVMUClassBasedStorageDefine != UE_RIGVM_UCLASS_BASED_STORAGE_DISABLED)
		{
			Reset_Internal();
			return;
		}
	}

	if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::AddedVMHashChecks)
	{
		Ar << CachedVMHash;
	}
	if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::NativizedFunctionAsCallables)
	{
		Ar << CachedCanonicalVMHash;
	}
	else
	{
		CachedCanonicalVMHash = CachedVMHash;
	}

	Ar << ExternalPropertyPathDescriptions;
	Ar << FunctionNamesStorage;
	Ar << ByteCodeStorage;
	ByteCodeStorage.AlignByteCode();
	Ar << Parameters;

	if (Ar.CustomVer(FUE5ReleaseStreamObjectVersion::GUID) >= FUE5ReleaseStreamObjectVersion::RigVMSaveDebugMapInGraphFunctionData ||
		Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) >= FFortniteMainBranchObjectVersion::RigVMSaveDebugMapInGraphFunctionData)
	{
		if (Ar.CustomVer(FRigVMObjectVersion::GUID) < FRigVMObjectVersion::DebugOperandMappingSimplified)
		{
			TMap<FRigVMOperand, TArray<FRigVMOperand>> PreviousOperandToDebugRegisters;
			Ar << PreviousOperandToDebugRegisters;
		}
	}
		
	if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::VMStoringUserDefinedStructMap
		&& Ar.CustomVer(FRigVMObjectVersion::GUID) < FRigVMObjectVersion::HostStoringUserDefinedData)
	{
		// now serialized at Host
		TMap<FString, FSoftObjectPath> UserDefinedStructGuidToPathName;
		Ar << UserDefinedStructGuidToPathName;
	}
	if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::VMStoringUserDefinedEnumMap
		&& Ar.CustomVer(FRigVMObjectVersion::GUID) < FRigVMObjectVersion::HostStoringUserDefinedData)
	{
		// now serialized at Host
		TMap<FString, FSoftObjectPath> UserDefinedEnumToPathName;
		Ar << UserDefinedEnumToPathName;
	}

	if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::VMMemoryStorageStructSerialized)
	{
		Ar << LiteralMemoryStorage;
	}

	if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::VMMemoryStorageDefaultsGeneratedAtVM)
	{
		Ar << DefaultWorkMemoryStorage;
		Ar << DefaultDebugMemoryStorage_DEPRECATED;
	}

	if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::LocalizedRegistry)
	{
		bool bStoredLocalizedRegistry = false;
		Ar << bStoredLocalizedRegistry;

		LocalizedRegistry.Reset();
		if(bStoredLocalizedRegistry)
		{
			const int64 ArchivePosBeforeSerializedRegistry = Ar.Tell();

			int64 ArchiveOffsetForSerializedRegistry = 0;
			Ar << ArchiveOffsetForSerializedRegistry;

			if(CVarRigVMEnableLocalizedRegistry.GetValueOnAnyThread() == false)
			{
				if (Ar.CustomVer(FRigVMObjectVersion::GUID) >= FRigVMObjectVersion::LocalizedRegistryWithRelativeSeekOffset)
				{
					Ar.Seek(ArchivePosBeforeSerializedRegistry + ArchiveOffsetForSerializedRegistry);
				}
				else
				{
					// in older versions the offset is considered absolute
					Ar.Seek(ArchiveOffsetForSerializedRegistry);
				}
			}
			else
			{
				LocalizedRegistry = FRigVMRegistry_NoLock::CreateLocalizedRegistry();
				LocalizedRegistry->Serialize_NoLock(Ar, this);
			}
		}
	}
}

void URigVM::CopyDataForSerialization(URigVM* InVM)
{
	check(InVM);
	UE_MT_SCOPED_WRITE_ACCESS(AccessDetector);

	Reset_Internal();

	CachedVMHash = InVM->CachedVMHash;
	CachedCanonicalVMHash = InVM->CachedCanonicalVMHash;
	ExternalPropertyPathDescriptions = InVM->ExternalPropertyPathDescriptions;
	FunctionNamesStorage = InVM->FunctionNamesStorage;
	ByteCodeStorage = InVM->ByteCodeStorage;
	Parameters = InVM->Parameters;

	LiteralMemoryStorage = InVM->LiteralMemoryStorage;
	DefaultWorkMemoryStorage = InVM->DefaultWorkMemoryStorage;
	DefaultDebugMemoryStorage_DEPRECATED.Reset();
	CopyExternalVariableDefs(InVM);

	LocalizedRegistry.Reset();
	if (InVM->LocalizedRegistry.IsValid())
	{
		LocalizedRegistry = FRigVMRegistry_NoLock::CloneLocalizedRegistry(InVM->LocalizedRegistry.Get());
	}
}

void URigVM::CopyExternalVariableDefs(URigVM* InVM)
{
	ExternalVariables = InVM->ExternalVariables;
}

bool URigVM::IsSerializingToDisk(const FArchive& Ar)
{
	return Ar.IsPersistent()
		&& !Ar.HasAnyPortFlags(PPF_Duplicate | PPF_DuplicateForPIE);
}

void URigVM::PostLoad()
{
	Super::PostLoad();

	// In packaged builds, initialize the CDO VM
	// In editor, the VM will be recompiled and initialized at URigVMBlueprint::HandlePackageDone::RecompileVM
#if WITH_EDITOR
	if (GetPackage()->bIsCookedForEditor)
#endif
	{
		Instructions.Reset();
		FunctionsStorage.Reset();
		FactoriesStorage.Reset();
		ParametersNameMap.Reset();

		for (int32 Index = 0; Index < Parameters.Num(); Index++)
		{
			ParametersNameMap.Add(Parameters[Index].Name, Index);
		}

		// Rebuild functions storage from serialized function names
		ResolveFunctionsIfRequired();

		// Rebuild instructions from ByteCodeStorage
		RefreshInstructionsIfRequired();

		// rebuild the bytecode to adjust for byte shifts in shipping
		RebuildByteCodeOnLoad();

		// The argument name caches are warmed by ValidateBytecode and Initialize, after the structural pass has checked
		// the operand counts they are keyed on, so nothing here reads them from unvalidated bytecode.
	}
}

void URigVM::RefreshArgumentNameCaches()
{
	// make sure that the functions cannot change at the same time as
	// the argument name caches are being updated.
	UE::TScopeLock ResolveFunctionsScopeLock(ResolveFunctionsMutex);

	// Every (factory, operand count) pair is warmed here under the factory's own mutex, so later lookups through
	// the _NoLock path, including operand validation, only read. Variadic factories see several counts.
	TSet<TPair<int32, int32>> WarmedFactoryCounts;

	const TArray<const FRigVMFunction*>& Functions = GetFunctions();
	const FRigVMByteCode& ByteCode = GetByteCode();
	const FRigVMInstructionArray ByteCodeInstructions = ByteCode.GetInstructions();
	for (const FRigVMInstruction& Instruction : ByteCodeInstructions)
	{
		if (Instruction.OpCode == ERigVMOpCode::Execute)
		{
			const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
			if (Functions.IsValidIndex(Op.CallableIndex))
			{
				if (!Functions[Op.CallableIndex])
				{
					continue;
				}

				if (const FRigVMDispatchFactory* Factory = Functions[Op.CallableIndex]->Factory)
				{
					const FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instruction);

					bool bAlreadyWarmed = false;
					WarmedFactoryCounts.Add(TPair<int32, int32>(Factory->GetFactoryIndex(), Operands.Num()), &bAlreadyWarmed);
					if(!bAlreadyWarmed)
					{
						if(LocalizedRegistry.IsValid())
						{
							// No registry lock for a localized registry, but still the factory's own mutex.
							(void)Factory->UpdateArgumentNameCache(Operands.Num(), LocalizedRegistry->GetHandle_NoLock());
						}
						else
						{
							FRigVMRegistryReadLock ReadLock;
							(void)Factory->UpdateArgumentNameCache(Operands.Num(), ReadLock);
						}
					}
				}
			}
		}
	}
}

#if WITH_EDITORONLY_DATA
void URigVM::DeclareConstructClasses(TArray<FTopLevelAssetPath>& OutConstructClasses, const UClass* SpecificSubclass)
{
	Super::DeclareConstructClasses(OutConstructClasses, SpecificSubclass);
	OutConstructClasses.Add(FTopLevelAssetPath(URigVMMemoryStorage::StaticClass()));
}
#endif

bool URigVM::IsContextValidForExecution(FRigVMExtendedExecuteContext& Context) const
{
	return Context.VMHash == GetVMHash();
}

// Stores the current VM hash
void URigVM::SetVMHash(uint32 InVMHash)
{
	CachedVMHash = InVMHash;
}

uint32 URigVM::GetVMHash() const
{
	return CachedVMHash;
}

uint32 URigVM::GetCanonicalVMHash() const
{
	return CachedCanonicalVMHash != 0 ? CachedCanonicalVMHash : CachedVMHash;
}

void URigVM::SetCanonicalVMHash(uint32 InHash)
{
	CachedCanonicalVMHash = InHash;
}

uint32 URigVM::ComputeVMHash() const
{
	return ComputeVMHash(ExternalVariables);
}

uint32 URigVM::ComputeVMHash(const TArray<FRigVMExternalVariableDef>& InExternalVariables) const
{
	uint32 Hash = 0;
	for(const FName& FunctionName : GetFunctionNames())
	{
		Hash = HashCombine(Hash, GetTypeHash(FunctionName.ToString()));
	}

	Hash = HashCombine(Hash, GetTypeHash(GetByteCode()));

	for(const FRigVMExternalVariableDef& ExternalVariable : InExternalVariables)
	{
		Hash = HashCombine(Hash, GetTypeHash(ExternalVariable.GetName().ToString()));
		Hash = HashCombine(Hash, GetTypeHash(ExternalVariable.GetExtendedCPPType().ToString()));
	}

	Hash = HashCombine(Hash, LiteralMemoryStorage.GetMemoryHash());
	Hash = HashCombine(Hash, DefaultWorkMemoryStorage.GetMemoryHash());

	return Hash;
}

uint32 URigVM::ComputeVMHash(const TArray<FRigVMExternalVariable>& InExternalVariables) const
{
	return ComputeVMHash(RigVMTypeUtils::GetExternalVariableDefs(InExternalVariables));
}

UClass* URigVM::GetNativizedClass(uint32 InHash) const
{
	return URigVMNativized::FindClassForHash(InHash);
}

bool URigVM::ValidateBytecode()
{
	// Every host of this VM calls this from PostLoad; the bytecode and the caches below are what Initialize rebuilds
	// or, on a failed validation, resets.
	UE::TWriteScopeLock<FTransactionallySafeRWLock> SharedCacheLock(SharedCacheMutex);
	TGuardValue<int32> SharedCacheOwnerGuard(SharedCacheLockOwnerThreadId, (int32)FPlatformTLS::GetCurrentThreadId());

	if(CVarRigVMValidateBytecode.GetValueOnAnyThread() == 0)
	{
		return true;
	}

	if(!ValidateBytecodeStructure_NoLock())
	{
		return false;
	}

	RefreshArgumentNameCaches();
	UE_RIGVM_GET_READ_REGISTRY_CONTEXT();
	// A local copy: ValidateBytecode only reads, and must not stamp the member the binder trusts after a full Initialize.
	TBitArray<> LocalResolvedFunctionFlags;
	RefreshResolvedFunctionFlags(LocalResolvedFunctionFlags);
	return ValidateOperandTypes_NoLock(RegistryHandle, false, LocalResolvedFunctionFlags);
}

bool URigVM::ValidateBytecodeStructure_NoLock()
{
	CheckSharedCacheLockHeld();

	// check all operands on all ops for validity
	const TArray<const FRigVMMemoryStorageStruct*> LocalMemory = { &GetDefaultWorkMemory(), &GetDefaultLiteralMemory(), &DefaultDebugMemoryStorage_DEPRECATED };

	// The instruction whose operands are being checked, for the messages below; set by the loop over the instructions.
	int32 OperandInstructionIndex = INDEX_NONE;
	auto CheckOperandValidity = [LocalMemory, &OperandInstructionIndex, this](const FRigVMOperand& InOperand) -> bool
	{
		if(InOperand.GetContainerIndex() < 0 || InOperand.GetContainerIndex() >= (int32)ERigVMMemoryType::Invalid)
		{
			UE_LOGF(LogRigVM, Error, "%ls: instruction %d names memory container %d, which does not exist.", *GetPathName(), OperandInstructionIndex, InOperand.GetContainerIndex());
			return false;
		}
		// Debug memory is deprecated: no compiler emits operands for it and the VM keeps no registers in it.
		if(InOperand.GetMemoryType() == ERigVMMemoryType::Debug)
		{
			UE_LOGF(LogRigVM, Error, "%ls: instruction %d names the deprecated debug memory.", *GetPathName(), OperandInstructionIndex);
			return false;
		}

		const FRigVMMemoryStorageStruct* MemoryForOperand = LocalMemory[InOperand.GetContainerIndex()];
		if(InOperand.GetMemoryType() != ERigVMMemoryType::External)
		{
			if(!MemoryForOperand->IsValidIndex(InOperand.GetRegisterIndex()))
			{
				UE_LOGF(LogRigVM, Error, "%ls: instruction %d names register %d of memory type %d, which does not exist.", *GetPathName(), OperandInstructionIndex, InOperand.GetRegisterIndex(), (int32)InOperand.GetMemoryType());
				return false;
			}

			if(InOperand.GetRegisterOffset() != INDEX_NONE)
			{
				if(!MemoryForOperand->GetPropertyPaths().IsValidIndex(InOperand.GetRegisterOffset()))
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d names property path %d of memory type %d, which does not exist.", *GetPathName(), OperandInstructionIndex, InOperand.GetRegisterOffset(), (int32)InOperand.GetMemoryType());
					return false;
				}
			}
		}
		else if (InOperand.GetMemoryType() == ERigVMMemoryType::External)
		{
			// given that external variables array is populated at runtime
			// checking for property path is the best we can do
			if(InOperand.GetRegisterOffset() != INDEX_NONE)
			{
				if (!ExternalPropertyPathDescriptions.IsValidIndex(InOperand.GetRegisterOffset()))
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d names external property path %d, which does not exist.", *GetPathName(), OperandInstructionIndex, InOperand.GetRegisterOffset());
					return false;
				}
			}
		}
		return true;
	};

	const TArray<const FRigVMFunction*>& Functions = GetFunctions();
	
	// The same program execution reads: ByteCodePtr may borrow another VM's storage.
	const FRigVMByteCode& ByteCode = GetByteCode();
	const FRigVMInstructionArray ByteCodeInstructions = ByteCode.GetInstructions();

	// GetInstructions discards the whole program when an op does not fit the byte code or carries an unknown op code,
	// so bytes without instructions are a refused program, not an empty one.
	if(ByteCodeInstructions.Num() == 0 && ByteCode.Num() > 0)
	{
		UE_LOGF(LogRigVM, Error, "%ls: byte code of %d bytes holds no readable instructions.", *GetPathName(), ByteCode.Num());
		return false;
	}

	// FindCallableFirst and the forwarded-register typing assume callable ranges are in bounds, ordered and
	// non-overlapping. Prove that once here; the scope checks below rely on it.
	for(int32 CallableIndex = 0; CallableIndex < ByteCode.NumCallables(); CallableIndex++)
	{
		const FRigVMCallableInfo* Callable = ByteCode.GetCallable(CallableIndex);
		if(Callable == nullptr)
		{
			continue;
		}
		// InvokeCallable hands Callable->Index to FRigVMCallstackGuard, which pushes the entry the recursion depth guard
		// counts and selects the slice offsets, so the index must be this entry's own position.
		if(Callable->Index != CallableIndex)
		{
			UE_LOGF(LogRigVM, Error, "%ls: callable %d carries index %d.", *GetPathName(), CallableIndex, Callable->Index);
			return false;
		}
		// An empty callable compiles to exactly [N, N-1] (GetNumInstructions() clamps to 0) and InvokeCallable steps over
		// it; any other reversed range is rejected, and a non-empty callable needs an in-bounds range. Where an empty
		// callable may sit is checked after the sort below. Count in int64 so the comparison is exact for any pair of
		// endpoints.
		const int64 NumInstructions = (int64)Callable->LastInstruction - (int64)Callable->FirstInstruction + 1;
		if(NumInstructions < 0 || (NumInstructions > 0 && (!ByteCodeInstructions.IsValidIndex(Callable->FirstInstruction) || !ByteCodeInstructions.IsValidIndex(Callable->LastInstruction))))
		{
			UE_LOGF(LogRigVM, Error, "%ls: callable %d has an invalid instruction range [%d, %d].", *GetPathName(), CallableIndex, Callable->FirstInstruction, Callable->LastInstruction);
			return false;
		}
	}

	// Validate that the callables are non-overlapping. Sort the non-empty callables by first instruction; in that
	// order any two overlapping ranges imply an overlapping adjacent pair, so comparing each callable with the one
	// before it is enough. Each range is already known to be in bounds and ordered. The sorted list is kept for the
	// scope helpers below, which binary-search it.
	TArray<const FRigVMCallableInfo*> CallablesByFirstInstruction;
	CallablesByFirstInstruction.Reserve(ByteCode.NumCallables());
	for(int32 CallableIndex = 0; CallableIndex < ByteCode.NumCallables(); CallableIndex++)
	{
		const FRigVMCallableInfo* Callable = ByteCode.GetCallable(CallableIndex);
		if(Callable != nullptr && Callable->GetNumInstructions() > 0)
		{
			CallablesByFirstInstruction.Add(Callable);
		}
	}
	CallablesByFirstInstruction.Sort([](const FRigVMCallableInfo& A, const FRigVMCallableInfo& B)
	{
		return A.FirstInstruction < B.FirstInstruction;
	});
	for(int32 SortedIndex = 1; SortedIndex < CallablesByFirstInstruction.Num(); SortedIndex++)
	{
		const FRigVMCallableInfo* Previous = CallablesByFirstInstruction[SortedIndex - 1];
		const FRigVMCallableInfo* Callable = CallablesByFirstInstruction[SortedIndex];
		if(Callable->FirstInstruction <= Previous->LastInstruction)
		{
			UE_LOGF(LogRigVM, Error, "%ls: callables %d and %d have overlapping instruction ranges.", *GetPathName(), Previous->Index, Callable->Index);
			return false;
		}
	}

	// ExecuteVM starts the top-level run one past the last instruction of any callable, empty ones included. The compiler
	// emits every callable, empty or not, before the top-level code, so an empty callable never sits past the end of the
	// last non-empty one and the top-level start is well defined.
	const int32 TopLevelStart = CallablesByFirstInstruction.IsEmpty() ? 0 : CallablesByFirstInstruction.Last()->LastInstruction + 1;
	for(int32 CallableIndex = 0; CallableIndex < ByteCode.NumCallables(); CallableIndex++)
	{
		const FRigVMCallableInfo* Callable = ByteCode.GetCallable(CallableIndex);
		if(Callable != nullptr && Callable->GetNumInstructions() == 0 && (Callable->FirstInstruction < 0 || Callable->FirstInstruction > TopLevelStart))
		{
			UE_LOGF(LogRigVM, Error, "%ls: empty callable %d at instruction %d lies past the top-level start %d.", *GetPathName(), CallableIndex, Callable->FirstInstruction, TopLevelStart);
			return false;
		}
	}

	// The callable enclosing an instruction: with the non-empty callables sorted and disjoint, it is the last one that
	// starts at or before the instruction, provided it also ends at or after it. Empty callables contain nothing and
	// are not in the list. Binary search keeps each scope question below logarithmic in the callable count.
	auto FindEnclosingCallable = [&CallablesByFirstInstruction](int32 InInstruction) -> const FRigVMCallableInfo*
	{
		const int32 NextIndex = Algo::UpperBoundBy(CallablesByFirstInstruction, InInstruction, [](const FRigVMCallableInfo* Callable) { return Callable->FirstInstruction; });
		if(NextIndex == 0)
		{
			return nullptr;
		}
		const FRigVMCallableInfo* Callable = CallablesByFirstInstruction[NextIndex - 1];
		return InInstruction <= Callable->LastInstruction ? Callable : nullptr;
	};

	// A jump, a RunInstructions range and a JumpToBranch target must land in the same scope that drives them:
	// the same callable body, or top-level code outside every callable. Static-position typing of a forwarded
	// register (below, and in ValidateOperandTypes_NoLock) is only sound under that invariant, since execution
	// must not enter a callable's range except by invoking it.
	auto SameEnclosingScope = [&FindEnclosingCallable](int32 InSourceInstruction, int32 InTargetInstruction) -> bool
	{
		// Callable ranges are disjoint, so the same callable is the same range; two top-level instructions both yield null.
		return FindEnclosingCallable(InSourceInstruction) == FindEnclosingCallable(InTargetInstruction);
	};

	// The compiler leaves a scope by jumping to one past its last instruction (LastInstruction + 1 in a callable,
	// GetNumInstructions() at top level). No instruction lives there, but ExecuteInstructions returns as soon as the
	// index leaves its range, so the target never runs anything and must be accepted as an exit.
	auto IsScopeExit = [&FindEnclosingCallable, &ByteCodeInstructions](int32 InSourceInstruction, int32 InTargetInstruction) -> bool
	{
		if(const FRigVMCallableInfo* Callable = FindEnclosingCallable(InSourceInstruction))
		{
			return InTargetInstruction == Callable->LastInstruction + 1;
		}
		return InTargetInstruction == ByteCodeInstructions.Num();
	};

	auto IsTopLevelInstruction = [&FindEnclosingCallable](int32 InInstruction) -> bool
	{
		return FindEnclosingCallable(InInstruction) == nullptr;
	};

	// Endpoint checks prove a range stays in one scope only when no callable lies between the endpoints. Callables are
	// disjoint, so a range inside a callable is contained; a top-level range must not overlap any callable body. Its
	// first instruction is outside every callable, so an overlapping callable must start after it: the first callable
	// starting after InFirst decides.
	auto TopLevelRangeCrossesCallable = [&CallablesByFirstInstruction, &IsTopLevelInstruction](int32 InFirst, int32 InLast) -> bool
	{
		if(!IsTopLevelInstruction(InFirst))
		{
			return false;
		}
		const int32 NextIndex = Algo::UpperBoundBy(CallablesByFirstInstruction, InFirst, [](const FRigVMCallableInfo* Callable) { return Callable->FirstInstruction; });
		return CallablesByFirstInstruction.IsValidIndex(NextIndex) && CallablesByFirstInstruction[NextIndex]->FirstInstruction <= InLast;
	};

	// Resolve jump targets in int64 so the arithmetic in FRigVMJumpOp::GetTargetInstruction is exact for any
	// displacement; Num() is the top-level scope exit, anything else outside the program comes back as INDEX_NONE and
	// fails the checks below.
	auto ResolveJumpTarget = [&ByteCodeInstructions](ERigVMOpCode InOpCode, int32 InInstruction, int32 InJumpIndex) -> int32
	{
		int64 Target = InJumpIndex;
		if(InOpCode == ERigVMOpCode::JumpForward || InOpCode == ERigVMOpCode::JumpForwardIf)
		{
			Target = (int64)InInstruction + (int64)InJumpIndex;
		}
		else if(InOpCode == ERigVMOpCode::JumpBackward || InOpCode == ERigVMOpCode::JumpBackwardIf)
		{
			Target = (int64)InInstruction - (int64)InJumpIndex;
		}
		return (Target >= 0 && Target <= (int64)ByteCodeInstructions.Num()) ? (int32)Target : INDEX_NONE;
	};

	// Linear execution enters a callable body from the top-level instruction right before it unless that instruction
	// transfers control unconditionally. The compiler never places top-level code before a callable, so compiled
	// bytecode always passes.
	for(int32 CallableIndex = 0; CallableIndex < ByteCode.NumCallables(); CallableIndex++)
	{
		const FRigVMCallableInfo* Callable = ByteCode.GetCallable(CallableIndex);
		if(Callable == nullptr || Callable->GetNumInstructions() == 0)
		{
			continue;
		}
		const int32 Predecessor = Callable->FirstInstruction - 1;
		if(!ByteCodeInstructions.IsValidIndex(Predecessor) || !IsTopLevelInstruction(Predecessor))
		{
			continue;
		}
		const ERigVMOpCode PredecessorOpCode = ByteCodeInstructions[Predecessor].OpCode;
		if(PredecessorOpCode != ERigVMOpCode::Exit && PredecessorOpCode != ERigVMOpCode::JumpAbsolute && PredecessorOpCode != ERigVMOpCode::JumpForward && PredecessorOpCode != ERigVMOpCode::JumpBackward)
		{
			UE_LOGF(LogRigVM, Error, "%ls: instruction %d falls through into callable %d at instruction %d.", *GetPathName(), Predecessor, CallableIndex, Callable->FirstInstruction);
			return false;
		}
	}

	// Entries are a second entry point into execution: ExecuteVM jumps to GetEntry(i).InstructionIndex and runs to the
	// program end. The engine starts entries at top-level code (past every callable) and a callable body is only
	// entered through InvokeCallable, so every entry must point at top-level code.
	for(int32 EntryIndex = 0; EntryIndex < ByteCode.NumEntries(); EntryIndex++)
	{
		const int32 EntryInstruction = ByteCode.GetEntry(EntryIndex).InstructionIndex;
		if(!ByteCodeInstructions.IsValidIndex(EntryInstruction) || !IsTopLevelInstruction(EntryInstruction))
		{
			UE_LOGF(LogRigVM, Error, "%ls: entry %d starts at instruction %d, which is not a valid top-level instruction.", *GetPathName(), EntryIndex, EntryInstruction);
			return false;
		}
	}

	for(const FRigVMInstruction& ByteCodeInstruction : ByteCodeInstructions)
	{
		OperandInstructionIndex = ByteCodeInstruction.Index;
		switch (ByteCodeInstruction.OpCode)
		{
			case ERigVMOpCode::Execute:
			{
				const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(ByteCodeInstruction);
				if (!Functions.IsValidIndex(Op.CallableIndex))
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d calls function %d, which does not exist.", *GetPathName(), ByteCodeInstruction.Index, Op.CallableIndex);
					return false;
				}
				// Execution reads PredicateBranches[FirstPredicateIndex] for PredicateCount entries, so both must be in
				// range. int32 math: the fields are uint16.
				if (Op.PredicateCount > 0 && (int32)Op.FirstPredicateIndex + (int32)Op.PredicateCount > ByteCode.NumPredicateBranches())
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d names predicate branches [%d, %d), but only %d exist.", *GetPathName(), ByteCodeInstruction.Index, (int32)Op.FirstPredicateIndex, (int32)Op.FirstPredicateIndex + (int32)Op.PredicateCount, ByteCode.NumPredicateBranches());
					return false;
				}
				FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(ByteCodeInstruction);
				for (const FRigVMOperand& Arg : Operands)
				{
					if (!CheckOperandValidity(Arg))
					{
						return false;
					}
				}
				break;
			}
			case ERigVMOpCode::InvokeCallable:
			{
				const FRigVMInvokeCallableOp& Op = ByteCode.GetOpAt<FRigVMInvokeCallableOp>(ByteCodeInstruction);
				if (!ByteCode.IsValidCallableIndex(Op.CallableIndex))
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d invokes callable %d, which does not exist.", *GetPathName(), ByteCodeInstruction.Index, Op.CallableIndex);
					return false;
				}
				FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(ByteCodeInstruction);
				for (const FRigVMOperand& Arg : Operands)
				{
					if (!CheckOperandValidity(Arg))
					{
						return false;
					}
				}
				break;
			}
			case ERigVMOpCode::Zero:
			case ERigVMOpCode::BoolFalse:
			case ERigVMOpCode::BoolTrue:
			case ERigVMOpCode::Increment:
			case ERigVMOpCode::Decrement:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(ByteCodeInstruction);
				if (!CheckOperandValidity(Op.Arg))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::Copy:
			{
				const FRigVMCopyOp& Op = ByteCode.GetOpAt<FRigVMCopyOp>(ByteCodeInstruction);
				if (!CheckOperandValidity(Op.Source) ||
					!CheckOperandValidity(Op.Target))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::Equals:
			case ERigVMOpCode::NotEquals:
			{
				const FRigVMComparisonOp& Op = ByteCode.GetOpAt<FRigVMComparisonOp>(ByteCodeInstruction);
				if (!CheckOperandValidity(Op.A) ||
					!CheckOperandValidity(Op.B) ||
					!CheckOperandValidity(Op.Result))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::JumpAbsolute:
			case ERigVMOpCode::JumpForward:
			case ERigVMOpCode::JumpBackward:
			{
				// The target is an instruction index resolved exactly as execution does; it must land on a real
				// instruction inside the current scope.
				const FRigVMJumpOp& Op = ByteCode.GetOpAt<FRigVMJumpOp>(ByteCodeInstruction);
				const int32 Target = ResolveJumpTarget(ByteCodeInstruction.OpCode, ByteCodeInstruction.Index, Op.InstructionIndex);
				if (!IsScopeExit(ByteCodeInstruction.Index, Target))
				{
					if (!ByteCodeInstructions.IsValidIndex(Target))
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d jumps to %d, which is not a valid instruction.", *GetPathName(), ByteCodeInstruction.Index, Target);
						return false;
					}
					if (!SameEnclosingScope(ByteCodeInstruction.Index, Target))
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d jumps to %d, which is outside its callable.", *GetPathName(), ByteCodeInstruction.Index, Target);
						return false;
					}
				}
				break;
			}
			case ERigVMOpCode::JumpAbsoluteIf:
			case ERigVMOpCode::JumpForwardIf:
			case ERigVMOpCode::JumpBackwardIf:
			{
				const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(ByteCodeInstruction);
				if (!CheckOperandValidity(Op.Arg))
				{
					return false;
				}
				const int32 Target = ResolveJumpTarget(ByteCodeInstruction.OpCode, ByteCodeInstruction.Index, Op.InstructionIndex);
				if (!IsScopeExit(ByteCodeInstruction.Index, Target))
				{
					if (!ByteCodeInstructions.IsValidIndex(Target))
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d jumps to %d, which is not a valid instruction.", *GetPathName(), ByteCodeInstruction.Index, Target);
						return false;
					}
					if (!SameEnclosingScope(ByteCodeInstruction.Index, Target))
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d jumps to %d, which is outside its callable.", *GetPathName(), ByteCodeInstruction.Index, Target);
						return false;
					}
				}
				break;
			}
			case ERigVMOpCode::BeginBlock:
			{
				const FRigVMBinaryOp& Op = ByteCode.GetOpAt<FRigVMBinaryOp>(ByteCodeInstruction);
				if (!CheckOperandValidity(Op.ArgA) ||
					!CheckOperandValidity(Op.ArgB))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::JumpToBranch:
			{
				const FRigVMJumpToBranchOp& Op = ByteCode.GetOpAt<FRigVMJumpToBranchOp>(ByteCodeInstruction);
				if (!CheckOperandValidity(Op.Arg))
				{
					return false;
				}
				// Execution lands on a branch's FirstInstruction; every branch this op owns must point at a real
				// instruction. FirstBranchInfoIndex itself must be in range before it is used.
				if (!ByteCode.BranchInfos.IsValidIndex(Op.FirstBranchInfoIndex))
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d names branch info %d, which does not exist.", *GetPathName(), ByteCodeInstruction.Index, Op.FirstBranchInfoIndex);
					return false;
				}
				// Execution walks the branch infos from this index for as long as they carry this op's instruction index,
				// so the first one must be this op's own or no branch is ever found.
				if (ByteCode.BranchInfos[Op.FirstBranchInfoIndex].InstructionIndex != ByteCodeInstruction.Index)
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d names branch info %d, which belongs to instruction %d.", *GetPathName(), ByteCodeInstruction.Index, Op.FirstBranchInfoIndex, ByteCode.BranchInfos[Op.FirstBranchInfoIndex].InstructionIndex);
					return false;
				}
				// The whole [FirstInstruction, LastInstruction] range of every branch info is validated in a single pass
				// after this loop, because lazy branches reach ExecuteBranch without a JumpToBranch op naming them.
				break;
			}
			case ERigVMOpCode::RunInstructions:
			{
				const FRigVMRunInstructionsOp& Op = ByteCode.GetOpAt<FRigVMRunInstructionsOp>(ByteCodeInstruction);
				if (!CheckOperandValidity(Op.Arg))
				{
					return false;
				}
				// An unpatched block stays (INDEX_NONE, INDEX_NONE) and the compiler writes an empty one as [N, N-1], where
				// N may be the program end. The interpreter skips both (it runs only when Start and End are set and
				// End >= Start), so validate the range only when it would actually run. Compare in int64 so the test is
				// exact for any field values.
				const bool bIsEmptyRange = (int64)Op.EndInstruction == (int64)Op.StartInstruction - 1;
				if (!bIsEmptyRange && (Op.StartInstruction != INDEX_NONE || Op.EndInstruction != INDEX_NONE))
				{
					// Executes the sub-range [Start, End]; both must be real instructions, ordered, and in the same scope.
					if (!ByteCodeInstructions.IsValidIndex(Op.StartInstruction) || !ByteCodeInstructions.IsValidIndex(Op.EndInstruction) || Op.EndInstruction < Op.StartInstruction)
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d runs instruction range [%d, %d], which is not valid.", *GetPathName(), ByteCodeInstruction.Index, Op.StartInstruction, Op.EndInstruction);
						return false;
					}
					if (!SameEnclosingScope(ByteCodeInstruction.Index, Op.StartInstruction) || !SameEnclosingScope(ByteCodeInstruction.Index, Op.EndInstruction))
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d runs instruction range [%d, %d], which is outside its callable.", *GetPathName(), ByteCodeInstruction.Index, Op.StartInstruction, Op.EndInstruction);
						return false;
					}
					if (TopLevelRangeCrossesCallable(Op.StartInstruction, Op.EndInstruction))
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d runs instruction range [%d, %d], which crosses a callable.", *GetPathName(), ByteCodeInstruction.Index, Op.StartInstruction, Op.EndInstruction);
						return false;
					}
				}
				break;
			}
			case ERigVMOpCode::SetupTraits:
			{
				const FRigVMSetupTraitsOp& Op = ByteCode.GetOpAt<FRigVMSetupTraitsOp>(ByteCodeInstruction);
				if (!CheckOperandValidity(Op.Arg))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::Invalid:
			{
				ensure(false);
				break;
			}
			default:
			{
				break;
			}
		}
	}

	// The compiler emits a sliced block as a BeginBlock / EndBlock pair inside one scope and one branch range, so every
	// callable body, the top-level code and every populated branch range opens and closes the same number of blocks.
	// The interpreter cannot tell an unbalanced program apart: an EndBlock with no block open pops nothing and the run
	// goes on to a successful exit, and a block never closed keeps its slice on the stack for the rest of the run.
	auto CheckBlockPairing = [this, &ByteCodeInstructions](int32 InFirstInstruction, int32 InLastInstruction, const FString& InScope) -> bool
	{
		int32 OpenBlocks = 0;
		for(int32 InstructionIndex = InFirstInstruction; InstructionIndex <= InLastInstruction; InstructionIndex++)
		{
			const ERigVMOpCode OpCode = ByteCodeInstructions[InstructionIndex].OpCode;
			if(OpCode == ERigVMOpCode::BeginBlock)
			{
				OpenBlocks++;
			}
			else if(OpCode == ERigVMOpCode::EndBlock)
			{
				if(OpenBlocks == 0)
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d ends a block that %ls did not begin.", *GetPathName(), InstructionIndex, *InScope);
					return false;
				}
				OpenBlocks--;
			}
		}
		if(OpenBlocks != 0)
		{
			UE_LOGF(LogRigVM, Error, "%ls: %ls ends with %d open block(s).", *GetPathName(), *InScope, OpenBlocks);
			return false;
		}
		return true;
	};
	for(const FRigVMCallableInfo* Callable : CallablesByFirstInstruction)
	{
		if(!CheckBlockPairing(Callable->FirstInstruction, Callable->LastInstruction, FString::Printf(TEXT("callable %d"), Callable->Index)))
		{
			return false;
		}
	}
	if(TopLevelStart < ByteCodeInstructions.Num() && !CheckBlockPairing(TopLevelStart, ByteCodeInstructions.Num() - 1, TEXT("the top-level code")))
	{
		return false;
	}

	// Every branch info is a potential entry point: ExecuteBranch runs ExecuteInstructions(FirstInstruction,
	// LastInstruction) for lazy branches that no JumpToBranch op names. Validate each one's whole range for bounds,
	// order and scope like any other range.
	for(int32 BranchInfoIndex = 0; BranchInfoIndex < ByteCode.BranchInfos.Num(); BranchInfoIndex++)
	{
		const FRigVMBranchInfo& BranchInfo = ByteCode.BranchInfos[BranchInfoIndex];
		// LazyBranches is sized to BranchInfos.Num() and indexed by this field; the compiler always writes the entry's
		// own position (AddBranchInfo), so anything else is corrupt.
		if(BranchInfo.Index != BranchInfoIndex)
		{
			UE_LOGF(LogRigVM, Error, "%ls: branch info %d carries index %d.", *GetPathName(), BranchInfoIndex, BranchInfo.Index);
			return false;
		}
		// FirstInstruction is always a live jump target: JumpToBranch does SetInstructionIndex(FirstInstruction) and keeps
		// running in the caller's range, so even an empty branch must land FirstInstruction in the owning instruction's
		// scope. An empty branch at the end of its scope compiles to FirstInstruction == scope end, which is the same
		// exit shape as a jump and returns from the scope without running anything.
		if(!ByteCodeInstructions.IsValidIndex(BranchInfo.InstructionIndex))
		{
			UE_LOGF(LogRigVM, Error, "%ls: branch info %d names owning instruction %d, which is not a valid instruction.", *GetPathName(), BranchInfoIndex, BranchInfo.InstructionIndex);
			return false;
		}
		const bool bFirstIsInScope = ByteCodeInstructions.IsValidIndex(BranchInfo.FirstInstruction) && SameEnclosingScope(BranchInfo.InstructionIndex, BranchInfo.FirstInstruction);
		if(!bFirstIsInScope && !IsScopeExit(BranchInfo.InstructionIndex, BranchInfo.FirstInstruction))
		{
			UE_LOGF(LogRigVM, Error, "%ls: branch at instruction %d targets %d, which is outside its callable.", *GetPathName(), BranchInfo.InstructionIndex, BranchInfo.FirstInstruction);
			return false;
		}
		// An empty branch compiles to [N, N-1] and ExecuteBranch returns immediately, so only a populated branch needs
		// its LastInstruction validated. LastInstruction == FirstInstruction - 1 is the empty shape; compare in int64 so
		// the test is exact for any field values.
		const bool bIsEmptyBranch = (int64)BranchInfo.LastInstruction == (int64)BranchInfo.FirstInstruction - 1;
		if(!bIsEmptyBranch)
		{
			if(!ByteCodeInstructions.IsValidIndex(BranchInfo.LastInstruction) || BranchInfo.LastInstruction < BranchInfo.FirstInstruction ||
				!SameEnclosingScope(BranchInfo.InstructionIndex, BranchInfo.LastInstruction))
			{
				UE_LOGF(LogRigVM, Error, "%ls: branch at instruction %d runs range [%d, %d], which is outside its callable.", *GetPathName(), BranchInfo.InstructionIndex, BranchInfo.FirstInstruction, BranchInfo.LastInstruction);
				return false;
			}
			if(TopLevelRangeCrossesCallable(BranchInfo.FirstInstruction, BranchInfo.LastInstruction))
			{
				UE_LOGF(LogRigVM, Error, "%ls: branch at instruction %d runs range [%d, %d], which crosses a callable.", *GetPathName(), BranchInfo.InstructionIndex, BranchInfo.FirstInstruction, BranchInfo.LastInstruction);
				return false;
			}
			if(!CheckBlockPairing(BranchInfo.FirstInstruction, BranchInfo.LastInstruction, FString::Printf(TEXT("the branch at instruction %d"), BranchInfo.InstructionIndex)))
			{
				return false;
			}
		}
	}

	return true;
}

void URigVM::RefreshResolvedFunctionFlags(TBitArray<>& OutResolvedFunctionFlags) const
{
	const TArray<const FRigVMFunction*>& Functions = GetFunctions();
	OutResolvedFunctionFlags.Init(false, Functions.Num());
	for(int32 FunctionIndex = 0; FunctionIndex < Functions.Num(); FunctionIndex++)
	{
		OutResolvedFunctionFlags[FunctionIndex] = Functions[FunctionIndex] != nullptr && Functions[FunctionIndex]->FunctionPtr != nullptr;
	}
}

bool URigVM::ValidateOperandTypes_NoLock(FRigVMRegistryHandle& InRegistry, bool bExternalVariablesBound, const TBitArray<>& InResolvedFunctionFlags)
{
	// Indexed by FRigVMOperand::GetContainerIndex. Debug memory is deliberately absent: the compiler never places an
	// operand there (debug values are mirrored through Context.OperandToDebugRegister), and cooked builds have no
	// default debug storage to bind such an operand to.
	const TArray<const FRigVMMemoryStorageStruct*> LocalMemory = { &GetDefaultWorkMemory(), &GetDefaultLiteralMemory() };

	// The same program execution reads: ByteCodePtr may borrow another VM's storage.
	const FRigVMByteCode& ByteCode = GetByteCode();

	// A FRigVMForwardedMemoryHandle register is read through the caller's operand while its callable runs (the handle
	// is bIsForwarded), so its type is that of the argument's interface register; outside those instructions it holds
	// nothing to dereference.
	struct FForwardedRegister
	{
		const FRigVMCallableInfo* Callable = nullptr;
		const FRigVMCallableArgument* Argument = nullptr;
	};
	TMap<int32, TArray<FForwardedRegister, TInlineAllocator<1>>> ForwardedRegisters;
	for(int32 CallableIndex = 0; CallableIndex < ByteCode.NumCallables(); CallableIndex++)
	{
		if(const FRigVMCallableInfo* Callable = ByteCode.GetCallable(CallableIndex))
		{
			for(const FRigVMCallableArgument& Argument : Callable->Arguments)
			{
				if(Argument.ForwardedOperand.GetMemoryType() == ERigVMMemoryType::Work && Argument.ForwardedOperand.GetRegisterOffset() == INDEX_NONE)
				{
					ForwardedRegisters.FindOrAdd(Argument.ForwardedOperand.GetRegisterIndex()).Add({ Callable, &Argument });
				}
			}
		}
	}
	int32 CurrentInstructionIndex = INDEX_NONE;

	// Filling FRigVMFunction::ArgumentTypeIndices would need the write lock; the non-caching overload is what
	// PrepareMemoryForExecution uses under this read lock, memoized here per function. That overload's FindOrAddType is
	// a lookup here, not an insert: a function's argument types are registered with the function, and the same call is
	// made under the read lock elsewhere (URigVMHost, PrepareMemoryForExecution).
	struct FFunctionInfo
	{
		TArray<TRigVMTypeIndex> TypeIndices;
		TArray<FName> ArgumentNames;
	};
	TMap<const FRigVMFunction*, FFunctionInfo> FunctionInfos;

	// A type as the registry describes it. The index is INDEX_NONE for a type the registry does not know, which is
	// legitimate for a register no function argument names; the value still allows an exact comparison.
	struct FOperandType
	{
		FRigVMTemplateArgumentType Value;
		TRigVMTypeIndex Index = INDEX_NONE;
		bool bSkipped = false;

		bool IsKnown() const
		{
			return !Value.IsWildCard();
		}
	};

	auto MakeOperandTypeFromIndex = [&InRegistry](TRigVMTypeIndex InTypeIndex) -> FOperandType
	{
		FOperandType Type;
		Type.Index = InTypeIndex;
		if(InTypeIndex != INDEX_NONE)
		{
			Type.Value = InRegistry->GetType_NoLock(InTypeIndex);
		}
		return Type;
	};

	auto MakeOperandTypeFromProperty = [&InRegistry](const FProperty* InProperty) -> FOperandType
	{
		FName CPPType = NAME_None;
		UObject* CPPTypeObject = nullptr;
		RigVMPropertyUtils::GetTypeFromProperty(InProperty, CPPType, CPPTypeObject);

		FOperandType Type;
		Type.Value = FRigVMTemplateArgumentType(CPPType, CPPTypeObject);
		Type.Index = InRegistry->GetTypeIndex_NoLock(Type.Value);
		return Type;
	};

	auto MakeArrayOf = [&InRegistry](const FOperandType& InElementType) -> FOperandType
	{
		FOperandType Type;
		Type.Index = InElementType.Index != INDEX_NONE ? InRegistry->GetArrayTypeFromBaseTypeIndex_NoLock(InElementType.Index) : INDEX_NONE;
		// Prefer the registry's own array type value, which carries the element type object; ConvertToArray only rewrites
		// the CPPType string and would drop the object for a struct element.
		if(Type.Index != INDEX_NONE)
		{
			Type.Value = InRegistry->GetType_NoLock(Type.Index);
		}
		else
		{
			Type.Value = InElementType.Value;
			Type.Value.ConvertToArray();
		}
		return Type;
	};

	// Resolves the register an operand binds to the way PreCacheSingleMemoryHandle will. Returns false when it
	// cannot be resolved. An external operand that is not bound yet comes back marked skipped.
	auto GetRegisterType = [this, &LocalMemory, &MakeOperandTypeFromProperty, &ForwardedRegisters, &CurrentInstructionIndex, bExternalVariablesBound](const FRigVMOperand& InOperand, FOperandType& OutType, bool bResolveForwarded) -> bool
	{
		OutType = FOperandType();

		const FProperty* Property = nullptr;
		const FRigVMPropertyPath* PropertyPath = nullptr;
		if(InOperand.GetMemoryType() == ERigVMMemoryType::External)
		{
			if(!bExternalVariablesBound)
			{
				OutType.bSkipped = true;
				return true;
			}
			if(!ExternalVariables.IsValidIndex(InOperand.GetRegisterIndex()))
			{
				return false;
			}
			Property = ExternalVariables[InOperand.GetRegisterIndex()].GetProperty();
			if(InOperand.GetRegisterOffset() != INDEX_NONE)
			{
				if(!ExternalPropertyPaths.IsValidIndex(InOperand.GetRegisterOffset()))
				{
					return false;
				}
				PropertyPath = &ExternalPropertyPaths[InOperand.GetRegisterOffset()];
				// An external path that failed to resolve is a variable whose layout no longer matches.
				if(PropertyPath->IsEmpty())
				{
					return false;
				}
			}
		}
		else
		{
			if(!LocalMemory.IsValidIndex(InOperand.GetContainerIndex()))
			{
				return false;
			}
			const FRigVMMemoryStorageStruct* Memory = LocalMemory[InOperand.GetContainerIndex()];
			if(!Memory->IsValidIndex(InOperand.GetRegisterIndex()))
			{
				return false;
			}
			Property = Memory->GetProperty(InOperand.GetRegisterIndex());
			if(bResolveForwarded && InOperand.GetMemoryType() == ERigVMMemoryType::Work)
			{
				const FStructProperty* HandleProperty = CastField<FStructProperty>(Property);
				if(HandleProperty && HandleProperty->Struct == FRigVMForwardedMemoryHandle::StaticStruct())
				{
					// Exactly one callable may own the register over this instruction: with two, the one that was invoked
					// decides what the handle points at, and the check could only guess.
					const TArray<FForwardedRegister, TInlineAllocator<1>>* Owners = ForwardedRegisters.Find(InOperand.GetRegisterIndex());
					const FForwardedRegister* Forwarded = nullptr;
					if(Owners)
					{
						for(const FForwardedRegister& Owner : *Owners)
						{
							if(CurrentInstructionIndex >= Owner.Callable->FirstInstruction && CurrentInstructionIndex <= Owner.Callable->LastInstruction)
							{
								if(Forwarded != nullptr)
								{
									return false;
								}
								Forwarded = &Owner;
							}
						}
					}
					if(Forwarded == nullptr)
					{
						return false;
					}
					const FRigVMOperand& InterfaceOperand = Forwarded->Argument->InterfaceOperand;
					if(InterfaceOperand.GetMemoryType() != ERigVMMemoryType::Work || InterfaceOperand.GetRegisterOffset() != INDEX_NONE || !Memory->IsValidIndex(InterfaceOperand.GetRegisterIndex()))
					{
						return false;
					}
					Property = Memory->GetProperty(InterfaceOperand.GetRegisterIndex());
				}
			}
			if(InOperand.GetRegisterOffset() != INDEX_NONE)
			{
				if(!Memory->GetPropertyPaths().IsValidIndex(InOperand.GetRegisterOffset()))
				{
					return false;
				}
				PropertyPath = &Memory->GetPropertyPaths()[InOperand.GetRegisterOffset()];
				// The binder falls back to the head property for an empty path, so the check does too.
				if(PropertyPath->IsEmpty())
				{
					PropertyPath = nullptr;
				}
			}
		}

		if(PropertyPath)
		{
			// The handle adds the path's offsets to the register's memory, so the path must start at this register:
			// a struct member path names a member of the register's struct, an array or map path names the register itself.
			const FRigVMPropertyPathSegment& FirstSegment = (*PropertyPath)[0];
			const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			const bool bRooted = FirstSegment.Property == Property ||
				(StructProperty && StructProperty->Struct && FirstSegment.Property && StructProperty->Struct->IsChildOf(FirstSegment.Property->GetOwnerStruct()));
			if(!bRooted)
			{
				return false;
			}
			Property = PropertyPath->GetTailProperty();
		}
		if(Property == nullptr)
		{
			return false;
		}

		OutType = MakeOperandTypeFromProperty(Property);
		return true;
	};

	// Exact match needs no registry index. Three tolerances exist, all index based and all on types that are
	// always registered: float against double where the caller converts (Copy targets, and a singleton dispatch's
	// array Execute operand, whose CopyProperty converts element by element - see bAllowFloatingPointCasts below), and
	// execute contexts on Execute ops only, whose register is never dereferenced because the generated wrapper takes
	// the context from InContext. Comparisons and fixed-type ops read the register as-is and get none of these.
	// FRigVMTemplateArgumentType::operator== compares the name only; two types of one name with different type objects
	// are different layouts.
	auto SameValue = [](const FRigVMTemplateArgumentType& InA, const FRigVMTemplateArgumentType& InB) -> bool
	{
		return InA.CPPType == InB.CPPType && InA.CPPTypeObject == InB.CPPTypeObject;
	};

	auto Matches = [&InRegistry, &SameValue](const FOperandType& InRegisterType, const FOperandType& InExpectedType, bool bAllowFloatingPointCasts, bool bAllowExecuteContexts) -> bool
	{
		if(SameValue(InRegisterType.Value, InExpectedType.Value))
		{
			return true;
		}
		// Same registry index is the registry's own proof of same type, stronger than the value: a type built by wrapping
		// (MakeArrayOf) can carry a null CPPTypeObject while the registry still resolved both sides to one index.
		if(InRegisterType.Index != INDEX_NONE && InRegisterType.Index == InExpectedType.Index)
		{
			return true;
		}
		// Otherwise a shared name with a different type object (or no index) is a different layout: refuse it. This is the
		// name-collision guard; it only bites when the indices did not already prove equality above.
		if(InRegisterType.Value.CPPType == InExpectedType.Value.CPPType)
		{
			return false;
		}
		if(InRegisterType.Index == INDEX_NONE || InExpectedType.Index == INDEX_NONE)
		{
			return false;
		}
		if(!bAllowExecuteContexts && InRegistry->IsExecuteType_NoLock(InRegisterType.Index))
		{
			return false;
		}
		if(!bAllowFloatingPointCasts && !bAllowExecuteContexts)
		{
			return false;
		}
		return InRegistry->CanMatchTypes_NoLock(InRegisterType.Index, InExpectedType.Index, bAllowFloatingPointCasts);
	};

	auto LogMismatch = [this](int32 InInstructionIndex, int32 InOperandIndex, const FName& InArgumentName, const FOperandType& InRegisterType, const FOperandType& InExpectedType, bool bRegisterResolved)
	{
		const FString RegisterType = bRegisterResolved ? InRegisterType.Value.CPPType.ToString() : FString(TEXT("<unresolved>"));
		const FString ExpectedType = InExpectedType.IsKnown() ? InExpectedType.Value.CPPType.ToString() : FString(TEXT("<unknown>"));
		UE_LOGF(LogRigVM, Error, "%ls: instruction %d operand %d ('%ls') is bound to a '%ls' register but the instruction expects '%ls'.",
			*GetPathName(), InInstructionIndex, InOperandIndex, *InArgumentName.ToString(), *RegisterType, *ExpectedType);
	};

	// Accepts any of the expected types; Zero is the one op with two (int32 and FName).
	// For an operand whose type cannot be compared yet (its partner is an unbound external): the register still has
	// to exist, since PrepareMemoryForExecution binds it before the second pass.
	auto Resolves = [&GetRegisterType, &LogMismatch](const FRigVMOperand& InOperand, int32 InInstructionIndex, int32 InOperandIndex, const FName& InArgumentName) -> bool
	{
		FOperandType RegisterType;
		if(!GetRegisterType(InOperand, RegisterType, true))
		{
			LogMismatch(InInstructionIndex, InOperandIndex, InArgumentName, RegisterType, FOperandType(), false);
			return false;
		}
		return true;
	};

	auto CheckOperand = [&GetRegisterType, &Matches, &LogMismatch](const FRigVMOperand& InOperand, TConstArrayView<FOperandType> InExpectedTypes, bool bAllowFloatingPointCasts, bool bAllowExecuteContexts, int32 InInstructionIndex, int32 InOperandIndex, const FName& InArgumentName) -> bool
	{
		FOperandType RegisterType;
		if(!GetRegisterType(InOperand, RegisterType, true))
		{
			LogMismatch(InInstructionIndex, InOperandIndex, InArgumentName, RegisterType, InExpectedTypes.Num() > 0 ? InExpectedTypes[0] : FOperandType(), false);
			return false;
		}
		if(RegisterType.bSkipped)
		{
			return true;
		}
		bool bAnyKnownExpected = false;
		for(const FOperandType& ExpectedType : InExpectedTypes)
		{
			if(!ExpectedType.IsKnown())
			{
				continue;
			}
			bAnyKnownExpected = true;
			if(Matches(RegisterType, ExpectedType, bAllowFloatingPointCasts, bAllowExecuteContexts))
			{
				return true;
			}
		}
		// A wildcard expected type means the function's own argument has no resolved type (a latent/lazy pin, e.g. UAF
		// AnimNext) and the wrapper reads the register through the register's own property. The expected type comes
		// from the function definition, not the bytecode. Still fail closed: only accept when the register itself
		// resolved to a concrete, known type. An unresolved or wildcard register against a wildcard expected type is
		// refused.
		if(!bAnyKnownExpected && RegisterType.IsKnown() && RegisterType.Index != INDEX_NONE)
		{
			return true;
		}
		LogMismatch(InInstructionIndex, InOperandIndex, InArgumentName, RegisterType, InExpectedTypes.Num() > 0 ? InExpectedTypes[0] : FOperandType(), true);
		return false;
	};

	auto CheckOperandIs = [&CheckOperand](const FRigVMOperand& InOperand, const FOperandType& InExpectedType, bool bAllowFloatingPointCasts, bool bAllowExecuteContexts, int32 InInstructionIndex, int32 InOperandIndex, const FName& InArgumentName) -> bool
	{
		return CheckOperand(InOperand, MakeArrayView(&InExpectedType, 1), bAllowFloatingPointCasts, bAllowExecuteContexts, InInstructionIndex, InOperandIndex, InArgumentName);
	};

	// In the externals pass only instructions that touch an external variable are revisited.
	auto TouchesExternal = [bExternalVariablesBound](TConstArrayView<FRigVMOperand> InOperands) -> bool
	{
		if(!bExternalVariablesBound)
		{
			return true;
		}
		return InOperands.ContainsByPredicate([](const FRigVMOperand& Operand) { return Operand.GetMemoryType() == ERigVMMemoryType::External; });
	};

	// The compiler places a register in literal memory only for an unlinked input default, and literal memory is owned
	// by the VM and shared by every instance executing in parallel, so it must only ever be read. An operand is rejected
	// wherever the opcode or the C++ definition says it is written: by the opcode, by a unit's compiled-in bIsWritten
	// flag, or by a dispatch's factory argument direction.
	// A write to a forwarded register inside a callable body is not followed to the call site: the compiler itself
	// passes an unlinked input literal straight through to a function whose body modifies it in place.
	auto CheckWritable = [this](const FRigVMOperand& InOperand, int32 InInstructionIndex, int32 InOperandIndex, const FName& InArgumentName) -> bool
	{
		if(InOperand.GetMemoryType() == ERigVMMemoryType::Literal)
		{
			UE_LOGF(LogRigVM, Error, "%ls: instruction %d operand %d ('%ls') writes to literal memory.", *GetPathName(), InInstructionIndex, InOperandIndex, *InArgumentName.ToString());
			return false;
		}
		return true;
	};

	// GetOutputData and GetPrivateData return the register itself and never apply a property path, so an operand read
	// through them must not carry one. The compiler only places paths on inputs and on Copy operands.
	auto CheckNoPropertyPath = [this](const FRigVMOperand& InOperand, int32 InInstructionIndex, int32 InOperandIndex, const FName& InArgumentName) -> bool
	{
		if(InOperand.GetRegisterOffset() != INDEX_NONE)
		{
			UE_LOGF(LogRigVM, Error, "%ls: instruction %d operand %d ('%ls') uses a property path, which this instruction does not apply.", *GetPathName(), InInstructionIndex, InOperandIndex, *InArgumentName.ToString());
			return false;
		}
		return true;
	};

	static const FName ArgName("Arg");
	static const FName ArgAName("ArgA");
	static const FName ArgBName("ArgB");
	static const FName SourceName("Source");
	static const FName TargetName("Target");
	static const FName AName("A");
	static const FName BName("B");
	static const FName ResultName("Result");

	const FOperandType BoolType = MakeOperandTypeFromIndex(RigVMTypeUtils::TypeIndex::Bool);
	const FOperandType Int32Type = MakeOperandTypeFromIndex(RigVMTypeUtils::TypeIndex::Int32);
	const FOperandType Int32ArrayType = MakeOperandTypeFromIndex(RigVMTypeUtils::TypeIndex::Int32Array);
	const FOperandType NameType = MakeOperandTypeFromIndex(RigVMTypeUtils::TypeIndex::FName);
	const FOperandType ZeroTypes[] = { Int32Type, NameType };

	const TArray<const FRigVMFunction*>& Functions = GetFunctions();
	const FRigVMInstructionArray ByteCodeInstructions = ByteCode.GetInstructions();
	for(const FRigVMInstruction& Instruction : ByteCodeInstructions)
	{
		const int32 InstructionIndex = Instruction.Index;
		CurrentInstructionIndex = InstructionIndex;
		switch(Instruction.OpCode)
		{
			case ERigVMOpCode::Execute:
			{
				const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
				if(!Functions.IsValidIndex(Op.CallableIndex))
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d calls function index %d of %d.", *GetPathName(), InstructionIndex, Op.CallableIndex, Functions.Num());
					return false;
				}
				// A function that failed to resolve, or whose definition no longer matches, is skipped at execution,
				// so its operands never bind.
				const FRigVMFunction* Function = Functions[Op.CallableIndex];
				if(Function == nullptr || !InResolvedFunctionFlags.IsValidIndex(Op.CallableIndex) || !InResolvedFunctionFlags[Op.CallableIndex])
				{
					break;
				}
				const FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instruction);

				// Dispatches may carry more operands than arguments (variadic pins repeat one name); units carry exactly as many.
				const bool bOperandCountValid = Function->Factory ? Function->Arguments.Num() <= Operands.Num() : Function->Arguments.Num() == Operands.Num();
				if(!bOperandCountValid)
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d has %d operands for function '%ls' which has %d arguments.", *GetPathName(), InstructionIndex, Operands.Num(), *Function->Name, Function->Arguments.Num());
					return false;
				}
				if(!TouchesExternal(Operands))
				{
					break;
				}

				// A permutation function is only created through GetPermutationName_NoLock, which builds these infos first,
				// so this only reads.
				const TArray<FRigVMTemplateArgumentInfo>* FactoryArgumentInfos = Function->Factory ? &Function->Factory->GetArgumentInfos(InRegistry) : nullptr;

				FFunctionInfo* FunctionInfo = FunctionInfos.Find(Function);
				if(FunctionInfo == nullptr)
				{
					FunctionInfo = &FunctionInfos.Add(Function);
					Function->GetArgumentTypeIndices_NoLock(InRegistry, FunctionInfo->TypeIndices);
					// Units cache their argument names at construction; dispatch permutations do not.
					if(Function->ArgumentNames.Num() == Function->Arguments.Num())
					{
						FunctionInfo->ArgumentNames = Function->ArgumentNames;
					}
					else
					{
						FunctionInfo->ArgumentNames.Reserve(Function->Arguments.Num());
						for(const FRigVMFunctionArgument& Argument : Function->Arguments)
						{
							FunctionInfo->ArgumentNames.Add(FName(Argument.Name));
						}
					}
				}
				const TConstArrayView<FName> FunctionArgumentNames = FunctionInfo->ArgumentNames;

				// One wrapper serves every permutation of a singleton factory and reads each register as it finds it, so the
				// instruction's types are its registers' and must form one permutation of the template (for the array
				// dispatches: Element is the array's element type). The function's own argument types are those of the
				// first permutation and say nothing about this instruction.
				TArray<TRigVMTypeIndex, TInlineAllocator<16>> SingletonTypeIndices;
				TConstArrayView<TRigVMTypeIndex> ArgumentTypeIndices = FunctionInfo->TypeIndices;
				if(Function->Factory && Function->Factory->IsSingleton())
				{
					bool bHasExternalOperand = false;
					for(const FRigVMOperand& Operand : Operands)
					{
						bHasExternalOperand |= Operand.GetMemoryType() == ERigVMMemoryType::External;
					}
					if(bHasExternalOperand && !bExternalVariablesBound)
					{
						// Typed once the externals are bound; the local registers must exist before then.
						for(int32 OperandIndex = 0; OperandIndex < Operands.Num(); OperandIndex++)
						{
							if(!Resolves(Operands[OperandIndex], InstructionIndex, OperandIndex, NAME_None))
							{
								return false;
							}
						}
						break;
					}
					// A permutation-specific function, the compiler's usual choice, carries the exact types. Only the generic
					// first-permutation function, which FindOrAddSingletonDispatchFunction hands out for any type, needs the
					// factory's rule.
					bool bOwnTypesMatch = Operands.Num() == ArgumentTypeIndices.Num();
					for(int32 OperandIndex = 0; bOwnTypesMatch && OperandIndex < Operands.Num(); OperandIndex++)
					{
						FOperandType RegisterType;
						bOwnTypesMatch = GetRegisterType(Operands[OperandIndex], RegisterType, true) && !RegisterType.bSkipped &&
							RegisterType.Index != INDEX_NONE && ArgumentTypeIndices[OperandIndex] != INDEX_NONE &&
							SameValue(RegisterType.Value, InRegistry->GetType_NoLock(ArgumentTypeIndices[OperandIndex]));
					}
					if(!bOwnTypesMatch)
					{
						auto FindArgumentInfo = [FactoryArgumentInfos](const FName& InName) -> const FRigVMTemplateArgumentInfo*
						{
							return FactoryArgumentInfos->FindByPredicate([InName](const FRigVMTemplateArgumentInfo& Info) { return Info.Name == InName; });
						};
						// Register types per factory argument, in operand order. Hidden arguments follow from the visible ones. A
						// dispatch argument is never an execute context (GetTemplate_NoLock refuses them), so such a register is
						// refused here rather than tolerated like a unit's.
						FRigVMTemplateTypeMap Types;
						TArray<FName, TInlineAllocator<8>> ArgumentOrder;
						for(int32 OperandIndex = 0; OperandIndex < Operands.Num(); OperandIndex++)
						{
							const FName ArgumentName = Function->GetArgumentNameForOperandIndex(OperandIndex, Operands.Num(), InRegistry);
							FName FactoryArgumentName = ArgumentName;
							bool bIsArrayElement = false;
							const FRigVMTemplateArgumentInfo* ArgumentInfo = FindArgumentInfo(ArgumentName);
							if(ArgumentInfo == nullptr)
							{
								FString BaseName;
								FString ElementIndex;
								if(ArgumentName.ToString().Split(TEXT("_"), &BaseName, &ElementIndex, ESearchCase::CaseSensitive, ESearchDir::FromEnd) && ElementIndex.IsNumeric())
								{
									FactoryArgumentName = FName(*BaseName);
									ArgumentInfo = FindArgumentInfo(FactoryArgumentName);
									bIsArrayElement = true;
								}
							}
							if(ArgumentInfo == nullptr)
							{
								UE_LOGF(LogRigVM, Error, "%ls: instruction %d operand %d ('%ls') names no argument of '%ls'.", *GetPathName(), InstructionIndex, OperandIndex, *ArgumentName.ToString(), *Function->Name);
								return false;
							}
							if(ArgumentInfo->Direction == ERigVMPinDirection::Hidden)
							{
								continue;
							}
							FOperandType RegisterType;
							if(!GetRegisterType(Operands[OperandIndex], RegisterType, true) || RegisterType.bSkipped)
							{
								LogMismatch(InstructionIndex, OperandIndex, ArgumentName, RegisterType, FOperandType(), false);
								return false;
							}
							if(RegisterType.Index == INDEX_NONE)
							{
								UE_LOGF(LogRigVM, Error, "%ls: instruction %d operand %d ('%ls') is bound to a '%ls' register, a type the registry does not know.", *GetPathName(), InstructionIndex, OperandIndex, *ArgumentName.ToString(), *RegisterType.Value.CPPType.ToString());
								return false;
							}
							if(InRegistry->IsExecuteType_NoLock(RegisterType.Index))
							{
								UE_LOGF(LogRigVM, Error, "%ls: instruction %d operand %d ('%ls') binds an execute context to a dispatch argument.", *GetPathName(), InstructionIndex, OperandIndex, *ArgumentName.ToString());
								return false;
							}
							const TRigVMTypeIndex TypeIndex = bIsArrayElement ? InRegistry->GetArrayTypeFromBaseTypeIndex_NoLock(RegisterType.Index) : RegisterType.Index;
							if(const TRigVMTypeIndex* ExistingTypeIndex = Types.Find(FactoryArgumentName))
							{
								if(*ExistingTypeIndex != TypeIndex)
								{
									LogMismatch(InstructionIndex, OperandIndex, ArgumentName, RegisterType, MakeOperandTypeFromIndex(*ExistingTypeIndex), true);
									return false;
								}
							}
							else
							{
								Types.Add(FactoryArgumentName, TypeIndex);
								ArgumentOrder.Add(FactoryArgumentName);
							}
						}

						// The rule the factory's permutations were generated with, GetPermutationsFromArgumentType, derives every
						// argument from one. Which argument it answers for is the factory's business (array factories answer for
						// their array, If for its values, Select for either side), so each register seeds it in turn and the first
						// derivation every register agrees with wins. Types compare by value: a localized registry can hold a type
						// under more than one index. A factory whose rule answers for none of its arguments has only fixed types,
						// which the function itself carries.
						auto SameType = [&InRegistry, &SameValue](TRigVMTypeIndex InA, TRigVMTypeIndex InB) -> bool
						{
							if(InA == InB)
							{
								return true;
							}
							if(InA == INDEX_NONE || InB == INDEX_NONE)
							{
								return false;
							}
							if(SameValue(InRegistry->GetType_NoLock(InA), InRegistry->GetType_NoLock(InB)))
							{
								return true;
							}
							// The wrapper copies element by element through URigVMMemoryStorage::CopyProperty, which converts
							// float to double and back (scalar and array). The registry encodes exactly that tolerance; nothing
							// else is accepted, since GetTypeIndex-level equality was the SameValue check above.
							return InRegistry->CanMatchTypes_NoLock(InA, InB, true) || InRegistry->CanMatchTypes_NoLock(InB, InA, true);
						};
						const FRigVMTemplateTypeMap* Match = nullptr;
						TArray<FRigVMTemplateTypeMap, TInlineAllocator<1>> Candidates;
						bool bAnyCandidate = false;
						for(const FName& SeedName : ArgumentOrder)
						{
							Candidates.Reset();
							Function->Factory->GetPermutationsFromArgumentType(SeedName, Types.FindChecked(SeedName), Candidates, InRegistry);
							bAnyCandidate |= !Candidates.IsEmpty();
							Match = Candidates.FindByPredicate([&Types, &SameType](const FRigVMTemplateTypeMap& Candidate)
							{
								for(const TPair<FName, TRigVMTypeIndex>& Pair : Types)
								{
									const TRigVMTypeIndex* CandidateTypeIndex = Candidate.Find(Pair.Key);
									if(CandidateTypeIndex == nullptr || !SameType(*CandidateTypeIndex, Pair.Value))
									{
										return false;
									}
								}
								return true;
							});
							if(Match)
							{
								break;
							}
						}
						if(Match)
						{
							// An argument the rule does not mention is one the factory does not vary; the function carries its type.
							SingletonTypeIndices.Reserve(FunctionArgumentNames.Num());
							for(int32 ArgumentIndex = 0; ArgumentIndex < FunctionArgumentNames.Num(); ArgumentIndex++)
							{
								const TRigVMTypeIndex* MatchTypeIndex = Match->Find(FunctionArgumentNames[ArgumentIndex]);
								SingletonTypeIndices.Add(MatchTypeIndex ? *MatchTypeIndex : (ArgumentTypeIndices.IsValidIndex(ArgumentIndex) ? ArgumentTypeIndices[ArgumentIndex] : INDEX_NONE));
							}
							ArgumentTypeIndices = SingletonTypeIndices;
						}
						else if(bAnyCandidate)
						{
							auto DescribeTypes = [&InRegistry](const FRigVMTemplateTypeMap& InTypes) -> FString
							{
								FString Result;
								for(const TPair<FName, TRigVMTypeIndex>& Pair : InTypes)
								{
									Result += FString::Printf(TEXT("%s%s:%s"), Result.IsEmpty() ? TEXT("") : TEXT(", "), *Pair.Key.ToString(), Pair.Value == INDEX_NONE ? TEXT("<none>") : *InRegistry->GetType_NoLock(Pair.Value).CPPType.ToString());
								}
								return Result;
							};
							FString CandidateTypes;
							for(const FRigVMTemplateTypeMap& Candidate : Candidates)
							{
								CandidateTypes += FString::Printf(TEXT("%s[%s]"), CandidateTypes.IsEmpty() ? TEXT("") : TEXT(" "), *DescribeTypes(Candidate));
							}
							UE_LOGF(LogRigVM, Error, "%ls: instruction %d binds registers (%ls) that are not a permutation of dispatch '%ls' (last derivation: %ls).", *GetPathName(), InstructionIndex, *DescribeTypes(Types), *Function->Name, *CandidateTypes);
							return false;
						}
					}
				}

				for(int32 OperandIndex = 0; OperandIndex < Operands.Num(); OperandIndex++)
				{
					// NAME_None means the factory does not support this operand count.
					const FName ArgumentName = Function->GetArgumentNameForOperandIndex(OperandIndex, Operands.Num(), InRegistry);
					if(ArgumentName.IsNone())
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d has %d operands, which function '%ls' does not support.", *GetPathName(), InstructionIndex, Operands.Num(), *Function->Name);
						return false;
					}

					// A variadic operand is labelled '<Argument>_<Index>' (FRigVMBranchInfo::GetFixedArrayLabel) and holds one
					// element of that array argument.
					int32 ArgumentIndex = FunctionArgumentNames.IndexOfByKey(ArgumentName);
					bool bIsArrayElement = false;
					if(ArgumentIndex == INDEX_NONE)
					{
						FString BaseName;
						FString ElementIndex;
						if(ArgumentName.ToString().Split(TEXT("_"), &BaseName, &ElementIndex, ESearchCase::CaseSensitive, ESearchDir::FromEnd) && ElementIndex.IsNumeric())
						{
							ArgumentIndex = FunctionArgumentNames.IndexOfByKey(FName(*BaseName));
							bIsArrayElement = ArgumentIndex != INDEX_NONE;
						}
					}
					if(!ArgumentTypeIndices.IsValidIndex(ArgumentIndex))
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d operand %d ('%ls') names no argument of function '%ls'.", *GetPathName(), InstructionIndex, OperandIndex, *ArgumentName.ToString(), *Function->Name);
						return false;
					}
					const FRigVMFunctionArgument& Argument = Function->Arguments[ArgumentIndex];

					// A unit's compiled-in table says which members the wrapper writes; a dispatch says it through the
					// factory argument direction further down. Written members are read without applying a property path.
					if(!FactoryArgumentInfos && Argument.bIsWritten && (!CheckWritable(Operands[OperandIndex], InstructionIndex, OperandIndex, ArgumentName) || !CheckNoPropertyPath(Operands[OperandIndex], InstructionIndex, OperandIndex, ArgumentName)))
					{
						return false;
					}

					// The wrapper reads sliced state through GetPrivateData(slice), which requires the register to be
					// an array of the argument type; every other argument is read as the argument type itself. A unit's
					// pin property is that type exactly, type object included; a dispatch has only the registry index.
					const FProperty* UnitProperty = Function->Struct ? Function->Struct->FindPropertyByName(ArgumentName) : nullptr;
					FOperandType ExpectedType = UnitProperty ? MakeOperandTypeFromProperty(UnitProperty) : MakeOperandTypeFromIndex(ArgumentTypeIndices[ArgumentIndex]);
					if(bIsArrayElement)
					{
						if(!ExpectedType.Value.IsArray())
						{
							LogMismatch(InstructionIndex, OperandIndex, ArgumentName, FOperandType(), ExpectedType, false);
							return false;
						}
						ExpectedType.Value.ConvertToBaseElement();
						ExpectedType.Index = ExpectedType.Index != INDEX_NONE ? InRegistry->GetBaseTypeFromArrayTypeIndex_NoLock(ExpectedType.Index) : INDEX_NONE;
					}
					bool bIsSliced = Argument.bIsSliced;
					if(FactoryArgumentInfos)
					{
						const FRigVMTemplateArgumentInfo* ArgumentInfo = FactoryArgumentInfos->FindByPredicate([ArgumentName](const FRigVMTemplateArgumentInfo& Info) { return Info.Name == ArgumentName; });
						if(ArgumentInfo)
						{
							bIsSliced = ArgumentInfo->Direction == ERigVMPinDirection::Hidden &&
								Function->Factory && !Function->Factory->HasArgumentMetaData(ArgumentName, FRigVMStruct::SingletonMetaName);
							// An IO argument linked root to root from a constant shares that constant's register (the compiler
							// emits no copy), so only Output and Hidden arguments are held to the literal check.
							// TODO: make FRigVMParserAST::TraverseLink emit a Copy for an IO pin fed from a constant, recook,
							// then hold IO arguments to the check again.
							const bool bIsWritten = ArgumentInfo->Direction == ERigVMPinDirection::Output || ArgumentInfo->Direction == ERigVMPinDirection::Hidden;
							if(bIsWritten && !CheckWritable(Operands[OperandIndex], InstructionIndex, OperandIndex, ArgumentName))
							{
								return false;
							}
							// Output, IO and Hidden arguments are read through GetOutputData or GetPrivateData, which take the
							// register itself without applying a property path.
							const bool bReadsRegisterDirectly = bIsWritten || ArgumentInfo->Direction == ERigVMPinDirection::IO;
							if(bReadsRegisterDirectly && !CheckNoPropertyPath(Operands[OperandIndex], InstructionIndex, OperandIndex, ArgumentName))
							{
								return false;
							}
						}
					}
					if(bIsSliced)
					{
						ExpectedType = MakeArrayOf(ExpectedType);
					}

					// Float/double is tolerated only for a singleton dispatch's array argument: the copy-style wrappers move
					// an array element by element through URigVMMemoryStorage::CopyProperty, which converts the two, and
					// CanMatchTypes allows exactly FloatArray<->DoubleArray there. A scalar float argument (ArrayIterator's
					// Ratio) is read and written as a float, so a double register must not bind to it; a unit reads every
					// register exactly. Keyed off the expected type being an array, not off the factory info, whose
					// TypeIndices member is empty for every normally-built dispatch argument.
					const bool bAllowFloatingPointCasts = Function->Factory && Function->Factory->IsSingleton() && ExpectedType.Value.IsArray();
					if(!CheckOperandIs(Operands[OperandIndex], ExpectedType, bAllowFloatingPointCasts, true, InstructionIndex, OperandIndex, ArgumentName))
					{
						return false;
					}
				}
				break;
			}
			case ERigVMOpCode::InvokeCallable:
			{
				const FRigVMInvokeCallableOp& Op = ByteCode.GetOpAt<FRigVMInvokeCallableOp>(Instruction);
				const FRigVMCallableInfo* Callable = ByteCode.GetCallable(Op.CallableIndex);
				if(Callable == nullptr)
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d invokes an unknown callable.", *GetPathName(), InstructionIndex);
					return false;
				}
				const FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instruction);
				if(Callable->Arguments.Num() != Operands.Num())
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d has %d operands for callable '%ls' which has %d arguments.", *GetPathName(), InstructionIndex, Operands.Num(), *Callable->Name.ToString(), Callable->Arguments.Num());
					return false;
				}
				if(!TouchesExternal(Operands))
				{
					break;
				}
				// The callee reads each argument through its interface register, so the operand must have exactly that
				// register's type. Both sides come from memory, not from the callable's type strings. The
				// forwarded operand receives an FRigVMForwardedMemoryHandle written at the register itself (GetData by
				// register index), so it must be a whole work register of that type, with no path into it.
				FOperandType ForwardedHandleType;
				ForwardedHandleType.Value = FRigVMTemplateArgumentType(FRigVMForwardedMemoryHandle::StaticStruct());
				ForwardedHandleType.Index = InRegistry->GetTypeIndex_NoLock(ForwardedHandleType.Value);
				for(int32 OperandIndex = 0; OperandIndex < Operands.Num(); OperandIndex++)
				{
					const FRigVMCallableArgument& Argument = Callable->Arguments[OperandIndex];
					FOperandType InterfaceType;
					if(!GetRegisterType(Argument.InterfaceOperand, InterfaceType, true) || InterfaceType.bSkipped)
					{
						LogMismatch(InstructionIndex, OperandIndex, Argument.Name, InterfaceType, FOperandType(), false);
						return false;
					}
					if(!CheckOperandIs(Operands[OperandIndex], InterfaceType, false, false, InstructionIndex, OperandIndex, Argument.Name))
					{
						return false;
					}
					FOperandType ForwardedType;
					if(Argument.ForwardedOperand.GetMemoryType() != ERigVMMemoryType::Work ||
						Argument.ForwardedOperand.GetRegisterOffset() != INDEX_NONE ||
						!GetRegisterType(Argument.ForwardedOperand, ForwardedType, false) ||
						!SameValue(ForwardedType.Value, ForwardedHandleType.Value))
					{
						UE_LOGF(LogRigVM, Error, "%ls: instruction %d argument '%ls' forwards into a register that is not a whole work FRigVMForwardedMemoryHandle.", *GetPathName(), InstructionIndex, *Argument.Name.ToString());
						return false;
					}
				}
				break;
			}
			case ERigVMOpCode::Copy:
			{
				const FRigVMCopyOp& Op = ByteCode.GetOpAt<FRigVMCopyOp>(Instruction);
				const FRigVMOperand CopyOperands[] = { Op.Source, Op.Target };
				if(!TouchesExternal(CopyOperands))
				{
					break;
				}
				if(!CheckWritable(Op.Target, InstructionIndex, 1, TargetName))
				{
					return false;
				}
				FOperandType SourceType;
				if(!GetRegisterType(Op.Source, SourceType, true))
				{
					LogMismatch(InstructionIndex, 0, SourceName, SourceType, FOperandType(), false);
					return false;
				}
				if(!SourceType.bSkipped)
				{
					if(!CheckOperandIs(Op.Target, SourceType, true, false, InstructionIndex, 1, TargetName))
					{
						return false;
					}
				}
				else if(!Resolves(Op.Target, InstructionIndex, 1, TargetName))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::Equals:
			case ERigVMOpCode::NotEquals:
			{
				const FRigVMComparisonOp& Op = ByteCode.GetOpAt<FRigVMComparisonOp>(Instruction);
				const FRigVMOperand ComparisonOperands[] = { Op.A, Op.B, Op.Result };
				if(!TouchesExternal(ComparisonOperands))
				{
					break;
				}
				// Identical() runs A's head property (FRigVMMemoryHandle::GetProperty) over both tails, so A may not carry a path.
				if(Op.A.GetRegisterOffset() != INDEX_NONE)
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d compares through a property path, which the comparison would not apply.", *GetPathName(), InstructionIndex);
					return false;
				}
				FOperandType AType;
				if(!GetRegisterType(Op.A, AType, true))
				{
					LogMismatch(InstructionIndex, 0, AName, AType, FOperandType(), false);
					return false;
				}
				// Identical() reads B through A's property, so no float/double tolerance here.
				if(!AType.bSkipped)
				{
					if(!CheckOperandIs(Op.B, AType, false, false, InstructionIndex, 1, BName))
					{
						return false;
					}
				}
				else if(!Resolves(Op.B, InstructionIndex, 1, BName))
				{
					return false;
				}
				if(!CheckWritable(Op.Result, InstructionIndex, 2, ResultName) || !CheckNoPropertyPath(Op.Result, InstructionIndex, 2, ResultName) || !CheckOperandIs(Op.Result, BoolType, false, false, InstructionIndex, 2, ResultName))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::Zero:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instruction);
				if(TouchesExternal(MakeArrayView(&Op.Arg, 1)) && (!CheckWritable(Op.Arg, InstructionIndex, 0, ArgName) || !CheckOperand(Op.Arg, ZeroTypes, false, false, InstructionIndex, 0, ArgName)))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::Increment:
			case ERigVMOpCode::Decrement:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instruction);
				if(TouchesExternal(MakeArrayView(&Op.Arg, 1)) && (!CheckWritable(Op.Arg, InstructionIndex, 0, ArgName) || !CheckOperandIs(Op.Arg, Int32Type, false, false, InstructionIndex, 0, ArgName)))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::BoolFalse:
			case ERigVMOpCode::BoolTrue:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instruction);
				if(TouchesExternal(MakeArrayView(&Op.Arg, 1)) && (!CheckWritable(Op.Arg, InstructionIndex, 0, ArgName) || !CheckOperandIs(Op.Arg, BoolType, false, false, InstructionIndex, 0, ArgName)))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::JumpAbsoluteIf:
			case ERigVMOpCode::JumpForwardIf:
			case ERigVMOpCode::JumpBackwardIf:
			{
				const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instruction);
				if(TouchesExternal(MakeArrayView(&Op.Arg, 1)) && !CheckOperandIs(Op.Arg, BoolType, false, false, InstructionIndex, 0, ArgName))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::BeginBlock:
			{
				const FRigVMBinaryOp& Op = ByteCode.GetOpAt<FRigVMBinaryOp>(Instruction);
				const FRigVMOperand BlockOperands[] = { Op.ArgA, Op.ArgB };
				if(!TouchesExternal(BlockOperands))
				{
					break;
				}
				if(!CheckOperandIs(Op.ArgA, Int32Type, false, false, InstructionIndex, 0, ArgAName) ||
					!CheckOperandIs(Op.ArgB, Int32Type, false, false, InstructionIndex, 1, ArgBName))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::JumpToBranch:
			{
				const FRigVMJumpToBranchOp& Op = ByteCode.GetOpAt<FRigVMJumpToBranchOp>(Instruction);
				if(TouchesExternal(MakeArrayView(&Op.Arg, 1)) && !CheckOperandIs(Op.Arg, NameType, false, false, InstructionIndex, 0, ArgName))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::RunInstructions:
			{
				const FRigVMRunInstructionsOp& Op = ByteCode.GetOpAt<FRigVMRunInstructionsOp>(Instruction);
				if(!TouchesExternal(MakeArrayView(&Op.Arg, 1)))
				{
					break;
				}
				// The execute state is read as the whole register, without applying a property path.
				if(!CheckWritable(Op.Arg, InstructionIndex, 0, ArgName) || !CheckNoPropertyPath(Op.Arg, InstructionIndex, 0, ArgName))
				{
					return false;
				}
				FOperandType ExpectedType;
				ExpectedType.Value = FRigVMTemplateArgumentType(FRigVMInstructionSetExecuteState::StaticStruct());
				ExpectedType.Index = InRegistry->GetTypeIndex_NoLock(ExpectedType.Value);
				if(!CheckOperandIs(Op.Arg, ExpectedType, false, false, InstructionIndex, 0, ArgName))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::SetupTraits:
			{
				const FRigVMSetupTraitsOp& Op = ByteCode.GetOpAt<FRigVMSetupTraitsOp>(Instruction);
				if(TouchesExternal(MakeArrayView(&Op.Arg, 1)) && !CheckOperandIs(Op.Arg, Int32ArrayType, false, false, InstructionIndex, 0, ArgName))
				{
					return false;
				}
				break;
			}
			case ERigVMOpCode::ChangeType:
			{
				// Binds its register but has no implementation (ExecuteInstructions ensures), and no compiler emits it.
				UE_LOGF(LogRigVM, Error, "%ls: instruction %d is a ChangeType op, which is not supported.", *GetPathName(), InstructionIndex);
				return false;
			}
			case ERigVMOpCode::JumpAbsolute:
			case ERigVMOpCode::JumpForward:
			case ERigVMOpCode::JumpBackward:
			case ERigVMOpCode::Exit:
			case ERigVMOpCode::EndBlock:
			case ERigVMOpCode::InvokeEntry:
			{
				// No operand.
				break;
			}
			default:
			{
				// Invalid and every deprecated op code: InstructionOpEval asserts on them.
				UE_LOGF(LogRigVM, Error, "%ls: instruction %d has op code %d, which is not supported.", *GetPathName(), InstructionIndex, (int32)Instruction.OpCode);
				return false;
			}
		}
	}

	return true;
}

const URigVMHost* URigVM::GetHostCDO() const
{
	return GetTypedOuter<const URigVMHost>();
}

void URigVM::Reset_Internal()
{
	CachedVMHash = 0;
	CachedCanonicalVMHash = 0;
	FunctionNamesStorage.Reset();
	FunctionsStorage.Reset();
	FactoriesStorage.Reset();
	ResolvedFunctionFlags.Reset();
	ExternalPropertyPathDescriptions.Reset();
	ExternalPropertyPaths.Reset();
	ByteCodeStorage.Reset();
	Instructions.Reset();
	Parameters.Reset();
	ParametersNameMap.Reset();

	FunctionNamesPtr = &FunctionNamesStorage;
	FunctionsPtr = &FunctionsStorage;
	FactoriesPtr = &FactoriesStorage;
	ByteCodePtr = &ByteCodeStorage;

	ExternalVariables.Reset();
	LazyBranches.Reset();

	InvalidateCachedMemory_Internal();
	LocalizedRegistry.Reset();
}

void URigVM::Reset(FRigVMExtendedExecuteContext& Context)
{
	Reset_Internal();
	InvalidateCachedMemory(Context);
}

void URigVM::Empty(FRigVMExtendedExecuteContext& Context)
{
	FunctionNamesStorage.Empty();
	FunctionsStorage.Empty();
	FactoriesStorage.Empty();
	ExternalPropertyPathDescriptions.Empty();
	ExternalPropertyPaths.Empty();
	ByteCodeStorage.Empty();
	Instructions.Empty();
	Parameters.Empty();
	ParametersNameMap.Empty();
	ExternalVariables.Empty();

	InvalidateCachedMemory(Context);

	Context.ExternalVariableRuntimeData.Reset();
}

int32 URigVM::AddRigVMFunction(UScriptStruct* InRigVMStruct, const FName& InMethodName)
{
	if (!IsValid(InRigVMStruct))
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot add a function. InRigVMStruct is invalid."));
		return INDEX_NONE;
	}

	const FString FunctionKey = FString::Printf(TEXT("F%s::%s"), *InRigVMStruct->GetName(), *InMethodName.ToString());
	return AddRigVMFunction(FunctionKey);
}

int32 URigVM::AddRigVMFunction(const FString& InFunctionName)
{
	const FName FunctionFName = *InFunctionName;
	const int32 FunctionIndex = GetFunctionNames().Find(FunctionFName);
	if (FunctionIndex != INDEX_NONE)
	{
		return FunctionIndex;
	}
	return AddRigVMFunctionImpl(FunctionFName, InFunctionName);
}

int32 URigVM::AddRigVMFunction(const FName& InFunctionFName)
{
	const int32 FunctionIndex = GetFunctionNames().Find(InFunctionFName);
	if (FunctionIndex != INDEX_NONE)
	{
		return FunctionIndex;
	}
	return AddRigVMFunctionImpl(InFunctionFName, InFunctionFName.ToString());
}

int32 URigVM::AddRigVMFunctionImpl(const FName& InFunctionFName, const FString& InFunctionName)
{
	const FRigVMFunction* Function = nullptr;
	if(LocalizedRegistry.IsValid())
	{
		Function = LocalizedRegistry.Get()->FindFunction_NoLock(*InFunctionName);
	}
	else
	{
		Function = FRigVMRegistry_RWLock::Get().FindFunction(*InFunctionName);
	}
	if (Function == nullptr)
	{
		return INDEX_NONE;
	}

	GetFunctionNames().Add(InFunctionFName);
	GetFactories().Add(Function->Factory);
	return GetFunctions().Add(Function);
}

FString URigVM::GetRigVMFunctionName(int32 InFunctionIndex) const
{
	const TArray<FName>& FunctionNames = GetFunctionNames();
	if (!FunctionNames.IsValidIndex(InFunctionIndex))
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(FString::Printf(TEXT("Cannot get the function name. InFunctionIndex %d is not a valid index in function names."), InFunctionIndex));
		return FString();
	}

	return FunctionNames[InFunctionIndex].ToString();
}

#if WITH_EDITOR
bool URigVM::IsNativizedInstruction(int32 InInstructionIndex) const
{
	const FRigVMByteCode& ByteCode = GetByteCode();
	const FRigVMInstructionArray InstructionArray = ByteCode.GetInstructions();
	if (!InstructionArray.IsValidIndex(InInstructionIndex))
	{
		return false;
	}

	const FRigVMInstruction& Instruction = InstructionArray[InInstructionIndex];
	if (Instruction.OpCode != ERigVMOpCode::Execute)
	{
		return false;
	}

	// The op carries only a function index, so resolve the name back to its struct - the function
	// table itself may not have been resolved yet.
	const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
	const TArray<FName>& FunctionNames = GetFunctionNames();
	if (!FunctionNames.IsValidIndex(Op.CallableIndex))
	{
		return false;
	}

	const FRigVMFunction* Function = FRigVMRegistry::Get().FindFunction(*FunctionNames[Op.CallableIndex].ToString());
	return Function && FRigVMRegistry::IsNativizedCallableStruct(Function->Struct);
}
#endif

FRigVMMemoryStorageStruct* URigVM::GetMemoryByType(FRigVMExtendedExecuteContext& Context, ERigVMMemoryType InMemoryType/*, bool bCreateIfNeeded*/)
{
	FRigVMMemoryStorageStruct* MemoryStorage = nullptr;

	switch(InMemoryType)
	{
		case ERigVMMemoryType::Literal:
		{
			MemoryStorage = GetLiteralMemory();
			break;
		}

		case ERigVMMemoryType::Work:
		{
			MemoryStorage = &Context.WorkMemoryStorage;
			break;
		}

		case ERigVMMemoryType::Debug:
		{
			MemoryStorage = &Context.DebugMemoryStorage;
			break;
		}

		default:
		{
			break;
		}
	}

	return MemoryStorage;
}

const FRigVMMemoryStorageStruct* URigVM::GetMemoryByType(const FRigVMExtendedExecuteContext& Context, ERigVMMemoryType InMemoryType) const
{
	return const_cast<URigVM*>(this)->GetMemoryByType(const_cast<FRigVMExtendedExecuteContext&>(Context), InMemoryType/*, false*/);
}

FRigVMMemoryStorageStruct* URigVM::CreateDebugMemory(FRigVMExtendedExecuteContext& Context)
{
#if WITH_EDITOR
	// first find all properties on the work memory which are used by any input or output operand
	// on the bytecode while skipping execute contexts.
	TMap<FRigVMOperand, FRigVMOperand> OperandMap;
	TSet<int32> WorkPropertyIndices;
	const FRigVMByteCode& ByteCode = GetByteCode();
	for (int32 Index = 0; Index < ByteCode.GetNumInstructions(); Index++)
	{
		const FRigVMOperandArray InputOperands = ByteCode.GetInputOperands(Index);
		const FRigVMOperandArray OutputOperands = ByteCode.GetOutputOperands(Index);
		for (int32 Phase = 0; Phase < 2; Phase++)
		{
			const FRigVMOperandArray& Operands = Phase == 0 ? InputOperands : OutputOperands;
			for (const FRigVMOperand& Operand : Operands)
			{
				if (Operand.GetMemoryType() != ERigVMMemoryType::Work)
				{
					continue;
				}
				
				// ignore the register offset / property paths since we need the whole operand's memory
				bool bAlreadyExistedInList = false;
				const int32 DebugOperandIndex = WorkPropertyIndices.Add(Operand.GetRegisterIndex(), &bAlreadyExistedInList).AsInteger();
				if (bAlreadyExistedInList)
				{
					continue;
				}
				
				OperandMap.Add(
					FRigVMOperand(ERigVMMemoryType::Work, Operand.GetRegisterIndex()),
					FRigVMOperand(ERigVMMemoryType::Debug, DebugOperandIndex));
			}
		}
	}

	const FRigVMMemoryStorageStruct& WorkMemory = GetDefaultWorkMemory();

	// create a debug property for each operand
	TArray<FRigVMPropertyDescription> PropertyDescriptions;
	for (const int32& WorkPropertyIndex : WorkPropertyIndices)
	{
		 if (!WorkMemory.IsValidIndex(WorkPropertyIndex))
		 {
			 continue;
		 }
		
		const FProperty* Property = WorkMemory.GetProperty(WorkPropertyIndex);
		check(Property);

		FString PropertyCPPType = RigVMTypeUtils::GetCPPTypeFromProperty(Property);
		UObject* CPPTypeObject = RigVMTypeUtils::GetCPPTypeObjectFromProperty(Property);

		// ignore any execute types
		if (const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(CPPTypeObject))
		{
			if (ScriptStruct->IsChildOf(FRigVMExecutePin::StaticStruct()))
			{
				continue;
			}
			PropertyCPPType = RigVMTypeUtils::GetUniqueStructTypeName(ScriptStruct);
		}
		const FString CPPType = RigVMTypeUtils::ArrayTypeFromBaseType(PropertyCPPType);

		FRigVMPropertyDescription PropertyDescription(Property->GetFName(), CPPType, CPPTypeObject, TEXT("()"), true);
		PropertyDescriptions.Add(PropertyDescription);
	}

	FRigVMMemoryStorageStruct DebugMemory;
	DebugMemory.AddProperties(PropertyDescriptions);

	Context.DebugMemoryStorage = DebugMemory;
	Context.DebuggedOperands.Reset();
	Context.OperandToDebugRegister = OperandMap;
#endif
	return &Context.DebugMemoryStorage; 
}

void URigVM::GenerateMemoryType(FRigVMExtendedExecuteContext& Context, ERigVMMemoryType InMemoryType, const TArray<FRigVMPropertyDescription>* InProperties)
{
	GenerateDefaultMemoryType(InMemoryType, InProperties);

	switch (InMemoryType)
	{
	case ERigVMMemoryType::Work:
	{
		Context.WorkMemoryStorage = DefaultWorkMemoryStorage;
		break;
	}

	case ERigVMMemoryType::Debug:
	{
		// debug memory is managed by the context of the host.
		break;
	}

	default:
	{
		break;
	}
	}
}

void URigVM::GenerateDefaultMemoryType(ERigVMMemoryType InMemoryType, const TArray<FRigVMPropertyDescription>* InProperties)
{
	FRigVMMemoryStorageStruct* Memory = nullptr;

	switch (InMemoryType)
	{
		case ERigVMMemoryType::Literal:
		{
			Memory = &LiteralMemoryStorage;
			break;
		}

		case ERigVMMemoryType::Work:
		{
			Memory = &DefaultWorkMemoryStorage;
			break;
		}

#if WITH_EDITOR
		case ERigVMMemoryType::Debug:
		{
			Memory = &DefaultDebugMemoryStorage_DEPRECATED;
			break;
		}
#endif

		default:
		{
			break;
		}
	}

	if (Memory != nullptr)
	{
		*Memory = (InProperties != nullptr) ? FRigVMMemoryStorageStruct(InMemoryType, *InProperties) : FRigVMMemoryStorageStruct(InMemoryType);
	}
}

FRigVMMemoryStorageStruct* URigVM::GetDefaultMemoryByType(ERigVMMemoryType InMemoryType)
{
	FRigVMMemoryStorageStruct* MemoryStorage = nullptr;

	switch (InMemoryType)
	{
		case ERigVMMemoryType::Literal:
		{
			MemoryStorage = &LiteralMemoryStorage;
			break;
		}

		case ERigVMMemoryType::Work:
		{
			MemoryStorage = &DefaultWorkMemoryStorage;
			break;
		}

		case ERigVMMemoryType::Debug:
		{
#if WITH_EDITOR
			MemoryStorage = &DefaultDebugMemoryStorage_DEPRECATED;
#endif
			break;
		}

		default:
		{
			break;
		}
	}

	return MemoryStorage;
}

const FRigVMMemoryStorageStruct* URigVM::GetDefaultMemoryByType(ERigVMMemoryType InMemoryType) const
{
	return const_cast<URigVM*>(this)->GetDefaultMemoryByType(InMemoryType/*, false*/);
}

void URigVM::ClearMemory_Internal()
{
	// At one point our memory objects were saved with RF_Public, so to truly clear them, we have to also clear the flags
	// RF_Public will make them stay around as zombie unreferenced objects, and get included in SavePackage and cooking.
	// Clear their flags so they are not included by editor or cook SavePackage calls.

	// we now make sure that only the literal memory object on the CDO is marked as RF_Public
	// and work memory objects are no longer marked as RF_Public
	// We don't do this for packaged builds, though.

#if WITH_EDITOR
	// Running with `-game` will set GIsEditor to nullptr.
	if (GIsEditor)
	{
		TArray<UObject*> SubObjects;
		GetObjectsWithOuter(GetOuter(), SubObjects);
		for (UObject* SubObject : SubObjects)
		{
			if (URigVMMemoryStorage* MemoryObject = Cast<URigVMMemoryStorage>(SubObject))
			{
				// we don't care about memory type here because
				// 
				// if "this" is not CDO, its subobjects will not include the literal memory and
				// thus only clears the flag for work mem
				// 
				// if "this" is CDO, its subobjects will include the literal memory and this allows
				// us to actually clear the literal memory
				MemoryObject->ClearFlags(RF_Public);
			}
		}
	}
#endif

	LiteralMemoryStorage = FRigVMMemoryStorageStruct(ERigVMMemoryType::Invalid);
	DefaultWorkMemoryStorage = FRigVMMemoryStorageStruct(ERigVMMemoryType::Invalid);
#if WITH_EDITOR
	DefaultDebugMemoryStorage_DEPRECATED = FRigVMMemoryStorageStruct(ERigVMMemoryType::Invalid);
#endif

	InvalidateCachedMemory_Internal();
}

void URigVM::ClearMemory(FRigVMExtendedExecuteContext& Context)
{
	ClearMemory_Internal();

	Context.WorkMemoryStorage = FRigVMMemoryStorageStruct(ERigVMMemoryType::Invalid);
	Context.DebugMemoryStorage = FRigVMMemoryStorageStruct(ERigVMMemoryType::Invalid);

	InvalidateCachedMemory(Context);
}

const FRigVMInstructionArray& URigVM::GetInstructions()
{
	return Instructions;
}

bool URigVM::ContainsEntry(const FName& InEntryName) const
{
	const FRigVMByteCode& ByteCode = GetByteCode();
	return ByteCode.FindEntryIndex(InEntryName) != INDEX_NONE;
}

int32 URigVM::FindEntry(const FName& InEntryName) const
{
	const FRigVMByteCode& ByteCode = GetByteCode();
	return ByteCode.FindEntryIndex(InEntryName);
}

const TArray<FName>& URigVM::GetEntryNames() const
{
	EntryNames.Reset();
	
	const FRigVMByteCode& ByteCode = GetByteCode();
	for (int32 EntryIndex = 0; EntryIndex < ByteCode.NumEntries(); EntryIndex++)
	{
		EntryNames.Add(ByteCode.GetEntry(EntryIndex).Name);
	}

	return EntryNames;
}

bool URigVM::CanExecuteEntry(const FRigVMExtendedExecuteContext& Context, const FName& InEntryName, bool bLogErrorForMissingEntry) const
{
	const int32 EntryIndex = FindEntry(InEntryName);
	if(EntryIndex == INDEX_NONE)
	{
		if(bLogErrorForMissingEntry)
		{
			static constexpr TCHAR MissingEntry[] = TEXT("Entry('%s') cannot be found.");
			Context.GetPublicData<>().Logf(EMessageSeverity::Error, MissingEntry, *InEntryName.ToString());
		}
		return false;
	}
	
	if(Context.EntriesBeingExecuted.Contains(EntryIndex))
	{
		TArray<FString> EntryNamesBeingExecuted;
		for(const int32 EntryBeingExecuted : Context.EntriesBeingExecuted)
		{
			EntryNamesBeingExecuted.Add(GetEntryNames()[EntryBeingExecuted].ToString());
		}
		EntryNamesBeingExecuted.Add(InEntryName.ToString());

		static constexpr TCHAR RecursiveEntry[] = TEXT("Entry('%s') is being invoked recursively (%s).");
		Context.GetPublicData<>().Logf(EMessageSeverity::Error, RecursiveEntry, *InEntryName.ToString(), *RigVMStringUtils::JoinStrings(EntryNamesBeingExecuted, TEXT(" -> ")));
		return false;
	}

	return true;
}

#if WITH_EDITOR

bool URigVM::ResumeExecution(FRigVMExtendedExecuteContext& Context, const FName& InEntryName)
{
	return false;
}

#endif 

const TArray<FRigVMParameter>& URigVM::GetParameters() const
{
	return Parameters;
}

FRigVMParameter URigVM::GetParameterByName(const FName& InParameterName)
{
	if (ParametersNameMap.Num() == Parameters.Num())
	{
		const int32* ParameterIndex = ParametersNameMap.Find(InParameterName);
		if (ParameterIndex)
		{
			Parameters[*ParameterIndex].GetScriptStruct();
			return Parameters[*ParameterIndex];
		}
		return FRigVMParameter();
	}

	for (FRigVMParameter& Parameter : Parameters)
	{
		if (Parameter.GetName() == InParameterName)
		{
			Parameter.GetScriptStruct();
			return Parameter;
		}
	}

	return FRigVMParameter();
}

bool URigVM::ResolveFunctionsIfRequired()
{
	// only create the function resolval lock if we are running
	// on the global registry.
#if WITH_EDITOR
	TUniquePtr<UE::TScopeLock<FTransactionallySafeCriticalSection>> ResolveFunctionsScopeLock;
	if(!LocalizedRegistry.IsValid())
	{
		ResolveFunctionsScopeLock = MakeUnique<UE::TScopeLock<FTransactionallySafeCriticalSection>>(ResolveFunctionsMutex);
	}
#endif
	
	bool bSuccess = true;
	
	if (GetFunctions().Num() != GetFunctionNames().Num())
	{
		GetFunctions().Reset();
		GetFunctions().SetNumZeroed(GetFunctionNames().Num());
		GetFactories().Reset();
		GetFactories().SetNumZeroed(GetFunctionNames().Num());

		FRigVMUserDefinedTypeResolver TypeResolver;
		if (const URigVMHost* HostCDO = GetHostCDO())
		{
			TypeResolver = FRigVMUserDefinedTypeResolver([HostCDO](const FString& InTypeName) -> UObject*
			{
				return HostCDO->ResolveUserDefinedTypeById(InTypeName);
			});
		}

		UE_RIGVM_GET_READ_REGISTRY_CONTEXT();
		
		TArray<FName>& FunctionNames = GetFunctionNames();
		for (int32 FunctionIndex = 0; FunctionIndex < FunctionNames.Num(); FunctionIndex++)
		{
			const FString FunctionNameString = FunctionNames[FunctionIndex].ToString();
			if(const FRigVMFunction* Function = RegistryHandle->FindFunction_NoLock(*FunctionNameString, TypeResolver))
			{
				GetFunctions()[FunctionIndex] = Function;
				GetFactories()[FunctionIndex] = Function->Factory;
				
				// update the name in the function name list. the resolved function
				// may differ since it may rely on a core redirect.
				if(!FunctionNameString.Equals(Function->Name, ESearchCase::CaseSensitive))
				{
					FunctionNames[FunctionIndex] = *Function->Name;
					UE_LOGF(LogRigVM, Verbose, "Redirected function '%ls' to '%ls' for VM '%ls'", *FunctionNameString, *Function->Name, *GetPathName());
				}
			}
			else
			{
				// We cannot recover from missing functions.
				UE_LOGF(LogRigVM, Error, "No handler found for function '%ls' for VM '%ls'", *FunctionNameString, *GetPathName());

				// Print more information to help with debugging
				if (LocalizedRegistry.IsValid())
				{
					for (int32 FactoryIndex = 0; FactoryIndex < LocalizedRegistry->GetFactories_NoLock().Num(); FactoryIndex++)
					{
						const FRigVMDispatchFactory* AvailableFactory = LocalizedRegistry->GetFactories_NoLock()[FactoryIndex];
						UE_LOGF(LogRigVM, Error, "Available factory [%03d] '%ls' for VM '%ls'", FactoryIndex, *AvailableFactory->GetFactoryName().ToString(), *GetPathName());
					}
					for (const FRigVMFunction& AvailableFunction : LocalizedRegistry->GetFunctions_NoLock())
					{
						UE_LOGF(LogRigVM, Error, "Available function [%03d] '%ls' for VM '%ls'", AvailableFunction.Index, *AvailableFunction.Name, *GetPathName());
					}
				}
				
				bSuccess = false;
			}
		}
	}

	return bSuccess;
}

void URigVM::RefreshInstructionsIfRequired()
{
	if (GetByteCode().Num() == 0 && Instructions.Num() > 0)
	{
		Instructions.Reset();
	}
	else if (Instructions.Num() == 0)
	{
		Instructions = GetByteCode().GetInstructions();
	}
}

void URigVM::InvalidateCachedMemory_Internal()
{
	FirstHandleForInstruction.Reset();
	MemoryHandleCount = 0;
	ExternalPropertyPaths.Reset();
	LazyBranches.Reset();
	PreCachedMemoryHandles.Reset();
	PreCachedMemoryHandlesMemoryType.Reset();
}

void URigVM::CheckSharedCacheLockHeld() const
{
	checkf(SharedCacheLockOwnerThreadId == (int32)FPlatformTLS::GetCurrentThreadId(),
		TEXT("%ls: SharedCacheMutex must be held by the calling thread here."), *GetPathName());
}

void URigVM::InvalidateCachedMemory(FRigVMExtendedExecuteContext& Context)
{
	UE::TWriteScopeLock<FTransactionallySafeRWLock> SharedCacheLock(SharedCacheMutex);
	TGuardValue<int32> SharedCacheOwnerGuard(SharedCacheLockOwnerThreadId, (int32)FPlatformTLS::GetCurrentThreadId());

	InvalidateCachedMemory_Internal();
	Context.InvalidateCachedMemory();
}

void URigVM::InstructionOpEval(
	FRigVMExtendedExecuteContext& Context,
	FRigVMRegistryHandle& RegistryHandle,
	int32 InstructionIndex,
	int32 InHandleBaseIndex,
	const TFunctionRef<void(
		FRigVMExtendedExecuteContext& /*Context*/,
		FRigVMRegistryHandle& /*RegistryHandle*/,
		int32 /*InstructionIndex*/,
		int32 /*InHandleIndex*/,
		const FRigVMBranchInfoKey& /*InBranchInfoKey*/,
		const FRigVMOperand& /*InArg*/
	)>& InOpFunc)
{
	const FRigVMByteCode& ByteCode = GetByteCode();
	const TArray<const FRigVMFunction*>& Functions = GetFunctions();

	const FRigVMInstruction& Instruction = Instructions[InstructionIndex]; 
	const ERigVMOpCode OpCode = Instruction.OpCode;

	if (OpCode == ERigVMOpCode::Execute)
	{
		const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
		FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instruction);
		// Skipped at execution, so no handles either; URigVM::ValidateOperandTypes_NoLock skips the same instructions.
		const FRigVMFunction* Function = Functions[Op.CallableIndex];
		if(Function == nullptr || !ResolvedFunctionFlags.IsValidIndex(Op.CallableIndex) || !ResolvedFunctionFlags[Op.CallableIndex])
		{
			return;
		}

		if (Function->Factory)
		{
			checkf(Function->Arguments.Num() <= Operands.Num(), TEXT("%s: invalid number of operands (%d) for dispatch '%s' - expected at least (%d)."), *GetPathName(), Operands.Num(), *Function->GetName(), Function->Arguments.Num());
		}
		else
		{
			checkf(Function->Arguments.Num() == Operands.Num(), TEXT("%s: invalid number of operands (%d) for function '%s' - expected (%d)."), *GetPathName(), Operands.Num(), *Function->GetName(), Function->Arguments.Num());
		}
		
		for (int32 ArgIndex = 0; ArgIndex < Operands.Num(); ArgIndex++)
		{
			InOpFunc(
				Context,
				RegistryHandle,
				InstructionIndex,
				InHandleBaseIndex++,
				{ InstructionIndex, ArgIndex, Function->GetArgumentNameForOperandIndex(ArgIndex, Operands.Num(), RegistryHandle) },
				Operands[ArgIndex]);
		}
	}
	else if (OpCode == ERigVMOpCode::InvokeCallable)
	{
		const FRigVMInvokeCallableOp& Op = ByteCode.GetOpAt<FRigVMInvokeCallableOp>(Instruction);
		FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instruction);
		const FRigVMCallableInfo* Callable = ByteCode.GetCallable(Op.CallableIndex);
		if(Callable == nullptr)
		{
			return;
		}

		checkf(Callable->Arguments.Num() == Operands.Num(), TEXT("%s: invalid number of operands (%d) for callable '%s' - expected (%d)."), *GetPathName(), Operands.Num(), *Callable->Name.ToString(), Callable->Arguments.Num());
		
		int32 TotalArgIndex = 0;
		for (int32 ArgIndex = 0; ArgIndex < Operands.Num(); ArgIndex++, TotalArgIndex++)
		{
			InOpFunc(
				Context,
				RegistryHandle,
				InstructionIndex,
				InHandleBaseIndex++,
				{ InstructionIndex, TotalArgIndex, Callable->Arguments[ArgIndex].Name },
				Operands[ArgIndex]);
		}
	}
	else
	{
		switch (OpCode)
		{
		case ERigVMOpCode::Zero:
		case ERigVMOpCode::BoolFalse:
		case ERigVMOpCode::BoolTrue:
		case ERigVMOpCode::Increment:
		case ERigVMOpCode::Decrement:
		{
			const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instruction);
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex, {}, Op.Arg);
			break;
		}
		case ERigVMOpCode::Copy:
		{
			const FRigVMCopyOp& Op = ByteCode.GetOpAt<FRigVMCopyOp>(Instruction);
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex + 0, {}, Op.Source);
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex + 1, {}, Op.Target);
			break;
		}
		case ERigVMOpCode::Equals:
		case ERigVMOpCode::NotEquals:
		{
			const FRigVMComparisonOp& Op = ByteCode.GetOpAt<FRigVMComparisonOp>(Instruction);
			FRigVMOperand Arg = Op.A;
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex + 0, {}, Arg);
			Arg = Op.B;
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex + 1, {}, Arg);
			Arg = Op.Result;
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex + 2, {}, Arg);
			break;
		}
		case ERigVMOpCode::JumpAbsolute:
		case ERigVMOpCode::JumpForward:
		case ERigVMOpCode::JumpBackward:
		{
			break;
		}
		case ERigVMOpCode::JumpAbsoluteIf:
		case ERigVMOpCode::JumpForwardIf:
		case ERigVMOpCode::JumpBackwardIf:
		{
			const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instruction);
			const FRigVMOperand& Arg = Op.Arg;
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex, {}, Arg);
			break;
		}
		case ERigVMOpCode::ChangeType:
		{
			const FRigVMChangeTypeOp& Op = ByteCode.GetOpAt<FRigVMChangeTypeOp>(Instruction);
			const FRigVMOperand& Arg = Op.Arg;
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex, {}, Arg);
			break;
		}
		case ERigVMOpCode::Exit:
		{
			break;
		}
		case ERigVMOpCode::BeginBlock:
		{
			const FRigVMBinaryOp& Op = ByteCode.GetOpAt<FRigVMBinaryOp>(Instruction);
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex + 0, {}, Op.ArgA);
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex + 1, {}, Op.ArgB);
			break;
		}
		case ERigVMOpCode::EndBlock:
		{
			break;
		}
		case ERigVMOpCode::InvokeEntry:
		{
			break;
		}
		case ERigVMOpCode::JumpToBranch:
		{
			const FRigVMJumpToBranchOp& Op = ByteCode.GetOpAt<FRigVMJumpToBranchOp>(Instruction);
			const FRigVMOperand& Arg = Op.Arg;
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex, {}, Arg);
			break;
		}
		case ERigVMOpCode::RunInstructions:
		{
			const FRigVMRunInstructionsOp& Op = ByteCode.GetOpAt<FRigVMRunInstructionsOp>(Instruction);
			const FRigVMOperand& Arg = Op.Arg;
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex, {}, Arg);
			break;
		}
		case ERigVMOpCode::SetupTraits:
		{
			const FRigVMSetupTraitsOp& Op = ByteCode.GetOpAt<FRigVMSetupTraitsOp>(Instruction);
			const FRigVMOperand& Arg = Op.Arg;
			InOpFunc(Context, RegistryHandle, InstructionIndex, InHandleBaseIndex, {}, Arg);
			break;
		}
		case ERigVMOpCode::Invalid:
		default:
		{
			checkNoEntry();
			break;
		}
		}
	}
}

void URigVM::PrepareMemoryForExecution(FRigVMExtendedExecuteContext& Context)
{
	ensureMsgf(Context.ExecutingThreadId == FPlatformTLS::GetCurrentThreadId(), TEXT("RigVM::PrepareMemoryForExecution from multiple threads (%d and %d)"), Context.ExecutingThreadId, (int32)FPlatformTLS::GetCurrentThreadId());

	// Requires SharedCacheMutex, which is why this uses the non-locking internals below. Initialize_NoLock
	// is the only caller today, but being private is not a barrier: the class grants friendship to
	// URigVMCompiler, FRigVMCompilerWorkData and FRigVMCodeConverter. The check states the requirement
	// rather than assuming it, so such a call fails loudly instead of tearing the handle cache.
	CheckSharedCacheLockHeld();

	InvalidateCachedMemory_Internal();
	Context.InvalidateCachedMemory();

	if (URigVMHost* CDO = Cast<URigVMHost>(GetOuter()))
	{
		FRigVMExtendedExecuteContext& ExtendedExecuteContext = CDO->GetRigVMExtendedExecuteContext();

		// update the VM's external variables
		ClearExternalVariables_NoLock(ExtendedExecuteContext);
		SetExternalVariableDefs_NoLock(CDO->GetExternalVariablesImpl(false));
	}

	if (Instructions.Num() == 0)
	{
		return;
	}

	RefreshExternalPropertyPaths();

	FRigVMByteCode& ByteCode = GetByteCode();

	// force to update the map of branch infos once
	(void)ByteCode.GetBranchInfo({ 0, 0 });

	const int32 LazyBranchSize = GetByteCode().BranchInfos.Num();
	LazyBranches.Reset(LazyBranchSize);
	LazyBranches.SetNumZeroed(LazyBranchSize);

	// Make sure we have enough room to prevent repeated allocations.
	FirstHandleForInstruction.Reset(Instructions.Num() + 1);

	TUniquePtr<FRigVMRegistryReadLock> RegistryReadLock;
	if(!LocalizedRegistry.IsValid())
	{
		RegistryReadLock = MakeUnique<FRigVMRegistryReadLock>();
	}
	FRigVMRegistryHandle& RegistryHandle = RegistryReadLock.IsValid() ? *RegistryReadLock.Get() : LocalizedRegistry->GetHandle_NoLock();

	// Count how many handles we need and set up the indirection offsets for the handles.
	int32 HandleCount = 0;
	FirstHandleForInstruction.Add(0);
	for (int32 InstructionIndex = 0; InstructionIndex < Instructions.Num(); InstructionIndex++)
	{
		InstructionOpEval(Context, RegistryHandle, InstructionIndex, INDEX_NONE,
			[&HandleCount](FRigVMExtendedExecuteContext&, const FRigVMRegistryHandle&, int32, int32, const FRigVMBranchInfoKey&, const FRigVMOperand& InArg)
			{
				HandleCount++;
			});
		FirstHandleForInstruction.Add(HandleCount);
	}

	MemoryHandleCount = HandleCount;
	PreCachedMemoryHandles.Reset(MemoryHandleCount);
	PreCachedMemoryHandlesMemoryType.Reset(MemoryHandleCount);
}

void URigVM::CacheMemoryHandles(FRigVMExtendedExecuteContext& Context)
{
	const int32 NumInstructions = Instructions.Num();
	if (NumInstructions == 0)
	{
		return;
	}

	check((NumInstructions + 1) == FirstHandleForInstruction.Num());

	if (PreCachedMemoryHandles.Num() == MemoryHandleCount)
	{
		return;
	}

	// Allocate all the space and zero it out to ensure all pages required for it are paged in immediately.
	PreCachedMemoryHandles.SetNumUninitialized(MemoryHandleCount);
	PreCachedMemoryHandlesMemoryType.SetNumUninitialized(MemoryHandleCount);

	UE_RIGVM_GET_READ_REGISTRY_CONTEXT();

	// Now cache the handles as needed, in several batches as needed
	const int32 MinHandlesForParallel = CVarControlRigCacheMemoryHandlesParallelMinSize->GetInt();
	const bool bUseParallel = CVarControlRigCacheMemoryHandlesBatchSize->GetInt() > 0 && MinHandlesForParallel > 0 && NumInstructions > MinHandlesForParallel;
	const int32 TaskBatchSize = bUseParallel ? CVarControlRigCacheMemoryHandlesBatchSize->GetInt() : INT32_MAX;

	ParallelFor(TEXT("CacheMemoryHandles"), NumInstructions, TaskBatchSize, [this, &Context, &RegistryHandle](int32 InstructionIndex)
		{
			InstructionOpEval(Context, RegistryHandle, InstructionIndex, FirstHandleForInstruction[InstructionIndex],
				[&](FRigVMExtendedExecuteContext& InContext, const FRigVMRegistryHandle& InRegistry, int32 InInstructionIndex, int32 InHandleIndex, const FRigVMBranchInfoKey& InBranchInfoKey, const FRigVMOperand& InOp)
				{
					PreCacheSingleMemoryHandle(InRegistry, InInstructionIndex, InHandleIndex, InBranchInfoKey, InOp);
				});
		}, bUseParallel ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread
	);
}

void URigVM::RebuildByteCodeOnLoad()
{
	Instructions = GetByteCode().GetInstructions();
	for(int32 InstructionIndex = 0; InstructionIndex < Instructions.Num(); InstructionIndex++)
	{
		const FRigVMInstruction& Instruction = Instructions[InstructionIndex];
		switch(Instruction.OpCode)
		{
			case ERigVMOpCode::Copy:
			{
				FRigVMCopyOp OldCopyOp = GetByteCode().GetOpAt<FRigVMCopyOp>(Instruction);
				if((OldCopyOp.Source.GetMemoryType() == ERigVMMemoryType::External) ||
					(OldCopyOp.Target.GetMemoryType() == ERigVMMemoryType::External))
				{
					if(ExternalVariables.IsEmpty())
					{
						break;
					}
				}
					
				// create a local copy of the original op
				FRigVMCopyOp& NewCopyOp = GetByteCode().GetOpAt<FRigVMCopyOp>(Instruction);
				NewCopyOp = GetCopyOpForOperands(OldCopyOp.Source, OldCopyOp.Target);
				check(OldCopyOp.Source == NewCopyOp.Source);
				check(OldCopyOp.Target == NewCopyOp.Target);
				break;
			}
			default:
			{
				break;
			}
		}
	}
}

bool URigVM::Initialize(FRigVMExtendedExecuteContext& Context)
{
	// Note that Context.ExecutingThreadId is per-instance state, so it can only ever catch reentrancy on
	// a single context - never two instances of the same asset initializing on two threads. The VM-owned
	// caches rebuilt below need SharedCacheMutex for that.
	if (Context.ExecutingThreadId != INDEX_NONE)
	{
		ensureMsgf(Context.ExecutingThreadId == FPlatformTLS::GetCurrentThreadId(), TEXT("RigVM::Initialize from multiple threads (%d and %d)"), Context.ExecutingThreadId, (int32)FPlatformTLS::GetCurrentThreadId());
	}

	UE::TWriteScopeLock<FTransactionallySafeRWLock> SharedCacheLock(SharedCacheMutex);
	TGuardValue<int32> SharedCacheOwnerGuard(SharedCacheLockOwnerThreadId, (int32)FPlatformTLS::GetCurrentThreadId());

	return Initialize_NoLock(Context);
}

bool URigVM::Initialize_NoLock(FRigVMExtendedExecuteContext& Context)
{
	CheckSharedCacheLockHeld();

	TGuardValue<int32> GuardThreadId(Context.ExecutingThreadId, FPlatformTLS::GetCurrentThreadId());

	RefreshInstructionsIfRequired();
	ResolveFunctionsIfRequired();

	// Reset(Context) takes the shared cache lock this function already holds, hence the inline reset.
	auto ResetAfterFailedValidation = [this, &Context]()
	{
		UE_LOGF(LogRigVM, Error, "%ls: bytecode failed validation. VM will be reset.", *GetPathName());
		// The byte code tests refuse programs on purpose, so the ensure reports content outside automation only.
		ensureMsgf(GIsAutomationTesting, TEXT("RigVM bytecode failed validation, VM reset: %s"), *GetPathName());
		Reset_Internal();
		InvalidateCachedMemory_Internal();
		Context.InvalidateCachedMemory();
	};

	// Only a VM without byte code is an empty program. Byte code that produced no instructions was discarded by the
	// parser, which RigVM.ValidateBytecode does not switch off, so the refusal does not wait for the passes below.
	if (Instructions.Num() == 0)
	{
		if (GetByteCode().Num() == 0)
		{
			return true;
		}
		ResetAfterFailedValidation();
		return false;
	}

	// Hosts validate from PostLoad, but bytecode can be replaced after that and not every VM reaches execution through a
	// host load, so the structural checks run here as well. They sort the callables once and binary-search them for
	// every scope question, so the pass costs about (instructions + branches) x log(callables).
	// Read once so the structural, local and external passes of this initialization agree.
	const bool bValidateBytecode = CVarRigVMValidateBytecode.GetValueOnAnyThread() != 0;

	if(bValidateBytecode && !ValidateBytecodeStructure_NoLock())
	{
		ResetAfterFailedValidation();
		return false;
	}

	// The argument-name caches are warmed with the asset's operand counts, so only after the structure has been proven,
	// the same order ValidateBytecode uses.
	RefreshArgumentNameCaches();

	// PrepareMemoryForExecution relies on valid callable indices and operand counts, so locals are checked first;
	// externals are only bound by it and are checked afterwards.
	{
		UE_RIGVM_GET_READ_REGISTRY_CONTEXT();
		RefreshResolvedFunctionFlags(ResolvedFunctionFlags);
		if(bValidateBytecode && !ValidateOperandTypes_NoLock(RegistryHandle, false, ResolvedFunctionFlags))
		{
			ResetAfterFailedValidation();
			return false;
		}
	}

	// Note for anyone tempted to skip this rebuild when the caches look like they already describe this
	// VM (every instance of one asset recomputes a byte-identical result, so the work is redundant):
	// PreCacheSingleMemoryHandle stores raw FProperty* taken from LiteralMemoryStorage /
	// DefaultWorkMemoryStorage, and raw FRigVMPropertyPath* into ExternalPropertyPaths. Reusing handles
	// therefore requires that every mutator of those invalidates first, and several do not -
	// GenerateDefaultMemoryType replaces the storages wholesale, and RefreshExternalPropertyPaths is
	// called from a number of sites in this file, RigVMCompiler and RigVMCodeConverter. None of those
	// change the instruction count or the VM hash, so a cheap validity check cannot see them, and the
	// consequence of getting it wrong is a use-after-free rather than a failed assert.
	//
	// Making the reuse safe means closing that contract across all of those call sites, or building the
	// cache once at compile/load time instead of per instance. Until then this rebuilds unconditionally,
	// which is what the surrounding code has always relied on.
	PrepareMemoryForExecution(Context);

	// The externals pass revisits only instructions with an external operand; it must run even with no external
	// variables bound, since such an operand then has nothing to bind to.
	{
		UE_RIGVM_GET_READ_REGISTRY_CONTEXT();
		if(bValidateBytecode && !ValidateOperandTypes_NoLock(RegistryHandle, true, ResolvedFunctionFlags))
		{
			ResetAfterFailedValidation();
			return false;
		}
	}

	CacheMemoryHandles(Context);

	return true;
}

bool URigVM::InitializeInstance(FRigVMExtendedExecuteContext& Context, bool bCopyMemory)
{
	TGuardValue<int32> GuardThreadId(Context.ExecutingThreadId, FPlatformTLS::GetCurrentThreadId());

	const int32 LazyBranchSize = GetByteCode().BranchInfos.Num();
	Context.Frame->LazyBranchExecuteState.Reset(LazyBranchSize);
	Context.Frame->LazyBranchExecuteState.SetNumZeroed(LazyBranchSize);

	if (bCopyMemory)
	{
		Context.VMHash = GetVMHash();
		Context.WorkMemoryStorage = DefaultWorkMemoryStorage;
	}

	return true;
}

ERigVMExecuteResult URigVM::ExecuteVM(FRigVMExtendedExecuteContext& Context, const FName& InEntryName)
{
	// if this the first entry being executed - get ready for execution
	const bool bIsRootEntry = Context.EntriesBeingExecuted.IsEmpty();

	// The VM is shared by every host built from one asset, and Initialize rebuilds the caches read below
	// while executing threads still hold raw interior pointers into them. Shared, so instances of one
	// asset keep evaluating in parallel; only a rebuild excludes them.
	//
	// Root entry only: InvokeEntry recurses into this function on the same thread and the lock is not
	// recursive. EntriesBeingExecuted is pushed after the test above, so nested calls skip the acquire.
	TOptional<UE::TReadScopeLock<FTransactionallySafeRWLock>> SharedCacheReadLock;
	if (bIsRootEntry)
	{
		SharedCacheReadLock.Emplace(SharedCacheMutex);
	}

	TGuardValue<FName> EntryNameGuard(Context.CurrentEntryName, InEntryName);
	TGuardValue<bool> RootEntryGuard(Context.bCurrentlyRunningRootEntry, bIsRootEntry);

	FRigVMByteCode& ByteCode = GetByteCode();

#if ENABLE_MT_DETECTOR
	FBaseScopedAccessDetector ScopedMTAccessDetector;
#endif

	if (bIsRootEntry)
	{
		Context.CurrentExecuteResult = ERigVMExecuteResult::Succeeded;
		Context.NumInstructionsExecuted = 0;
		Context.bLoggedInstructionCeiling = false;
		Context.bExecutionLimitReached = false;
		Context.ExecutionDepth = 0;

#if ENABLE_MT_DETECTOR
		ScopedMTAccessDetector = MakeScopedReaderAccessDetector(AccessDetector);
#endif

		if (Instructions.Num() == 0)
		{
			return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
		}

		Context.UpdateInstanceMemory(GetLiteralMemory());

		if (ByteCode.HasPublicContextAssetPath())
		{
			const FTopLevelAssetPath ContextPublicDataAssetPath(Context.GetContextPublicDataStruct());
			if (ByteCode.GetPublicContextAssetPath().IsNull() || ByteCode.GetPublicContextAssetPath() != ContextPublicDataAssetPath)
			{
				UE_LOGF(LogRigVM, Error, "Context PublicData [%ls] does not match ByteCode Public Data [%ls]. Likely a corrupt VM. Exiting.", *ContextPublicDataAssetPath.ToString(), *ByteCode.GetPublicContextAssetPath().ToString());
				return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
			}
		}
	}


	TArray<const FRigVMFunction*>& Functions = GetFunctions();
	TArray<const FRigVMDispatchFactory*>& Factories = GetFactories();

	FRigVMExecuteContext& ContextPublicData = Context.GetPublicData<>();

#if WITH_EDITOR
	TArray<FName>& FunctionNames = GetFunctionNames();

	if(bIsRootEntry)
	{
		SetupInstructionTracking(Context, Instructions.Num(), ByteCode.NumCallables(), InEntryName);
	}
#endif

	if(bIsRootEntry)
	{
		Context.ResetExecutionState();
		Context.SetVM(this);
		Context.Frame->SliceOffsetsPerInstruction.AddZeroed(Instructions.Num());
		Context.Frame->SliceOffsetsPerCallable.AddZeroed(ByteCode.NumCallables());
	}

	ensure(Context.GetVM() == this);

	if(bIsRootEntry)
	{
		ClearDebugMemory(Context);
	}

	int32 EntryIndexToPush = INDEX_NONE;
	if (!InEntryName.IsNone())
	{
		int32 EntryIndex = ByteCode.FindEntryIndex(InEntryName);
		if (EntryIndex == INDEX_NONE)
		{
			return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
		}
		
		if (!SetInstructionIndex(Context, ContextPublicData, ByteCode.GetEntry(EntryIndex).InstructionIndex))
		{
			return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
		}
		
		EntryIndexToPush = EntryIndex;

		if(bIsRootEntry)
		{
			ContextPublicData.EventName = InEntryName;
		}
	}
	else
	{
		int32 FirstInstructionIndex = 0;
		if (bIsRootEntry)
		{
			// move the instruction index to the first instruction not owned by callable
			for (int32 CallableIndex = 0; CallableIndex < ByteCode.NumCallables(); ++CallableIndex)
			{
				const FRigVMCallableInfo* Callable = ByteCode.GetCallable(CallableIndex);
				check(Callable);
				FirstInstructionIndex = FMath::Max(FirstInstructionIndex, Callable->LastInstruction + 1);
			}
			if (!SetInstructionIndex(Context, ContextPublicData, FirstInstructionIndex))
			{
				return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
			}
		}
		
		for(int32 EntryIndex = 0; EntryIndex < ByteCode.NumEntries(); EntryIndex++)
		{
			if(ByteCode.GetEntry(EntryIndex).InstructionIndex == FirstInstructionIndex)
			{
				EntryIndexToPush = EntryIndex;
				break;
			}
		}
		
		if(bIsRootEntry)
		{
			if(ByteCode.Entries.IsValidIndex(EntryIndexToPush))
			{
				ContextPublicData.EventName = ByteCode.GetEntry(EntryIndexToPush).Name;
			}
			else
			{
				ContextPublicData.EventName = NAME_None;
			}
		}
	}

	FEntryExecuteGuard EntryExecuteGuard(Context.EntriesBeingExecuted, EntryIndexToPush);

	if(bIsRootEntry)
	{
		ContextPublicData.NumExecutions++;
	}

	if(Context.bCurrentlyRunningRootEntry)
	{
		StartProfiling(Context);
	}
#if WITH_EDITOR
	
#if UE_RIGVM_DEBUG_EXECUTION
	if (CVarControlRigDebugAllVMExecutions->GetBool() || ContextPublicData.bDebugExecution)
	{
		ContextPublicData.InstanceOpCodeEnum = StaticEnum<ERigVMOpCode>();
		FRigVMMemoryStorageStruct* LiteralMemory = GetLiteralMemory();
		ContextPublicData.DebugMemoryString = FString("\n\nLiteral Memory\n\n");
		for (int32 PropertyIndex=0; PropertyIndex<LiteralMemory->Num(); ++PropertyIndex)
		{
			ContextPublicData.DebugMemoryString += FString::Printf(TEXT("%s: %s\n"), *LiteralMemory->GetProperties()[PropertyIndex]->GetFullName(), *LiteralMemory->GetDataAsString(PropertyIndex));				
		}
		ContextPublicData.DebugMemoryString += FString(TEXT("\n\nWork Memory\n\n"));
	}
	
#endif
	
#endif

	// find the last instruction
	int32 LastInstruction = Instructions.Num() - 1;
	for (int32 InstructionIndex = ContextPublicData.InstructionIndex + 1; InstructionIndex < Instructions.Num(); InstructionIndex++)
	{
		if (Instructions[InstructionIndex].OpCode == ERigVMOpCode::Exit)
		{
			LastInstruction = InstructionIndex;
			break;
		}
	}

#if WITH_EDITOR
	TSharedPtr<FRigVMDebugInfo> RigVMDebugInfo = Context.GetRigVMDebugInfoWeak().Pin();

	if (bIsRootEntry && RigVMDebugInfo)
	{
		// The marker needs to make sure to record until it has passed
		// the origin to be able to step forward, into etc.
		RigVMDebugInfo->BeginExecution();
	}
#endif

	Context.CurrentExecuteResult = ExecuteInstructions(Context, ContextPublicData.InstructionIndex, LastInstruction);

#if WITH_EDITOR
	if(bIsRootEntry)
	{
		Context.CurrentVMMemory.Reset();
		
		if (RigVMDebugInfo)
		{
			if (RigVMDebugInfo->IsActive())
			{
				if (Context.CurrentExecuteResult != ERigVMExecuteResult::Failed)
				{
					Context.CurrentExecuteResult = ERigVMExecuteResult::Halted;
					RigVMDebugInfo->ExecutionHalted().Broadcast(RigVMDebugInfo->GetStepCondition().OriginInstruction, nullptr, InEntryName);
				}
			}
		}
	}
#endif

	return Context.CurrentExecuteResult;
}

struct FRigVMCallstackGuard
{
public:
	FRigVMCallstackGuard(FRigVMExtendedExecuteContext& InContext, const FRigVMByteCode& ByteCode, int32 InCallableIndex)
		: Context(InContext)
		, PublicData(InContext.GetPublicData<>())
		, PreviousInstructionIndex(INDEX_NONE)
		, PreviousCallstackHash(InContext.CallstackHash)
		, bIsValid(false)
	{
		PreviousInstructionIndex = Context.GetInstructionIndex();
		bIsValid = PreviousInstructionIndex != INDEX_NONE && ByteCode.IsValidCallableIndex(InCallableIndex);
		if (bIsValid)
		{
			const FRigVMCallableInfo* Callable = ByteCode.GetCallable(InCallableIndex);
			PublicData.InstructionIndex = Callable->FirstInstruction;
			Context.Callstack.Push({PreviousInstructionIndex, Callable});
			Context.CallstackHash = HashCombine(PreviousInstructionIndex, InCallableIndex, Context.CallstackHash);
			Context.BeginCallableSlice(Callable->Index);

#if WITH_EDITOR
			if (FRigVMInstructionVisitInfo* RigVMInstructionVisitInfo = Context.GetRigVMInstructionVisitInfo())
			{
				RigVMInstructionVisitInfo->SetCallableVisitedDuringLastRun(Callable->Index);
				RigVMInstructionVisitInfo->AddCallableIndexToVisitOrder(Callable->Index);
			}
#endif
		}
	}

	~FRigVMCallstackGuard()
	{
		if (bIsValid)
		{
			Context.EndCallableSlice();
			Context.CallstackHash = PreviousCallstackHash;
			Context.Callstack.Pop();
			PublicData.InstructionIndex = PreviousInstructionIndex;
		}
	}
		
private:
	FRigVMExtendedExecuteContext& Context;
	FRigVMExecuteContext& PublicData;
	int32 PreviousInstructionIndex;
	uint32 PreviousCallstackHash;
	bool bIsValid;
};

ERigVMExecuteResult URigVM::ExecuteInstructions(FRigVMExtendedExecuteContext& Context, int32 InFirstInstruction, int32 InLastInstruction)
{
	FRigVMExecuteContext& ContextPublicData = Context.GetPublicData<>();
	
#if RIGVM_TRACE_ENABLED
	if (ContextPublicData.IsHostPlayingRewindDebugTrace())
	{
		return ERigVMExecuteResult::Succeeded;
	}
#endif
	
	// make we are already executing this VM
	check(!Context.CurrentVMMemory.IsEmpty());

	// Every nested run (InvokeCallable, RunInstructions, lazy branches, nested entries) comes through here and costs a
	// C++ frame of several KB, so the depth is bounded here to cover every path at once. 0 or negative disables the
	// limit.
	const int32 MaxExecutionDepth = CVarRigVMMaxCallableRecursionDepth.GetValueOnAnyThread();
	TGuardValue<int32> ExecutionDepthGuard(Context.ExecutionDepth, Context.ExecutionDepth + 1);
	if(MaxExecutionDepth > 0 && Context.ExecutionDepth > MaxExecutionDepth)
	{
		UE_CLOGF(!Context.bLoggedInstructionCeiling, LogRigVM, Error, "%ls: nested execution exceeded the depth limit of %d; the program may invoke a callable or run an instruction range in a cycle. Execution aborted.", *GetPathName(), MaxExecutionDepth);
		Context.bLoggedInstructionCeiling = true;
		Context.bExecutionLimitReached = true;
		return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
	}

	FRigVMByteCode& ByteCode = GetByteCode();

	TGuardValue<int32> InstructionIndexGuard(ContextPublicData.InstructionIndex, InFirstInstruction);
	
#if WITH_EDITOR
	FInstructionBracketGuard InstructionBracket(Context, InFirstInstruction, InLastInstruction);
	if(!InstructionBracket.ErrorMessage.IsEmpty())
	{
		Context.GetPublicDataSafe<>().Log(EMessageSeverity::Error, InstructionBracket.ErrorMessage);
		return ERigVMExecuteResult::Failed;
	}

	TSharedPtr<TGuardValue<FRigVMDebugInfo*>> GuardStrongDebugInfo;
	const TWeakPtr<FRigVMDebugInfo>& WeakDebugInfo = Context.GetRigVMDebugInfoWeak();
	if (WeakDebugInfo.IsValid())
	{
		if (FRigVMDebugInfo* CurrentDebugInfo = WeakDebugInfo.Pin().Get())
		{
			GuardStrongDebugInfo = MakeShared<TGuardValue<FRigVMDebugInfo*>>(Context.DebugInfoStrong, CurrentDebugInfo);
		}
	}
#endif
	
	TArray<const FRigVMFunction*>& Functions = GetFunctions();
	TArray<const FRigVMDispatchFactory*>& Factories = GetFactories();

	TArray<FRigVMMemoryHandle, TInlineAllocator<64>> HandlesMemory; // have ready some memory to patch handles

	// have the VM instance memory by type ready for handles patching
	static_assert((int32)ERigVMMemoryType::Num == 4);
	const TStaticArray<uint8*, (int32)ERigVMMemoryType::Num> VMMemoryPtrs =
	{
		GetMemoryByType(Context, ERigVMMemoryType::Work) != nullptr ? (uint8*)GetMemoryByType(Context, ERigVMMemoryType::Work)->GetContainerPtr() : nullptr,
		GetMemoryByType(Context, ERigVMMemoryType::Literal) != nullptr ? (uint8*)GetMemoryByType(Context, ERigVMMemoryType::Literal)->GetContainerPtr() : nullptr,
		GetMemoryByType(Context, ERigVMMemoryType::External) != nullptr ? (uint8*)GetMemoryByType(Context, ERigVMMemoryType::External)->GetContainerPtr() : nullptr,
		GetMemoryByType(Context, ERigVMMemoryType::Debug) != nullptr ? (uint8*)GetMemoryByType(Context, ERigVMMemoryType::Debug)->GetContainerPtr() : nullptr,
	};
	check(PreCachedMemoryHandles.Num() == MemoryHandleCount);
	check(PreCachedMemoryHandlesMemoryType.Num() == MemoryHandleCount);
	
#if WITH_EDITOR
	TArray<FName>& FunctionNames = GetFunctionNames();
	FRigVMInstructionVisitInfo* RigVMInstructionVisitInfo = Context.GetRigVMInstructionVisitInfo();
	FRigVMProfilingInfo* RigVMProfilingInfo = Context.GetRigVMProfilingInfo();
#endif

	bool bMovingToNextInstructionSucceeded = true;

	// Read the runaway-loop ceiling once: it is constant for the run, and this is the inner interpreter loop. Widen to
	// int64 for the comparison against the uint64 counter.
	const int64 MaxInstructionsPerRun = (int64)CVarRigVMMaxInstructionsPerRun.GetValueOnAnyThread();

	while (Instructions.IsValidIndex(ContextPublicData.InstructionIndex))
	{
#if WITH_EDITOR
		if(Context.CurrentExecuteResult == ERigVMExecuteResult::Halted)
		{
			return Context.CurrentExecuteResult;
		}
#endif

		// A limit reached in a nested run ends the whole run, including where the caller restores the result of a nested
		// range or lazy branch, so it is checked before this frame can leave its range as succeeded.
		if(Context.bExecutionLimitReached)
		{
			return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
		}

		if(ContextPublicData.InstructionIndex > InLastInstruction)
		{
			// A forwarded handle is only live while its callable's own range runs, so execution that leaves the range
			// ends here. Past the last instruction is how a callable body or a branch completes.
			return Context.CurrentExecuteResult = ERigVMExecuteResult::Succeeded;
		}
		if(ContextPublicData.InstructionIndex < InFirstInstruction)
		{
			// No compiled program jumps before the start of a nested range, and a run that does has not completed the
			// range. Sticky like the limits, so the caller cannot restore a Succeeded over it.
			UE_LOGF(LogRigVM, Error, "%ls: instruction %d lies before the range [%d, %d] being run. Execution aborted.", *GetPathName(), ContextPublicData.InstructionIndex, InFirstInstruction, InLastInstruction);
			Context.bExecutionLimitReached = true;
			return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
		}

		// This absolute ceiling bounds the run whatever its control flow: the counter lives on the execute context, so it
		// keeps tripping every iteration and cannot be swallowed by a nested run that ignores a return value. It is above
		// any real workload yet low enough to bound a runaway to a fraction of a frame. 0 disables it
		// (RigVM.MaxInstructionsPerRun).
		if(MaxInstructionsPerRun > 0 && (int64)++Context.NumInstructionsExecuted > MaxInstructionsPerRun)
		{
			UE_CLOGF(!Context.bLoggedInstructionCeiling, LogRigVM, Error, "%ls: exceeded the instruction ceiling of %lld for one run; the program may loop or recurse without end. Execution aborted.", *GetPathName(), MaxInstructionsPerRun);
			Context.bLoggedInstructionCeiling = true;
			Context.bExecutionLimitReached = true;
			return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
		}

#if WITH_EDITOR

		const int32 CurrentInstructionIndex = ContextPublicData.InstructionIndex;

		if (RigVMInstructionVisitInfo != nullptr)
		{
			RigVMInstructionVisitInfo->SetInstructionVisitedDuringLastRun(ContextPublicData.InstructionIndex);
			RigVMInstructionVisitInfo->AddInstructionIndexToVisitOrder(ContextPublicData.InstructionIndex);
		}
	
#endif

		const FRigVMInstruction& Instruction = Instructions[ContextPublicData.InstructionIndex];

#if WITH_EDITOR
#if UE_RIGVM_DEBUG_EXECUTION
		if (CVarControlRigDebugAllVMExecutions->GetBool() || ContextPublicData.bDebugExecution)
		{
			if (Instruction.OpCode == ERigVMOpCode::Execute)
			{
				const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
				FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instructions[ContextPublicData.InstructionIndex]);

				TArray<FString> Labels;
				for (const FRigVMOperand& Operand : Operands)
				{
					Labels.Add(GetOperandLabel(Context, Operand));
				}

				ContextPublicData.DebugMemoryString += FString::Printf(TEXT("Instruction %d: %s(%s)\n"), ContextPublicData.InstructionIndex, *FunctionNames[Op.FunctionIndex].ToString(), *RigVMStringUtils::JoinStrings(Labels, TEXT(", ")));
			}
			else if(Instruction.OpCode == ERigVMOpCode::Copy)
			{
				static auto FormatFunction = [](const FString& RegisterName, const FString& RegisterOffsetName) -> FString
				{
					return FString::Printf(TEXT("%s%s"), *RegisterName, *RegisterOffsetName);
				};
				const FRigVMCopyOp& Op = ByteCode.GetOpAt<FRigVMCopyOp>(Instruction);
				ContextPublicData.DebugMemoryString += FString::Printf(TEXT("Instruction %d: Copy %s -> %s\n"), ContextPublicData.InstructionIndex, *GetOperandLabel(Context, Op.Source, FormatFunction), *GetOperandLabel(Context, Op.Target, FormatFunction));
			}
			else
			{
				ContextPublicData.DebugMemoryString += FString::Printf(TEXT("Instruction %d: %s\n"), ContextPublicData.InstructionIndex, *ContextPublicData.InstanceOpCodeEnum->GetNameByIndex((uint8)Instruction.OpCode).ToString());
			}
		}
#endif
#endif

		switch (Instruction.OpCode)
		{
			case ERigVMOpCode::Execute:
			{
				const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
				const int32 OperandCount = FirstHandleForInstruction[ContextPublicData.InstructionIndex + 1] - FirstHandleForInstruction[ContextPublicData.InstructionIndex];

				TArrayView<FRigVMMemoryHandle> Handles;

				if(OperandCount > 0)
				{
					HandlesMemory.SetNumUninitialized(OperandCount, EAllowShrinking::No);
					Handles = TArrayView<FRigVMMemoryHandle>(HandlesMemory.GetData(), OperandCount);
					GeneratePatchedHandles(Handles, Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandles, PreCachedMemoryHandlesMemoryType, FirstHandleForInstruction[ContextPublicData.InstructionIndex], OperandCount);
				}

				FRigVMPredicateBranchArray Predicates;
				if (Op.PredicateCount > 0)
				{
					Predicates = FRigVMPredicateBranchArray(&ByteCode.PredicateBranches[Op.FirstPredicateIndex], Op.PredicateCount);
				}
#if WITH_EDITOR
				ContextPublicData.FunctionName = FunctionNames[Op.CallableIndex];
#endif
				Context.Factory = Factories[Op.CallableIndex];
				// Handles are cached at initialization and only for functions that resolved then, which is what
				// ResolvedFunctionFlags records. A function revived since (plugin reload) has none, so it is skipped like
				// an unresolved one; the flag covers this even for an op with no operands, where the handle count alone
				// could not tell the two apart.
				const FRigVMFunction* Function = Functions[Op.CallableIndex];
				const bool bResolvedAtInitialize = ResolvedFunctionFlags.IsValidIndex(Op.CallableIndex) && ResolvedFunctionFlags[Op.CallableIndex];
				if (Function && Function->FunctionPtr && bResolvedAtInitialize && OperandCount == Op.GetOperandCount())
				{
#if WITH_EDITOR
					// Name each dispatch by its rig unit so individual nodes appear in Insights.
					TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(FunctionNames[Op.CallableIndex]);
#endif
					(*Function->FunctionPtr)(Context, Handles, Predicates);
				}
				else
				{
					// Slow path: build diagnostic strings only when we actually need them. An unresolved function (no registry
					// entry, a definition that no longer matches its compiled-in unit, or one revived after Initialize) is asset
					// or plugin state the loader already reported, so it is skipped without an ensure. A function that resolved
					// at Initialize but whose cached handles disagree with the op's operand count is a programming error.
					const bool bUnresolved = Function == nullptr || Function->FunctionPtr == nullptr || !bResolvedAtInitialize;
					const FString FunctionNameStr = GetFunctionNames().IsValidIndex(Op.CallableIndex)
						? GetFunctionNames()[Op.CallableIndex].ToString() : TEXT("<oob>");
					const FString FactoryNameStr = (Function && Function->Factory)
						? Function->Factory->GetFactoryName().ToString() : TEXT("<unknown>");
					const UObject* OuterObj = GetOuter();
					const FString OuterClassPathStr = (OuterObj && OuterObj->GetClass())
						? OuterObj->GetClass()->GetPathName() : TEXT("<no outer>");
					// Skip the instruction (don't dispatch through a null pointer) but continue VM execution
					// so the rest of the rig evaluates normally. UE_LOG fires in Shipping where ensureMsgf is compiled out.
					const FString Message = FString::Printf(
						TEXT("Null FunctionPtr or no cached operand handles - skipping instruction. FunctionIndex=%d, FunctionName='%s', Factory='%s', VM='%s', OwningClass='%s'."),
						Op.CallableIndex,
						*FunctionNameStr,
						*FactoryNameStr,
						*GetPathName(),
						*OuterClassPathStr);
					static bool bLogged = false;
					if (!bLogged)
					{
						UE_LOGF(LogRigVM, Error, "%ls", *Message);
						bLogged = true;
					}
					ensureMsgf(bUnresolved, TEXT("%s"), *Message);
				}

#if WITH_EDITOR
				if(GetDebugMemory(Context) && GetDebugMemory(Context)->Num() > 0)
				{
					const FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instruction);
					for(int32 OperandIndex = 0, HandleIndex = 0; OperandIndex < Operands.Num() && HandleIndex < Handles.Num(); HandleIndex++)
					{
						CopyOperandForDebuggingIfNeeded(Context, Operands[OperandIndex++], Handles[HandleIndex]);
					}
				}
#endif

				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::InvokeCallable:
			{
				const FRigVMInvokeCallableOp& Op = ByteCode.GetOpAt<FRigVMInvokeCallableOp>(Instruction);
				const FRigVMCallableInfo* Callable = ByteCode.GetCallable(Op.CallableIndex);
				check(Callable);

				// it's possible to have empty callables, so just step over this 
				if (Callable->GetNumInstructions() == 0)
				{
					bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
					break;
				}

				// Recursion through a callable cycle is bounded by the execution depth guard at ExecuteInstructions entry; a
				// failed nested run returns through the forwarded-handle reset below, so no live forwarded pointer is left.
				const int32 OperandCount = FirstHandleForInstruction[ContextPublicData.InstructionIndex + 1] - FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const int32 ArgumentCount = Callable->Arguments.Num();
				check(ArgumentCount == OperandCount);

				if(OperandCount > 0)
				{
					// generate patches handles for the call site memory
					HandlesMemory.SetNumUninitialized(ArgumentCount, EAllowShrinking::No);
					TArrayView<FRigVMMemoryHandle> Handles = TArrayView<FRigVMMemoryHandle>(HandlesMemory.GetData(), ArgumentCount);
					GeneratePatchedHandles(Handles, Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandles, PreCachedMemoryHandlesMemoryType, FirstHandleForInstruction[ContextPublicData.InstructionIndex], ArgumentCount);

					// bend the content of the callable's interface operand memory to point to this callsite
					for (int32 ArgumentIndex = 0; ArgumentIndex < ArgumentCount; ArgumentIndex++)
					{
						const FRigVMOperand& ForwardedOperand = Callable->Arguments[ArgumentIndex].ForwardedOperand;
#if WITH_EDITOR
						check(ForwardedOperand.IsValid() && ForwardedOperand.GetMemoryType() == ERigVMMemoryType::Work);
#endif
						FRigVMMemoryStorageStruct* PropertyBag = GetMemoryByType(Context, ForwardedOperand.GetMemoryType());
#if WITH_EDITOR
						const FProperty* ArgumentProperty = PropertyBag->GetProperty(ForwardedOperand.GetRegisterIndex());
						check(ArgumentProperty);
						check(CastFieldChecked<FStructProperty>(ArgumentProperty)->Struct == FRigVMForwardedMemoryHandle::StaticStruct());
#endif
						FRigVMForwardedMemoryHandle* ForwardHandle = PropertyBag->GetData<FRigVMForwardedMemoryHandle>(ForwardedOperand.GetRegisterIndex());
						ForwardHandle->Memory = Handles[ArgumentIndex].GetData_Internal(true, INDEX_NONE);
						ForwardHandle->Property = Handles[ArgumentIndex].GetResolvedProperty();
#if WITH_EDITOR
						const FRigVMOperand& InterfaceOperand = Callable->Arguments[ArgumentIndex].InterfaceOperand;
						check(InterfaceOperand.IsValid() && InterfaceOperand.GetMemoryType() == ERigVMMemoryType::Work);
						const FProperty* InterfaceProperty = PropertyBag->GetProperty(InterfaceOperand.GetRegisterIndex());
						check(InterfaceProperty);
						check(InterfaceProperty->SameType(ForwardHandle->Property));
#endif
					}
				}

				// invoke the range of the callable
				ERigVMExecuteResult CallableResult = ERigVMExecuteResult::Failed; 
				{
					const FRigVMCallstackGuard CallstackGuard(Context, ByteCode, Callable->Index);
					
					CallableResult = ExecuteInstructions(Context, Callable->FirstInstruction, Callable->LastInstruction);

					// reset the forwarded handles
					for (int32 ArgumentIndex = 0; ArgumentIndex < ArgumentCount; ArgumentIndex++)
					{
						const FRigVMOperand& ForwardedOperand = Callable->Arguments[ArgumentIndex].ForwardedOperand;
						FRigVMMemoryStorageStruct* PropertyBag = GetMemoryByType(Context, ForwardedOperand.GetMemoryType());
						FRigVMForwardedMemoryHandle* ForwardHandle = PropertyBag->GetData<FRigVMForwardedMemoryHandle>(ForwardedOperand.GetRegisterIndex());
						ForwardHandle->Reset();
					}
				}

				if (CallableResult != ERigVMExecuteResult::Succeeded)
				{
					return CallableResult;
				}

				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::Zero:
			{
				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				if(Handle.GetProperty()->IsA<FIntProperty>())
				{
					*((int32*)Handle.GetInputData()) = 0;
				}
				else if(Handle.GetProperty()->IsA<FNameProperty>())
				{
					*((FName*)Handle.GetInputData()) = NAME_None;
				}
#if WITH_EDITOR
				if(GetDebugMemory(Context) && GetDebugMemory(Context)->Num() > 0)
				{
					const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instruction);
					CopyOperandForDebuggingIfNeeded(Context, Op.Arg, Handle);
				}
#endif

				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::BoolFalse:
			{
				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				*((bool*)Handle.GetInputData()) = false;
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::BoolTrue:
			{
				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				*((bool*)Handle.GetInputData()) = true;
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::Copy:
			{
				const FRigVMCopyOp& Op = ByteCode.GetOpAt<FRigVMCopyOp>(Instruction);

				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				FRigVMMemoryHandle SourceHandle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);
				FRigVMMemoryHandle TargetHandle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex + 1], PreCachedMemoryHandles[FirstHandleIndex + 1]);

				FRigVMMemoryStorageStruct::CopyProperty(TargetHandle, SourceHandle);
					
#if WITH_EDITOR
				if(GetDebugMemory(Context) && GetDebugMemory(Context)->Num() > 0)
				{
					CopyOperandForDebuggingIfNeeded(Context, Op.Source, SourceHandle);
				}
#endif
					
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::Increment:
			{
				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				(*((int32*)Handle.GetInputData()))++;
#if WITH_EDITOR
				if(GetDebugMemory(Context) && GetDebugMemory(Context)->Num() > 0)
				{
					const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instruction);
					CopyOperandForDebuggingIfNeeded(Context, Op.Arg, Handle);
				}
#endif
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::Decrement:
			{
				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				(*((int32*)Handle.GetInputData()))--;
#if WITH_EDITOR
				if(GetDebugMemory(Context) && GetDebugMemory(Context)->Num() > 0)
				{
					const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instruction);
					CopyOperandForDebuggingIfNeeded(Context, Op.Arg, Handle);
				}
#endif
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::Equals:
			case ERigVMOpCode::NotEquals:
			{
				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle HandleA = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);
				const FRigVMMemoryHandle HandleB = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex + 1], PreCachedMemoryHandles[FirstHandleIndex + 1]);
				FRigVMMemoryHandle HandleR = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex + 2], PreCachedMemoryHandles[FirstHandleIndex + 2]);

				const bool Identical = HandleA.GetProperty()->Identical(HandleA.GetInputData(), HandleB.GetInputData());;
				const bool Result = Instruction.OpCode == ERigVMOpCode::Equals ? Identical : !Identical;

				*((bool*)HandleR.GetOutputData()) = Result;
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::JumpAbsolute:
			{
				const FRigVMJumpOp& Op = ByteCode.GetOpAt<FRigVMJumpOp>(Instruction);
				bMovingToNextInstructionSucceeded = SetInstructionIndex(Context, ContextPublicData, FRigVMJumpOp::GetTargetInstruction(Instruction.OpCode, ContextPublicData.InstructionIndex, Op.InstructionIndex));
				break;
			}
			case ERigVMOpCode::JumpForward:
			{
				const FRigVMJumpOp& Op = ByteCode.GetOpAt<FRigVMJumpOp>(Instruction);
				bMovingToNextInstructionSucceeded = SetInstructionIndex(Context, ContextPublicData, FRigVMJumpOp::GetTargetInstruction(Instruction.OpCode, ContextPublicData.InstructionIndex, Op.InstructionIndex));
				break;
			}
			case ERigVMOpCode::JumpBackward:
			{
				const FRigVMJumpOp& Op = ByteCode.GetOpAt<FRigVMJumpOp>(Instruction);
				bMovingToNextInstructionSucceeded = SetInstructionIndex(Context, ContextPublicData, FRigVMJumpOp::GetTargetInstruction(Instruction.OpCode, ContextPublicData.InstructionIndex, Op.InstructionIndex));
				break;
			}
			case ERigVMOpCode::JumpAbsoluteIf:
			{
				const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instruction);

				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				const bool Condition = *(bool*)Handle.GetInputData();
				if (Condition == Op.Condition)
				{
					bMovingToNextInstructionSucceeded = SetInstructionIndex(Context, ContextPublicData, FRigVMJumpOp::GetTargetInstruction(Instruction.OpCode, ContextPublicData.InstructionIndex, Op.InstructionIndex));
				}
				else
				{
					bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				}
				break;
			}
			case ERigVMOpCode::JumpForwardIf:
			{
				const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instruction);

				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				const bool Condition = *(bool*)Handle.GetInputData();
				if (Condition == Op.Condition)
				{
					bMovingToNextInstructionSucceeded = SetInstructionIndex(Context, ContextPublicData, FRigVMJumpOp::GetTargetInstruction(Instruction.OpCode, ContextPublicData.InstructionIndex, Op.InstructionIndex));
				}
				else
				{
					bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				}
				break;
			}
			case ERigVMOpCode::JumpBackwardIf:
			{
				const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instruction);

				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				const bool Condition = *(bool*)Handle.GetInputData();
				if (Condition == Op.Condition)
				{
					bMovingToNextInstructionSucceeded = SetInstructionIndex(Context, ContextPublicData, FRigVMJumpOp::GetTargetInstruction(Instruction.OpCode, ContextPublicData.InstructionIndex, Op.InstructionIndex));
				}
				else
				{
					bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				}
				break;
			}
			case ERigVMOpCode::ChangeType:
			{
				ensureMsgf(false, TEXT("not implemented."));
				break;
			}
			case ERigVMOpCode::Exit:
			{
				if(Context.bCurrentlyRunningRootEntry)
				{
					StopProfiling(Context);

					if (Context.OnExecutionReachedExitCallback)
					{
						Context.OnExecutionReachedExitCallback(Context.CurrentEntryName);
					}

#if WITH_EDITOR					
#if UE_RIGVM_DEBUG_EXECUTION
					if (CVarControlRigDebugAllVMExecutions->GetBool() || ContextPublicData.bDebugExecution)
					{
						ContextPublicData.Log(EMessageSeverity::Info, ContextPublicData.DebugMemoryString);
					}
#endif
#endif
				}
				return ERigVMExecuteResult::Succeeded;
			}
			case ERigVMOpCode::BeginBlock:
			{
				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle CountHandle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);
				const FRigVMMemoryHandle IndexHandle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex + 1], PreCachedMemoryHandles[FirstHandleIndex + 1]);

				const int32 Count = (*((int32*)CountHandle.GetInputData()));
				const int32 Index = (*((int32*)IndexHandle.GetInputData()));
				// Count and Index are register values, so only the interpreter can check them. The slice index they produce
				// indexes sliced memory, which grows to hold it, so it must be non-negative and bounded. No loop unit
				// produces a negative value, and RigVM.MaxLoopSliceIndex is far above any realistic loop. Only Index is bounded
				// above: it is what the slices grow to, and the array iterator legitimately runs it past Count when the
				// array grows inside the loop.
				const int32 MaxLoopSliceIndex = CVarRigVMMaxLoopSliceIndex.GetValueOnAnyThread();
				if(Count < 0 || Index < 0 || (MaxLoopSliceIndex > 0 && Index >= MaxLoopSliceIndex))
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d begins a block with loop index %d of count %d, outside the allowed range: negative, or at or above RigVM.MaxLoopSliceIndex (%d). Execution aborted.", *GetPathName(), ContextPublicData.InstructionIndex, Index, Count, MaxLoopSliceIndex);
					Context.bExecutionLimitReached = true;
					return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
				}
				Context.BeginLoopSlice(Count, Index);
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::EndBlock:
			{
				// EndLoopSlice leaves the base slice in place, so the slice stack stays valid. An EndBlock with no block
				// open is a program the structural pass refuses, or a jump into a block; the run fails here. Sticky like
				// the limits, so a lazy branch cannot restore a Succeeded over it.
				if(!Context.EndLoopSlice())
				{
					UE_LOGF(LogRigVM, Error, "%ls: instruction %d ends a block that was not begun. Execution aborted.", *GetPathName(), ContextPublicData.InstructionIndex);
					Context.bExecutionLimitReached = true;
					return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
				}
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::InvokeEntry:
			{
				const FRigVMInvokeEntryOp& Op = ByteCode.GetOpAt<FRigVMInvokeEntryOp>(Instruction);

				if(!CanExecuteEntry(Context, Op.EntryName))
				{
					return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
				}
				else
				{
					// this will restore the public data after invoking the entry
					TGuardValue<FRigVMExecuteContext> PublicDataGuard(ContextPublicData, ContextPublicData);
					const ERigVMExecuteResult ExecuteResult = ExecuteVM(Context, Op.EntryName);
					if(ExecuteResult != ERigVMExecuteResult::Succeeded)
					{
						return Context.CurrentExecuteResult = ExecuteResult;
					}
				}
					
				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::JumpToBranch:
			{
				const FRigVMJumpToBranchOp& Op = ByteCode.GetOpAt<FRigVMJumpToBranchOp>(Instruction);
				
				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				const FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				// BranchLabel = Op.Arg
				FName BranchLabel = *(FName*)Handle.GetInputData();

				// iterate over the branches stored in the bytecode,
				// starting at the first branch index stored in the operator.
				// look over all branches matching this instruction index and
				// find the one with the right label - then jump to the branch.
				bool bBranchFound = false;
				const TArray<FRigVMBranchInfo>& Branches = ByteCode.BranchInfos;
				if(Branches.IsEmpty())
				{
					UE_LOGF(LogRigVM, Error, "No branches in ByteCode - but JumpToBranch instruction %d found. Likely a corrupt VM. Exiting.", ContextPublicData.InstructionIndex);
					return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
				}

				for(int32 PassIndex = 0; PassIndex < 2; PassIndex++)
				{
					for(int32 BranchIndex = Op.FirstBranchInfoIndex // start at the first branch known to this jump op
						; BranchIndex < Branches.Num(); BranchIndex++)
					{
						const FRigVMBranchInfo& Branch = Branches[BranchIndex];
						if(Branch.InstructionIndex != ContextPublicData.InstructionIndex)
						{
							break;
						}
						if(Branch.Label == BranchLabel)
						{
							bMovingToNextInstructionSucceeded = SetInstructionIndex(Context, ContextPublicData, Branch.FirstInstruction);
							bBranchFound = true;
							break;
						}
					}

					// if we don't find the branch - try to jump to the completed branch
					if (!bBranchFound)
					{
						if(PassIndex == 0 && BranchLabel != FRigVMStruct::ControlFlowCompletedName)
						{
							UE_LOGF(LogRigVM, Warning, "Branch '%ls' was not found for instruction %d.", *BranchLabel.ToString(), ContextPublicData.InstructionIndex);
							BranchLabel = FRigVMStruct::ControlFlowCompletedName;
							continue;
						}
						
						UE_LOGF(LogRigVM, Error, "Branch '%ls' was not found for instruction %d.", *BranchLabel.ToString(), ContextPublicData.InstructionIndex);
						Context.bExecutionLimitReached = true;
						return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
					}
					break;
				}
				break;
			}
			case ERigVMOpCode::RunInstructions:
			{
				const FRigVMRunInstructionsOp& Op = ByteCode.GetOpAt<FRigVMRunInstructionsOp>(Instruction);

				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				FRigVMInstructionSetExecuteState& ExecuteState = *(FRigVMInstructionSetExecuteState*)Handle.GetPrivateData(INDEX_NONE);

				if((Op.StartInstruction != INDEX_NONE) &&
					(Op.EndInstruction != INDEX_NONE) &&
					(Op.EndInstruction >= Op.StartInstruction))
				{
					if (ExecuteState.RequiresExecute(Context.GetSliceHash(), Context.GetHashForLazyBranch()))
					{
						// Honor a Failed from the sub-range (e.g. the recursion-depth guard) rather than swallowing it;
						// otherwise a later normal exit would overwrite CurrentExecuteResult with Succeeded.
						const int32 SliceDepth = Context.GetSliceDepth();
						const ERigVMExecuteResult RangeResult = ExecuteInstructions(Context, Op.StartInstruction, Op.EndInstruction);
						Context.DiscardLoopSlicesAbove(SliceDepth);
						if(RangeResult == ERigVMExecuteResult::Failed)
						{
							return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
						}
					}
				}

				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::SetupTraits:
			{
				ContextPublicData.Traits.Reset();
				ContextPublicData.AdditionalTraitMemoryHandles.Reset();

				const int32 FirstHandleIndex = FirstHandleForInstruction[ContextPublicData.InstructionIndex];
				FRigVMMemoryHandle Handle = GeneratePatchedHandle(Context.ExternalVariableRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[FirstHandleIndex], PreCachedMemoryHandles[FirstHandleIndex]);

				const TArray<int32>& TraitList = *(TArray<int32>*)Handle.GetInputData();
				ContextPublicData.Traits.Reserve(TraitList.Num());
				ContextPublicData.AdditionalTraitMemoryHandles.Reserve(TraitList.Num());
				int32 AdditionalStartIndex = INDEX_NONE;
				int32 AdditionalNum = 0;
				for(const int32 TraitPropertyIndex : TraitList)
				{
					// Properties from programmatic pins that are added to the trait index list are added before their respective trait.
					// AdditionalMemoryHandles is accumulated prior to building the FRigVMTraitScope, and each FRigVMTraitScope has a view into
					// the overall ContextPublicData.AdditionalTraitMemoryHandles buffer.
					if(Context.WorkMemoryStorage.GetProperties().IsValidIndex(TraitPropertyIndex))
					{
						const FProperty* Property = Context.WorkMemoryStorage.GetProperties()[TraitPropertyIndex];
						const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
						if(StructProperty && StructProperty->Struct && StructProperty->Struct->IsChildOf(FRigVMTrait::StaticStruct()))
						{
							TConstArrayView<FRigVMMemoryHandle> AdditionalMemoryHandles;
							if(AdditionalStartIndex != INDEX_NONE)
							{
								AdditionalMemoryHandles = TConstArrayView<FRigVMMemoryHandle>(&ContextPublicData.AdditionalTraitMemoryHandles[AdditionalStartIndex], AdditionalNum);
								AdditionalStartIndex = INDEX_NONE;
							}

							ContextPublicData.Traits.Emplace(
								Context.WorkMemoryStorage.GetData<FRigVMTrait>(TraitPropertyIndex),
								Cast<UScriptStruct>(StructProperty->Struct),
								AdditionalMemoryHandles);
						}
						else
						{
							if(AdditionalStartIndex == INDEX_NONE)
							{
								AdditionalStartIndex = ContextPublicData.AdditionalTraitMemoryHandles.Num();
								AdditionalNum = 0;
							}
							ContextPublicData.AdditionalTraitMemoryHandles.Emplace(Context.WorkMemoryStorage.GetHandle(TraitPropertyIndex));
							AdditionalNum++;
						}
					}
				}

				bMovingToNextInstructionSucceeded = IncrementInstructionIndex(Context, ContextPublicData);
				break;
			}
			case ERigVMOpCode::Invalid:
			{
				ensure(false);
				return Context.CurrentExecuteResult = ERigVMExecuteResult::Failed;
			}
		}

#if WITH_EDITOR
		if ((RigVMInstructionVisitInfo != nullptr) && (RigVMProfilingInfo != nullptr))
		{
			if (!RigVMInstructionVisitInfo->GetInstructionVisitOrder().IsEmpty())
			{
				const uint64 EndCycles = FPlatformTime::Cycles64();
				const uint64 Cycles = EndCycles - RigVMProfilingInfo->GetStartCycles();
				if (RigVMProfilingInfo->GetInstructionCyclesDuringLastRun(CurrentInstructionIndex) == UINT64_MAX)
				{
					RigVMProfilingInfo->SetInstructionCyclesDuringLastRun(CurrentInstructionIndex, Cycles);
				}
				else
				{
					RigVMProfilingInfo->AddInstructionCyclesDuringLastRun(CurrentInstructionIndex, Cycles);
				}

				if (Instruction.OpCode == ERigVMOpCode::InvokeCallable)
				{
					const FRigVMInvokeCallableOp& Op = ByteCode.GetOpAt<FRigVMInvokeCallableOp>(Instruction);
					const FRigVMCallableInfo* Callable = ByteCode.GetCallable(Op.CallableIndex);
					check(Callable);

					if (RigVMProfilingInfo->GetCallableCyclesDuringLastRun(Callable->Index) == UINT64_MAX)
					{
						RigVMProfilingInfo->SetCallableCyclesDuringLastRun(Callable->Index, Cycles);
					}
					else
					{
						RigVMProfilingInfo->AddCallableCyclesDuringLastRun(Callable->Index, Cycles);
					}
				}

				RigVMProfilingInfo->SetStartCycles(EndCycles);
				RigVMProfilingInfo->AddOverallCycles(Cycles);
			}
		}

		if (!bMovingToNextInstructionSucceeded)
		{
			return ERigVMExecuteResult::Halted;
		}
		
#if UE_RIGVM_DEBUG_EXECUTION
		if (CVarControlRigDebugAllVMExecutions->GetBool() || ContextPublicData.bDebugExecution)
		{
			TArray<FString> CurrentWorkMemory;
			FRigVMMemoryStorageStruct* WorkMemory = GetWorkMemory(Context);
			int32 LineIndex = 0;
			for (int32 PropertyIndex=0; PropertyIndex<WorkMemory->Num(); ++PropertyIndex, ++LineIndex)
			{
				FString Line = FString::Printf(TEXT("%s: %s"), *WorkMemory->GetProperties()[PropertyIndex]->GetFullName(), *WorkMemory->GetDataAsString(PropertyIndex));
				if (ContextPublicData.PreviousWorkMemory.Num() > 0 && ContextPublicData.PreviousWorkMemory.IsValidIndex(PropertyIndex) && ContextPublicData.PreviousWorkMemory[PropertyIndex].StartsWith(TEXT(" -- ")))
				{
					ContextPublicData.PreviousWorkMemory[PropertyIndex].RightChopInline(4);
				}
				if (ContextPublicData.PreviousWorkMemory.Num() == 0 || (ContextPublicData.PreviousWorkMemory.IsValidIndex(PropertyIndex) && Line == ContextPublicData.PreviousWorkMemory[PropertyIndex]))
				{
					CurrentWorkMemory.Add(Line);
				}
				else
				{
					CurrentWorkMemory.Add(FString::Printf(TEXT(" -- %s"), *Line));
				}
			}
			for (const FRigVMExternalVariable& ExternalVariable : GetExternalVariables(Context))
			{
				if (ExternalVariable.Memory == nullptr)
				{
					continue;
				}
				
				FString Value;
				ExternalVariable.Property->ExportTextItem_Direct(Value, ExternalVariable.Memory, nullptr, nullptr, PPF_None);
				FString Line = FString::Printf(TEXT("External %s: %s"), *ExternalVariable.Name.ToString(), *Value);
				if (ContextPublicData.PreviousWorkMemory.Num() > 0 && ContextPublicData.PreviousWorkMemory.IsValidIndex(LineIndex) && ContextPublicData.PreviousWorkMemory[LineIndex].StartsWith(TEXT(" -- ")))
				{
					ContextPublicData.PreviousWorkMemory[LineIndex].RightChopInline(4);
				}
				if (ContextPublicData.PreviousWorkMemory.Num() == 0 || (ContextPublicData.PreviousWorkMemory.IsValidIndex(LineIndex) && Line == ContextPublicData.PreviousWorkMemory[LineIndex]))
				{
					CurrentWorkMemory.Add(Line);
				}
				else
				{
					CurrentWorkMemory.Add(FString::Printf(TEXT(" -- %s"), *Line));
				}
				++LineIndex;
			}
			ContextPublicData.DebugMemoryString += RigVMStringUtils::JoinStrings(CurrentWorkMemory, TEXT("\n")) + FString(TEXT("\n\n"));
			ContextPublicData.PreviousWorkMemory = CurrentWorkMemory;
		}
#endif
#endif
	}

	// The index can also run off the instruction array right after a nested run reached a limit. A jump to a negative
	// index leaves the loop before the range check above sees it, so the backward exit is caught here as well.
	if(!Context.bExecutionLimitReached && ContextPublicData.InstructionIndex < InFirstInstruction)
	{
		UE_LOGF(LogRigVM, Error, "%ls: instruction %d lies before the range [%d, %d] being run. Execution aborted.", *GetPathName(), ContextPublicData.InstructionIndex, InFirstInstruction, InLastInstruction);
		Context.bExecutionLimitReached = true;
	}
	return Context.CurrentExecuteResult = Context.bExecutionLimitReached ? ERigVMExecuteResult::Failed : ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URigVM::ExecuteBranch(FRigVMExtendedExecuteContext& Context, const FRigVMBranchInfo& InBranchToRun)
{
#if WITH_EDITOR
	const double LastExecutionMicroSecondsGuard = Context.GetRigVMProfilingInfo() ? Context.GetRigVMProfilingInfo()->GetLastExecutionMicroSeconds() : 0.0;
	ON_SCOPE_EXIT
	{
		if (Context.GetRigVMProfilingInfo())
		{
			Context.GetRigVMProfilingInfo()->SetLastExecutionMicroSeconds(LastExecutionMicroSecondsGuard);
		}
	};
#endif

	// Maintain all settings on the context - to be reset once the branch has executed. 
	FRigVMExecuteContext& PublicContext = Context.GetPublicData<>();
	TGuardValue<uint32> NumExecutionsGuard(PublicContext.NumExecutions, PublicContext.NumExecutions);
	TGuardValue<ERigVMExecuteResult> CurrentExecuteResultGuard(Context.CurrentExecuteResult, Context.CurrentExecuteResult);
	TGuardValue<FName> CurrentEntryNameGuard(Context.CurrentEntryName, Context.CurrentEntryName);
	TGuardValue<bool> bCurrentlyRunningRootEntryGuard(Context.bCurrentlyRunningRootEntry, Context.bCurrentlyRunningRootEntry);
	TGuardValue<FName> EventNameGuard(PublicContext.EventName, PublicContext.EventName);
	TGuardValue<FName> FunctionNameGuard(PublicContext.FunctionName, PublicContext.FunctionName);
	TGuardValue<int32> InstructionIndexGuard(PublicContext.InstructionIndex, PublicContext.InstructionIndex);
	TGuardValue<double> DeltaTimeGuard(PublicContext.DeltaTime, PublicContext.DeltaTime);
	TGuardValue<double> AbsoluteTimeGuard(PublicContext.AbsoluteTime, PublicContext.AbsoluteTime);
	TGuardValue<double> FramesPerSecondGuard(PublicContext.FramesPerSecond, PublicContext.FramesPerSecond);

	const int32 SliceDepth = Context.GetSliceDepth();
	const ERigVMExecuteResult BranchResult = ExecuteInstructions(Context, InBranchToRun.FirstInstruction, InBranchToRun.LastInstruction);
	Context.DiscardLoopSlicesAbove(SliceDepth);
	return BranchResult;
}

void URigVM::ClearExternalVariables(FRigVMExtendedExecuteContext& Context)
{
	UE::TWriteScopeLock<FTransactionallySafeRWLock> SharedCacheLock(SharedCacheMutex);
	TGuardValue<int32> SharedCacheOwnerGuard(SharedCacheLockOwnerThreadId, (int32)FPlatformTLS::GetCurrentThreadId());

	ClearExternalVariables_NoLock(Context);
}

void URigVM::ClearExternalVariables_NoLock(FRigVMExtendedExecuteContext& Context)
{
	CheckSharedCacheLockHeld();

	ExternalVariables.Reset();
	Context.ExternalVariableRuntimeData.Reset();
}

FRigVMExternalVariableDef URigVM::GetExternalVariableDefByName(const FName& InExternalVariableName)
{
	for (const FRigVMExternalVariableDef& ExternalVariable : ExternalVariables)
	{
		if (ExternalVariable.GetName() == InExternalVariableName)
		{
			return ExternalVariable;
		}
	}
	return FRigVMExternalVariableDef();
}

FRigVMExternalVariable URigVM::GetExternalVariableByName(const FRigVMExtendedExecuteContext& Context, const FName& InExternalVariableName)
{
	const int32 NumExternalVariables = ExternalVariables.Num();
	for (int i=0; i<NumExternalVariables; ++i)
	{
		const FRigVMExternalVariableDef& ExternalVariableDef = ExternalVariables[i];
		if (ExternalVariableDef.GetName() == InExternalVariableName)
		{
			const FRigVMExternalVariableRuntimeData& ExternalVariableData = Context.ExternalVariableRuntimeData[i];
			return FRigVMExternalVariable(ExternalVariableDef, ExternalVariableData.Memory);;
		}
	}
	return FRigVMExternalVariable();
}

void URigVM::SetExternalVariableDefs(const TArray<FRigVMExternalVariable>& InExternalVariables)
{
	UE::TWriteScopeLock<FTransactionallySafeRWLock> SharedCacheLock(SharedCacheMutex);
	TGuardValue<int32> SharedCacheOwnerGuard(SharedCacheLockOwnerThreadId, (int32)FPlatformTLS::GetCurrentThreadId());

	SetExternalVariableDefs_NoLock(InExternalVariables);
}

void URigVM::SetExternalVariableDefs_NoLock(const TArray<FRigVMExternalVariable>& InExternalVariables)
{
	CheckSharedCacheLockHeld();

	ExternalVariables.Reset(InExternalVariables.Num());
	for (const FRigVMExternalVariableDef& ExternalVariable : InExternalVariables)
	{
		ExternalVariables.Add(ExternalVariable);
	}

	RefreshExternalPropertyPaths();
}

void URigVM::SetPropertyValueFromString(FRigVMExtendedExecuteContext& Context, const FRigVMOperand& InOperand, const FString& InDefaultValue)
{
	FRigVMMemoryStorageStruct* Memory = GetMemoryByType(Context, InOperand.GetMemoryType());
	if(Memory == nullptr)
	{
		return;
	}

	Memory->SetDataFromString(InOperand.GetRegisterIndex(), InDefaultValue);
}

FRigVMRegistry_NoLock* URigVM::GetLocalizedRegistry() const
{
	UE::TScopeLock CreateLocalizedRegistryScopeLock(CreateLocalizedRegistryMutex);
	
	if(LocalizedRegistry.IsValid())
	{
		return LocalizedRegistry.Get();
	}
	return nullptr;
}

bool URigVM::CreateLocalizedRegistryIfRequired(bool bForce)
{
	UE::TScopeLock CreateLocalizedRegistryScopeLock(CreateLocalizedRegistryMutex);
	return CreateLocalizedRegistryIfRequired_NoLock(bForce);
}

bool URigVM::CreateLocalizedRegistryIfRequired_NoLock(bool bForce)
{
	if(LocalizedRegistry.IsValid())
	{
		return true;
	}

	if(!bForce && CVarRigVMEnableLocalizedRegistry.GetValueOnAnyThread() == false)
	{
		return false;
	}

	auto ResetLocalizedRegistry = [this]() -> bool
	{
		LocalizedRegistry.Reset();
		FunctionsStorage.Reset();
		FactoriesStorage.Reset();
		verify(ResolveFunctionsIfRequired());
		return false;
	};
		
	// create a new registry
	TSharedRef<FRigVMRegistry_NoLock> TemporaryRegistry = FRigVMRegistry_NoLock::CreateLocalizedRegistry();
	FRigVMRegistryHandle TemporaryHandle(&TemporaryRegistry.Get());

	RefreshInstructionsIfRequired();
	if(ExternalPropertyPaths.IsEmpty())
	{
		RefreshExternalPropertyPaths();
	}
	ResolveFunctionsIfRequired();

	const FRigVMByteCode& ByteCode = GetByteCode();

	// add all required types to it
	{
	FRigVMRegistryReadLock ReadLock;

	for (int32 InstructionIndex = 0; InstructionIndex < Instructions.Num(); InstructionIndex++)
	{
		FRigVMOperandArray Operands = ByteCode.GetOperandsForOp(Instructions[InstructionIndex]);
		for(const FRigVMOperand& Operand : Operands)
		{
			const FProperty* Property = nullptr;
			switch(Operand.GetMemoryType())
			{
				case ERigVMMemoryType::Literal:
				{
					if(Operand.GetRegisterOffset() != INDEX_NONE)
					{
						if(!LiteralMemoryStorage.GetPropertyPaths().IsValidIndex(Operand.GetRegisterOffset()))
						{
							UE_LOGF(LogRigVM, Error, "%ls: Cannot resolve literal memory property path '%d'.", *GetPathName(), Operand.GetRegisterOffset());
							return ResetLocalizedRegistry();
						}
						Property = LiteralMemoryStorage.GetPropertyPaths()[Operand.GetRegisterOffset()].GetTailProperty();
					}
					else
					{
						if(!LiteralMemoryStorage.IsValidIndex(Operand.GetRegisterIndex()))
						{
							UE_LOGF(LogRigVM, Error, "%ls: Cannot resolve literal memory property '%d'.", *GetPathName(), Operand.GetRegisterIndex());
							return ResetLocalizedRegistry();
						}
						Property = LiteralMemoryStorage.GetProperty(Operand.GetRegisterIndex());
					}
					break;
				}
				case ERigVMMemoryType::Work:
				{
					if(Operand.GetRegisterOffset() != INDEX_NONE)
					{
						if(!DefaultWorkMemoryStorage.GetPropertyPaths().IsValidIndex(Operand.GetRegisterOffset()))
						{
							UE_LOGF(LogRigVM, Error, "%ls: Cannot resolve work memory property path '%d'.", *GetPathName(), Operand.GetRegisterOffset());
							return ResetLocalizedRegistry();
						}
						Property = DefaultWorkMemoryStorage.GetPropertyPaths()[Operand.GetRegisterOffset()].GetTailProperty();
					}
					else
					{
						if(!DefaultWorkMemoryStorage.IsValidIndex(Operand.GetRegisterIndex()))
						{
							UE_LOGF(LogRigVM, Error, "%ls: Cannot resolve work memory property '%d'.", *GetPathName(), Operand.GetRegisterIndex());
							return ResetLocalizedRegistry();
						}
						Property = DefaultWorkMemoryStorage.GetProperty(Operand.GetRegisterIndex());
					}
					break;
				}
				case ERigVMMemoryType::External:
				{
					if(Operand.GetRegisterOffset() != INDEX_NONE)
					{
						if(!ExternalPropertyPaths.IsValidIndex(Operand.GetRegisterOffset()))
						{
							RefreshExternalPropertyPaths();
						}
						if(!ExternalPropertyPaths.IsValidIndex(Operand.GetRegisterOffset()))
						{
							UE_LOGF(LogRigVM, Error, "%ls: Cannot resolve external variable property path '%d'.", *GetPathName(), Operand.GetRegisterOffset());
							return ResetLocalizedRegistry();
						}
						Property = ExternalPropertyPaths[Operand.GetRegisterOffset()].GetTailProperty();
					}
					else
					{
						if(!ExternalVariables.IsValidIndex(Operand.GetRegisterIndex()))
						{
							UE_LOGF(LogRigVM, Error, "%ls: Cannot resolve external variable '%d'.", *GetPathName(), Operand.GetRegisterIndex());
							return ResetLocalizedRegistry();
						}
						Property = ExternalVariables[Operand.GetRegisterIndex()].GetProperty();
					}
					break;
				}
				case ERigVMMemoryType::Debug:
				default:
				{
					break;
				}
			}

			if(Property == nullptr)
			{
				continue;
			}

			// set up the types - but try to avoid loading types relying on StaticFindObjectFast
			// since this may be happening during GC or serialization
			const FName CPPTypeName = *RigVMTypeUtils::GetCPPTypeFromProperty(Property);
			UObject* CPPTypeObject = RigVMTypeUtils::GetCPPTypeObjectFromProperty(Property);

			if (CPPTypeObject && ReadLock->IsSpecificallyAllowedType_NoLock(CPPTypeObject))
			{
				TemporaryHandle->AddSpecificallyAllowedType_NoLock(CPPTypeObject);
			}
			TemporaryHandle->FindOrAddType_NoLock(FRigVMTemplateArgumentType(CPPTypeName, CPPTypeObject, bIsSerializing), true /* force */);
		}
	}

	// for dispatch functions we need to register all of the argument types for the given permutations
	// otherwise we won't be able to retrieve the permutation from string again later.
	{
		for(const FRigVMFunction* Function : FunctionsStorage)
		{
			if(Function && Function->Factory)
			{
				TArray<TRigVMTypeIndex> ArgumentTypeIndices;
				Function->GetArgumentTypeIndices_NoLock(ReadLock, ArgumentTypeIndices);
			
				for(const TRigVMTypeIndex& ArgumentTypeIndex : ArgumentTypeIndices)
				{
					if (ArgumentTypeIndex != INDEX_NONE)
					{
						const FRigVMTemplateArgumentType& Type = ReadLock->GetType_NoLock(ArgumentTypeIndex);
						if (Type.IsValid())
						{
							if (Type.CPPTypeObject && ReadLock->IsSpecificallyAllowedType_NoLock(Type.CPPTypeObject))
							{
								TemporaryHandle->AddSpecificallyAllowedType_NoLock(Type.CPPTypeObject);
							}
							TemporaryRegistry->FindOrAddType_NoLock(Type, true /* force */);
						}
						else
						{
							UE_LOGF(LogRigVM, Error, "%ls: Cannot resolve Argument Type %d for function '%ls'.", *GetPathName(), (int32)ArgumentTypeIndex, *Function->Name);
							return ResetLocalizedRegistry();
						}
					}
				}
			}
		}
	}

	// register all of the factories
	TMap<const FRigVMDispatchFactory*, TArray<const FRigVMFunction*>> RequiredFactories;
	for(const FRigVMFunction* Function : FunctionsStorage)
	{
		if(Function == nullptr)
		{
			continue;
		}
		if(Function->Factory)
		{
			RequiredFactories.FindOrAdd(Function->Factory).Add(Function);
		}
	}
	for(const TPair<const FRigVMDispatchFactory*, TArray<const FRigVMFunction*>>& Pair : RequiredFactories)
	{
		const FRigVMDispatchFactory* Factory = Pair.Key;
		if (Factory == nullptr)
		{
			UE_LOGF(LogRigVM, Error, "Found an unexpected nullptr for required dispatch factories in VM '%ls'.", *GetPathName());
			return ResetLocalizedRegistry();
		}

		UScriptStruct* FactoryStruct = Factory->GetScriptStruct();
		if (FactoryStruct == nullptr)
		{
			UE_LOGF(LogRigVM, Error, "Dispatch factory '%ls' has an unexpected nullptr for its script struct in VM '%ls'.", *Factory->GetFactoryName().ToString(), *GetPathName());
			return ResetLocalizedRegistry();
		}

		const TArray<const FRigVMFunction*>& OriginalFunctionsForFactory = Pair.Value; 

		// flatten the argument infos to the permutations used only
		TArray<FRigVMTemplateArgumentInfo> TemporaryArgumentInfos;
		{
			const TArray<FRigVMTemplateArgumentInfo> FlattenedArgumentInfos = Factory->GetTemplate_NoLock(ReadLock)->GetFlattenedArgumentInfosForFunctions_NoLock(OriginalFunctionsForFactory, ReadLock);
			TemporaryArgumentInfos.Reserve(FlattenedArgumentInfos.Num());

			for(const FRigVMTemplateArgumentInfo& ArgumentInfo : FlattenedArgumentInfos)
			{
				const TArray<TRigVMTypeIndex>& OriginalTypeIndices = ArgumentInfo.GetArgument_NoLock(ReadLock).TypeIndices;
				TArray<TRigVMTypeIndex> TemporaryTypeIndices;
				TemporaryTypeIndices.Reserve(OriginalTypeIndices.Num());
				
				for(int32 TypeIndex = 0; TypeIndex < OriginalTypeIndices.Num(); TypeIndex++)
				{
					const FRigVMTemplateArgumentType OriginalType = ReadLock.GetRegistry().GetType_NoLock(OriginalTypeIndices[TypeIndex]);
					if (!OriginalType.IsValid())
					{
						UE_LOGF(LogRigVM, Error, "Cannot register dispatch dispatch '%ls' for VM '%ls'. Invalid types found.\nCannot localize registry.", *Factory->GetFactoryName().ToString(), *GetPathName());
						return ResetLocalizedRegistry();
					}

					if (OriginalType.CPPTypeObject && (OriginalType.CPPTypeObject->IsA<UClass>() || ReadLock->IsSpecificallyAllowedType_NoLock(OriginalType.CPPTypeObject)))
					{
						TemporaryRegistry->AddSpecificallyAllowedType_NoLock(OriginalType.CPPTypeObject);
					}
					TemporaryTypeIndices.Add(TemporaryRegistry->FindOrAddType_NoLock(OriginalType, true /* force */));
					if (TemporaryTypeIndices.Last() == INDEX_NONE)
					{
						UE_LOGF(LogRigVM, Error, "Cannot register type '%ls' in dispatch '%ls' for VM '%ls'\nCannot localize registry.", *OriginalType.CPPType.ToString(), *Factory->GetFactoryName().ToString(), *GetPathName());
						return ResetLocalizedRegistry();
					}

					const FRigVMTemplateArgumentType TemporaryType = TemporaryRegistry->GetType_NoLock(TemporaryTypeIndices.Last());
					if(TemporaryType != OriginalType)
					{
						UE_LOGF(LogRigVM, Error, "Registered type '%ls' in dispatch '%ls' does not match ('%ls') for VM '%ls'\nCannot localize registry.", *OriginalType.CPPType.ToString(), *Factory->GetFactoryName().ToString(), *TemporaryType.CPPType.ToString(), *GetPathName());
						return ResetLocalizedRegistry();
					}
				}
				TemporaryArgumentInfos.Add(FRigVMTemplateArgumentInfo::MakeFlattenedFromTypeIndices(ArgumentInfo.Name, ArgumentInfo.Direction, TemporaryTypeIndices));
			}
		}

		// register the factory
		FRigVMDispatchFactory* TemporaryFactory = const_cast<FRigVMDispatchFactory*>(TemporaryRegistry->RegisterFactory_NoLock(FactoryStruct, TemporaryArgumentInfos));

		// update all argument name caches,
		// force create all function pointers
		if(FRigVMTemplate* Template = const_cast<FRigVMTemplate*>(TemporaryFactory->GetTemplate_NoLock(TemporaryHandle)))
		{
			(void)TemporaryFactory->UpdateArgumentNameCache_NoLock(Template->NumArguments(), TemporaryHandle);

			TArray<const FRigVMFunction*> TemporaryFunctionsForFactory;
			TemporaryFunctionsForFactory.Reserve(OriginalFunctionsForFactory.Num());
			
			for (int32 PermutationIndex = 0; PermutationIndex < Template->NumPermutations_NoLock(TemporaryHandle); PermutationIndex++)
			{
				const FRigVMFunction* TemporaryPermutation = Template->GetOrCreatePermutation_NoLock(PermutationIndex, TemporaryHandle);
				if (!TemporaryPermutation)
				{
					FRigVMTemplateTypeMap Types = Template->GetTypesForPermutation_NoLock(PermutationIndex, TemporaryHandle);
					const FString TypesString = Template->GetStringFromArgumentTypes(Types, TemporaryHandle);
					UE_LOGF(LogRigVM, Error, "Cannot create permutation [%03d] of template '%ls' types '%ls' for VM '%ls'\nCannot localize registry.", PermutationIndex, *Template->GetNotation().ToString(), *TypesString, *GetPathName());
					return ResetLocalizedRegistry();
				}

				TemporaryFunctionsForFactory.Add(TemporaryPermutation);
			}

			for (const FRigVMFunction* OriginalFunction : OriginalFunctionsForFactory)
			{
				int32 TemporaryFunctionIndex = TemporaryFunctionsForFactory.IndexOfByPredicate([OriginalFunction](const FRigVMFunction* TemporaryFunction)
				{
					return OriginalFunction->Name == TemporaryFunction->Name;
				});

				if (TemporaryFunctionIndex == INDEX_NONE)
				{
					for (int32 OriginalFunctionIndex = 0; OriginalFunctionIndex < OriginalFunctionsForFactory.Num(); OriginalFunctionIndex++)
					{
						UE_LOGF(LogRigVM, Error, "Original function [%03d] '%ls' of template '%ls' for VM '%ls'.", OriginalFunctionIndex, *OriginalFunctionsForFactory[OriginalFunctionIndex]->Name, *Template->GetNotation().ToString(), *GetPathName());
					}
					for (TemporaryFunctionIndex = 0; TemporaryFunctionIndex < TemporaryFunctionsForFactory.Num(); TemporaryFunctionIndex++)
					{
						UE_LOGF(LogRigVM, Error, "Temporary function [%03d] '%ls' of template '%ls' for VM '%ls'.", TemporaryFunctionIndex, *TemporaryFunctionsForFactory[TemporaryFunctionIndex]->Name, *Template->GetNotation().ToString(), *GetPathName());
					}
					UE_LOGF(LogRigVM, Error, "Missing expected permutation '%ls' of template '%ls' for VM '%ls'.\nCannot localize registry.", *OriginalFunction->Name, *Template->GetNotation().ToString(), *GetPathName());
					return ResetLocalizedRegistry();
				}
			}
		}
	}
	}

	// register all functions
	for(const FRigVMFunction* Function : FunctionsStorage)
	{
		if(Function == nullptr)
		{
			continue;
		}
		
		if(Function->Factory)
		{
			// pulling on the function makes sure the permutation exists
			if (!TemporaryRegistry->FindFunction_NoLock(*Function->Name))
			{
				for (int32 FactoryIndex = 0; FactoryIndex < TemporaryRegistry->GetFactories_NoLock().Num(); FactoryIndex++)
				{
					const FRigVMDispatchFactory* AvailableFactory = TemporaryRegistry->GetFactories_NoLock()[FactoryIndex];
					UE_LOGF(LogRigVM, Error, "Available factory [%03d] '%ls' for VM '%ls'", FactoryIndex, *AvailableFactory->GetFactoryName().ToString(), *GetPathName());
				}
				for (const FRigVMFunction& AvailableFunction : TemporaryRegistry->GetFunctions_NoLock())
				{
					UE_LOGF(LogRigVM, Error, "Available function [%03d] '%ls' for VM '%ls'", AvailableFunction.Index, *AvailableFunction.Name, *GetPathName());
				}

				UE_LOGF(LogRigVM, Error, "Cannot find expected permutation '%ls' for VM '%ls'\nCannot localize registry.", *Function->Name, *GetPathName());
				return ResetLocalizedRegistry();
			}
		}
		else
		{
			// registering the function will also register it's potential template
			TemporaryRegistry->Register_NoLock(*Function->Name, Function->FunctionPtr, Function->Struct, Function->Arguments);
		}
	}

	// finally relate this VM to the localized registry
	LocalizedRegistry = TemporaryRegistry.ToSharedPtr();

	// now that we've registered all functions - let's re-resolve the functions
	FunctionsStorage.Reset();
	FactoriesStorage.Reset();

	// if any of the functions fail to resolve we'll revert back to the global registry
	if(!ResolveFunctionsIfRequired())
	{
		UE_LOGF(LogRigVM, Error, "Cannot localize registry due to missing function.");
		return ResetLocalizedRegistry();
	}

	return true;
}

FString URigVM::GetLocalizedRegistryAsString() const
{
	if (!LocalizedRegistry.IsValid())
	{
		return FString();
	}

	FRigVMObjectArchive Archive;
	{
		FRigVMObjectArchiveWriter Writer(Archive, nullptr);
		LocalizedRegistry->Serialize_NoLock(Writer, this);
	}
	Archive.Compress();
	return Archive.ToString();
}

void URigVM::SetLocalizedRegistryFromString(const FString& InData)
{
	LocalizedRegistry.Reset();
	
	if (InData.IsEmpty())
	{
		return;
	}
	
	FRigVMObjectArchive Archive;
	if (!Archive.SetFromString(InData))
	{
		return;
	}

	if (!Archive.Decompress())
	{
		return;
	}

	LocalizedRegistry = FRigVMRegistry_NoLock::CreateLocalizedRegistry();
	{
		FRigVMObjectArchiveReader Reader(Archive, nullptr);
		LocalizedRegistry->Serialize_NoLock(Reader, this);
	}
}

#if WITH_EDITOR

TArray<FString> URigVM::DumpByteCodeAsTextArray(FRigVMExtendedExecuteContext& Context, const TArray<int32>& InInstructionOrder, bool bIncludeLineNumbers, TFunction<FString(const FString& RegisterName, const FString& RegisterOffsetName)> OperandFormatFunction)
{
	RefreshInstructionsIfRequired();
	const FRigVMByteCode& ByteCode = GetByteCode();
	const TArray<FName>& FunctionNames = GetFunctionNames();

	TArray<int32> InstructionOrder;
	InstructionOrder.Append(InInstructionOrder);
	if (InstructionOrder.Num() == 0)
	{
		for (int32 InstructionIndex = 0; InstructionIndex < Instructions.Num(); InstructionIndex++)
		{
			InstructionOrder.Add(InstructionIndex);
		}
	}

	TArray<FString> Result;

	for (int32 InstructionIndex : InstructionOrder)
	{
		FString ResultLine;

		switch (Instructions[InstructionIndex].OpCode)
		{
			case ERigVMOpCode::Execute:
			{
				const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instructions[InstructionIndex]);
				FString FunctionName = FunctionNames[Op.CallableIndex].ToString();
				FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instructions[InstructionIndex]);

				TArray<FString> Labels;
				for (const FRigVMOperand& Operand : Operands)
				{
					Labels.Add(GetOperandLabel(Context, Operand, OperandFormatFunction));
				}

				ResultLine = FString::Printf(TEXT("%s(%s)"), *FunctionName, *RigVMStringUtils::JoinStrings(Labels, TEXT(",")));
				break;
			}
			case ERigVMOpCode::InvokeCallable:
			{
				const FRigVMInvokeCallableOp& Op = ByteCode.GetOpAt<FRigVMInvokeCallableOp>(Instructions[InstructionIndex]);
				const FRigVMCallableInfo* CallableInfo = ByteCode.GetCallable(Op.CallableIndex);
				check(CallableInfo);
				const FString CallableName = CallableInfo->Name.ToString();
				FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instructions[InstructionIndex]);

				TArray<FString> Labels;
				for (const FRigVMOperand& Operand : Operands)
				{
					Labels.Add(GetOperandLabel(Context, Operand, OperandFormatFunction));
				}

				ResultLine = FString::Printf(TEXT("%s(%s)"), *CallableName, *RigVMStringUtils::JoinStrings(Labels, TEXT(",")));
				break;
			}
			case ERigVMOpCode::Zero:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Set %s to 0"), *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::BoolFalse:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Set %s to False"), *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::BoolTrue:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Set %s to True"), *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::Increment:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Inc %s ++"), *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::Decrement:
			{
				const FRigVMUnaryOp& Op = ByteCode.GetOpAt<FRigVMUnaryOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Dec %s --"), *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::Copy:
			{
				const FRigVMCopyOp& Op = ByteCode.GetOpAt<FRigVMCopyOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Copy %s to %s"), *GetOperandLabel(Context, Op.Source, OperandFormatFunction), *GetOperandLabel(Context, Op.Target, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::Equals:
			{
				const FRigVMComparisonOp& Op = ByteCode.GetOpAt<FRigVMComparisonOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Set %s to %s == %s "), *GetOperandLabel(Context, Op.Result, OperandFormatFunction), *GetOperandLabel(Context, Op.A, OperandFormatFunction), *GetOperandLabel(Context, Op.B, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::NotEquals:
			{
				const FRigVMComparisonOp& Op = ByteCode.GetOpAt<FRigVMComparisonOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Set %s to %s != %s"), *GetOperandLabel(Context, Op.Result, OperandFormatFunction), *GetOperandLabel(Context, Op.A, OperandFormatFunction), *GetOperandLabel(Context, Op.B, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::JumpAbsolute:
			{
				const FRigVMJumpOp& Op = ByteCode.GetOpAt<FRigVMJumpOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Jump to instruction %d"), Op.InstructionIndex);
				break;
			}
			case ERigVMOpCode::JumpForward:
			{
				const FRigVMJumpOp& Op = ByteCode.GetOpAt<FRigVMJumpOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Jump %d instructions forwards"), Op.InstructionIndex);
				break;
			}
			case ERigVMOpCode::JumpBackward:
			{
				const FRigVMJumpOp& Op = ByteCode.GetOpAt<FRigVMJumpOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Jump %d instructions backwards"), Op.InstructionIndex);
				break;
			}
			case ERigVMOpCode::JumpAbsoluteIf:
			{
				const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instructions[InstructionIndex]);
				if (Op.Condition)
				{
					ResultLine = FString::Printf(TEXT("Jump to instruction %d if %s"), Op.InstructionIndex, *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				}
				else
				{
					ResultLine = FString::Printf(TEXT("Jump to instruction %d if !%s"), Op.InstructionIndex, *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				}
				break;
			}
			case ERigVMOpCode::JumpForwardIf:
			{
				const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instructions[InstructionIndex]);
				if (Op.Condition)
				{
					ResultLine = FString::Printf(TEXT("Jump %d instructions forwards if %s"), Op.InstructionIndex, *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				}
				else
				{
					ResultLine = FString::Printf(TEXT("Jump %d instructions forwards if !%s"), Op.InstructionIndex, *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				}
				break;
			}
			case ERigVMOpCode::JumpBackwardIf:
			{
				const FRigVMJumpIfOp& Op = ByteCode.GetOpAt<FRigVMJumpIfOp>(Instructions[InstructionIndex]);
				if (Op.Condition)
				{
					ResultLine = FString::Printf(TEXT("Jump %d instructions backwards if %s"), Op.InstructionIndex, *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				}
				else
				{
					ResultLine = FString::Printf(TEXT("Jump %d instructions backwards if !%s"), Op.InstructionIndex, *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				}
				break;
			}
			case ERigVMOpCode::ChangeType:
			{
				const FRigVMChangeTypeOp& Op = ByteCode.GetOpAt<FRigVMChangeTypeOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Change type of %s"), *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::Exit:
			{
				ResultLine = TEXT("Exit");
				break;
			}
			case ERigVMOpCode::BeginBlock:
			{
				ResultLine = TEXT("Begin Block");
				break;
			}
			case ERigVMOpCode::EndBlock:
			{
				ResultLine = TEXT("End Block");
				break;
			}
			case ERigVMOpCode::InvokeEntry:
			{
				const FRigVMInvokeEntryOp& Op = ByteCode.GetOpAt<FRigVMInvokeEntryOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Invoke entry %s"), *Op.EntryName.ToString());
				break;
			}
			case ERigVMOpCode::JumpToBranch:
			{
				const FRigVMJumpToBranchOp& Op = ByteCode.GetOpAt<FRigVMJumpToBranchOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Jump To Branch %s"), *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::RunInstructions:
			{
				const FRigVMRunInstructionsOp& Op = ByteCode.GetOpAt<FRigVMRunInstructionsOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Run Instructions %d-%d (%s)"), Op.StartInstruction, Op.EndInstruction, *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			case ERigVMOpCode::SetupTraits:
			{
				const FRigVMSetupTraitsOp& Op = ByteCode.GetOpAt<FRigVMSetupTraitsOp>(Instructions[InstructionIndex]);
				ResultLine = FString::Printf(TEXT("Setup Traits (%s)"), *GetOperandLabel(Context, Op.Arg, OperandFormatFunction));
				break;
			}
			default:
			{
				ensure(false);
				break;
			}
		}

		if (bIncludeLineNumbers)
		{
			FString ResultIndexStr = FString::FromInt(InstructionIndex);
			while (ResultIndexStr.Len() < 3)
			{
				ResultIndexStr = TEXT("0") + ResultIndexStr;
			}
			Result.Add(FString::Printf(TEXT("%s. %s"), *ResultIndexStr, *ResultLine));
		}
		else
		{
			Result.Add(ResultLine);
		}
	}

	return Result;
}

FString URigVM::DumpByteCodeAsText(FRigVMExtendedExecuteContext& Context, const TArray<int32>& InInstructionOrder, bool bIncludeLineNumbers)
{
	RefreshExternalPropertyPaths();
	return RigVMStringUtils::JoinStrings(DumpByteCodeAsTextArray(Context, InInstructionOrder, bIncludeLineNumbers), TEXT("\n"));
}

FString URigVM::GetOperandLabel(FRigVMExtendedExecuteContext& Context, const FRigVMOperand& InOperand, TFunction<FString(const FString& RegisterName, const FString& RegisterOffsetName)> FormatFunction)
{
	FString RegisterName;
	FString RegisterOffsetName;
	if (InOperand.GetMemoryType() == ERigVMMemoryType::External)
	{
		const FRigVMExternalVariableDef& ExternalVariable = ExternalVariables[InOperand.GetRegisterIndex()];
		RegisterName = FString::Printf(TEXT("Variable::%s"), *ExternalVariable.GetName().ToString());
		if (InOperand.GetRegisterOffset() != INDEX_NONE)
		{
			if(ensure(ExternalPropertyPaths.IsValidIndex(InOperand.GetRegisterOffset())))
			{
				RegisterOffsetName = ExternalPropertyPaths[InOperand.GetRegisterOffset()].ToString();
			}
		}
	}
	else
	{
		FRigVMMemoryStorageStruct* Memory = GetMemoryByType(Context, InOperand.GetMemoryType());
		if(Memory == nullptr)
		{
			return FString();
		}

		if(!Memory->IsValidIndex(InOperand.GetRegisterIndex()))
		{
			if(Memory->Num() == 0)
			{
				Memory = GetDefaultMemoryByType(InOperand.GetMemoryType());
			}
		}

		if(!Memory->IsValidIndex(InOperand.GetRegisterIndex()))
		{
			static const UEnum* MemoryTypeEnum = StaticEnum<ERigVMMemoryType>();
			static constexpr TCHAR Format[] = TEXT("%s_%d");
			RegisterName = FString::Printf(Format, *MemoryTypeEnum->GetDisplayNameTextByValue((int64)InOperand.GetMemoryType()).ToString(), InOperand.GetRegisterIndex());
		}
		else
		{
			RegisterName = Memory->GetProperties()[InOperand.GetRegisterIndex()]->GetName();
			RegisterOffsetName =
				InOperand.GetRegisterOffset() != INDEX_NONE ?
				Memory->GetPropertyPaths()[InOperand.GetRegisterOffset()].ToString() :
				FString();
		}
	}
	
	FString OperandLabel = RegisterName;
	
	// caller can provide an alternative format to override the default format(optional)
	if (FormatFunction)
	{
		OperandLabel = FormatFunction(RegisterName, RegisterOffsetName);
	}

	return OperandLabel;
}

#endif

void URigVM::ClearDebugMemory(FRigVMExtendedExecuteContext& Context)
{
#if WITH_EDITOR
	if (GetDebugMemory(Context))
	{
		for (int32 PropertyIndex = 0; PropertyIndex < GetDebugMemory(Context)->Num(); PropertyIndex++)
		{
			if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(GetDebugMemory(Context)->GetProperties()[PropertyIndex]))
			{
				FScriptArrayHelper ArrayHelper(ArrayProperty, GetDebugMemory(Context)->GetData<uint8>(PropertyIndex));
				ArrayHelper.EmptyValues();
			}
		}
	}
#endif
}

void URigVM::PreCacheSingleMemoryHandle(const FRigVMRegistryHandle& InRegistry, int32 InInstructionIndex, int32 InHandleIndex, const FRigVMBranchInfoKey& InBranchInfoKey, const FRigVMOperand& InArg, bool bForExecute)
{
	FRigVMMemoryStorageStruct* Memory = GetDefaultMemoryByType(InArg.GetMemoryType());

	if (InArg.GetMemoryType() == ERigVMMemoryType::External)
	{
		const FRigVMPropertyPath* PropertyPath = nullptr;
		if (InArg.GetRegisterOffset() != INDEX_NONE)
		{
			check(ExternalPropertyPaths.IsValidIndex(InArg.GetRegisterOffset()));
			PropertyPath = &ExternalPropertyPaths[InArg.GetRegisterOffset()];
		}

		check(ExternalVariables.IsValidIndex(InArg.GetRegisterIndex()));

		const int32 ExternalVariableIndex = InArg.GetRegisterIndex();
		FRigVMExternalVariableDef& ExternalVariable = ExternalVariables[ExternalVariableIndex];
		check(ExternalVariable.IsValid());

		// External variables store the ExternalVariableIndex as the memory offset, as it is needed to generate the final memory address
		PreCachedMemoryHandles[InHandleIndex] = { (uint8*)((PTRINT)ExternalVariableIndex), ExternalVariable.GetProperty(), PropertyPath };
		PreCachedMemoryHandlesMemoryType[InHandleIndex] = ERigVMMemoryType::External;
		return;
	}

	const FRigVMPropertyPath* PropertyPath = nullptr;
	if (InArg.GetRegisterOffset() != INDEX_NONE)
	{
		check(Memory->GetPropertyPaths().IsValidIndex(InArg.GetRegisterOffset()));
		PropertyPath = &Memory->GetPropertyPaths()[InArg.GetRegisterOffset()];
		if (PropertyPath->IsEmpty())
		{
			UE_LOGF(LogRigVM, Error, "VM '%ls' uses an invalid property path.", *GetPathName());
			PropertyPath = nullptr;
		}
	}

	// if you are hitting this it's likely that the VM was created outside of a valid
	// package. the compiler bases the memory class construction on the package the VM
	// is in - so a VM under GetTransientPackage() can be created - but not run.
	uint8* Data = Memory->GetData<uint8>(InArg.GetRegisterIndex());
	PTRINT DataOffset = ((uint8*)Data - (uint8*)Memory->GetContainerPtr());
	const FProperty* Property = Memory->GetProperties()[InArg.GetRegisterIndex()];
	FRigVMMemoryHandle& Handle = PreCachedMemoryHandles[InHandleIndex];

	Handle = { (uint8*)DataOffset, Property, PropertyPath };
	PreCachedMemoryHandlesMemoryType[InHandleIndex] = InArg.GetMemoryType();

	// if we are lazy executing update the handle to point to a lazy branch
	if (InBranchInfoKey.IsValid())
	{
		if (const FRigVMBranchInfo* BranchInfo = GetByteCode().GetBranchInfo(InBranchInfoKey))
		{
			FRigVMLazyBranch* LazyBranch = &LazyBranches[BranchInfo->Index];
			LazyBranch->VM = this;
			LazyBranch->BranchInfo = *BranchInfo;
			Handle.LazyBranch = LazyBranch;
		}
	}

#if UE_BUILD_DEBUG
	// make sure the handle points to valid memory
	if (PropertyPath)
	{
		if (!Handle.bIsForwarded)
		{
			uint8* MemoryPtr = (uint8*)Memory->GetContainerPtr() + (PTRINT)Handle.GetOutputData();
			// don't check the result - since it may be an array element
			// that doesn't exist yet. 
			PropertyPath->GetData<uint8>(MemoryPtr, Property);
		}
	}
#endif
}

void URigVM::GeneratePatchedHandles(
	const TArrayView<FRigVMMemoryHandle>& OutHandles,
	const TArray<FRigVMExternalVariableRuntimeData>& ExternalVariablesRuntimeData,
	const TStaticArray<uint8*, (int32)ERigVMMemoryType::Num>& VMMemoryPtrs,
	const TArray<FRigVMMemoryHandle>& PreCachedMemoryHandles,
	const TArray<ERigVMMemoryType>& PreCachedMemoryHandlesMemoryType,
	int32 FirstHandleIndex,
	int32 OperandCount)
{
	check(OutHandles.Num() == OperandCount);
	for (int32 HandleIndex = 0; HandleIndex < OperandCount; HandleIndex++)
	{
		const int32 PreCachedHandleIndex = FirstHandleIndex + HandleIndex;
		const FRigVMMemoryHandle& PreCachedHandle = PreCachedMemoryHandles[PreCachedHandleIndex];
		
		OutHandles[HandleIndex] = GeneratePatchedHandle(ExternalVariablesRuntimeData, VMMemoryPtrs, PreCachedMemoryHandlesMemoryType[PreCachedHandleIndex], PreCachedHandle);
	}
}

FRigVMMemoryHandle URigVM::GeneratePatchedHandle(
	const TArray<FRigVMExternalVariableRuntimeData>& ExternalVariablesRuntimeData,
	const TStaticArray<uint8*, (int32)ERigVMMemoryType::Num>& VMMemoryPtrs,
	ERigVMMemoryType HandleMemoryType,
	const FRigVMMemoryHandle& PreCachedHandle)
{
	FRigVMMemoryHandle Handle = PreCachedHandle;

	if (HandleMemoryType == ERigVMMemoryType::External)
	{
		const int32 ExternalVariableIndex = (int32)((PTRINT)Handle.Ptr); // For external variables we store the RegisterIndex in the memory pointer, so we can retrieve the correct var

		check(ExternalVariablesRuntimeData.IsValidIndex(ExternalVariableIndex));
		const FRigVMExternalVariableRuntimeData& ExternalVariableRuntimeData = ExternalVariablesRuntimeData[ExternalVariableIndex];
		check(ExternalVariableRuntimeData.Memory != nullptr);

		Handle.Ptr = ExternalVariableRuntimeData.Memory;
		return Handle;
	}

	if (const uint8* Memory = VMMemoryPtrs[(int32)HandleMemoryType])
	{
		const PTRINT BaseAddress = (PTRINT)Memory;
		const PTRINT Offset = (PTRINT)Handle.Ptr;
		Handle.Ptr = (uint8*)(BaseAddress + Offset);
	}

	return Handle;
}

void URigVM::CopyOperandForDebuggingImpl(FRigVMExtendedExecuteContext& Context, const FRigVMOperand& InArg, const FRigVMMemoryHandle& InHandle, const FRigVMOperand& InDebugOperand)
{
#if WITH_EDITOR

	FRigVMMemoryStorageStruct* TargetMemory = GetDebugMemory(Context);
	if(TargetMemory == nullptr)
	{
		return;
	}
	const FProperty* TargetProperty = TargetMemory->GetProperties()[InDebugOperand.GetRegisterIndex()];
	uint8* TargetPtr = TargetMemory->GetData<uint8>(InDebugOperand.GetRegisterIndex());

	// since debug properties are always arrays, we need to divert to the last array element's memory
	const FArrayProperty* TargetArrayProperty = CastField<FArrayProperty>(TargetProperty);
	if(TargetArrayProperty == nullptr)
	{
		return;
	}

	// add an element to the end for debug watching
	FScriptArrayHelper ArrayHelper(TargetArrayProperty, TargetPtr);

	if (Context.GetSlice().GetIndex() == 0)
	{
		ArrayHelper.Resize(0);
	}
	else if(Context.GetSlice().GetIndex() == ArrayHelper.Num() - 1)
	{
		return;
	}

	const int32 AddedIndex = ArrayHelper.AddValue();
	TargetPtr = ArrayHelper.GetRawPtr(AddedIndex);
	TargetProperty = TargetArrayProperty->Inner;

	if(InArg.GetMemoryType() == ERigVMMemoryType::External)
	{
		if(ExternalVariables.IsValidIndex(InArg.GetRegisterIndex()))
		{
			const int32 ExternalVariableIndex = InArg.GetRegisterIndex();
			FRigVMExternalVariableDef& ExternalVariable = ExternalVariables[ExternalVariableIndex];
			const FProperty* SourceProperty = ExternalVariable.GetProperty();
			FRigVMExternalVariableRuntimeData& ExternalVariableRuntimeData = Context.ExternalVariableRuntimeData[ExternalVariableIndex];
			const uint8* SourcePtr = ExternalVariableRuntimeData.Memory;
			FRigVMMemoryStorageStruct::CopyProperty(TargetProperty, TargetPtr, SourceProperty, SourcePtr);
		}
		return;
	}

	FRigVMMemoryStorageStruct* SourceMemory = GetMemoryByType(Context, InArg.GetMemoryType());
	if(SourceMemory == nullptr)
	{
		return;
	}
	const FProperty* SourceProperty = SourceMemory->GetProperties()[InArg.GetRegisterIndex()];
	const uint8* SourcePtr = SourceMemory->GetData<uint8>(InArg.GetRegisterIndex());

	FRigVMMemoryStorageStruct::CopyProperty(TargetProperty, TargetPtr, SourceProperty, SourcePtr);
	
#endif
}

FRigVMCopyOp URigVM::GetCopyOpForOperands(const FRigVMOperand& InSource, const FRigVMOperand& InTarget)
{
	return FRigVMCopyOp(InSource, InTarget);
}

void URigVM::RefreshExternalPropertyPaths()
{
	ExternalPropertyPaths.Reset();

	ExternalPropertyPaths.SetNumZeroed(ExternalPropertyPathDescriptions.Num());
	for(int32 PropertyPathIndex = 0; PropertyPathIndex < ExternalPropertyPaths.Num(); PropertyPathIndex++)
	{
		ExternalPropertyPaths[PropertyPathIndex] = FRigVMPropertyPath();

		int32 PropertyIndex = ExternalPropertyPathDescriptions[PropertyPathIndex].PropertyIndex;
		if(ExternalVariables.IsValidIndex(PropertyIndex))
		{
			// it's possible for the external variables in a different order
			const FString& ExpectedHeadCPPType = ExternalPropertyPathDescriptions[PropertyPathIndex].HeadCPPType;
			if (ExternalVariables[PropertyIndex].GetExtendedCPPType() != ExpectedHeadCPPType)
			{
				PropertyIndex = ExternalVariables.IndexOfByPredicate([ExpectedHeadCPPType](const FRigVMExternalVariableDef& ExternalVariableDef) -> bool
				{
					return ExternalVariableDef.GetExtendedCPPType() == ExpectedHeadCPPType;	
				});
			}
		}
		if(ExternalVariables.IsValidIndex(PropertyIndex))
		{
			check(ExternalVariables[PropertyIndex].GetProperty());
			
			ExternalPropertyPaths[PropertyPathIndex] = FRigVMPropertyPath(
				ExternalVariables[PropertyIndex].GetProperty(),
				ExternalPropertyPathDescriptions[PropertyPathIndex].SegmentPath);
#if WITH_EDITOR
			if (!ExternalPropertyPaths[PropertyPathIndex].IsValid())
			{
#if UE_BUILD_DEBUG
				UE_LOGF(LogRigVM, Warning, "Unable to resolve property path '%ls' for property '%ls'.", *ExternalPropertyPathDescriptions[PropertyPathIndex].SegmentPath, *ExternalVariables[PropertyIndex].GetProperty()->GetPathName());
#endif
			}
#endif
		}
	}
}

TArray<const UObject*> URigVM::GetUserDefinedDependencies(const TArray<const FRigVMMemoryStorageStruct*> InMemory)
{
	TArray<const UObject*> Dependencies;
	for (const FRigVMMemoryStorageStruct* MemoryStorage : InMemory)
	{
		MemoryStorage->GetUserDefinedDependencies(Dependencies);
	}

	const TArray<const FRigVMFunction*>& Functions = GetFunctions();
	for (const FRigVMFunction* Function : Functions)
	{
		FRigVMRegistry_NoLock* Registry = GetLocalizedRegistry();

		// if the VM doesn't have a localized registry
		// then access the global one and lock it for reading.
		TUniquePtr<FRigVMRegistryReadLock> ReadLock;
		if(Registry == nullptr)
		{
			FRigVMRegistry_RWLock& RegistryRef = FRigVMRegistry_RWLock::Get();
			Registry = &RegistryRef;
			ReadLock = MakeUnique<FRigVMRegistryReadLock>(RegistryRef);
		}
		
		const TArray<TRigVMTypeIndex>& TypeIndices = Function->GetArgumentTypeIndices_NoLock(Registry->GetHandle_NoLock());
		for (const TRigVMTypeIndex& TypeIndex : TypeIndices)
		{
			const FRigVMTemplateArgumentType& Type = Registry->GetType_NoLock(TypeIndex);
			if (Cast<UUserDefinedStruct>(Type.CPPTypeObject) ||
				Cast<UUserDefinedEnum>(Type.CPPTypeObject))
			{
				Dependencies.AddUnique(Type.CPPTypeObject);
			}
		}
	}

	return Dependencies;
}

void URigVM::GetRequiredPlugins(TArray<FString>& OutPlugins)
{
	GetDefaultMemoryByType(ERigVMMemoryType::Literal)->GetRequiredPlugins(OutPlugins);
	GetDefaultMemoryByType(ERigVMMemoryType::Work)->GetRequiredPlugins(OutPlugins);

	ResolveFunctionsIfRequired();

#if WITH_EDITOR
	TUniquePtr<UE::TScopeLock<FTransactionallySafeCriticalSection>> ResolveFunctionsScopeLock;
	if(!LocalizedRegistry.IsValid())
	{
		ResolveFunctionsScopeLock = MakeUnique<UE::TScopeLock<FTransactionallySafeCriticalSection>>(ResolveFunctionsMutex);
	}
#endif

	for(const FRigVMFunction* Function : FunctionsStorage)
	{
		if (!Function)
		{
			continue;
		}
		
		FString PluginName;
		if (Function->Struct)
		{
			PluginName = RigVMTypeUtils::GetPluginName(Function->Struct);
		}
		else if (Function->Factory && Function->Factory->GetScriptStruct())
		{
			PluginName = RigVMTypeUtils::GetPluginName(Function->Factory->GetScriptStruct());
		}
		if (!PluginName.IsEmpty())
		{
			OutPlugins.AddUnique(PluginName);
		}
	}
}

void URigVM::SetupInstructionTracking(FRigVMExtendedExecuteContext& Context, int32 InInstructionCount, int32 InCallableCount, const FName& InEntryName)
{
#if WITH_EDITOR
	if (FRigVMInstructionVisitInfo* RigVMInstructionVisitInfo = Context.GetRigVMInstructionVisitInfo())
	{
		if (RigVMInstructionVisitInfo->GetFirstEntryEventInEventQueue() == NAME_None || RigVMInstructionVisitInfo->GetFirstEntryEventInEventQueue() == InEntryName)
		{
			RigVMInstructionVisitInfo->SetupInstructionTracking(InInstructionCount, InCallableCount);
		}
	}
	if (FRigVMProfilingInfo* RigVMProfilingInfo = Context.GetRigVMProfilingInfo())
	{
		RigVMProfilingInfo->SetupInstructionTracking(InInstructionCount, InCallableCount, true);
	}
#endif
}

void URigVM::StartProfiling(FRigVMExtendedExecuteContext& Context)
{
#if WITH_EDITOR
	if (FRigVMProfilingInfo* RigVMProfilingInfo = Context.GetRigVMProfilingInfo())
	{
		RigVMProfilingInfo->StartProfiling(true);
	}
#endif
	
	// if we are going to trace the VM for Rewind Debugger
	// we should set up the debug memory and prepare the host.
	TRACE_SETUP_RIGVM_EVALUATION(Context);
}

void URigVM::StopProfiling(FRigVMExtendedExecuteContext& Context)
{
#if WITH_EDITOR
	if (FRigVMProfilingInfo* RigVMProfilingInfo = Context.GetRigVMProfilingInfo())
	{
		RigVMProfilingInfo->StopProfiling();
	}
#endif
	TRACE_RIGVM_EVALUATION(Context);
}

#undef UE_RIGVM_GET_READ_REGISTRY_CONTEXT
