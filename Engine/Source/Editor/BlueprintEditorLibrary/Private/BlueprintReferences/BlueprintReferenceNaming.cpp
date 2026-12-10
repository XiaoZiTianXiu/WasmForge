// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintReferences/BlueprintReferenceNaming.h"

#include "Algo/Find.h"
#include "BlueprintReferences/BlueprintPaletteIndex.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "Containers/Map.h"
#include "Engine/Blueprint.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Templates/SharedPointer.h"
#include "UObject/Class.h"
#include "UObject/Field.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

namespace UE::BlueprintReferences
{
	namespace
	{
		const FVerbWord VerbWordRows[] = {
			{ EReferenceVerb::Set, TEXT("set") },
			{ EReferenceVerb::Add, TEXT("add") },
			{ EReferenceVerb::Remove, TEXT("remove") },
			{ EReferenceVerb::Clear, TEXT("clear") },
			{ EReferenceVerb::Message, TEXT("message") },
			{ EReferenceVerb::Make, TEXT("make") },
			{ EReferenceVerb::Break, TEXT("break") },
			{ EReferenceVerb::SetMembers, TEXT("setmembers") },
			{ EReferenceVerb::Cast, TEXT("cast") },
			{ EReferenceVerb::CastClass, TEXT("castclass") },
			{ EReferenceVerb::EnumLiteral, TEXT("enumliteral") },
			{ EReferenceVerb::EnumCount, TEXT("enumcount") },
			{ EReferenceVerb::ForEach, TEXT("foreach") },
			{ EReferenceVerb::Defaults, TEXT("defaults") },
			{ EReferenceVerb::Subsystem, TEXT("subsystem") },
			{ EReferenceVerb::PcSubsystem, TEXT("pcsubsystem") },
			{ EReferenceVerb::Switch, TEXT("switch") },
			{ EReferenceVerb::Select, TEXT("select") },
			{ EReferenceVerb::Entry, TEXT("entry") },
		};
		static_assert(UE_ARRAY_COUNT(VerbWordRows) == static_cast<int32>(EReferenceVerb::Entry), "VerbWordRows must list every EReferenceVerb but None");

		const TCHAR* const ReservedOwnerWordRows[] = { SelfOwner, ParentOwner, LocalOwner };

		TMap<const UClass*, TSet<FString>>& DuplicatedNameCensus()
		{
			static TMap<const UClass*, TSet<FString>> Census;
			return Census;
		}

		bool bCensusSubscribed = false;

		// The nearest of the three kinds a type spelling is looked up under.
		const UClass* TypeSpellingKind(const UObject& Type)
		{
			if (Type.IsA<UClass>())
			{
				return UClass::StaticClass();
			}
			if (Type.IsA<UScriptStruct>())
			{
				return UScriptStruct::StaticClass();
			}
			return Type.IsA<UEnum>() ? UEnum::StaticClass() : nullptr;
		}

		TSet<FString> BuildDuplicatedNativeNames(const UClass& Kind)
		{
			TSet<FString> Seen;
			TSet<FString> Duplicated;
			TArray<UObject*> Objects;
			GetObjectsOfClass(&Kind, Objects, /*bIncludeDerivedClasses*/ true);
			for (const UObject* Object : Objects)
			{
				// Native types live in /Script packages.
				if (!FPackageName::IsScriptPackage(Object->GetOutermost()->GetName()))
				{
					continue;
				}
				bool bAlreadySeen = false;
				Seen.Add(Object->GetName(), &bAlreadySeen);
				if (bAlreadySeen)
				{
					Duplicated.Add(Object->GetName());
				}
			}
			return Duplicated;
		}

		TArray<FString> NativePathsNamed(const UClass& Kind, const FString& Name)
		{
			TArray<FString> Paths;
			TArray<UObject*> Objects;
			GetObjectsOfClass(&Kind, Objects, /*bIncludeDerivedClasses*/ true);
			for (const UObject* Object : Objects)
			{
				if (Object->GetName() == Name && FPackageName::IsScriptPackage(Object->GetOutermost()->GetName()))
				{
					Paths.Add(Object->GetPathName());
				}
			}
			return Paths;
		}

