using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Creatures;
using SpaceMMO.Domain.Economy;
using SpaceMMO.Domain.Items;
using SpaceMMO.Domain.Progression;
using SpaceMMO.Domain.Quests;
using SpaceMMO.Domain.Universe;

namespace SpaceMMO.Domain.Content;

/// <summary>A skill, as authored in <c>data/skills/</c>.</summary>
/// <param name="Weapon">What makes it a weapon's skill (ADR-0015), or null for every other skill.</param>
/// <param name="Pool">What makes it the stamina pool's skill (ADR-0017), or null for every other skill.</param>
public sealed record SkillContent(
    string Key, string Name, SkillCategory Category, WeaponSkillContent? Weapon = null, PoolSkillContent? Pool = null)
{
    /// <summary>A weapon skill's family, type, mount and XP rate, or null for any other skill.</summary>
    public WeaponSkillContent? Weapon { get; init; } = Weapon;

    /// <summary>The stamina skill's XP rate, or null for any other skill.</summary>
    public PoolSkillContent? Pool { get; init; } = Pool;
}

/// <summary>
/// What the stamina skill says about itself (ADR-0017, task 101): what spending the pool is worth. The pool's size
/// by level is a rule, <see cref="StaminaPool.Max"/>, not content.
/// </summary>
/// <param name="XpPerHundredSpent">
/// XP per hundred points of stamina spent, sprinting or dodging. Per hundred so a rate below one a point is a whole
/// number, as a weapon's is.
/// </param>
public sealed record PoolSkillContent(int XpPerHundredSpent);

/// <summary>
/// What a weapon's skill says about itself (ADR-0015, task 194): which weapons share its XP, and what damage is
/// worth.
/// </summary>
/// <param name="XpPerHundredDamage">
/// XP per hundred points of damage dealt with it (ADR-0017): about 12, so a weapon reaches 70 in about 50 hours
/// of fighting. Per hundred so a rate below one a point is a whole number.
/// </param>
public sealed record WeaponSkillContent(
    WeaponFamily Family, WeaponType Type, WeaponMount Mount, int XpPerHundredDamage);

/// <summary>
/// What a weapon item does when it fires (task 194): the skill it levels, and its numbers.
/// </summary>
/// <param name="Skill">The weapon skill's key: the Laser Rifle item levels <c>laser_rifle</c>.</param>
/// <param name="Damage">A basic attack's damage on the body, from the front, before armour.</param>
/// <param name="CooldownMs">The least time between two basic attacks, in milliseconds.</param>
/// <param name="RangeMetres">How far a basic attack reaches.</param>
/// <remarks>
/// On the item, not the skill, because damage comes from the weapon's tier (ADR-0017): a better-crafted rifle
/// is another item with bigger numbers, levelling the same skill.
/// </remarks>
public sealed record WeaponContent(
    string Skill, int Damage, int CooldownMs, int RangeMetres,
    WeaponHeatContent? Heat = null, WeaponHeavyContent? Heavy = null)
{
    /// <summary>Its heat, for a weapon that has it (the Laser family's mechanic); null for one that has none.</summary>
    public WeaponHeatContent? Heat { get; init; } = Heat;

    /// <summary>Its heavy attack, a click held; null for a weapon with only its basic attack.</summary>
    public WeaponHeavyContent? Heavy { get; init; } = Heavy;
}

/// <summary>
/// How a weapon heats (task 232, weapons/laser-rifle.md): the Laser family's resource, each weapon at its own rates.
/// Heat runs from 0 to 100; at 100 the weapon is overheated and will not fire.
/// </summary>
/// <param name="PerShot">What a basic attack adds.</param>
/// <param name="DrainPerSecond">What is lost each second once it is draining.</param>
/// <param name="DrainDelayMs">How long after the last shot draining begins.</param>
/// <param name="OverheatMs">How long an overheated weapon is locked.</param>
/// <param name="RestartAt">Where heat stands when the lock ends.</param>
public sealed record WeaponHeatContent(int PerShot, int DrainPerSecond, int DrainDelayMs, int OverheatMs, int RestartAt);

