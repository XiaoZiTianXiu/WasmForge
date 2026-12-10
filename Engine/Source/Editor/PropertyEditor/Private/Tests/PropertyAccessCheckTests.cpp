// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyAccessCheckTests.h"

#include "PropertyAccessCheck.h"
#include "PropertyPermissionList.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PropertyAccessCheckTests)

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA

using namespace UE::PropertyEditor;

namespace
{
	/**
	 * Enables the permission list with only an unrelated name allow-listed, so every real property is
	 * filtered. Restores the previous enable *predicate* rather than a bool: SetEnabled(bool) replaces
	 * the predicate with a constant, so a bool round-trip would silently drop a dynamic one.
	 */
	struct FScopedFilteringPermissionList
	{
		FScopedFilteringPermissionList(const UStruct* Type, FName InOwner)
			: List(FPropertyEditorPermissionList::Get())
			, SavedEnable(List.DelegateEnablePathFilter())
			, Owner(InOwner)
		{
			List.AddToAllowList(Type, FName(TEXT("__NoSuchProperty__")), Owner);
			List.SetEnabled(true, false);
			List.ClearCache();
		}

		~FScopedFilteringPermissionList()
		{
			List.UnregisterOwner(Owner);
			List.SetEnabled(SavedEnable, false);
			List.ClearCache();
		}

		FPropertyEditorPermissionList& List;
		FDelegateEnablePathFilter SavedEnable;
		FName Owner;
	};

