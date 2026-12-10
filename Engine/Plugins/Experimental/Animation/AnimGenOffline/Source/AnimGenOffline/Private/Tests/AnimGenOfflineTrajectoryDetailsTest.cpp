// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineCircularTrajectoryGenerator.h"
#include "AnimGenOfflineProceduralTrajectoryGenerator.h"
#include "AnimGenOfflineStraightTrajectoryGenerator.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineTrajectorySpeedProfile.h"
#include "AnimGenOfflineTurnTrajectoryGenerator.h"
#include "AnimGenOfflineWaypointTrajectoryGenerator.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::AnimGenOffline::Tests::TrajectoryDetails
{
	// The property rows a details panel shows for an object, by property name, with the category each row sits in.
	struct FDetailsRows
	{
		TArray<FName> Categories;
		TMap<FName, FName> RowCategories;
		TMap<FName, TSharedPtr<IPropertyHandle>> Handles;

		bool Has(FName PropertyName) const
		{
			return RowCategories.Contains(PropertyName);
		}

		bool IsIn(FName PropertyName, FName CategoryName) const
		{
			const FName* Category = RowCategories.Find(PropertyName);
			return Category && *Category == CategoryName;
		}

		FString ToString() const
		{
			FString Text;
			for (const TPair<FName, FName>& Row : RowCategories)
			{
				Text += FString::Printf(TEXT("%s.%s "), *Row.Value.ToString(), *Row.Key.ToString());
			}
			return Text;
		}
	};

	// Walks the rows under a node as the details panel shows them. A row its edit condition hides is not visited.
	void GatherDetailsRows(const TSharedRef<IDetailTreeNode>& Node, FName CategoryName, FDetailsRows& OutRows)
	{
		if (Node->GetNodeType() == EDetailNodeType::Category)
		{
			CategoryName = Node->GetNodeName();
			OutRows.Categories.AddUnique(CategoryName);
		}
		else if (Node->GetNodeType() == EDetailNodeType::Item)
		{
			const TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle();
			const FProperty* Property = Handle.IsValid() ? Handle->GetProperty() : nullptr;
			if (Property)
			{
				OutRows.RowCategories.Add(Property->GetFName(), CategoryName);
				OutRows.Handles.Add(Property->GetFName(), Handle);
			}
		}
		TArray<TSharedRef<IDetailTreeNode>> Children;
		Node->GetChildren(Children);
		for (const TSharedRef<IDetailTreeNode>& Child : Children)
		{
			GatherDetailsRows(Child, CategoryName, OutRows);
		}
	}

	FDetailsRows MakeDetailsRows(IPropertyRowGenerator& RowGenerator, UObject& Object)
	{
		FDetailsRows Rows;
		RowGenerator.SetObjects({&Object});
		for (const TSharedRef<IDetailTreeNode>& RootNode : RowGenerator.GetRootTreeNodes())
		{
			GatherDetailsRows(RootNode, NAME_None, Rows);
		}
		return Rows;
	}

	// The choices of an enum row that the panel shows disabled, by the name of the enum value.
	TArray<FString> GetDisabledChoices(const FDetailsRows& Rows, FName PropertyName, int32& OutNumChoices)
	{
		TArray<FString> DisabledChoices;
		OutNumChoices = 0;
		const TSharedPtr<IPropertyHandle>* Handle = Rows.Handles.Find(PropertyName);
		if (!Handle || !Handle->IsValid())
		{
			return DisabledChoices;
		}
		TArray<FString> OptionStrings;
		TArray<FText> ToolTips;
		TArray<bool> RestrictedItems;
		(*Handle)->GeneratePossibleValues(OptionStrings, ToolTips, RestrictedItems, nullptr);
		OutNumChoices = OptionStrings.Num();
		for (int32 ChoiceIndex = 0; ChoiceIndex < OptionStrings.Num(); ++ChoiceIndex)
		{
			if (RestrictedItems.IsValidIndex(ChoiceIndex) && RestrictedItems[ChoiceIndex])
			{
				DisabledChoices.Add(OptionStrings[ChoiceIndex]);
			}
		}
		return DisabledChoices;
	}
}