/// <summary>
/// A weapon's heavy attack (task 232): the click held to charge and released to fire. For the Laser Rifle, the
/// Focused beam.
/// </summary>
/// <param name="ChargeMs">How long a full charge takes. Released early, it scales with the charge.</param>
/// <param name="DamagePercent">A full charge's damage, in percent of a basic attack's: 300 is three bolts.</param>
/// <param name="Heat">What a full charge adds, for a weapon with heat; scaled like the damage.</param>
/// <param name="Pierces">How many targets a full charge goes through before the one it stops in.</param>
public sealed record WeaponHeavyContent(int ChargeMs, int DamagePercent, int Heat, int Pierces);

/// <summary>One place in a weapon's tree (task 231), as authored in <c>data/weapons/</c>.</summary>
/// <param name="Key">Unique among the weapon's nodes, and permanent: the game server grants an ability by it.</param>
/// <param name="Effect">What it does, for the player to read.</param>
/// <param name="Upgrades">The active an upgrade belongs to, in the same tree; null for every other kind.</param>
/// <param name="CooldownSeconds">How long an active waits between uses, as the player is told; null for every other kind.</param>
public sealed record WeaponNodeContent(
    string Key, string Name, WeaponNodeKind Kind, string Effect, string? Upgrades = null, int? CooldownSeconds = null);

/// <summary>One of a weapon's two themed trees (ADR-0015).</summary>
/// <param name="Theme">What it is about in a few words, beside its name on the tree screen.</param>
public sealed record WeaponTreeContent(string Key, string Name, string Theme, IReadOnlyList<WeaponNodeContent> Nodes);

/// <summary>A weapon's trees, under the skill whose levels give its points.</summary>
public sealed record WeaponTreesContent(string Skill, IReadOnlyList<WeaponTreeContent> Trees)
{
    /// <summary>Every node of both trees, as the rules see them.</summary>
    public IEnumerable<WeaponNode> Nodes() =>
        Trees.SelectMany(t => t.Nodes.Select(n => new WeaponNode(n.Key, t.Key, n.Kind, n.Upgrades)));
}

/// <summary>An item definition, as authored in <c>data/items/</c>.</summary>
/// <param name="FactionBuyPrice">
/// Whole credits a faction standing order pays per unit, or null if no faction buys this.
/// Whole credits, not minor units, matching <see cref="QuestContent.RewardCredits"/> — authored
/// content speaks in the units a designer thinks in.
/// </param>
/// <remarks>
/// <para>
/// <strong>The faction price is a floor, not a valuation.</strong> It exists so a player holding
/// nothing but ore can always turn some of it into credits — at zero balance they can neither start
/// a job nor place a sell order, both of which charge up front. It must therefore be low enough that
/// selling to the faction is always the worst available option, or players will sell to it instead
/// of to each other and the player market never forms.
/// </para>
/// <para>
/// Priced on raw materials only. A standing bid on manufactured goods would put a floor under the
/// things players are supposed to compete on, which is the opposite of the point.
/// </para>
/// </remarks>
public sealed record ItemContent(
    string Key,
    string Name,
    ItemCategory Category,
    double VolumeM3,
    long? FactionBuyPrice = null,
    bool PlanetLocked = false,
    double? HoldCapacityM3 = null,
    string? Family = null,
    ItemStyle Style = ItemStyle.Common,
    EquipKind? EquipsAs = null,
    WeaponContent? Weapon = null)
{
    /// <summary>What it does when it fires, for a weapon (task 194); null for anything else.</summary>
    public WeaponContent? Weapon { get; init; } = Weapon;

    /// <summary>
    /// Whether this material occurs on exactly one body and nowhere else (ADR-0008).
    /// </summary>
    /// <remarks>
    /// Declared rather than inferred. "Every raw material appears on one planet" would be the
    /// wrong rule — scrap is deliberately everywhere (Joe, 9 October 2026, task 184), so a new
    /// player on any world has the first thing the questline asks for — and a rule that forbids the
    /// common case would be turned off rather than obeyed. Each world's starter ore is locked, as
    /// are the level-15 materials the cross-faction tier consumes.
    ///
    /// Saying it out loud is also what lets the validator catch the failure that matters:
    /// planet-locked quietly becoming "mostly on one planet", which dissolves hauling as a
    /// profession without anything looking broken.
    /// </remarks>
    public bool PlanetLocked { get; init; } = PlanetLocked;

    /// <summary>
    /// A group of items that a quest step may ask for as one, or null (task 186).
    /// </summary>
    /// <remarks>
    /// On the item rather than as a list on the step, so a fifth world's ore joins "mine 20 ore from
    /// your home world" by being authored, without the quest being edited. The four starter ores are
    /// <c>starter_ore</c>.
    /// </remarks>
    public string? Family { get; init; } = Family;

    /// <summary>
    /// The world a raw material belongs to, and so the style of anything made from it (task 187).
    /// </summary>
    /// <remarks>
    /// Authored on raw materials only: a crafted good's style is decided when it is made, by what it
    /// was made from, and is a property of the stack rather than of the item. The validator holds a
    /// styled material to the planet it is locked to, so the two cannot drift apart.
    /// </remarks>
    public ItemStyle Style { get; init; } = Style;

    /// <summary>
    /// What slot a weapon, armour piece or tool goes in (task 193), or null for anything not worn.
    /// </summary>
    /// <remarks>
    /// Required of every weapon, armour piece and tool, and refused on anything else, by the validator: a
    /// tool that does not say must never be equipped, and a tool must be equipped to work.
    /// </remarks>
    public EquipKind? EquipsAs { get; init; } = EquipsAs;
}

