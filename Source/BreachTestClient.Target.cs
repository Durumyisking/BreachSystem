// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.Collections.Generic;

public class BreachTestClientTarget : TargetRules
{
	public BreachTestClientTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Client;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;

		// Client targets need a source engine, which may be shared with other projects.
		// A unique environment compiles the engine under this project instead of the shared engine folders.
		BuildEnvironment = TargetBuildEnvironment.Unique;

        ExtraModuleNames.Add("BreachTest");
	}
}
