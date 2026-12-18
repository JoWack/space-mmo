using UnrealBuildTool;

/// <summary>
/// Talks to the SpaceMMO backend over HTTP.
/// </summary>
/// <remarks>
/// A module of its own rather than part of SpaceMMOCore, because Core is deliberately free of
/// gameplay concepts and this is nothing but gameplay concepts — accounts, characters, skills,
/// inventory. Core stays something that can be reasoned about without knowing the game exists.
///
/// The split also keeps HTTP out of the flight and coordinate code entirely. Nothing that runs
/// per-frame should be able to reach for a network request by accident.
/// </remarks>
public class SpaceMMOBackend : ModuleRules
{
	public SpaceMMOBackend(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",

			// Backend depends on Core, never the reverse. Placing a deposit means asking
			// FPlanetTerrain where the ground is, and that maths belongs to Core. Core in turn
			// stays free of any notion that deposits, items, or a server exist.
			"SpaceMMOCore",

			// Abilities, cooldowns and timed effects (ADR-0019). Public, because the player state's header is an
			// IAbilitySystemInterface.
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			// The HUD. UMG is the designable half -- Widget Blueprints, laid out in the editor --
			// and it is built on Slate, which both of them ultimately draw through. Private,
			// because nothing outside this module should be constructing widgets: the panel
			// builders stay pure functions returning strings, and only the widget renders them.
			"UMG",
			"Slate",
			"SlateCore",

			// UDeveloperSettings, which is how the deposit mesh mapping reaches Project Settings
			// and DefaultGame.ini rather than being compiled into a header.
			"DeveloperSettings",

			// FKey, so the deposit prompt can read which key is actually bound to Gather rather
			// than printing an "E" that stops being true the moment anyone rebinds it.
			"InputCore",

			// The rifle's shot effects (task 224): its sparks and dust are Niagara systems, spawned on the bolt.
			"Niagara",

			// Private: callers get the subsystem's API, not the transport. Nothing outside this
			// module should be constructing an HTTP request against the game server.
			"HTTP",
			"Json",
		});
	}
}