/// <summary>One material a recipe consumes.</summary>
public sealed record RecipeInputContent(string Item, int Quantity);

/// <summary>A recipe, as authored in <c>data/recipes/</c>.</summary>
/// <param name="MainInput">
/// The input whose style the output takes (task 187), or null for a recipe whose output is Common:
/// one made from shared materials only, or from several worlds' with none in charge.
/// </param>
public sealed record RecipeContent(
    string Key,
    string Output,
    int OutputQuantity,
    string Skill,
    int RequiredLevel,
    int JobSeconds,
    long XpPerRun,
    string? RequiredTool,
    IReadOnlyList<RecipeInputContent> Inputs,
    string? MainInput = null);

/// <summary>One objective within a quest.</summary>
/// <param name="Target">The item, body or station the step is about. Null when the step names a
/// family instead.</param>
/// <param name="TargetFamily">
/// A family of items any of which satisfies the step (task 186), in place of one item: "mine 20 ore
/// from your home world" is one step for four races, each mining an ore the others cannot reach.
/// Exactly one of the two is set, which the validator enforces.
/// </param>
public sealed record QuestStepContent(
    int Ordinal,
    string Description,
    ObjectiveType Objective,
    string? Target,
    int Quantity,
    string? TargetFamily = null);

/// <summary>A quest, as authored in <c>data/quests/</c>.</summary>
/// <param name="RewardCredits">Whole credits, not minor units — content is authored in the unit
/// designers think in, and converted on load.</param>
/// <param name="RequiresTurnIn">
/// Whether finishing the objectives leaves the quest waiting to be handed in, rather than paying
/// out where the player stands.
/// </param>
/// <remarks>
/// <para>
/// <strong>Nullable so that "content did not say" is a state, and it resolves to true.</strong>
/// A quest is finished by going back and reporting it; auto-payment is the exception a quest has to
/// ask for. Before 7 September nothing could ask for either — the column existed on the entity, the
/// service branched on it, and content had no field to set it, so every quest paid out on the last
/// swing of a pickaxe (task 150).
/// </para>
/// <para>
/// A nullable rather than a plain bool defaulting to true, deliberately: whether
/// System.Text.Json honours an optional constructor parameter's default for an absent property has
/// changed between versions, and a silent false there is the exact bug being fixed. Null cannot be
/// mistaken for an authored value, and the seeder resolves it in one place.
/// </para>
/// </remarks>
public sealed record QuestContent(
    string Key,
    string Name,
    QuestKind Kind,
    string? Prerequisite,
    long RewardCredits,
    string? RewardSkill,
    long RewardXp,
    int? CooldownSeconds,
    IReadOnlyList<QuestStepContent> Steps,
    bool? RequiresTurnIn = null)
{
    /// <summary>What the seeder writes: true unless the content says otherwise.</summary>
    public bool TurnInRequired => RequiresTurnIn ?? true;
}