		FString JoinCapped(TArray<FString> Names)
		{
			constexpr int32 MaxListed = 10;
			Names.Sort();
			const bool bTruncated = Names.Num() > MaxListed;
			if (bTruncated)
			{
				Names.SetNum(MaxListed);
			}
			return FString::Join(Names, TEXT(", ")) + (bTruncated ? TEXT(", ...") : TEXT(""));
		}

		// Whether Owner names something a member can be spelled on: a class, or a Blueprint asset such as a macro library, which generates no class.
		bool OwnerResolves(const FString& Owner)
		{
			FString Ignored;
			if (ResolveOwnerReference(Owner, Ignored) != nullptr)
			{
				return true;
			}
			return Owner.StartsWith(AssetPathMark, ESearchCase::CaseSensitive) && CheckNameLength(Owner, Ignored)
				&& LoadObject<UBlueprint>(nullptr, *ObjectPathForAsset(Owner), nullptr, LOAD_NoWarn | LOAD_Quiet) != nullptr;
		}

		FString StructSpelling(const UStruct& Scope)
		{
			if (const UClass* Class = Cast<UClass>(&Scope))
			{
				return GetTypeReference(*Private::AuthoritativeOrSelf(Class));
			}
			return GetTypeReference(Scope);
		}

		FString FunctionReferenceText(const UFunction& Function)
		{
			return GetTypeReference(*Private::AuthoritativeOrSelf(Function.GetOwnerClass())) + MemberSeparator + MemberSpelling(Function);
		}
	}

	namespace Private
	{
		FString OwnerSpellingForPath(const FString& ClassPath, bool bIsClass)
		{
			FString Package;
			FString Object;
			if (!ClassPath.Split(MemberSeparator, &Package, &Object))
			{
				return FString();
			}
			if (FPackageName::IsScriptPackage(Package))
			{
				return IsReservedOwnerWord(Object) ? ClassPath : Object;
			}
			// An asset's class repeats the asset name with a _C suffix, so the package alone spells it. An
			// asset named differently keeps its object name, which resolution recognizes by the inner '.'.
			FString Asset = Object;
			if (bIsClass)
			{
				Asset.RemoveFromEnd(GeneratedClassSuffix, ESearchCase::CaseSensitive);
			}
			int32 SlashIndex = INDEX_NONE;
			const FString ShortName = Package.FindLastChar(AssetPathMarkChar, SlashIndex) ? Package.Mid(SlashIndex + 1) : Package;
			return Asset == ShortName ? Package : Package + MemberSeparator + Asset;
		}

		const UClass* AuthoritativeOrSelf(const UClass* Class)
		{
			const UClass* Authoritative = Class ? Class->GetAuthoritativeClass() : nullptr;
			return Authoritative ? Authoritative : Class;
		}

		bool OwnerIsSelf(const UClass& Owner, const UBlueprint* Context)
		{
			if (!Context)
			{
				return false;
			}
			const UClass* OwnerAuthoritative = AuthoritativeOrSelf(&Owner);
			const UClass* Skeleton = Context->SkeletonGeneratedClass.Get();
			const UClass* Generated = Context->GeneratedClass.Get();
			return (Skeleton && (Skeleton->IsChildOf(&Owner) || Skeleton->IsChildOf(OwnerAuthoritative)))
				|| (Generated && Generated->IsChildOf(OwnerAuthoritative));
		}

		void ResetNamingCensus()
		{
			bCensusSubscribed = false;
			DuplicatedNameCensus().Reset();
		}
	}

	TConstArrayView<FVerbWord> VerbWords()
	{
		return VerbWordRows;
	}

	const TCHAR* VerbWord(EReferenceVerb Verb)
	{
		const FVerbWord* Row = Algo::FindBy(VerbWordRows, Verb, &FVerbWord::Verb);
		return Row ? Row->Word : TEXT("");
	}

	TConstArrayView<const TCHAR*> ReservedOwnerWords()
	{
		return ReservedOwnerWordRows;
	}

	bool IsReservedOwnerWord(const FString& Word)
	{
		return Algo::FindByPredicate(ReservedOwnerWordRows, [&Word](const TCHAR* Reserved) { return Word.Equals(Reserved, ESearchCase::CaseSensitive); }) != nullptr;
	}

	bool ParseReference(const FString& Text, EReferenceVerb& OutVerb, FString& OutBody, FString& OutError)
	{
		OutVerb = EReferenceVerb::None;
		OutBody.Reset();
		OutError.Reset();

		const FString Trimmed = Text.TrimStart();
		if (Trimmed.IsEmpty())
		{
			OutError = TEXT("The reference is empty. Spell a reference such as \"KismetSystemLibrary.PrintString\" or \"cast Pawn\".");
			return false;
		}

		int32 SpaceIndex = INDEX_NONE;
		const bool bHasSpace = Trimmed.FindChar(TEXT(' '), SpaceIndex);
		const FString Head = bHasSpace ? Trimmed.Left(SpaceIndex) : Trimmed;
		for (const FVerbWord& Row : VerbWordRows)
		{
			if (Head.Equals(Row.Word, ESearchCase::CaseSensitive))
			{
				OutVerb = Row.Verb;
				OutBody = bHasSpace ? Trimmed.Mid(SpaceIndex + 1) : FString();
				if (OutBody.IsEmpty())
				{
					OutError = FString::Printf(TEXT("\"%s\" names no type or member after the verb"), Row.Word);
					return false;
				}
				return true;
			}
		}

		OutBody = Trimmed;
		return true;
	}

	FString MakeReference(EReferenceVerb Verb, const FString& Body)
	{
		return Verb == EReferenceVerb::None ? Body : FString::Printf(TEXT("%s %s"), VerbWord(Verb), *Body);
	}

	bool SplitMemberReference(const FString& Body, FString& OutOwner, FString& OutMember, FString& OutError)
	{
		OutOwner.Reset();
		OutMember.Reset();
		OutError = FString::Printf(TEXT("\"%s\" is not an owner and a member; spell Owner%sMember."), *Body, MemberSeparator);

		int32 FirstDot = INDEX_NONE;
		if (!Body.FindChar(MemberSeparatorChar, FirstDot))
		{
			return false;
		}
		const int32 SecondDot = Body.Find(MemberSeparator, ESearchCase::CaseSensitive, ESearchDir::FromStart, FirstDot + 1);

		int32 OwnerEnd = FirstDot;
		if (FPackageName::IsScriptPackage(Body))
		{
			if (SecondDot == INDEX_NONE)
			{
				return false;
			}
			OwnerEnd = SecondDot;
		}
		else if (Body.StartsWith(AssetPathMark, ESearchCase::CaseSensitive) && SecondDot != INDEX_NONE)
		{
			const bool bFirstResolves = OwnerResolves(Body.Left(FirstDot));
			const bool bSecondResolves = OwnerResolves(Body.Left(SecondDot));
			if (bFirstResolves && bSecondResolves)
			{
				OutError = FString::Printf(TEXT("\"%s\" is ambiguous: both \"%s\" and \"%s\" name an owner."), *Body, *Body.Left(FirstDot), *Body.Left(SecondDot));
				return false;
			}
			// When neither resolves the first split is kept, so resolution reports the missing class.
			OwnerEnd = (bSecondResolves && !bFirstResolves) ? SecondDot : FirstDot;
		}

		const FString Owner = Body.Left(OwnerEnd);
		const FString Member = Body.Mid(OwnerEnd + 1);
		if (Owner.IsEmpty() || Member.IsEmpty() || Owner.Contains(TEXT(" ")) || Owner.Contains(PartSeparator))
		{
			return false;
		}
		OutOwner = Owner;
		OutMember = Member;
		OutError.Reset();
		return true;
	}

	bool CheckNameLength(const FString& Text, FString& OutError)
	{
		if (Text.Len() < NAME_SIZE)
		{
			return true;
		}
		OutError = FString::Printf(TEXT("\"%s...\" is %d characters long; a name can hold at most %d."), *Text.Left(40), Text.Len(), NAME_SIZE - 1);
		return false;
	}

