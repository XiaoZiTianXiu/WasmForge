// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlainPropsBind.h"
#include "PlainPropsUObjectRuntime.h"
#include "UObject/ObjectHandle.h"

////////////////////////////////////////////////////////////////////////////////
class FLinkerLoad;
class FLinkerSave;
class FText;
struct FLazyObjectPtr;
struct FSoftObjectPath;
struct FSoftObjectPtr;
struct FWeakObjectPtr;

namespace PlainProps
{

struct FDeclId;
struct FSaveContext;
struct FSoleMemberSpec;
struct FStructLoadView;
class FMemberBuilder;

} // namespace PlainProps



namespace PlainProps::UE
{

////////////////////////////////////////////////////////////////////////////////
template <typename Type>
bool DiffProperty(const Type& A, const Type& B);

template<class Type, class BatchType>
struct TCustomPropertyBinding final
	: public ICustomBinding
{
	static constexpr bool bFastLoad = requires(Type* Tag, FMemcpyLoadPlan& Out) { BatchType::Plan(Tag, Out); };

	TCustomPropertyBinding(BatchType& InBatch) : Batch(InBatch) {}

	BatchType& Batch;

	virtual void SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx) override
	{
		Batch.Save(Dst, *static_cast<const Type*>(Src), Ctx);
	}

	virtual void LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod) const override
	{
		if constexpr (bFastLoad)
		{
			unimplemented();
		}
		else
		{
			Batch.Load(*static_cast<Type*>(Dst), Src);
		}
	}

	virtual bool DiffCustom(const void* A, const void* B, const FBindContext&) const override
	{
		return DiffProperty(*static_cast<const Type*>(A), *static_cast<const Type*>(B));
	}

	virtual void PlanCustom(FMemcpyLoadPlan& Out) const override
	{
		if constexpr (bFastLoad)
		{
			Batch.Plan((Type*)nullptr, Out);
		}
	}
};

template<class BatchType>
struct TCustomPropertyBindings
{
	TCustomPropertyBindings(BatchType& Batch, const FCustomBindings& Underlay)
	: Overlay(Underlay)
	, Name(Batch)
	, Text(Batch)
	, ObjectPtr(Batch)
	, SoftObjectPtr(Batch)
	, WeakObjectPtr(Batch)
	, LazyObjectPtr(Batch)
	{
		Bind(GUE.Structs.Name, Name);
		Bind(GUE.Structs.Text, Text);
		Bind(GUE.Structs.ClassPtr, ObjectPtr); // TSubclassOf<> is essentially a TObjectPtr
		Bind(GUE.Structs.ObjectPtr, ObjectPtr);
		Bind(GUE.Structs.SoftObjectPtr, SoftObjectPtr);
		Bind(GUE.Structs.WeakObjectPtr, WeakObjectPtr);
		Bind(GUE.Structs.LazyObjectPtr, LazyObjectPtr);
	}

	template<class Type>
	void Bind(FDualStructId Id, TCustomPropertyBinding<Type, BatchType>& Binding)
	{
		Overlay.BindStruct(Id, Binding, Declare(BatchType::Spec((Type*)nullptr, Id)), {});
	}

	FCustomBindingsOverlay								Overlay;
	TCustomPropertyBinding<FName, BatchType>			Name;
	TCustomPropertyBinding<FText, BatchType>			Text;
	TCustomPropertyBinding<FObjectHandle, BatchType>	ObjectPtr;
	TCustomPropertyBinding<FSoftObjectPtr, BatchType>	SoftObjectPtr;
	TCustomPropertyBinding<FWeakObjectPtr, BatchType>	WeakObjectPtr;
	TCustomPropertyBinding<FLazyObjectPtr, BatchType>	LazyObjectPtr;
};



////////////////////////////////////////////////////////////////////////////////
struct FLinkerPropertyBatch
{
	explicit FLinkerPropertyBatch() = default;
	explicit FLinkerPropertyBatch(const FLinkerSave& InLinkerSave);
	explicit FLinkerPropertyBatch(FLinkerLoad& InLinkerLoad);

	static FSoleMemberSpec Spec(FLazyObjectPtr*, FDeclId Id);	
	static FSoleMemberSpec Spec(FName*, FDeclId Id);
	static FSoleMemberSpec Spec(FObjectHandle*, FDeclId Id);
	static FSoleMemberSpec Spec(FSoftObjectPath*, FDeclId Id);
	static FSoleMemberSpec Spec(FSoftObjectPtr*, FDeclId Id);
	static FSoleMemberSpec Spec(FText*, FDeclId Id);
	static FSoleMemberSpec Spec(FWeakObjectPtr*, FDeclId Id);

	static void Load(FLazyObjectPtr& Out, FStructLoadView In);
	void Load(FName& Out, FStructLoadView In);
	void Load(FObjectHandle& Out, FStructLoadView In);
	void Load(FSoftObjectPath& Out, FStructLoadView In);
	void Load(FSoftObjectPtr& Out, FStructLoadView In);
	void Load(FText& Out, FStructLoadView In) const;
	void Load(FWeakObjectPtr& Out, FStructLoadView In);

	static void Save(FMemberBuilder& Out, const FLazyObjectPtr& In, const FSaveContext& Ctx);
	void Save(FMemberBuilder& Out, FName In, const FSaveContext&);
	void Save(FMemberBuilder& Out, const FObjectHandle& In, const FSaveContext&);
	void Save(FMemberBuilder& Out, const FSoftObjectPath& In, const FSaveContext& Ctx);
	void Save(FMemberBuilder& Out, const FSoftObjectPtr& In, const FSaveContext& Ctx);
	void Save(FMemberBuilder& Out, const FText& In, const FSaveContext&);
	void Save(FMemberBuilder& Out, const FWeakObjectPtr& In, const FSaveContext& Ctx);

	TArray<FText>& GrabTexts();
	void GiveTexts(TArray<FText>&& InTexts);

private:
	union
	{
		const FLinkerSave* LinkerSave = nullptr;
		FLinkerLoad* LinkerLoad;
		const FLinker* Linker;
	};

	TArray<FText> Texts; // Tricky to serialize non-intrusively
};

struct FLinkerPropertyBindings
	: public TCustomPropertyBindings<FLinkerPropertyBatch>
{
	FLinkerPropertyBindings(FLinkerPropertyBatch& Batch, const FCustomBindings& Underlay)
	: TCustomPropertyBindings<FLinkerPropertyBatch>(Batch, Underlay)
	, SoftObjectPath(Batch)
	{
		Bind(GUE.Structs.SoftObjectPath, SoftObjectPath);
	}
	
	TCustomPropertyBinding<FSoftObjectPath, FLinkerPropertyBatch> SoftObjectPath;
};

} // namespace PlainProps::UE