/// <summary>A star system, as authored in <c>data/universe/</c>.</summary>
/// <param name="GalaxyX">Galaxy-space coordinates in kilometres, int64 (ADR-0001). These never
/// enter Unreal — they position systems relative to each other and nothing more.</param>
public sealed record StarSystemContent(
    string Key,
    string Name,
    long GalaxyX,
    long GalaxyY,
    long GalaxyZ,
    long Seed,
    SecurityLevel SecurityLevel);

/// <summary>A planet or moon, as authored in <c>data/universe/</c>.</summary>
/// <param name="RadiusKm">Already at the 1:10 universe scale (ADR-0001). The scale is applied
/// once, here in authored content, rather than at every conversion.</param>
/// <param name="SystemPosition">
/// Where the body sits in its system, in kilometres, or null for a body nobody has placed yet.
/// </param>
/// <remarks>
/// <para>
/// <strong><c>SystemPosition</c> and <c>RadiusKm</c> are not in the same scale, and that is not an
/// oversight.</strong> The client draws every body at one compiled-in radius — 20 km — whatever
/// <c>RadiusKm</c> says, so the distances authored here are spaced for 20 km worlds and a ship that
/// does 2 km/s. <c>RadiusKm</c> is the 1:10 figure and currently drives nothing at runtime; making
/// it drive the drawn size is its own task, and it would move every one of these positions.
/// </para>
/// <para>
/// Before 8 September a body had no position at all, which is why four of the six seeded stations
/// were skipped by the client with nowhere to stand (task 157).
/// </para>
/// </remarks>
public sealed record BodyContent(
    string Key,
    string Name,
    string System,
    BodyKind Kind,
    SecurityLevel SecurityLevel,
    double RadiusKm,
    BodyAppearanceContent? Appearance = null,
    BodyTerrainContent? Terrain = null,
    double[]? SystemPosition = null,
    double[]? StartDirection = null);

/// <summary>
/// The shape of a body's ground, as authored in <c>data/universe/</c>.
/// </summary>
/// <remarks>
/// <para>
/// <strong>Shape, not colour.</strong> The palette says what a world is made of; this says what it
/// looks like from a distance — whether it is smooth swells, rugged hills, or something jagged. Two
/// planets sharing a palette and differing here read as genuinely different places, and two sharing
/// these and differing in palette read as the same place painted twice.
/// </para>
/// <para>
/// These were constants in the client until 19 August, which meant every world had one silhouette
/// and the only thing content could change was its tint.
/// </para>
/// </remarks>
/// <param name="Seed">Decorrelates one body's surface from another's. Two bodies sharing a seed and
/// a frequency are the same landscape.</param>
/// <param name="MaxElevationKm">How far the surface rises above the nominal radius. Modest by
/// design: Everest is 0.14% of Earth's radius, and terrain built the other way round makes a planet
/// look like a golf ball.</param>
/// <param name="BaseFrequency">Features per radius at the coarsest octave. Low values give broad
/// swells; it was 2 and produced a planet whose steepest ground anywhere was 5.9 degrees, which no
/// slope-based material could say anything about.</param>
public sealed record BodyTerrainContent(
    long Seed,
    double MaxElevationKm,
    double BaseFrequency);