	FString ObjectPathForAsset(const FString& Spelling)
	{
		return Spelling.Contains(MemberSeparator) ? Spelling : FPackageName::ObjectPathCombine(Spelling, FPackageName::GetShortName(Spelling));
	}

	FString GetTypeReference(const UObject& Type)
	{
		const FString Path = Type.GetPathName();
		if (FPackageName::IsScriptPackage(Path))
		{
			if (const UClass* Kind = TypeSpellingKind(Type))
			{
				if (DuplicatedNativeNames(*Kind).Contains(Type.GetName()))
				{
					return Path;
				}
			}
		}
		return Private::OwnerSpellingForPath(Path, Type.IsA<UClass>());
	}

	FString MemberOwnerSpelling(const UClass& Owner, const UBlueprint* Context, bool bSelfContext)
	{
		if (bSelfContext && Private::OwnerIsSelf(Owner, Context))
		{
			return SelfOwner;
		}
		return GetTypeReference(*Private::AuthoritativeOrSelf(&Owner));
	}

	FString MemberSpelling(const UField& Field)
	{
		return Field.GetAuthoredName();
	}

	FString MemberSpelling(const FField& Field)
	{
		return Field.GetAuthoredName();
	}

	const TSet<FString>& DuplicatedNativeNames(const UClass& Kind)
	{
		// Modules loading later add native types, so the census follows the module set.
		if (!bCensusSubscribed)
		{
			bCensusSubscribed = true;
			FModuleManager::Get().OnModulesChanged().AddSPLambda(&Private::SubscriptionOwner().Get(),
				[](FName, EModuleChangeReason) { DuplicatedNameCensus().Reset(); });
		}
		TMap<const UClass*, TSet<FString>>& Census = DuplicatedNameCensus();
		if (const TSet<FString>* Built = Census.Find(&Kind))
		{
			return *Built;
		}
		return Census.Add(&Kind, BuildDuplicatedNativeNames(Kind));
	}

	void ForEachMemberFunction(const UClass* Scope, TFunctionRef<void(UFunction&)> Visit)
	{
		if (!Scope)
		{
			return;
		}
		for (TFieldIterator<UFunction> It(Scope); It; ++It)
		{
			Visit(**It);
		}
		for (const UClass* Chain = Scope; Chain; Chain = Chain->GetSuperClass())
		{
			for (const FImplementedInterface& Interface : Chain->Interfaces)
			{
				if (!Interface.Class)
				{
					continue;
				}
				for (TFieldIterator<UFunction> It(Interface.Class); It; ++It)
				{
					Visit(**It);
				}
			}
		}
	}

	namespace
	{
		template <typename T>
		T* ResolveTypeOf(const FString& Spelling, const TCHAR* Noun, const TCHAR* ObjectSuffix, FString& OutError)
		{
			// An object lookup splits the path into names, so a spelling too long for a name never reaches one.
			if (!CheckNameLength(Spelling, OutError))
			{
				return nullptr;
			}
			// A /Script path names a native type directly, never the _C object an asset class has.
			if (FPackageName::IsScriptPackage(Spelling))
			{
				T* Type = FindObject<T>(nullptr, *Spelling);
				if (!Type)
				{
					OutError = FString::Printf(TEXT("No native %s exists at \"%s\"."), Noun, *Spelling);
				}
				return Type;
			}
			if (Spelling.StartsWith(AssetPathMark, ESearchCase::CaseSensitive))
			{
				const FString WrittenPath = ObjectPathForAsset(Spelling);
				const FString ObjectPath = WrittenPath + ObjectSuffix;
				// Probing splits and reporting misses both go through OutError, so the load itself must stay silent. A class that carries no
				// suffix (generated outside Blueprints) is found by its name as written; a Blueprint class by the suffixed one.
				T* Type = LoadObject<T>(nullptr, *WrittenPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
				if (!Type && ObjectPath != WrittenPath)
				{
					Type = LoadObject<T>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
				}
				if (!Type)
				{
					OutError = FString::Printf(TEXT("No %s exists at \"%s\"."), Noun, *ObjectPath);
				}
				return Type;
			}
			if (DuplicatedNativeNames(*T::StaticClass()).Contains(Spelling))
			{
				OutError = FString::Printf(TEXT("More than one native %s is named \"%s\"; spell one of these paths: %s"),
					Noun, *Spelling, *JoinCapped(NativePathsNamed(*T::StaticClass(), Spelling)));
				return nullptr;
			}
			T* Type = FindFirstObject<T>(*Spelling, EFindFirstObjectOptions::NativeFirst);
			if (!Type || !Type->IsNative())
			{
				OutError = FString::Printf(
					TEXT("\"%s\" names no native %s. An asset spells its /Package/Asset path."), *Spelling, Noun);
				return nullptr;
			}
			return Type;
		}

	}