	/**
	 * Names a denial so a mismatch reports which gate actually fired. TestEqual on a bare enum falls
	 * through to the generic template, whose failure message carries neither value.
	 */
	FString DenialName(EPropertyAccessDenial Denial)
	{
		switch (Denial)
		{
		case EPropertyAccessDenial::Allowed:                 return TEXT("Allowed");
		case EPropertyAccessDenial::ReadOnly:                return TEXT("ReadOnly");
		case EPropertyAccessDenial::CannotEditTemplate:      return TEXT("CannotEditTemplate");
		case EPropertyAccessDenial::CannotEditInstance:      return TEXT("CannotEditInstance");
		case EPropertyAccessDenial::AccessProtected:         return TEXT("AccessProtected");
		case EPropertyAccessDenial::UndecodedFlags:          return TEXT("UndecodedFlags");
		case EPropertyAccessDenial::CannotEditChange:        return TEXT("CannotEditChange");
		case EPropertyAccessDenial::DisabledByEditCondition: return TEXT("DisabledByEditCondition");
		case EPropertyAccessDenial::PermissionListFiltered:  return TEXT("PermissionListFiltered");
		}
		return FString::Printf(TEXT("<unnamed %u>"), static_cast<uint8>(Denial));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPropertyEditorTests_PropertyAccessCheck,
	"PropertyEditor.PropertyAccessCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPropertyEditorTests_PropertyAccessCheck::RunTest(const FString& Parameters)
{
	UPropertyAccessCheckTestObject* Obj = NewObject<UPropertyAccessCheckTestObject>();
	UClass* Class = Obj->GetClass();
	UScriptStruct* StructType = FPropertyAccessCheckTestStruct::StaticStruct();

	auto TestDenial = [this](const TCHAR* What, const FPropertyAccessResult& Result, EPropertyAccessDenial Expected)
	{
		TestEqual(What, DenialName(Result.Denial), DenialName(Expected));
	};

	// Resolve every fixture field before asserting anything. The gates report Allowed for a null
	// property, so a renamed or removed field would otherwise leave the positive assertions passing
	// while checking nothing - bail instead.
	bool bAllFound = true;
	auto Find = [this, &bAllFound](const UStruct* Owner, const TCHAR* Name) -> FProperty*
	{
		FProperty* Found = FindFProperty<FProperty>(Owner, Name);
		if (!Found)
		{
			AddError(FString::Printf(TEXT("fixture property '%s' not found on '%s'"), Name, *Owner->GetName()));
			bAllFound = false;
		}
		return Found;
	};

	FProperty* AlwaysEditable      = Find(Class, TEXT("AlwaysEditable"));
	FProperty* ReadOnlyProperty    = Find(Class, TEXT("ReadOnlyProperty"));
	FProperty* InstanceOnly        = Find(Class, TEXT("InstanceOnlyProperty"));
	FProperty* DefaultsOnly        = Find(Class, TEXT("DefaultsOnlyProperty"));
	FProperty* NonEditable         = Find(Class, TEXT("NonEditableProperty"));
	FProperty* GatedByCanEditChange = Find(Class, TEXT("GatedByCanEditChange"));
	FProperty* GatedByBool         = Find(Class, TEXT("GatedByBool"));
	FProperty* StructAlwaysEditable = Find(StructType, TEXT("StructAlwaysEditable"));
	FProperty* StructGatedByBool   = Find(StructType, TEXT("StructGatedByBool"));
	FProperty* StructGatedByOwner  = Find(StructType, TEXT("StructGatedByOwner"));

	if (!bAllFound)
	{
		return false;
	}

	// Allowed.
	TestTrue(TEXT("AlwaysEditable allowed"), CheckCanSetProperty(Obj, AlwaysEditable).IsAllowed());

	// Read-only.
	TestDenial(TEXT("ReadOnly denial"),
		CheckCanSetProperty(Obj, ReadOnlyProperty), EPropertyAccessDenial::ReadOnly);

	// Property-flags decode: template/instance locks (via OwnerIsTemplateOverride) and access-protected.
	{
		FCanSetPropertyContext Ctx;
		Ctx.Property = InstanceOnly;
		Ctx.OwnerIsTemplateOverride = true;
		TestDenial(TEXT("CannotEditTemplate denial"),
			CheckCanSetProperty(Ctx), EPropertyAccessDenial::CannotEditTemplate);
	}
	{
		FCanSetPropertyContext Ctx;
		Ctx.Property = DefaultsOnly;
		Ctx.OwnerIsTemplateOverride = false;
		TestDenial(TEXT("CannotEditInstance denial"),
			CheckCanSetProperty(Ctx), EPropertyAccessDenial::CannotEditInstance);
	}
	TestDenial(TEXT("AccessProtected denial"),
		CheckCanSetProperty(Obj, NonEditable), EPropertyAccessDenial::AccessProtected);

	// CanEditChange.
	Obj->bBlockEdit = true;
	TestDenial(TEXT("CanEditChange denial"),
		CheckCanSetProperty(Obj, GatedByCanEditChange), EPropertyAccessDenial::CannotEditChange);
	Obj->bBlockEdit = false;
	TestTrue(TEXT("allowed when unblocked"),
		CheckCanSetProperty(Obj, GatedByCanEditChange).IsAllowed());

	// EditCondition.
	Obj->bGateEnabled = false;
	{
		const FPropertyAccessResult R = CheckCanSetProperty(Obj, GatedByBool);
		TestDenial(TEXT("EditCondition denial"), R, EPropertyAccessDenial::DisabledByEditCondition);
		TestEqual(TEXT("EditCondition detail"), R.Detail, FString(TEXT("bGateEnabled")));
	}
	Obj->bGateEnabled = true;
	TestTrue(TEXT("allowed when gate on"), CheckCanSetProperty(Obj, GatedByBool).IsAllowed());

	// Permission list.
	{
		FScopedFilteringPermissionList Scoped(Class, TEXT("PropertyAccessCheckTest"));
		TestDenial(TEXT("PermissionList denial"),
			CheckCanSetProperty(Obj, AlwaysEditable), EPropertyAccessDenial::PermissionListFiltered);
	}

	// Struct data with no owning object, e.g. a standalone struct created by script. EditCondition and
	// the permission list still run off the struct; CanEditChange cannot, having no object to ask.
	{
		FPropertyAccessCheckTestStruct Data;
		auto MakeCtx = [StructType, &Data](FProperty* Prop)
		{
			FCanSetPropertyContext Ctx;
			Ctx.Property        = Prop;
			Ctx.OwnerStruct     = StructType;
			Ctx.ContainerMemory = &Data;
			Ctx.OwnerObject     = nullptr;
			return Ctx;
		};

		TestTrue(TEXT("struct AlwaysEditable allowed"),
			CheckCanSetProperty(MakeCtx(StructAlwaysEditable)).IsAllowed());

		Data.bStructGate = false;
		TestDenial(TEXT("struct EditCondition denial"),
			CheckCanSetProperty(MakeCtx(StructGatedByBool)),
			EPropertyAccessDenial::DisabledByEditCondition);
		Data.bStructGate = true;
		TestTrue(TEXT("struct allowed when gate on"),
			CheckCanSetProperty(MakeCtx(StructGatedByBool)).IsAllowed());

		{
			FScopedFilteringPermissionList Scoped(StructType, TEXT("PropertyAccessCheckTestStruct"));
			TestDenial(TEXT("struct PermissionList denial"),
				CheckCanSetProperty(MakeCtx(StructAlwaysEditable)),
				EPropertyAccessDenial::PermissionListFiltered);
		}
	}

	// Struct member reached through an owning object: the owner's CanEditChange applies to the struct's
	// member. Supplying OwnerObject is the only thing that enables this, so the same context without it
	// must be allowed - that difference is what the Python struct-wrapper write path depends on.
	{
		UPropertyAccessCheckStructOwnerObject* Owner = NewObject<UPropertyAccessCheckStructOwnerObject>();

		FCanSetPropertyContext Ctx;
		Ctx.Property        = StructGatedByOwner;
		Ctx.OwnerStruct     = StructType;
		Ctx.ContainerMemory = &Owner->StructProperty;
		Ctx.OwnerObject     = Owner;

		TestDenial(TEXT("struct member denied by owner's CanEditChange"),
			CheckCanSetProperty(Ctx), EPropertyAccessDenial::CannotEditChange);

		// Same struct memory, no owner supplied -> the gate cannot run, so it is allowed. This is the
		// gap that dropping the owner object on a write path silently reopens.
		FCanSetPropertyContext NoOwnerCtx = Ctx;
		NoOwnerCtx.OwnerObject = nullptr;
		TestTrue(TEXT("struct member allowed when no owner is supplied"),
			CheckCanSetProperty(NoOwnerCtx).IsAllowed());

		// The owner does not blanket-deny: a sibling member it does not gate is still settable.
		FCanSetPropertyContext SiblingCtx = Ctx;
		SiblingCtx.Property = StructAlwaysEditable;
		TestTrue(TEXT("ungated sibling member allowed with the same owner"),
			CheckCanSetProperty(SiblingCtx).IsAllowed());
	}

	// Fully-null context falls back to the flags gate only.
	{
		FCanSetPropertyContext Ctx;
		Ctx.Property = AlwaysEditable;
		TestTrue(TEXT("null context allowed via flags"), CheckCanSetProperty(Ctx).IsAllowed());
	}

	// --- CheckCanGetProperty ---
	TestTrue(TEXT("get: AlwaysEditable allowed"), CheckCanGetProperty(Obj, AlwaysEditable).IsAllowed());
	TestDenial(TEXT("get: AccessProtected denial"),
		CheckCanGetProperty(Obj, NonEditable), EPropertyAccessDenial::AccessProtected);
	{
		FScopedFilteringPermissionList Scoped(Class, TEXT("PropertyAccessCheckGetTest"));
		TestDenial(TEXT("get: PermissionList denial"),
			CheckCanGetProperty(Obj, AlwaysEditable), EPropertyAccessDenial::PermissionListFiltered);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA
