// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Experimental/ContentBrowserExtensionUtils.h"
#include "ContentBrowserDataSubsystem.h"
#include "ContentBrowserUtils.h"
#include "CollectionViewUtils.h"
#include "ContentBrowserItemPath.h"
#include "IContentBrowserDataModule.h"
#include "Internationalization/Text.h"
#include "Misc/DateTime.h"
#include "Misc/PackageName.h"
#include "UObject/Class.h"
#include "UObject/Field.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "ContentBrowserExtensionUtils"

namespace UE::Editor::ContentBrowser::ExtensionUtils
{
	namespace Private
	{
		static FText ReformatNumberStringForDisplay(const FString& InNumberString)
		{
			// Respect the number of decimal places in the source string when converting for display
			int32 NumDecimalPlaces = 0;
			{
				int32 DotIndex = INDEX_NONE;
				if (InNumberString.FindChar(TEXT('.'), DotIndex))
				{
					NumDecimalPlaces = InNumberString.Len() - DotIndex - 1;
				}
			}

			if (NumDecimalPlaces > 0)
			{
				double Num = 0.0;
				LexFromString(Num, *InNumberString);

				const FNumberFormattingOptions NumFormatOpts = FNumberFormattingOptions()
					.SetMinimumFractionalDigits(NumDecimalPlaces)
					.SetMaximumFractionalDigits(NumDecimalPlaces);

				return FText::AsNumber(Num, &NumFormatOpts);
			}

			const bool bIsSigned = InNumberString.Len() > 0 && (InNumberString[0] == TEXT('-') || InNumberString[0] == TEXT('+'));
			if (bIsSigned)
			{
				int64 Num = 0;
				LexFromString(Num, *InNumberString);
				return FText::AsNumber(Num);
			}

			uint64 Num = 0;
			LexFromString(Num, *InNumberString);
			return FText::AsNumber(Num);
		}
	}