	UObject* ResolveTypeReference(const FString& Spelling, const UClass& Kind, FString& OutError)
	{
		if (&Kind == UClass::StaticClass())
		{
			return ResolveTypeOf<UClass>(Spelling, TEXT("class"), GeneratedClassSuffix, OutError);
		}
		if (&Kind == UScriptStruct::StaticClass())
		{
			return ResolveTypeOf<UScriptStruct>(Spelling, TEXT("struct"), TEXT(""), OutError);
		}
		if (&Kind == UEnum::StaticClass())
		{
			return ResolveTypeOf<UEnum>(Spelling, TEXT("enum"), TEXT(""), OutError);
		}
		OutError = FString::Printf(TEXT("\"%s\" is not a kind of type; ask for %s, %s or %s."), *Kind.GetName(),
			*UClass::StaticClass()->GetName(), *UScriptStruct::StaticClass()->GetName(), *UEnum::StaticClass()->GetName());
		return nullptr;
	}

	UClass* ResolveOwnerReference(const FString& Owner, FString& OutError)
	{
		UClass* Class = Cast<UClass>(ResolveTypeReference(Owner, *UClass::StaticClass(), OutError));
		return Class ? Class->GetAuthoritativeClass() : nullptr;
	}

	namespace Private
	{
		UFunction* FindMemberFunctionExact(UClass* Scope, const FString& Member, FString& OutAmbiguity)
		{
			OutAmbiguity.Reset();
			if (!Scope || !CheckNameLength(Member, OutAmbiguity))
			{
				return nullptr;
			}

			// Keyed by FName so an override chain counts as one function; the first visited is the most derived.
			TMap<FName, UFunction*> Matches;
			ForEachMemberFunction(Scope, [&Member, &Matches](UFunction& Function)
			{
				if (MemberSpelling(Function).Equals(Member, ESearchCase::CaseSensitive) && !Matches.Contains(Function.GetFName()))
				{
					Matches.Add(Function.GetFName(), &Function);
				}
			});
			// FNAME_Find: a lookup must not add every misspelled name it is given to the name table.
			const FName MemberName(*Member, FNAME_Find);
			if (UFunction* ByName = MemberName.IsNone() ? nullptr : Scope->FindFunctionByName(MemberName))
			{
				if (!Matches.Contains(ByName->GetFName()))
				{
					Matches.Add(ByName->GetFName(), ByName);
				}
			}
			if (Matches.Num() == 1)
			{
				return Matches.CreateIterator()->Value;
			}
			if (Matches.Num() > 1)
			{
				TArray<FString> Spelled;
				for (const TPair<FName, UFunction*>& Pair : Matches)
				{
					Spelled.Add(FunctionReferenceText(*Pair.Value));
				}
				OutAmbiguity = FString::Printf(TEXT("\"%s\" matches more than one function (%s). Spell the exact function name."),
					*Member, *JoinCapped(Spelled));
			}
			return nullptr;
		}