// 1. Create Straight, Circular and Turn In Place generators and a property row generator.
// 2. Verify the Straight categories, rows per category, speed members without a struct row, rows shown per mode, ramp unit and turn along the path, and the two disabled center facings.
// 3. Verify the Circular shape rows, snapping and arc rows per mode, and that no facing choice is disabled.
// 4. Verify the Turn In Place rows and that its duration and snapping show only with its own duration.
// 5. Verify which generator classes the class picker lists. No cleanup, the generators are released with their keepers.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryDetailsRowsTest, "Animation.AnimGenOffline.Core.Trajectory.DetailsRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryDetailsRowsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::TrajectoryDetails;

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const TSharedRef<IPropertyRowGenerator> RowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());

	UAnimGenOfflineStraightTrajectoryGenerator* Straight = NewObject<UAnimGenOfflineStraightTrajectoryGenerator>();
	UAnimGenOfflineCircularTrajectoryGenerator* Circular = NewObject<UAnimGenOfflineCircularTrajectoryGenerator>();
	UAnimGenOfflineTurnTrajectoryGenerator* Turn = NewObject<UAnimGenOfflineTurnTrajectoryGenerator>();
	const TStrongObjectPtr<UObject> StraightKeeper(Straight);
	const TStrongObjectPtr<UObject> CircularKeeper(Circular);
	const TStrongObjectPtr<UObject> TurnKeeper(Turn);
	if (!TestNotNull(TEXT("Straight generator exists"), Straight) || !Straight || !TestNotNull(TEXT("Circular generator exists"), Circular) || !Circular
		|| !TestNotNull(TEXT("Turn In Place generator exists"), Turn) || !Turn)
	{
		return false;
	}

	// A new Straight generator keeps the section length, ramps by time and does not turn along the path.
	FDetailsRows Rows = MakeDetailsRows(*RowGenerator, *Straight);
	AddInfo(FString::Printf(TEXT("Straight rows: %s"), *Rows.ToString()));
	TestTrue(TEXT("Straight has the categories Path, Timing, Speed and Facing"), Rows.Categories.Contains(FName("Path")) && Rows.Categories.Contains(FName("Timing"))
		&& Rows.Categories.Contains(FName("Speed")) && Rows.Categories.Contains(FName("Facing")));
	TestTrue(TEXT("The rows sit in their categories"), Rows.IsIn(FName("Direction"), FName("Path")) && Rows.IsIn(FName("StartOffset"), FName("Path"))
		&& Rows.IsIn(FName("Mode"), FName("Timing")) && Rows.IsIn(FName("Facing"), FName("Facing")) && Rows.IsIn(FName("FacingAngle"), FName("Facing"))
		&& Rows.IsIn(FName("TurnAngleAtStart"), FName("Facing")) && Rows.IsIn(FName("TurnDurationAtStart"), FName("Facing"))
		&& Rows.IsIn(FName("TurnAngleAtEnd"), FName("Facing")) && Rows.IsIn(FName("TurnDurationAtEnd"), FName("Facing")));
	TestTrue(TEXT("The speed members show without a row for their struct"), Rows.IsIn(FName("Speed"), FName("Speed")) && Rows.IsIn(FName("RampUnit"), FName("Speed"))
		&& Rows.IsIn(FName("HoldDurationAtStart"), FName("Speed")) && Rows.IsIn(FName("HoldDurationAtEnd"), FName("Speed")) && !Rows.Has(FName("SpeedProfile")));
	TestTrue(TEXT("With the section length neither a distance nor a duration shows"), !Rows.Has(FName("Distance")) && !Rows.Has(FName("Duration"))
		&& !Rows.Has(FName("bSnapToFrames")));
	TestTrue(TEXT("Ramps by time show their durations"), Rows.Has(FName("AccelerationDuration")) && Rows.Has(FName("DecelerationDuration"))
		&& !Rows.Has(FName("AccelerationDistance")) && !Rows.Has(FName("DecelerationDistance")));
	TestTrue(TEXT("Without a turn along the path its settings do not show"), Rows.Has(FName("bTurnAlongPath")) && !Rows.Has(FName("EndFacingAngle"))
		&& !Rows.Has(FName("TurnBasis")));
	int32 NumChoices = 0;
	TArray<FString> DisabledChoices = GetDisabledChoices(Rows, FName("Facing"), NumChoices);
	TestEqual(TEXT("Straight lists the five facing choices"), NumChoices, 5);
	TestTrue(TEXT("Straight shows the two choices that need a center disabled"), DisabledChoices.Num() == 2 && DisabledChoices.Contains(TEXT("TowardCenter"))
		&& DisabledChoices.Contains(TEXT("AwayFromCenter")));

	Straight->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
	Straight->GetSpeedProfile().RampUnit = EAnimGenOfflineTrajectoryRampUnit::Distance;
	Straight->SetTurnAlongPath(true, 90.0);
	Rows = MakeDetailsRows(*RowGenerator, *Straight);
	TestTrue(TEXT("Speed And Distance shows the distance and the frame snapping"), Rows.IsIn(FName("Distance"), FName("Path")) && Rows.Has(FName("bSnapToFrames"))
		&& !Rows.Has(FName("Duration")));
	TestTrue(TEXT("Ramps by distance show their distances"), Rows.Has(FName("AccelerationDistance")) && Rows.Has(FName("DecelerationDistance"))
		&& !Rows.Has(FName("AccelerationDuration")) && !Rows.Has(FName("DecelerationDuration")));
	TestTrue(TEXT("A turn along the path shows its end angle and its basis"), Rows.IsIn(FName("EndFacingAngle"), FName("Facing"))
		&& Rows.IsIn(FName("TurnBasis"), FName("Facing")));

	Straight->SetMode(EAnimGenOfflineTrajectoryMode::Duration);
	Rows = MakeDetailsRows(*RowGenerator, *Straight);
	TestTrue(TEXT("Speed And Duration shows the duration and no distance"), Rows.IsIn(FName("Duration"), FName("Timing")) && Rows.Has(FName("bSnapToFrames"))
		&& !Rows.Has(FName("Distance")));
	Straight->SetMode(EAnimGenOfflineTrajectoryMode::DistanceAndDuration);
	Rows = MakeDetailsRows(*RowGenerator, *Straight);
	TestTrue(TEXT("Distance And Duration shows both"), Rows.Has(FName("Duration")) && Rows.Has(FName("Distance")) && Rows.Has(FName("bSnapToFrames")));
	Straight->SetMode(EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength);
	Rows = MakeDetailsRows(*RowGenerator, *Straight);
	TestTrue(TEXT("Distance And Section Length shows the distance alone"), Rows.Has(FName("Distance")) && !Rows.Has(FName("Duration"))
		&& !Rows.Has(FName("bSnapToFrames")));

	// A new Circular generator takes its arc angle and resizes the section. Every facing choice is open to it.
	Rows = MakeDetailsRows(*RowGenerator, *Circular);
	AddInfo(FString::Printf(TEXT("Circular rows: %s"), *Rows.ToString()));
	TestTrue(TEXT("Circular shows its shape in Path"), Rows.IsIn(FName("Radius"), FName("Path")) && Rows.IsIn(FName("ArcAngle"), FName("Path"))
		&& Rows.IsIn(FName("TurnDirection"), FName("Path")) && Rows.IsIn(FName("Placement"), FName("Path")) && Rows.IsIn(FName("MaxPathError"), FName("Path")));
	TestTrue(TEXT("Circular shows the frame snapping and no duration by default"), Rows.Has(FName("bSnapToFrames")) && !Rows.Has(FName("Duration")));
	DisabledChoices = GetDisabledChoices(Rows, FName("Facing"), NumChoices);
	TestTrue(TEXT("Circular has the five facing choices and none is disabled"), NumChoices == 5 && DisabledChoices.IsEmpty());
	Circular->SetMode(EAnimGenOfflineTrajectoryMode::SectionLength);
	Rows = MakeDetailsRows(*RowGenerator, *Circular);
	TestTrue(TEXT("With the section length the arc angle does not show"), Rows.Has(FName("Radius")) && !Rows.Has(FName("ArcAngle")) && !Rows.Has(FName("bSnapToFrames")));

	// Turn In Place shows its duration and the frame snapping only when it has its own duration.
	Rows = MakeDetailsRows(*RowGenerator, *Turn);
	AddInfo(FString::Printf(TEXT("Turn In Place rows: %s"), *Rows.ToString()));
	TestTrue(TEXT("Turn In Place shows its turn and its timing"), Rows.IsIn(FName("TurnAngle"), FName("Turn")) && Rows.IsIn(FName("FacingAngle"), FName("Turn"))
		&& Rows.IsIn(FName("StartOffset"), FName("Turn")) && Rows.IsIn(FName("Mode"), FName("Timing")) && Rows.IsIn(FName("HoldDurationAtStart"), FName("Timing"))
		&& Rows.IsIn(FName("HoldDurationAtEnd"), FName("Timing")));
	TestTrue(TEXT("Turn In Place over the section length shows no duration"), !Rows.Has(FName("Duration")) && !Rows.Has(FName("bSnapToFrames")));
	Turn->SetMode(EAnimGenOfflineTurnTiming::Duration);
	Rows = MakeDetailsRows(*RowGenerator, *Turn);
	TestTrue(TEXT("Turn In Place with its own duration shows it"), Rows.IsIn(FName("Duration"), FName("Timing")) && Rows.IsIn(FName("bSnapToFrames"), FName("Timing")));

	// The class picker of the section lists a class unless it is hidden from pickers.
	TestFalse(TEXT("Turn In Place is listed in class pickers"), UAnimGenOfflineTurnTrajectoryGenerator::StaticClass()->HasAnyClassFlags(CLASS_HideDropDown | CLASS_Hidden | CLASS_Abstract));
	TestFalse(TEXT("Straight is listed in class pickers"), UAnimGenOfflineStraightTrajectoryGenerator::StaticClass()->HasAnyClassFlags(CLASS_HideDropDown | CLASS_Hidden | CLASS_Abstract));
	TestFalse(TEXT("Circular is listed in class pickers"), UAnimGenOfflineCircularTrajectoryGenerator::StaticClass()->HasAnyClassFlags(CLASS_HideDropDown | CLASS_Hidden | CLASS_Abstract));
	TestTrue(TEXT("The Waypoint generator is hidden from class pickers"), UAnimGenOfflineWaypointTrajectoryGenerator::StaticClass()->HasAnyClassFlags(CLASS_HideDropDown));
	TestTrue(TEXT("The procedural base class is abstract"), UAnimGenOfflineProceduralTrajectoryGenerator::StaticClass()->HasAnyClassFlags(CLASS_Abstract));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
