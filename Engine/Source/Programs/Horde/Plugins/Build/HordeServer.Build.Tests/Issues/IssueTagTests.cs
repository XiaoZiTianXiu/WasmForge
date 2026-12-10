// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using HordeServer.Issues;

namespace HordeServer.Tests.Issues
{
	[TestClass]
	public class IssueTagTests
	{
		[TestMethod]
		public void IssueTag()
		{
			Assert.IsTrue(IssueTagService.ParseTags("#horde", "hello\n#horde 123 ").SequenceEqual(new[] { 123 }));
			Assert.IsTrue(IssueTagService.ParseTags("#horde", "hello\n#horde 123 456").SequenceEqual(new[] { 123, 456 }));
			Assert.IsTrue(IssueTagService.ParseTags("#horde", "hello\n #horde 123 ").SequenceEqual(new[] { 123 }));
			Assert.IsTrue(IssueTagService.ParseTags("#horde", "hello\n #horde 123 \n#horde 456").SequenceEqual(new[] { 123, 456 }));
			Assert.IsTrue(IssueTagService.ParseTags("#horde", "hello\n #horde 123 \n #ROBOMERGE-SOURCE foo").SequenceEqual(Array.Empty<int>()));
			Assert.IsTrue(IssueTagService.ParseTags("#horde", "hello\n #horde 123, 456").SequenceEqual(new[] { 123, 456 }));
			Assert.IsTrue(IssueTagService.ParseTags("#horde", "hello\n #horde 123 , garbage 456").SequenceEqual(new[] { 123, 456 }));
		}
	}
}
