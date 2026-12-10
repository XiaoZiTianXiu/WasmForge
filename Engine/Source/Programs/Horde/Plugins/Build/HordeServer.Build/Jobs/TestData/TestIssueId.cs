// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel;
using EpicGames.Core;
using HordeServer.Utilities;
using MongoDB.Bson;

namespace HordeServer.Jobs.TestData
{
	/// <summary>
	/// Identifier for a test issue
	/// </summary>
	/// <param name="Id">Id to construct from</param>
	[JsonSchemaString]
	[TypeConverter(typeof(ObjectIdTypeConverter<TestIssueId, TestIssueIdConverter>))]
	[ObjectIdConverter(typeof(TestIssueIdConverter))]
	public record struct TestIssueId(ObjectId Id)
	{
		/// <summary>
		/// Default empty value for test issue id
		/// </summary>
		public static TestIssueId Empty { get; } = default;

		/// <summary>
		/// Creates a new <see cref="TestIssueId"/>
		/// </summary>
		public static TestIssueId GenerateNewId() => new TestIssueId(ObjectId.GenerateNewId());

		/// <inheritdoc cref="ObjectId.Parse(System.String)"/>
		public static TestIssueId Parse(string text) => new TestIssueId(ObjectId.Parse(text));

		/// <inheritdoc cref="ObjectId.TryParse(System.String, out ObjectId)"/>
		public static bool TryParse(string text, out TestIssueId id)
		{
			if (ObjectId.TryParse(text, out ObjectId objectId))
			{
				id = new TestIssueId(objectId);
				return true;
			}
			else
			{
				id = default;
				return false;
			}
		}

		/// <inheritdoc/>
		public override string ToString() => Id.ToString();
	}

	/// <summary>
	/// Converter to and from <see cref="ObjectId"/> instances.
	/// </summary>
	class TestIssueIdConverter : ObjectIdConverter<TestIssueId>
	{
		/// <inheritdoc/>
		public override TestIssueId FromObjectId(ObjectId id) => new TestIssueId(id);

		/// <inheritdoc/>
		public override ObjectId ToObjectId(TestIssueId value) => value.Id;
	}
}