/// <summary>
/// What a body's ground looks like, as authored in <c>data/universe/</c>.
/// </summary>
/// <remarks>
/// <para>
/// <strong>Here rather than in the client, because a planet's look is content.</strong> Ares is red
/// oxide and Grimhold is black slag for the same reason one is 339 km and the other 780 — somebody
/// decided, and wrote it down. Keeping the palette in C++ would mean the only way to say what a new
/// world looks like is to recompile the game, and would let a body's appearance and its facts drift
/// apart in a way nothing could catch.
/// </para>
/// <para>
/// The three colours are the ground low down, the ground high up, and the rock that shows on
/// anything steep. The two ranges remap the terrain's own measurements onto that blend: height and
/// steepness each occupy only part of 0..1 on any given planet, and a material fed the raw values
/// draws a flat colour however it is authored.
/// </para>
/// <para>
/// Optional, and null means the client keeps whatever material it was configured with. A body
/// nobody has painted yet is a working state, not a broken one.
/// </para>
/// </remarks>
/// <param name="LowColour">Ground at the bottom of the body's relief, as "r,g,b" in 0..1.</param>
/// <param name="HighColour">Ground at the top of it.</param>
/// <param name="RockColour">What shows through on slopes.</param>
/// <param name="HeightFrom">Where the height blend starts, in fractions of maximum relief.</param>
/// <param name="HeightTo">And where it finishes.</param>
/// <param name="SlopeFrom">Where rock starts showing, as the sine of the slope angle.</param>
/// <param name="SlopeTo">And where it covers the ground entirely.</param>
public sealed record BodyAppearanceContent(
    string LowColour,
    string HighColour,
    string RockColour,
    double HeightFrom,
    double HeightTo,
    double SlopeFrom,
    double SlopeTo);

/// <summary>A resource deposit, as authored in <c>data/universe/</c>.</summary>
/// <param name="Direction">Direction from the body's centre. Normalised on load, so authors may
/// write whole numbers rather than unit vectors.</param>
/// <param name="RequiredTool">Item key of a tool the character must hold, or null for bare hands.
/// The database column and <c>GathingService.GuardToolAsync</c> have always existed; this field did
/// not, so no authored deposit could ever require a tool and the gate was unreachable.</param>
public sealed record ResourceNodeContent(
    string Key,
    string Body,
    string Item,
    string Skill,
    int RequiredLevel,
    int QuantityMax,
    int RespawnSeconds,
    double[] Direction,
    string? RequiredTool = null);

/// <summary>
/// Ground a station levels under itself, as authored in <c>data/universe/</c> (task 168).
/// </summary>
/// <remarks>
/// <para>
/// <strong>Part of the height function, not a mesh laid over it.</strong> A city is built flat and a
/// planet is not, so inside <see cref="FlatRadiusKm"/> the ground stands at exactly
/// <see cref="ElevationKm"/>, and across <see cref="BlendKm"/> beyond that it eases back into the
/// body's own shape. The client and a dedicated server both evaluate it from these numbers, the same
/// way they evaluate the noise, so where a player may stand is still one function both sides agree on
/// (ADR-0002, ADR-0013) rather than a second surface only one of them has.
/// </para>
/// <para>
/// <strong>On the station because the station is what needs it.</strong> Its centre is the station's
/// direction rather than a second one authored beside it, which could only ever drift from it.
/// </para>
/// </remarks>
/// <param name="FlatRadiusKm">How far from the station the ground is level, along the surface.</param>
/// <param name="BlendKm">How wide the ring is in which the level ground returns to the land.</param>
/// <param name="ElevationKm">Height of the level ground above the body's nominal radius. Between
/// zero and the body's relief, which is all the height function can represent.</param>
public sealed record GroundPadContent(double FlatRadiusKm, double BlendKm, double ElevationKm);