		FProperty* FindMemberPropertyExact(UStruct* Scope, const FString& Member, FString& OutAmbiguity)
		{
			OutAmbiguity.Reset();
			if (!Scope || !CheckNameLength(Member, OutAmbiguity))
			{
				return nullptr;
			}
			// Authored name first, then the exact FName; a property each spells differently is ambiguous.
			TMap<FName, FProperty*> Matches;
			for (TFieldIterator<FProperty> It(Scope); It; ++It)
			{
				if (MemberSpelling(**It).Equals(Member, ESearchCase::CaseSensitive) && !Matches.Contains(It->GetFName()))
				{
					Matches.Add(It->GetFName(), *It);
				}
			}
			const FName MemberName(*Member, FNAME_Find);
			for (TFieldIterator<FProperty> It(Scope); It && !MemberName.IsNone(); ++It)
			{
				if (It->GetFName() == MemberName && !Matches.Contains(It->GetFName()))
				{
					Matches.Add(It->GetFName(), *It);
				}
			}
			if (Matches.Num() == 1)
			{
				return Matches.CreateIterator()->Value;
			}
			if (Matches.Num() > 1)
			{
				TArray<FString> Names;
				for (const TPair<FName, FProperty*>& Pair : Matches)
				{
					Names.Add(Pair.Key.ToString());
				}
				OutAmbiguity = FString::Printf(TEXT("\"%s\" matches more than one property (%s). Spell the exact property name."),
					*Member, *JoinCapped(Names));
			}
			return nullptr;
		}
	}

	UFunction* FindMemberFunction(UClass* Scope, const FString& Member, FString& OutError)
	{
		if (!Scope)
		{
			OutError = FString::Printf(TEXT("\"%s\" has no class to resolve against."), *Member);
			return nullptr;
		}

		FString Ambiguity;
		if (UFunction* Exact = Private::FindMemberFunctionExact(Scope, Member, Ambiguity))
		{
			return Exact;
		}
		if (!Ambiguity.IsEmpty())
		{
			OutError = Ambiguity;
			return nullptr;
		}
		// A display-name spelling is not a reference; it only lets the error name the right one.
		TMap<FName, UFunction*> DisplayHits;
		ForEachMemberFunction(Scope, [&Member, &DisplayHits](UFunction& Function)
		{
			FString Display = Function.GetDisplayNameText().BuildSourceString();
			Display.ReplaceInline(TEXT(" "), TEXT(""), ESearchCase::CaseSensitive);
			if (Display.Equals(Member, ESearchCase::IgnoreCase) && !DisplayHits.Contains(Function.GetFName()))
			{
				DisplayHits.Add(Function.GetFName(), &Function);
			}
		});
		if (DisplayHits.Num() > 0)
		{
			TArray<FString> Spelled;
			for (const TPair<FName, UFunction*>& Pair : DisplayHits)
			{
				Spelled.Add(FunctionReferenceText(*Pair.Value));
			}
			OutError = FString::Printf(TEXT("\"%s\" is not a reference; use %s"), *Member, *FString::Join(Spelled, TEXT(", ")));
			return nullptr;
		}

		TArray<FString> Available;
		TSet<FName> Seen;
		ForEachMemberFunction(Scope, [&Available, &Seen](UFunction& Function)
		{
			bool bAlreadySeen = false;
			Seen.Add(Function.GetFName(), &bAlreadySeen);
			if (!bAlreadySeen)
			{
				Available.Add(MemberSpelling(Function));
			}
		});
		OutError = FString::Printf(TEXT("\"%s\" names no function on %s. Functions include: %s"),
			*Member, *GetTypeReference(*Private::AuthoritativeOrSelf(Scope)), *JoinCapped(Available));
		return nullptr;
	}

	FProperty* FindMemberProperty(UStruct* Scope, const FString& Member, FString& OutError)
	{
		if (!Scope)
		{
			OutError = FString::Printf(TEXT("\"%s\" has no type to resolve against."), *Member);
			return nullptr;
		}
		FString Ambiguity;
		if (FProperty* Exact = Private::FindMemberPropertyExact(Scope, Member, Ambiguity))
		{
			return Exact;
		}
		if (!Ambiguity.IsEmpty())
		{
			OutError = Ambiguity;
			return nullptr;
		}
		TArray<FString> Available;
		for (TFieldIterator<FProperty> It(Scope); It; ++It)
		{
			Available.Add(MemberSpelling(**It));
		}
		OutError = FString::Printf(TEXT("\"%s\" names no property on %s. Properties include: %s"),
			*Member, *StructSpelling(*Scope), *JoinCapped(Available));
		return nullptr;
	}

}
