// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using System.Xml.Serialization;

namespace GitDependencies
{
	public class WorkingFile
	{
		[XmlAttribute]
		public string Name = null!;

		[XmlAttribute]
		public string Hash = null!;

		[XmlAttribute]
		public string ExpectedHash = null!;

		[XmlAttribute]
		public long Timestamp;
	}

	public class WorkingManifest
	{
		[XmlArrayItem("File")]
		public List<WorkingFile> Files = new List<WorkingFile>();
	}
}
