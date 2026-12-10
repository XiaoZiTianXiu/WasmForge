// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VerseVM/VVMVerseFunction.h"
#include "VerseVM/Inline/VVMEnterVMInline.h"
#include "VerseVM/VVMUHTNativeLoader.h"
#include "VerseVM/VVMVerseClass.h"

#if WITH_VERSE_BPVM
#include "VerseVM/VVMPackageName.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(VVMVerseFunction)

const FTopLevelAssetPath UVerseFunction::VerseFunctionTopLevelAssetPath(FName("/Script/CoreUObject"), FName("VerseFunction"));

UVerseFunction::UVerseFunction(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UVerseFunction::UVerseFunction(const FObjectInitializer& ObjectInitializer, UFunction* InSuperFunction, EFunctionFlags InFunctionFlags, SIZE_T ParamsSize)
	: Super(ObjectInitializer, InSuperFunction, InFunctionFlags, ParamsSize)
{
}

void UVerseFunction::Serialize(FArchive& Ar)
{
	using namespace UE::CoreUObject::Private;

	// Capture the UHT native state of the function before reading the flags.
	// We do this to catch the unlikely (and probably won't happen) case of
	// a UHT native function being loaded into a freshly allocated instance.
	bool bWasUHTNative = IsUHTNative();
	Ar << VerseFunctionFlags;

	// Loading of UHT native functions is a bit tricky.  Unlike with UVerseClass, we check
	// that the owner is UHT native and not the function itself.  The owning UVerseClass can
	// contain both UHT native and verse compiler generated functions.
	if (IsUHTNativeLoad(this, Ar))
	{
		FirstPropertyToInit = nullptr;
		ScriptAndPropertyObjectReferences.Empty();
		Script.Empty();

		// If the function isn't UHT native, then first make sure the properties are reset
		// before loading the function normally.
		if (!bWasUHTNative)
		{
			DestroyChildPropertiesAndResetPropertyLinks();
			Super::Serialize(Ar);
		}

		// Otherwise if the function is UHT native, then we do the specialized serialization
		// for cooked UHT native types.
		else
		{
			FSetUHTNativeLoadSerializeContext SetSerializeContext(this);
			Super::Serialize(Ar);
		}
	}
	else
	{
		Super::Serialize(Ar);
	}

	Ar << AlternateName;
}

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
void UVerseFunction::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(InThis, Collector);
	UVerseFunction* This = static_cast<UVerseFunction*>(InThis);
	Collector.AddReferencedVerseValue(This->Callee);
}

namespace
{
DEFINE_FUNCTION(InvokeCalleeThunk)
{
	Verse::FOpResult OpResult{Verse::FOpResult::Error};

	AutoRTFM::Open([&] AUTORTFM_DISABLE {
		// TODO: Marshal arguments
		Verse::VFunction::Args ArgValues;
		P_FINISH;

		Verse::FRunningContext RunningContext = Verse::FRunningContextPromise{};
		UVerseFunction* ThisFunction = CastChecked<UVerseFunction>(Stack.CurrentNativeFunction);
		Verse::VValue Self(Context);

		// Invoke the callee
		RunningContext.EnterVM([RunningContext, ThisFunction, Self, &ArgValues, &OpResult] {
			OpResult = ThisFunction->Callee->InvokeWithSelf(RunningContext, Self, MoveTemp(ArgValues));
		});
	});

	// TODO: Marshal return value and handle other outcomes
	ensure(OpResult.IsReturn());
}
} // namespace
#endif

void UVerseFunction::Bind()
{
#if WITH_VERSE_VM || defined(__INTELLISENSE__)
	SetNativeFunc(&InvokeCalleeThunk);
#endif
#if WITH_VERSE_BPVM
	if (EnumHasAnyFlags(FunctionFlags, FUNC_Native) && EnumHasAnyFlags(VerseFunctionFlags, EVerseFunctionFlags::UHTTaskUpdate))
	{
		UClass* OwnerClass = GetOwnerClass();
		if (OwnerClass != nullptr)
		{
			FName Name = GetFName();
			FNativeFunctionLookup* Found = OwnerClass->NativeFunctionLookupTable.FindByPredicate([=](const FNativeFunctionLookup& NativeFunctionLookup) { return Name == NativeFunctionLookup.Name; });
			if (Found)
			{
				SetNativeFunc(Found->Pointer);
				return;
			}
		}

		if (TryBindingCoroutine())
		{
			return;
		}
	}

	UFunction::Bind();
#endif
}

#if WITH_VERSE_BPVM
bool UVerseFunction::TryBindingCoroutine()
{
	UClass* TaskClass = GetOwnerClass();
	if (TaskClass == nullptr)
	{
		return false;
	}

	FNameBuilder TaskClassName(TaskClass->GetFName());
	TStringView TaskClassNameView(TaskClassName.ToView());
	if (!TaskClassNameView.StartsWith(Verse::FPackageName::TaskUClassPrefix))
	{
		return false;
	}

	TaskClassNameView.RightChopInline(FCString::Strlen(Verse::FPackageName::TaskUClassPrefix));
	int Index;
	if (!TaskClassNameView.FindChar('$', Index))
	{
		return false;
	}

	FStringView ClassNameView = TaskClassNameView.Left(Index);
	FStringView FuncNameView = TaskClassNameView.RightChop(Index + 1);
	UClass* VerseClass = FindObjectFast<UClass>(TaskClass->GetOuter(), FName(ClassNameView));
	if (VerseClass == nullptr)
	{
		return false;
	}

	FName Name(FuncNameView);
	FNativeFunctionLookup* Found = VerseClass->NativeFunctionLookupTable.FindByPredicate([=](const FNativeFunctionLookup& NativeFunctionLookup) { return Name == NativeFunctionLookup.Name; });
	if (Found)
	{
		SetNativeFunc(Found->Pointer);
		TaskClass->NativeFunctionLookupTable.Emplace(GetFName(), Found->Pointer);
		return true;
	}
	return false;
}

#endif

#if WITH_VERSE_VM
FName UVerseFunction::GetUFunctionFName(Verse::VFunction& Callee)
{
	FUtf8StringView Name;
	if (Verse::VProcedure* Procedure = Callee.Procedure.Get().DynamicCast<Verse::VProcedure>())
	{
		Name = Procedure->Name->AsStringView();
	}
	else if (Verse::VNativeProcedure* NativeProcedure = Callee.Procedure.Get().DynamicCast<Verse::VNativeProcedure>())
	{
		Name = NativeProcedure->Name->AsStringView();
	}
	else
	{
		VERSE_UNREACHABLE();
	}
	return Verse::Names::VerseFuncToUEFName(StringCast<TCHAR>(Name.GetData(), Name.Len()));
}
#endif