/// <summary>A station, as authored in <c>data/universe/</c>.</summary>
public sealed record StationContent(
    string Key,
    string Name,
    string System,
    string? Body,
    StationKind Kind,
    double[]? Direction = null,
    double[]? SystemPosition = null,
    double DockingRangeKm = 0.1,
    GroundPadContent? Pad = null)
{
    /// <summary>The ground this station levels under itself, or null where it stands on the land.</summary>
    public GroundPadContent? Pad { get; init; } = Pad;

    /// <summary>
    /// Where it stands on its body, as a direction from that body's centre.
    /// </summary>
    /// <remarks>
    /// The same way deposits are placed, and for the same reasons: a latitude-longitude pair has
    /// two singular points and an outpost at a pole is no less valid than one on the equator, and
    /// storing an altitude would be a second answer to a question the terrain function already
    /// answers.
    /// </remarks>
    public double[]? Direction { get; init; } = Direction;

    /// <summary>Where it floats, for a station that orbits nothing. Kilometres.</summary>
    public double[]? SystemPosition { get; init; } = SystemPosition;

    /// <summary>How close a ship must be to dock, in kilometres.</summary>
    public double DockingRangeKm { get; init; } = DockingRangeKm;
}

/// <summary>
/// The shape of the system's PvP rules, as authored in <c>data/universe/</c> (ADR-0008, task 104).
/// </summary>
/// <param name="Capital">The body at the centre of both radii: the Capital.</param>
/// <param name="SafeRadiusKm">The anchorage: no PvP within this distance of the Capital's centre.</param>
/// <param name="ContestedRadiusKm">The contested ring, out to this distance; faction space beyond.</param>
/// <param name="FactionADirection">
/// The direction of Faction A's half from the Capital. Faction B's is the other side of the plane through
/// the Capital at right angles to it.
/// </param>
/// <param name="RetaliationSeconds">How long someone attacked may answer their attacker (ADR-0009).</param>
/// <remarks>
/// Content rather than code because every number here is the world's: where the planets were put
/// decides where the line can run. Defaults in code described a system that did not exist, and every
/// test passed against it (task 104).
/// </remarks>
public sealed record FactionSpaceContent(
    string Capital,
    double SafeRadiusKm,
    double ContestedRadiusKm,
    double[] FactionADirection,
    double RetaliationSeconds);

/// <summary>A kind of creature, as authored in <c>data/creatures/</c> (task 216).</summary>
/// <param name="Key">Stable identifier, e.g. <c>creature_rooftop_predator</c>.</param>
/// <param name="Name">What players are shown.</param>
/// <param name="Asset">
/// The folder its mesh and clips are in, <c>/Game/Creatures/&lt;Asset&gt;/</c>, as the importer names them
/// (<c>SK_&lt;Asset&gt;</c>, <c>anim_&lt;Asset&gt;_&lt;Clip&gt;</c>).
/// </param>
/// <param name="Temper">How it treats a player who comes near.</param>
/// <param name="Health">Against ADR-0017's 1,000 for a player; nothing takes it away until 218.</param>
/// <param name="WalkMetresPerSecond">Wandering pace: its Walk clip's, so the feet do not slide.</param>
/// <param name="RunMetresPerSecond">Chasing, fleeing and going home: its Run clip's.</param>
/// <param name="NoticeMetres">How near a player has to come before it notices them.</param>
/// <param name="ChaseMetres">
/// How far past the edge of its zone it follows before it gives up, runs home and is whole again: the leash.
/// </param>
/// <param name="RespawnSeconds">How long after a kill it is back in its zone (218).</param>
/// <param name="KillXp">
/// Weapon XP paid on the kill to everyone who hurt it, in the weapon each last hurt it with (task 218: Joe chose the
/// kill over every hit, 13 December; everyone who hurt it is New World's way, as its loot is). Shared with the weapon's
/// siblings and constitution as a hit's XP is.
/// </param>
/// <param name="Attack">Its plain attack, the one it makes over and over at arm's length (218).</param>
public sealed record CreatureContent(
    string Key,
    string Name,
    string Asset,
    CreatureTemper Temper,
    int Health,
    double WalkMetresPerSecond,
    double RunMetresPerSecond,
    double NoticeMetres,
    double ChaseMetres,
    int RespawnSeconds,
    int KillXp = 0,
    CreatureAttackContent? Attack = null);