	FText FormatAssetTagValueForDisplay(
		UObject::FAssetRegistryTag::ETagType TagType,
		uint32 DisplayFlags,
		const FString& RawValue,
		const FAssetData& AssetData,
		FName AttributeName)
	{
		FText DisplayValue;
		bool bHasSetDisplayValue = false;

		// Numerical tags need to format the specified number based on the display flags
		if (!bHasSetDisplayValue && TagType == UObject::FAssetRegistryTag::TT_Numerical && RawValue.IsNumeric())
		{
			bHasSetDisplayValue = true;

			const bool bAsMemory = !!(DisplayFlags & UObject::FAssetRegistryTag::TD_Memory);

			if (bAsMemory)
			{
				uint64 NumBytes = 0;
				LexFromString(NumBytes, *RawValue);
				DisplayValue = FText::AsMemory(NumBytes);
			}
			else
			{
				DisplayValue = Private::ReformatNumberStringForDisplay(RawValue);
			}
		}

		// Dimensional tags need to be split into their component numbers, with each component number re-formatted
		if (!bHasSetDisplayValue && TagType == UObject::FAssetRegistryTag::TT_Dimensional)
		{
			// Formats:
			//   123             (1D)
			//   123x234         (2D)
			//   123x234*345     (2D array)
			//   123x234x345     (3D)
			//   123x234x345*456 (3D array)
			int32 FirstXPos;
			if (RawValue.FindChar(TEXT('x'), FirstXPos))
			{
				FString FirstPart = RawValue.Left(FirstXPos);
				FString Remainder = RawValue.Mid(FirstXPos + 1);
				int32 RemainderSeparatorPos;

				if (Remainder.FindChar(TEXT('*'), RemainderSeparatorPos))
				{
					FString SecondPart = Remainder.Left(RemainderSeparatorPos);

					int SecondXPos;
					if (SecondPart.FindChar(TEXT('x'), SecondXPos))
					{
						// AxBxC*D form (3D array)
						FString ThirdPart = Remainder.Mid(SecondXPos + 1);
						FString FourthPart = Remainder.Mid(RemainderSeparatorPos + 1);

						bHasSetDisplayValue = true;
						DisplayValue = FText::Format(LOCTEXT("DisplayTag3xArrayFmt", "{0} × {1} × {2} ({3} elements)"),
							Private::ReformatNumberStringForDisplay(FirstPart),
							Private::ReformatNumberStringForDisplay(SecondPart),
							Private::ReformatNumberStringForDisplay(ThirdPart),
							Private::ReformatNumberStringForDisplay(FourthPart));
					}
					else
					{
						// AxB*C form (2D array)
						FString ThirdPart = Remainder.Mid(RemainderSeparatorPos + 1);

						bHasSetDisplayValue = true;
						DisplayValue = FText::Format(LOCTEXT("DisplayTag2xArrayFmt", "{0} × {1} ({2} elements)"),
							Private::ReformatNumberStringForDisplay(FirstPart),
							Private::ReformatNumberStringForDisplay(SecondPart),
							Private::ReformatNumberStringForDisplay(ThirdPart));
					}
				}
				else if (Remainder.FindChar(TEXT('x'), RemainderSeparatorPos))
				{
					// AxBxC form (3D)
					FString SecondPart = Remainder.Left(RemainderSeparatorPos);
					FString ThirdPart = Remainder.Mid(RemainderSeparatorPos + 1);

					bHasSetDisplayValue = true;
					DisplayValue = FText::Format(LOCTEXT("DisplayTag3xFmt", "{0} × {1} × {2}"),
						Private::ReformatNumberStringForDisplay(FirstPart),
						Private::ReformatNumberStringForDisplay(SecondPart),
						Private::ReformatNumberStringForDisplay(ThirdPart));
				}
				else
				{
					// 2D form by default
					bHasSetDisplayValue = true;
					DisplayValue = FText::Format(LOCTEXT("DisplayTag2xFmt", "{0} × {1}"),
						Private::ReformatNumberStringForDisplay(FirstPart),
						Private::ReformatNumberStringForDisplay(Remainder));
				}
			}
			else
			{
				// No separators, assume 1D
				bHasSetDisplayValue = true;
				DisplayValue = Private::ReformatNumberStringForDisplay(RawValue);
			}
		}

		// Chronological tags need to format the specified timestamp based on the display flags
		if (!bHasSetDisplayValue && TagType == UObject::FAssetRegistryTag::TT_Chronological)
		{
			bHasSetDisplayValue = true;

			FDateTime Timestamp;
			if (FDateTime::Parse(RawValue, Timestamp))
			{
				const bool bDisplayDate = !!(DisplayFlags & UObject::FAssetRegistryTag::TD_Date);
				const bool bDisplayTime = !!(DisplayFlags & UObject::FAssetRegistryTag::TD_Time);
				const FString TimeZone = (DisplayFlags & UObject::FAssetRegistryTag::TD_InvariantTz) ? FText::GetInvariantTimeZone() : FString();

				if (bDisplayDate && bDisplayTime)
				{
					DisplayValue = FText::AsDateTime(Timestamp, EDateTimeStyle::Short, EDateTimeStyle::Short, TimeZone);
				}
				else if (bDisplayDate)
				{
					DisplayValue = FText::AsDate(Timestamp, EDateTimeStyle::Short, TimeZone);
				}
				else if (bDisplayTime)
				{
					DisplayValue = FText::AsTime(Timestamp, EDateTimeStyle::Short, TimeZone);
				}
			}
		}

		// The tag value might be localized text, so we need to parse it for display
		if (!bHasSetDisplayValue && FTextStringHelper::IsComplexText(*RawValue))
		{
			bHasSetDisplayValue = FTextStringHelper::ReadFromBuffer(*RawValue, DisplayValue) != nullptr;
		}

		// Do our best to build something valid from the string value
		if (!bHasSetDisplayValue)
		{
			// Since all we have at this point is a string, we can't be very smart here.
			// We need to strip some noise off class paths in some cases, but can't load the asset to inspect its UPROPERTYs manually due to performance concerns.
			FString ValueString = FPackageName::ExportTextPathToObjectPath(RawValue);

			const TCHAR StringToRemove[] = TEXT("/Script/");
			if (ValueString.StartsWith(StringToRemove))
			{
				// Remove the class path for native classes, and also remove Engine. for engine classes
				const int32 SizeOfPrefix = UE_ARRAY_COUNT(StringToRemove) - 1;
				ValueString.MidInline(SizeOfPrefix, ValueString.Len() - SizeOfPrefix, EAllowShrinking::No);
				ValueString.ReplaceInline(TEXT("Engine."), TEXT(""));
			}

			if (AssetData.IsValid() && !AttributeName.IsNone())
			{
				if (const UClass* AssetClass = AssetData.GetClass())
				{
					if (const FProperty* TagField = FindFProperty<FProperty>(AssetClass, AttributeName))
					{
						const FProperty* TagProp = nullptr;
						const UEnum* TagEnum = nullptr;
						if (const FByteProperty* ByteProp = CastField<FByteProperty>(TagField))
						{
							TagProp = ByteProp;
							TagEnum = ByteProp->Enum;
						}
						else if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(TagField))
						{
							TagProp = EnumProp;
							TagEnum = EnumProp->GetEnum();
						}

						// Strip off enum prefixes if they exist
						if (TagProp)
						{
							if (TagEnum)
							{
								const FString EnumPrefix = TagEnum->GenerateEnumPrefix();
								if (EnumPrefix.Len() && ValueString.StartsWith(EnumPrefix))
								{
									ValueString.RightChopInline(EnumPrefix.Len() + 1, EAllowShrinking::No); // +1 to skip over the underscore
								}
							}

							ValueString = FName::NameToDisplayString(ValueString, false);
						}
					}
				}
			}

			DisplayValue = FText::AsCultureInvariant(MoveTemp(ValueString));
		}

