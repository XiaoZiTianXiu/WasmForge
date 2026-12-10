// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UE::Editor::DataStorage::QueryStack::Searching
{
	template<auto MemberVariable> requires Searching::SearchableMemberColumn<MemberVariable>
	StringSearchFunction CreateSearchFunction()
	{
		return [](const Searching::FSearchContext& Context, const FProperty* Searcher, const void* Column, FString& TempString)
			{
				return Searching::Search<MemberVariable>(Column, Context, TempString);
			};
	}

	template<auto MemberVariable> requires SearchableMemberColumn<MemberVariable>
	bool Search(const void* Column, const FSearchContext& Context, FString& TempString)
	{
		using Class = typename Searching::MemberPointerTraits<decltype(MemberVariable)>::ClassType;
		
		const Class& ColumnCast = *static_cast<const Class*>(Column);
		return Search(ColumnCast.*MemberVariable, Context, TempString);
	}
} // namespace UE::Editor::DataStorage::QueryStack::Searching
