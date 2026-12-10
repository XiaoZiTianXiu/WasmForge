// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintInfo.h"

#include "Styling/AppStyle.h"
#include "Styling/SlateBrush.h"
#include "Transform/TransformConstraint.h"
#include "Transform/TransformConstraintUtil.h"
#include "UObject/Class.h"

const TArray< const FSlateBrush* >& FConstraintInfo::GetBrushes()
{
	static const TArray< const FSlateBrush* > Brushes({
		FAppStyle::Get().GetBrush("EditorViewport.TranslateMode"),
		FAppStyle::Get().GetBrush("EditorViewport.RotateMode"),
		FAppStyle::Get().GetBrush("EditorViewport.ScaleMode"),
		FAppStyle::Get().GetBrush("Icons.ConstraintManager.ParentHierarchy"),
		FAppStyle::Get().GetBrush("Icons.ConstraintManager.LookAt")
		});
	return Brushes;
}

const TMap< UClass*, ETransformConstraintType >& FConstraintInfo::GetConstraintToType()
{
	static const TMap< UClass*, ETransformConstraintType > ConstraintToType({
		{UTickableTranslationConstraint::StaticClass(), ETransformConstraintType::Translation},
		{UTickableRotationConstraint::StaticClass(), ETransformConstraintType::Rotation},
		{UTickableScaleConstraint::StaticClass(), ETransformConstraintType::Scale},
		{UTickableParentConstraint::StaticClass(), ETransformConstraintType::Parent},
		{UTickableLookAtConstraint::StaticClass(), ETransformConstraintType::LookAt}
		});
	return ConstraintToType;
}

const TArray< UTickableTransformConstraint* >& FConstraintInfo::GetConfigurableConstraints()
{
	using namespace UE::TransformConstraintUtil;
	static TArray< UTickableTransformConstraint* > ConfigurableConstraints({
		GetConfig(UTickableTranslationConstraint::StaticClass()),
		GetConfig(UTickableRotationConstraint::StaticClass()),
		GetConfig(UTickableScaleConstraint::StaticClass()),
		GetConfig(UTickableParentConstraint::StaticClass()),
		GetConfig(UTickableLookAtConstraint::StaticClass()),
	});
	return ConfigurableConstraints;
}

const FSlateBrush* FConstraintInfo::GetBrush(uint8 InType)
{
	static const UEnum* ETransformConstraintTypeEnum = StaticEnum<ETransformConstraintType>();
	if (ETransformConstraintTypeEnum->IsValidEnumValue(InType))
	{
		return GetBrushes()[InType];
	}

	return FAppStyle::Get().GetDefaultBrush();
}

int8 FConstraintInfo::GetType(UClass* InClass)
{
	if (const ETransformConstraintType* TransformConstraint = GetConstraintToType().Find(InClass))
	{
		return static_cast<int8>(*TransformConstraint);
	}
	return -1;
}

FText FConstraintInfo::GetConstraintTypeDisplayName(UClass* InClass)
{
	const int8 Type = GetType(InClass);
	if (Type < 0)
	{
		return FText::GetEmpty();
	}

	const UEnum* TypeEnum = StaticEnum<ETransformConstraintType>();
	return TypeEnum->GetDisplayNameTextByValue(Type);
}

UTickableTransformConstraint* FConstraintInfo::GetConfigurable(ETransformConstraintType InType)
{
	static const UEnum* ETransformConstraintTypeEnum = StaticEnum<ETransformConstraintType>();
	const uint8 ConstraintType = static_cast<uint8>(InType);
	if (ETransformConstraintTypeEnum->IsValidEnumValue(ConstraintType))
	{
		return GetConfigurableConstraints()[ConstraintType];
	}
	return nullptr;
}