		return DisplayValue;
	}

	TOptional<FLinearColor> CheckAndGetCollectionColor(const FString& InVirtualPath)
	{
		TSharedPtr<ICollectionContainer> CollectionContainer;
		FName CollectionName;
		ECollectionShareType::Type CollectionFolderShareType = ECollectionShareType::CST_All;

		if (ContentBrowserUtils::IsCollectionPath(InVirtualPath, &CollectionContainer , &CollectionName, &CollectionFolderShareType))
		{
			return CollectionViewUtils::GetCustomColor(CollectionContainer.Get(), CollectionName, CollectionFolderShareType);
		}
		
		return TOptional<FLinearColor>();
	} 

	TOptional<FLinearColor> GetFolderColor(const FContentBrowserItem& FolderItem)
	{
		if (TOptional<FLinearColor> CollectionColor = CheckAndGetCollectionColor(FolderItem.GetVirtualPath().ToString()))
		{
			return CollectionColor;
		}
		
		return ContentBrowserUtils::GetPathColor(FolderItem.GetInvariantPath().ToString());
	}

	TOptional<FLinearColor> GetFolderColor(const FContentBrowserItemPath& FolderPath)
	{
		if (TOptional<FLinearColor> CollectionColor = CheckAndGetCollectionColor(FolderPath.GetVirtualPathString()))
		{
			return CollectionColor;
		}

		if (FolderPath.HasInternalPath())
		{
			return ContentBrowserUtils::GetPathColor(FolderPath.GetInternalPathString());
		}

		return TOptional<FLinearColor>();
	}
	
	TOptional<FLinearColor> GetFolderColor(const FName& FolderPath)
	{
		const FContentBrowserItemPath ItemPath(FolderPath, EContentBrowserPathType::Internal);
		return GetFolderColor(ItemPath);
	}

	void SetFolderColor(const FName& FolderPath, const FLinearColor& FolderColor)
	{
		ContentBrowserUtils::SetPathColor(FolderPath.ToString(), FolderColor);
	}

	bool IsFolderFavorite(const FContentBrowserItemPath& ItemPath)
	{
		return ContentBrowserUtils::IsFavoriteFolder(ItemPath);
	}

	void SetFolderFavorite(const FString& FolderPath, bool bIsFavorite)
	{
		if (bIsFavorite)
		{
			ContentBrowserUtils::AddFavoriteFolder(FContentBrowserItemPath(FolderPath, EContentBrowserPathType::Internal));
		}
		else
		{
			ContentBrowserUtils::RemoveFavoriteFolder(FContentBrowserItemPath(FolderPath, EContentBrowserPathType::Internal));
		}

	}
}

#undef LOCTEXT_NAMESPACE
