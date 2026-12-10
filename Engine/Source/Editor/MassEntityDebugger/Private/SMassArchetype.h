// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Widgets/SCompoundWidget.h"
#include "SMassBitSet.h"

struct FMassDebuggerArchetypeData;
struct FMassEntityHandle;
struct FMassDebuggerModel;

class SMassArchetype : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SMassArchetype){}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedPtr<FMassDebuggerArchetypeData> InArchetypeData, TSharedPtr<FMassDebuggerArchetypeData> InBaseArchetypeData, const EMassBitSetDiffPrune Prune, TSharedRef<FMassDebuggerModel> InDebuggerModel);

protected:
	TSharedPtr<FMassDebuggerArchetypeData> ArchetypeData;
	TSharedPtr<FMassDebuggerModel> DebuggerModel;
	bool bBitSetsVisible = true;
	bool bEntitiesVisible = true;
	FReply ShowEntities();
};
