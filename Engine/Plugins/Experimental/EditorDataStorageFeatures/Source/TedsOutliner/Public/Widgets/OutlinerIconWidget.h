// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Styling/StyleColors.h"
#include "UObject/OverridableManager.h"

#include "OutlinerIconWidget.generated.h"

struct FSlateBrush;
struct FTypedElementClassTypeInfoColumn;

struct FOverrideBadgeStyle
{
	const FSlateBrush* Backdrop = nullptr;
	const FSlateBrush* Symbol = nullptr;
	FSlateColor Color = FStyleColors::White;
};

UCLASS()
class UOutlinerIconWidgetFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	virtual void RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
		UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};

struct FOutlinerIconWidgetLogic
{
	virtual ~FOutlinerIconWidgetLogic() = default;

	TEDSOUTLINER_API static FOverrideBadgeStyle GetOverrideBadgeStyle(EOverriddenState State);

	TEDSOUTLINER_API virtual const FSlateBrush* GetOverrideBadgeFirstLayer(const UE::Editor::DataStorage::ICoreProvider& Storage,
		UE::Editor::DataStorage::RowHandle Row) const;
	TEDSOUTLINER_API virtual const FSlateBrush* GetOverrideBadgeSecondLayer(const UE::Editor::DataStorage::ICoreProvider& Storage,
		UE::Editor::DataStorage::RowHandle Row) const;
	TEDSOUTLINER_API virtual FText GetOverrideTooltip(const UE::Editor::DataStorage::ICoreProvider& Storage,
		UE::Editor::DataStorage::RowHandle Row) const;
	
	TEDSOUTLINER_API virtual EOverriddenState GetOverriddenState(const UE::Editor::DataStorage::ICoreProvider& Storage,
		UE::Editor::DataStorage::RowHandle Row) const;
};

USTRUCT()
struct FOutlinerIconWidgetConstructor : public FSimpleWidgetConstructor
{
	GENERATED_BODY()

public:
	TEDSOUTLINER_API FOutlinerIconWidgetConstructor(const UScriptStruct* InTypeInfo = StaticStruct());

	TEDSOUTLINER_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;

protected:
	virtual const FOutlinerIconWidgetLogic& GetLogic() const;
};
