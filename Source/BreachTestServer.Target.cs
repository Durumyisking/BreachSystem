// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.Collections.Generic;

public class BreachTestServerTarget : TargetRules
{
	public BreachTestServerTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Server;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;

		// Server targets need a source engine, which may be shared with other projects.
		// A unique environment compiles the engine under this project instead of the shared engine folders.
		BuildEnvironment = TargetBuildEnvironment.Unique;

        ExtraModuleNames.Add("BreachTest");
	}
}