/// <summary>A creature's plain attack (task 218): a clip, played every so often while somebody is in reach.</summary>
/// <param name="Clip">
/// Which of its clips, by name, e.g. <c>Rake</c>. The game server knows from the clip when each blow lands: Rake's two
/// claws at 0.30 and 0.55 s, as <c>tools/creatures/predator_animate.py</c> made it.
/// </param>
/// <param name="Damage">What each blow takes off, against ADR-0017's 1,000 for a player.</param>
/// <param name="EverySeconds">From the start of one to the start of the next.</param>
public sealed record CreatureAttackContent(string Clip, int Damage, double EverySeconds);

/// <summary>Where creatures of one kind live, and how many (task 216).</summary>
/// <param name="Key">Stable identifier, e.g. <c>zone_capital_predators_west</c>.</param>
/// <param name="Body">The body it is on.</param>
/// <param name="Creature">Which kind lives in it.</param>
/// <param name="Count">How many at once.</param>
/// <param name="RadiusMetres">How far from its centre they wander, along the ground.</param>
/// <param name="Direction">
/// Its centre, as a direction from the body's centre; normalised on load, as a deposit's is. No altitude: the
/// terrain function answers that.
/// </param>
public sealed record CreatureZoneContent(
    string Key,
    string Body,
    string Creature,
    int Count,
    double RadiusMetres,
    double[] Direction);

/// <summary>
/// Everything loaded from <c>data/</c>, before it reaches the database.
/// </summary>
/// <remarks>
/// Plain records with no persistence concerns, so <see cref="ContentValidator"/> can check a pack
/// without a database — which is what lets content be validated in a unit test and in CI rather
/// than only at server startup.
/// </remarks>
public sealed record ContentPack(
    IReadOnlyList<SkillContent> Skills,
    IReadOnlyList<ItemContent> Items,
    IReadOnlyList<RecipeContent> Recipes,
    IReadOnlyList<QuestContent> Quests,
    IReadOnlyList<StarSystemContent> Systems,
    IReadOnlyList<BodyContent> Bodies,
    IReadOnlyList<StationContent> Stations,
    IReadOnlyList<ResourceNodeContent> ResourceNodes)
{
    /// <summary>An empty pack, for tests and for merging.</summary>
    public static ContentPack Empty { get; } = new([], [], [], [], [], [], [], []);

    /// <summary>The system's PvP geometry, or null if the pack does not author it (task 104).</summary>
    public FactionSpaceContent? FactionSpace { get; init; }

    /// <summary>Kinds of creature (task 216). Init-only, as the faction space is, so no pack built in a test changes.</summary>
    public IReadOnlyList<CreatureContent> Creatures { get; init; } = [];

    /// <summary>Where creatures live (task 216).</summary>
    public IReadOnlyList<CreatureZoneContent> CreatureZones { get; init; } = [];

    /// <summary>Weapons' trees (task 231). A weapon without one has no points to spend.</summary>
    public IReadOnlyList<WeaponTreesContent> WeaponTrees { get; init; } = [];

    /// <summary>Combines two packs, so content can be split across many files.</summary>
    public ContentPack Concat(ContentPack other)
    {
        ArgumentNullException.ThrowIfNull(other);

        return new ContentPack(
            [.. Skills, .. other.Skills],
            [.. Items, .. other.Items],
            [.. Recipes, .. other.Recipes],
            [.. Quests, .. other.Quests],
            [.. Systems, .. other.Systems],
            [.. Bodies, .. other.Bodies],
            [.. Stations, .. other.Stations],
            [.. ResourceNodes, .. other.ResourceNodes])
        {
            // One file authors it. The loader refuses a second, naming the file, before this is reached.
            FactionSpace = FactionSpace ?? other.FactionSpace,
            Creatures = [.. Creatures, .. other.Creatures],
            CreatureZones = [.. CreatureZones, .. other.CreatureZones],
            WeaponTrees = [.. WeaponTrees, .. other.WeaponTrees],
        };
    }
}
