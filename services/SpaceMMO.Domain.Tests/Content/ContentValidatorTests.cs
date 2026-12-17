using SpaceMMO.Domain.Characters;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Items;
using SpaceMMO.Domain.Progression;
using SpaceMMO.Domain.Quests;
using SpaceMMO.Domain.Universe;
using Xunit;

namespace SpaceMMO.Domain.Tests.Content;

/// <summary>
/// Tests for content validation.
/// </summary>
/// <remarks>
/// The validator's job is to turn content mistakes into startup failures instead of runtime
/// mysteries. A recipe pointing at a nonexistent item should be a line in an error list, not a
/// null reference three weeks later when someone finally crafts it.
/// </remarks>
public sealed class ContentValidatorTests
{
    private static SkillContent Skill(string key = "refining") =>
        new(key, "Refining", SkillCategory.Life);

    private static ItemContent Item(
        string key,
        ItemCategory category = ItemCategory.Raw,
        double volume = 1.0,
        long? factionBuyPrice = null,
        bool planetLocked = false,
        EquipKind? equipsAs = null) =>
        new(key, key, category, volume, factionBuyPrice, planetLocked, EquipsAs: equipsAs);

    private static RecipeContent Recipe(
        string key = "r1",
        string output = "plate",
        string skill = "refining",
        int level = 1,
        string? tool = null,
        params RecipeInputContent[] inputs) =>
        new(key, output, 1, skill, level, 60, 100, tool,
            inputs.Length > 0 ? inputs : [new RecipeInputContent("ore", 1)]);

    private static QuestContent Quest(
        string key = "q1",
        QuestKind kind = QuestKind.MainStory,
        string? prerequisite = null,
        int? cooldown = null,
        string? rewardSkill = null,
        long rewardXp = 0,
        params QuestStepContent[] steps) =>
        new(key, key, kind, prerequisite, 100, rewardSkill, rewardXp, cooldown,
            steps.Length > 0
                ? steps
                : [new QuestStepContent(1, "Do the thing.", ObjectiveType.Gather, "ore", 5)]);

    private static ContentPack Pack(
        IReadOnlyList<SkillContent>? skills = null,
        IReadOnlyList<ItemContent>? items = null,
        IReadOnlyList<RecipeContent>? recipes = null,
        IReadOnlyList<QuestContent>? quests = null,
        IReadOnlyList<StarSystemContent>? systems = null,
        IReadOnlyList<BodyContent>? bodies = null,
        IReadOnlyList<StationContent>? stations = null,
        IReadOnlyList<ResourceNodeContent>? resourceNodes = null) =>
        new(skills ?? [Skill()],
            items ?? [Item("ore"), Item("plate", ItemCategory.Refined)],
            recipes ?? [],
            quests ?? [],
            systems ?? [],
            // Empty by default. ValidateUniverse only demands the four homeworlds once a pack
            // authors any body at all, so recipe and quest tests are unaffected by it.
            bodies ?? [],
            stations ?? [],
            resourceNodes ?? []);

    private static bool HasError(IReadOnlyList<ContentError> errors, string fragment) =>
        errors.Any(e => e.Message.Contains(fragment, StringComparison.OrdinalIgnoreCase));

    // ── A valid pack ─────────────────────────────────────────────────────────

    [Fact]
    public void AValidPack_HasNoErrors()
    {
        Assert.Empty(ContentValidator.Validate(Pack(recipes: [Recipe()], quests: [Quest()])));
    }

    [Fact]
    public void AnEmptyPack_IsValid()
    {
        // Nothing to be wrong with. Useful because content is merged from many files, any of
        // which may define only one section.
        Assert.Empty(ContentValidator.Validate(ContentPack.Empty));
    }

    [Fact]
    public void ValidateOrThrow_ReportsEveryProblemAtOnce()
    {
        // Fixing errors one server restart at a time is miserable; the message lists them all.
        ContentPack pack = Pack(recipes: [Recipe(output: "nope", skill: "missing")]);

        InvalidOperationException error =
            Assert.Throws<InvalidOperationException>(() => ContentValidator.ValidateOrThrow(pack));

        Assert.Contains("nope", error.Message, StringComparison.Ordinal);
        Assert.Contains("missing", error.Message, StringComparison.Ordinal);
    }

    // ── Duplicates and references ────────────────────────────────────────────

    [Fact]
    public void DuplicateKeys_AreRejected()
    {
        // An upsert would silently pick a winner, and the author would never learn which of their
        // two definitions is live.
        IReadOnlyList<ContentError> errors =
            ContentValidator.Validate(Pack(items: [Item("ore"), Item("ore")]));

        Assert.True(HasError(errors, "Duplicate key"));
    }

    [Fact]
    public void UnknownRecipeReferences_AreRejected()
    {
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(
            Pack(recipes: [Recipe(output: "ghost", skill: "phantom",
                inputs: new RecipeInputContent("vapour", 1))]));

        Assert.True(HasError(errors, "Unknown output item 'ghost'"));
        Assert.True(HasError(errors, "Unknown skill 'phantom'"));
        Assert.True(HasError(errors, "Unknown input item 'vapour'"));
    }

    [Fact]
    public void AToolGateOnANonToolItem_IsRejected()
    {
        // The tool check looks for a tracked instance, and stackable items have none — so this
        // gate could never be satisfied by any player.
        IReadOnlyList<ContentError> errors =
            ContentValidator.Validate(Pack(recipes: [Recipe(tool: "ore")]));

        Assert.True(HasError(errors, "not a tool-category item"));
    }

    [Fact]
    public void AValidToolGate_IsAccepted()
    {
        ContentPack pack = Pack(
            items:
            [
                Item("ore"),
                Item("plate", ItemCategory.Refined),
                Item("laser", ItemCategory.Tool, equipsAs: EquipKind.MiningTool),
            ],
            recipes: [Recipe(tool: "laser")]);

        Assert.Empty(ContentValidator.Validate(pack));
    }

    // ── Equipment (task 193) ─────────────────────────────────────────────────

    [Theory]
    [InlineData(ItemCategory.Tool)]
    [InlineData(ItemCategory.Weapon)]
    [InlineData(ItemCategory.Armor)]
    public void AWornItemThatDoesNotSayWhereItGoes_IsRejected(ItemCategory category)
    {
        // A tool must be equipped to work, so a tool with no slot is a tool nobody can ever use: every
        // gate that asks for it would refuse forever, and nothing would say why.
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(
            Pack(items: [Item("ore"), Item("plate", ItemCategory.Refined), Item("worn", category)]));

        Assert.True(HasError(errors, "must say what slot it equips as"));
    }

    [Theory]
    [InlineData(ItemCategory.Weapon, EquipKind.MiningTool)]
    [InlineData(ItemCategory.Tool, EquipKind.Weapon)]
    [InlineData(ItemCategory.Armor, EquipKind.Weapon)]
    [InlineData(ItemCategory.Raw, EquipKind.Head)]
    public void AnItemEquippingAsSomethingItIsNot_IsRejected(ItemCategory category, EquipKind kind)
    {
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(Pack(
            items: [Item("ore"), Item("plate", ItemCategory.Refined), Item("odd", category, equipsAs: kind)]));

        Assert.True(HasError(errors, $"cannot equip as {kind}"));
    }

    [Theory]
    [InlineData(ItemCategory.Tool, EquipKind.MiningTool)]
    [InlineData(ItemCategory.Armor, EquipKind.Head)]
    [InlineData(ItemCategory.Armor, EquipKind.Body)]
    [InlineData(ItemCategory.Armor, EquipKind.Legs)]
    public void AnItemEquippingAsWhatItIs_IsAccepted(ItemCategory category, EquipKind kind) =>
        Assert.Empty(ContentValidator.Validate(Pack(
            items: [Item("ore"), Item("plate", ItemCategory.Refined), Item("worn", category, equipsAs: kind)])));

    // ── Objectives nothing raises (16 October) ───────────────────────────────

    [Theory]
    [InlineData(ObjectiveType.Travel)]
    [InlineData(ObjectiveType.Talk)]
    public void AnObjectiveNothingRaises_IsRejected(ObjectiveType objective)
    {
        // Dock was one of these until 16 October: the engine counted it and nothing ever sent it, and the last
        // main-story quest could not be finished by anybody.
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(Pack(
            quests: [Quest(steps: new QuestStepContent(1, "Go somewhere.", objective, "station_somewhere", 1))]));

        Assert.True(HasError(errors, "nothing raises one yet"));
    }

    // ── Weapons (task 194) ───────────────────────────────────────────────────

    private static readonly SkillContent RifleSkill = new(
        "laser_rifle", "Laser Rifle", SkillCategory.Combat,
        new WeaponSkillContent(WeaponFamily.Laser, WeaponType.Ranged, WeaponMount.OnFoot, 12));

    private static readonly SkillContent Constitution = new("constitution", "Constitution", SkillCategory.Combat);

    private static ItemContent Rifle(WeaponContent? weapon) =>
        new("rifle", "Rifle", ItemCategory.Weapon, 2.0, EquipsAs: EquipKind.Weapon, Weapon: weapon);

    private static ContentPack WeaponPack(ItemContent weapon, params SkillContent[] skills) =>
        Pack(
            skills: skills.Length > 0 ? skills : [Skill(), RifleSkill, Constitution],
            items: [Item("ore"), Item("plate", ItemCategory.Refined), weapon]);

    [Fact]
    public void AWeaponThatSaysWhatItDoes_IsAccepted() =>
        Assert.Empty(ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150)))));

    [Fact]
    public void AWeaponWithNoNumbers_IsRejected()
    {
        // It would equip, and never fire.
        Assert.True(HasError(ContentValidator.Validate(WeaponPack(Rifle(null))), "must say what it does"));
    }

    [Fact]
    public void AWeaponLevellingSomethingThatIsNotAWeaponsSkill_IsRejected()
    {
        // It would fire and pay its XP to refining.
        IReadOnlyList<ContentError> errors =
            ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("refining", 55, 500, 150))));

        Assert.True(HasError(errors, "is not a weapon's skill"));
    }

    [Theory]
    [InlineData(0, 500, 150)]
    [InlineData(55, 0, 150)]
    [InlineData(55, 500, 0)]
    public void AWeaponWithANumberThatIsNotPositive_IsRejected(int damage, int cooldown, int range) =>
        Assert.True(HasError(
            ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("laser_rifle", damage, cooldown, range)))),
            "must all be positive"));

    // ── Heat and the heavy attack (task 232) ─────────────────────────────────

    private static readonly WeaponHeatContent Heat = new(PerShot: 8, DrainPerSecond: 20, DrainDelayMs: 1000,
        OverheatMs: 2000, RestartAt: 50);

    private static readonly WeaponHeavyContent Beam = new(ChargeMs: 1500, DamagePercent: 300, Heat: 25, Pierces: 1);

    [Fact]
    public void AWeaponWithHeatAndAHeavyAttack_IsAccepted() =>
        Assert.Empty(ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150, Heat, Beam)))));

    [Fact]
    public void AHeavyAttackWithoutHeat_IsAcceptedWhenItAddsNone() =>
        Assert.Empty(ContentValidator.Validate(
            WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150, Heavy: Beam with { Heat = 0 })))));

    [Theory]
    [InlineData(100)]
    [InlineData(150)]
    [InlineData(-1)]
    public void HeatThatRestartsAtTheTopOrOutside_IsRejected(int restartAt)
    {
        // At 100 the lock would end overheated, and the weapon would never fire again.
        Assert.True(HasError(
            ContentValidator.Validate(
                WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150, Heat with { RestartAt = restartAt })))),
            "must restart between"));
    }

    [Theory]
    [InlineData(0, 20, 1000, 2000)]
    [InlineData(101, 20, 1000, 2000)]
    [InlineData(8, 0, 1000, 2000)]
    [InlineData(8, 20, -1, 2000)]
    [InlineData(8, 20, 1000, 0)]
    public void HeatThatCannotWork_IsRejected(int perShot, int drain, int delay, int overheat) =>
        Assert.True(HasError(
            ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150,
                new WeaponHeatContent(perShot, drain, delay, overheat, 50))))),
            "heat must add between"));

    [Fact]
    public void AHeavyAttackAddingHeatToAWeaponWithout_IsRejected() =>
        Assert.True(HasError(
            ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150, Heavy: Beam)))),
            "adds heat, but the weapon has none"));

    [Theory]
    [InlineData(0, 300, 1)]
    [InlineData(1500, 0, 1)]
    [InlineData(1500, 300, -1)]
    public void AHeavyAttackThatCannotWork_IsRejected(int chargeMs, int damagePercent, int pierces) =>
        Assert.True(HasError(
            ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150, Heat,
                new WeaponHeavyContent(chargeMs, damagePercent, 25, pierces))))),
            "A heavy attack must take time"));

    [Fact]
    public void SomethingThatIsNotAWeaponFiring_IsRejected()
    {
        ItemContent firingTool = new(
            "laser", "Laser", ItemCategory.Tool, 2.0, EquipsAs: EquipKind.MiningTool,
            Weapon: new WeaponContent("laser_rifle", 55, 500, 150));

        Assert.True(HasError(ContentValidator.Validate(WeaponPack(firingTool)), "Only a weapon fires"));
    }

    [Fact]
    public void AnOnFootWeaponsSkillOutsideCombat_IsRejected()
    {
        SkillContent misfiled = RifleSkill with { Category = SkillCategory.Life };

        Assert.True(HasError(
            ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150)), Skill(), misfiled, Constitution)),
            "skill is Combat"));
    }

    [Fact]
    public void WeaponsWithoutConstitution_AreRejected()
    {
        // Constitution earns a third of every weapon's XP (ADR-0017); with no row to pay it into, it would
        // quietly earn nothing.
        Assert.True(HasError(
            ContentValidator.Validate(WeaponPack(Rifle(new WeaponContent("laser_rifle", 55, 500, 150)), Skill(), RifleSkill)),
            "constitution must"));
    }

    // ── Stamina (task 101) ───────────────────────────────────────────────────

    private static readonly SkillContent Stamina = new(
        "stamina", "Stamina", SkillCategory.Combat, Pool: new PoolSkillContent(100));

    [Fact]
    public void StaminaThatSaysWhatSpendingIsWorth_IsAccepted() =>
        Assert.Empty(ContentValidator.Validate(Pack(skills: [Skill(), Stamina])));

    [Fact]
    public void StaminaWithoutARate_IsRejected()
    {
        // The game server would report every sprint, and the skill would never move.
        Assert.True(HasError(
            ContentValidator.Validate(Pack(skills: [Skill(), Stamina with { Pool = null }])),
            "what spending it is worth"));
    }

    [Theory]
    [InlineData(0)]
    [InlineData(-10)]
    public void StaminaEarningNothing_IsRejected(int rate) =>
        Assert.True(HasError(
            ContentValidator.Validate(Pack(skills: [Skill(), Stamina with { Pool = new PoolSkillContent(rate) }])),
            "must earn something"));

    [Fact]
    public void APoolOnAnyOtherSkill_IsRejected()
    {
        // Spending stamina pays only the stamina skill; a second pool block would be read by nothing.
        SkillContent elsewhere = new("athletics", "Athletics", SkillCategory.Combat, Pool: new PoolSkillContent(100));

        Assert.True(HasError(
            ContentValidator.Validate(Pack(skills: [Skill(), Stamina, elsewhere])), "Only stamina sizes"));
    }

    [Fact]
    public void StaminaOutsideCombat_IsRejected() =>
        Assert.True(HasError(
            ContentValidator.Validate(Pack(skills: [Skill(), Stamina with { Category = SkillCategory.Life }])),
            "pool's skill is Combat"));

    // ── Ranges ───────────────────────────────────────────────────────────────

    [Theory]
    [InlineData(0)]
    [InlineData(100)]
    public void ARecipeLevelOutsideTheCurve_IsRejected(int level)
    {
        IReadOnlyList<ContentError> errors =
            ContentValidator.Validate(Pack(recipes: [Recipe(level: level)]));

        Assert.True(HasError(errors, "Required level"));
    }

    [Fact]
    public void NonPositiveQuantitiesAndDurations_AreRejected()
    {
        var recipe = new RecipeContent(
            "r1", "plate", 0, "refining", 1, 0, -1, null, [new RecipeInputContent("ore", 0)]);

        IReadOnlyList<ContentError> errors = ContentValidator.Validate(Pack(recipes: [recipe]));

        Assert.True(HasError(errors, "Output quantity must be positive"));
        Assert.True(HasError(errors, "Job duration must be positive"));
        Assert.True(HasError(errors, "XP per run cannot be negative"));
        Assert.True(HasError(errors, "quantity must be positive"));
    }

    [Fact]
    public void ANonPositiveItemVolume_IsRejected()
    {
        IReadOnlyList<ContentError> errors =
            ContentValidator.Validate(Pack(items: [Item("ore", volume: 0)]));

        Assert.True(HasError(errors, "Volume must be positive"));
    }

    // ── Material conservation ────────────────────────────────────────────────

    [Fact]
    public void ARecipeWithNoInputs_IsRejected()
    {
        // Turning time into material from nothing is a faucet outside gathering, which is the one
        // place material is supposed to enter the economy.
        var recipe = new RecipeContent("r1", "plate", 1, "refining", 1, 60, 0, null, []);

        IReadOnlyList<ContentError> errors = ContentValidator.Validate(Pack(recipes: [recipe]));

        Assert.True(HasError(errors, "create material from nothing"));
    }

    [Fact]
    public void AnItemThatIsBothInputAndOutput_IsRejected()
    {
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(
            Pack(recipes: [Recipe(output: "plate", inputs: new RecipeInputContent("plate", 1))]));

        Assert.True(HasError(errors, "conversion loop"));
    }

    [Fact]
    public void ARecipeDependencyCycle_IsRejected()
    {
        // Ore makes plate and plate makes ore: players could convert back and forth forever.
        // Catching this in content is far cheaper than reading it off a price chart months later.
        ContentPack pack = Pack(recipes:
        [
            Recipe("r1", output: "plate", inputs: new RecipeInputContent("ore", 1)),
            Recipe("r2", output: "ore", inputs: new RecipeInputContent("plate", 1)),
        ]);

        IReadOnlyList<ContentError> errors = ContentValidator.Validate(pack);

        Assert.True(HasError(errors, "dependency cycle"));
    }

    [Fact]
    public void ADeepRecipeChain_IsNotMistakenForACycle()
    {
        // A long chain revisits shared ingredients, which a naive check would flag.
        ContentPack pack = Pack(
            items: [Item("ore"), Item("plate"), Item("part"), Item("hull")],
            recipes:
            [
                Recipe("r1", output: "plate", inputs: new RecipeInputContent("ore", 1)),
                Recipe("r2", output: "part",
                    inputs: [new RecipeInputContent("plate", 1), new RecipeInputContent("ore", 1)]),
                Recipe("r3", output: "hull",
                    inputs: [new RecipeInputContent("part", 1), new RecipeInputContent("plate", 1)]),
            ]);

        Assert.Empty(ContentValidator.Validate(pack));
    }

    [Fact]
    public void DuplicateRecipeInputs_AreRejected()
    {
        // The database keys inputs by (recipe, item), so a duplicate would drop a row rather than
        // summing the quantities.
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(Pack(recipes:
        [
            Recipe(inputs: [new RecipeInputContent("ore", 1), new RecipeInputContent("ore", 2)]),
        ]));

        Assert.True(HasError(errors, "listed more than once"));
    }

    // ── Quests ───────────────────────────────────────────────────────────────

    [Fact]
    public void AnUnknownPrerequisite_IsRejected()
    {
        IReadOnlyList<ContentError> errors =
            ContentValidator.Validate(Pack(quests: [Quest(prerequisite: "ghost")]));

        Assert.True(HasError(errors, "Unknown prerequisite"));
    }

    [Fact]
    public void APrerequisiteCycle_IsRejected()
    {
        // Every quest in the loop would be permanently unreachable.
        ContentPack pack = Pack(quests:
        [
            Quest("a", prerequisite: "b"),
            Quest("b", prerequisite: "a"),
        ]);

        IReadOnlyList<ContentError> errors = ContentValidator.Validate(pack);

        Assert.True(HasError(errors, "Prerequisite cycle"));
    }

    [Fact]
    public void NonContiguousStepOrdinals_AreRejected()
    {
        // The engine advances by incrementing, so a gap leaves a quest stuck on a step that does
        // not exist.
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(Pack(quests:
        [
            Quest(steps:
            [
                new QuestStepContent(1, "First.", ObjectiveType.Gather, "ore", 1),
                new QuestStepContent(3, "Third.", ObjectiveType.Gather, "ore", 1),
            ]),
        ]));

        Assert.True(HasError(errors, "no gaps"));
    }

    [Fact]
    public void AQuestWithNoSteps_IsRejected()
    {
        var quest = new QuestContent("q1", "q1", QuestKind.MainStory, null, 100, null, 0, null, []);

        Assert.True(HasError(ContentValidator.Validate(Pack(quests: [quest])), "no steps"));
    }

    [Fact]
    public void AFactionBuyPriceOnAManufacturedGood_IsRejected()
    {
        // A standing bid on a crafted item puts a price floor under exactly the thing players are
        // supposed to compete on. Nobody would notice until the market for it quietly stopped
        // forming, which is far too late and very hard to attribute.
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(
            Pack(items: [Item("plate", ItemCategory.Refined, factionBuyPrice: 5)]));

        Assert.True(HasError(errors, "Only Raw items"));
    }

    [Fact]
    public void ANonPositiveFactionBuyPrice_IsRejected()
    {
        // Not a cheap floor but a broken one: the player hands over material and receives nothing,
        // which reads as theft rather than as a bad deal they chose.
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(
            Pack(items: [Item("ore", ItemCategory.Raw, factionBuyPrice: 0)]));

        Assert.True(HasError(errors, "must be positive"));
    }

    [Fact]
    public void ARawItemWithAFactionBuyPrice_IsAccepted()
    {
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(
            Pack(items: [Item("ore", ItemCategory.Raw, factionBuyPrice: 2)]));

        Assert.False(HasError(errors, "faction buy price"));
        Assert.False(HasError(errors, "Only Raw items"));
    }

    [Fact]
    public void ASidequestWithoutACooldown_IsRejected()
    {
        // A repeatable with no cooldown is an unbounded faucet regardless of the daily cap.
        IReadOnlyList<ContentError> errors =
            ContentValidator.Validate(Pack(quests: [Quest(kind: QuestKind.Sidequest)]));

        Assert.True(HasError(errors, "must define a cooldown"));
    }

    [Fact]
    public void AOneShotQuestWithACooldown_IsRejected()
    {
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(
            Pack(quests: [Quest(kind: QuestKind.MainStory, cooldown: 3_600)]));

        Assert.True(HasError(errors, "cannot have a cooldown"));
    }

    [Fact]
    public void XpWithNoNamedSkill_IsRejected()
    {
        IReadOnlyList<ContentError> errors =
            ContentValidator.Validate(Pack(quests: [Quest(rewardXp: 500)]));

        Assert.True(HasError(errors, "names no skill"));
    }

    [Theory]
    [InlineData(ObjectiveType.Travel)]
    [InlineData(ObjectiveType.Dock)]
    [InlineData(ObjectiveType.Talk)]
    public void ASingularObjectiveAskingForMoreThanOne_IsRejected(ObjectiveType objective)
    {
        // Each such event carries a quantity of one, so a step asking for three could never
        // complete.
        IReadOnlyList<ContentError> errors = ContentValidator.Validate(Pack(quests:
        [
            Quest(steps: [new QuestStepContent(1, "Go there.", objective, "station", 3)]),
        ]));

        Assert.True(HasError(errors, "must have quantity 1"));
    }

    [Fact]
    public void ASingularObjectiveAskingForOne_IsAccepted()
    {
        ContentPack pack = Pack(quests:
        [
            Quest(steps: [new QuestStepContent(1, "Go there.", ObjectiveType.Dock, "station", 1)]),
        ]);

        Assert.Empty(ContentValidator.Validate(pack));
    }

    [Fact]
    public void Validate_WithNullPack_Throws()
    {
        Assert.Throws<ArgumentNullException>(() => ContentValidator.Validate(null!));
    }

    // ── Universe ─────────────────────────────────────────────────────────────

    [Fact]
    public void EveryRaceMustHaveAStartingBody()
    {
        // The one that matters. A missing homeworld does not degrade something — character
        // creation fails outright for everyone who picks that race, and it fails at the API with
        // a 500 rather than at load with an explanation. This is exactly the state the live
        // database was in.
        ContentPack missingOrcHome = Pack(
            systems: [System()],
            bodies:
            [
                Body("body_terra"),
                Body("body_ares"),
                Body("body_verdance"),
            ]);

        Assert.True(HasError(
            ContentValidator.Validate(missingOrcHome), "Missing starting body for SpaceOrc"));
    }

    [Fact]
    public void EveryHomeBodySaysWhereItsNewCharactersStart()
    {
        // Task 145. Without one, a new Martian stays wherever the connection first spawned them --
        // the Capital -- and nothing anywhere says why.
        ContentPack pack = Pack(
            systems: [System()],
            bodies:
            [
                .. AllHomeworlds().Where(b => b.Key != "body_ares"),
                Body("body_ares"),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Martian's home body has no startDirection"));
    }

    [Fact]
    public void AStartDirectionNamesAPointOnTheSphere()
    {
        // All zeros normalises to NaN: a character placed nowhere.
        ContentPack pack = Pack(
            systems: [System()],
            bodies:
            [
                .. AllHomeworlds().Where(b => b.Key != "body_ares"),
                Body("body_ares", startDirection: [0.0, 0.0, 0.0]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Start direction must be three components"));
    }

    [Fact]
    public void AFullUniverseValidates()
    {
        Assert.Empty(ContentValidator.Validate(Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations: [Station("station_hub", body: "body_terra")])));
    }

    [Fact]
    public void ABodyInAnUnknownSystemIsRejected()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: [.. AllHomeworlds(), Body("body_orphan", system: "system_nowhere")]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Unknown system 'system_nowhere'"));
    }

    [Fact]
    public void AStationOnAnUnknownBodyIsRejected()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations: [Station("station_ghost", body: "body_nowhere")]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Unknown body 'body_nowhere'"));
    }

    [Fact]
    public void ADeepSpaceStationNeedsNoBody()
    {
        // A null body is legitimate — a station orbiting nothing — and must not be confused with
        // a dangling reference.
        Assert.Empty(ContentValidator.Validate(Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations: [Station("station_deep", body: null)])));
    }

    [Theory]
    [InlineData(0.0)]
    [InlineData(-1.0)]
    public void ABodyRadiusMustBePositive(double radius)
    {
        // Zero makes every gravity and altitude calculation degenerate; negative inverts "up".
        ContentPack pack = Pack(
            systems: [System()],
            bodies: [.. AllHomeworlds(), Body("body_flat", radiusKm: radius)]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Radius must be positive"));
    }

    [Fact]
    public void ABodyPositionMustHaveThreeComponents()
    {
        // A malformed position becomes three nulls in the seeder rather than an error, so the body
        // would go unplaced and its stations would be skipped by the client with nothing anywhere
        // saying why -- which is the failure task 157 exists to have stopped happening.
        ContentPack pack = Pack(
            systems: [System()],
            bodies: [.. AllHomeworlds(), Body("body_half", systemPosition: [1.0, 2.0])]);

        Assert.True(HasError(
            ContentValidator.Validate(pack), "System position must be three components"));
    }

    [Fact]
    public void ABodyWithNoPositionIsStillValid()
    {
        // Unplaced is a working state: the client draws nothing for it. Every body in the shipped
        // pack is placed, but a world authored before somebody has decided where it goes must not
        // fail the load.
        Assert.Empty(ContentValidator.Validate(Pack(
            systems: [System()],
            bodies: AllHomeworlds())));
    }

    [Fact]
    public void TwoBodiesCannotShareAPosition()
    {
        // The copy-paste mistake. Two worlds at one point is wrong at any scale, which is the only
        // overlap claim this validator can honestly make -- it does not know the radius the client
        // draws bodies at, and the authored 1:10 radii would reject the whole shipped pack.
        ContentPack pack = Pack(
            systems: [System()],
            bodies:
            [
                .. AllHomeworlds(),
                Body("body_here", systemPosition: [10.0, 20.0, 30.0]),
                Body("body_also_here", systemPosition: [10.0, 20.0, 30.0]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Shares a system position"));
    }

    [Fact]
    public void TwoBodiesInDifferentSystemsMayShareAPosition()
    {
        // System positions are relative to their own system, so the same coordinates in two
        // systems are two different places. A rule that missed this would forbid every system
        // after the first from having a planet near its star.
        ContentPack pack = Pack(
            systems: [System(), System("system_far")],
            bodies:
            [
                .. AllHomeworlds(),
                Body("body_here", systemPosition: [10.0, 20.0, 30.0]),
                Body("body_far", system: "system_far", systemPosition: [10.0, 20.0, 30.0]),
            ]);

        Assert.False(HasError(ContentValidator.Validate(pack), "Shares a system position"));
    }

    [Fact]
    public void APackWithNoUniverseAtAllIsStillValid()
    {
        // Content is split across files, so a pack holding only recipes is an ordinary thing to
        // validate. Demanding homeworlds of it would fail every other test in this class.
        Assert.Empty(ContentValidator.Validate(Pack()));
    }

    [Fact]
    public void AResourceNodeMustReferToRealContent()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes:
            [
                new ResourceNodeContent(
                    "node_bad", "body_nowhere", "unobtainium", "prospecting",
                    1, 200, 1200, [1.0, 0.0, 0.0]),
            ]);

        IReadOnlyList<ContentError> errors = ContentValidator.Validate(pack);

        TestErrors(errors, "Unknown body 'body_nowhere'");
        TestErrors(errors, "Unknown item 'unobtainium'");
        TestErrors(errors, "Unknown skill 'prospecting'");
    }

    [Fact]
    public void AStationCannotBeInTwoPlaces()
    {
        // Two answers to "where is it" means whichever the code happens to read wins and the other
        // is a lie nobody notices until docking works from somewhere it should not.
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations:
            [
                new StationContent(
                    "station_confused", "Confused", "system_origin", "body_terra",
                    StationKind.TradingHub,
                    Direction: [1.0, 0.0, 0.0],
                    SystemPosition: [30.0, 0.0, 0.0]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "only be in one place"));
    }

    [Fact]
    public void ADirectionNeedsABodyToBeFrom()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations:
            [
                new StationContent(
                    "station_adrift", "Adrift", "system_origin", null,
                    StationKind.Spaceport,
                    Direction: [1.0, 0.0, 0.0]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "orbits no body"));
    }

    [Fact]
    public void ASystemPositionOnABodyWouldDriftAwayFromIt()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations:
            [
                new StationContent(
                    "station_pinned", "Pinned", "system_origin", "body_ares",
                    StationKind.TradingHub,
                    SystemPosition: [30.0, 0.0, 0.0]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "drift away"));
    }

    [Fact]
    public void AStationNobodyCanDockAtIsRejected()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations:
            [
                new StationContent(
                    "station_sealed", "Sealed", "system_origin", "body_terra",
                    StationKind.TradingHub,
                    Direction: [1.0, 0.0, 0.0],
                    DockingRangeKm: 0.0),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Docking range must be positive"));
    }

    [Fact]
    public void AStationLevellingGroundIsAccepted()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: [.. AllHomeworlds(), LevelledWorld()],
            stations: [CityOn("body_levelled", new GroundPadContent(0.42, 0.15, 0.172))]);

        Assert.Empty(ContentValidator.Validate(pack));
    }

    [Fact]
    public void APadOnAStationInDeepSpaceHasNoGroundToLevel()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations:
            [
                new StationContent(
                    "station_floating", "Floating", "system_origin", null, StationKind.Spaceport,
                    SystemPosition: [30.0, 12.0, 4.0],
                    Pad: new GroundPadContent(0.42, 0.15, 0.1)),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "no body for there to be ground"));
    }

    [Fact]
    public void APadWithNoFlatGroundIsRejected()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: [.. AllHomeworlds(), LevelledWorld()],
            stations: [CityOn("body_levelled", new GroundPadContent(0.0, 0.15, 0.1))]);

        Assert.True(HasError(ContentValidator.Validate(pack), "flat radius must be positive"));
    }

    [Fact]
    public void APadAboveWhatTheGroundCanReachIsRejected()
    {
        // The height function clamps to the body's relief, so this pad would stand at 0.35 km while
        // content said 0.5 -- lower than authored, with nothing anywhere looking wrong.
        ContentPack pack = Pack(
            systems: [System()],
            bodies: [.. AllHomeworlds(), LevelledWorld()],
            stations: [CityOn("body_levelled", new GroundPadContent(0.42, 0.15, 0.5))]);

        Assert.True(HasError(ContentValidator.Validate(pack), "outside what 'body_levelled' can stand at"));
    }

    [Fact]
    public void AStationMayBeAuthoredBeforeAnyoneDecidesWhereItStands()
    {
        // Unplaced is legitimate and safe: nothing can dock at a station with no position, which
        // is better than one that accepts docking from across the system.
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations:
            [
                new StationContent(
                    "station_planned", "Planned", "system_origin", "body_terra",
                    StationKind.TradingHub),
            ]);

        Assert.Empty(ContentValidator.Validate(pack));
    }

    [Fact]
    public void BothWaysOfPlacingAStationAreAccepted()
    {
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            stations:
            [
                new StationContent(
                    "station_ground", "Ground", "system_origin", "body_terra",
                    StationKind.TradingHub, Direction: [-1.0, 0.03, 0.01]),
                new StationContent(
                    "station_orbit", "Orbit", "system_origin", null,
                    StationKind.Spaceport, SystemPosition: [30.0, 12.0, 4.0]),
            ]);

        Assert.Empty(ContentValidator.Validate(pack));
    }

    [Fact]
    public void APlanetLockedMaterialMayNotOccurTwice()
    {
        // Two planets means it is not locked, and the damage is invisible: hauling quietly stops
        // being a trade, the capital stops being the only place to buy across the faction line,
        // and nothing in the world looks wrong while that is true.
        ContentPack pack = Pack(
            items: [Item("slag", planetLocked: true), Item("plate", ItemCategory.Refined)],
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes:
            [
                new ResourceNodeContent(
                    "node_a", "body_grimhold", "slag", "refining", 1, 150, 1800, [1.0, 0.0, 0.0]),
                new ResourceNodeContent(
                    "node_b", "body_terra", "slag", "refining", 1, 150, 1800, [1.0, 0.0, 0.0]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "occurs on 2 bodies"));
    }

    [Fact]
    public void APlanetLockedMaterialMustOccurSomewhere()
    {
        // Nowhere is the louder failure: it is an input to a recipe nobody can ever satisfy, and
        // a player meets that as a broken game rather than as missing content.
        ContentPack pack = Pack(
            items: [Item("slag", planetLocked: true), Item("plate", ItemCategory.Refined)],
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes: []);

        Assert.True(HasError(ContentValidator.Validate(pack), "no deposit anywhere produces it"));
    }

    [Fact]
    public void AMaterialOnOnePlanetIsLocked()
    {
        ContentPack pack = Pack(
            items: [Item("slag", planetLocked: true), Item("plate", ItemCategory.Refined)],
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes:
            [
                new ResourceNodeContent(
                    "node_a", "body_grimhold", "slag", "refining", 1, 150, 1800, [1.0, 0.0, 0.0]),
                new ResourceNodeContent(
                    "node_b", "body_grimhold", "slag", "refining", 1, 150, 1800, [0.0, 1.0, 0.0]),
            ]);

        // Several deposits on the same world are fine and expected — locked is about the planet,
        // not about the number of holes in the ground.
        Assert.False(HasError(ContentValidator.Validate(pack), "Planet-locked"));
    }

    [Fact]
    public void TheStarterChainIsDeliberatelyNotLocked()
    {
        // Scrap is everywhere on purpose, so a brand-new character on any world has the first thing
        // the questline asks for (ferrite was too, until task 184 made it Terra's). A blanket "one
        // planet per raw material" rule would forbid exactly the case the onboarding depends on.
        ContentPack pack = Pack(
            items: [Item("ore"), Item("plate", ItemCategory.Refined)],
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes:
            [
                new ResourceNodeContent(
                    "node_a", "body_terra", "ore", "refining", 1, 150, 1800, [1.0, 0.0, 0.0]),
                new ResourceNodeContent(
                    "node_b", "body_ares", "ore", "refining", 1, 150, 1800, [1.0, 0.0, 0.0]),
            ]);

        Assert.False(HasError(ContentValidator.Validate(pack), "Planet-locked"));
    }

    // ── Steps that ask for a family (task 186) ───────────────────────────────

    private static ContentPack FamilyPack(QuestStepContent step, bool withDeposit = true) =>
        Pack(
            items:
            [
                Item("ore") with { Family = "starter_ore" },
                Item("plate", ItemCategory.Refined),
            ],
            quests: [Quest(steps: [step])],
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes: withDeposit
                ?
                [
                    new ResourceNodeContent(
                        "node_a", "body_terra", "ore", "refining", 1, 150, 1800, [1.0, 0.0, 0.0]),
                ]
                : []);

    [Fact]
    public void AStepMayAskForAFamily()
    {
        ContentPack pack = FamilyPack(new QuestStepContent(
            1, "Mine ore.", ObjectiveType.Gather, null, 5, TargetFamily: "starter_ore"));

        Assert.False(HasError(ContentValidator.Validate(pack), "Step 1"));
    }

    [Fact]
    public void AStepMayNotNameATargetAndAFamily()
    {
        // Whichever the engine read would win, which is the same reason a station may not carry a
        // direction and a system position at once.
        ContentPack pack = FamilyPack(new QuestStepContent(
            1, "Mine ore.", ObjectiveType.Gather, "ore", 5, TargetFamily: "starter_ore"));

        Assert.True(HasError(ContentValidator.Validate(pack), "names both a target and a target family"));
    }

    [Fact]
    public void AStepMustNameATargetOrAFamily()
    {
        ContentPack pack = FamilyPack(new QuestStepContent(
            1, "Mine ore.", ObjectiveType.Gather, null, 5));

        Assert.True(HasError(ContentValidator.Validate(pack), "has no target"));
    }

    [Fact]
    public void AFamilyNoItemBelongsToIsRefused()
    {
        // A misspelt family is a step waiting for an item that does not exist, forever.
        ContentPack pack = FamilyPack(new QuestStepContent(
            1, "Mine ore.", ObjectiveType.Gather, null, 5, TargetFamily: "starter_oer"));

        Assert.True(HasError(ContentValidator.Validate(pack), "which no item belongs to"));
    }

    [Fact]
    public void AGatheredFamilyNeedsADepositOfSomeMember()
    {
        ContentPack pack = FamilyPack(
            new QuestStepContent(
                1, "Mine ore.", ObjectiveType.Gather, null, 5, TargetFamily: "starter_ore"),
            withDeposit: false);

        Assert.True(HasError(ContentValidator.Validate(pack), "no deposit yields any of ore"));
    }

    [Fact]
    public void AResourceNodeNeedsSomewhereToBe()
    {
        // A zero direction has no point on the sphere to correspond to, and normalising it later
        // produces a NaN — a deposit at no position at all rather than a visible mistake.
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes:
            [
                new ResourceNodeContent(
                    "node_nowhere", "body_terra", "ore", "refining",
                    1, 200, 1200, [0.0, 0.0, 0.0]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Direction must be three"));
    }

    [Fact]
    public void AResourceNodeMustRespawn()
    {
        // A deposit that never refills is an infinite one, which removes the throttle the whole
        // material faucet depends on.
        ContentPack pack = Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes:
            [
                new ResourceNodeContent(
                    "node_forever", "body_terra", "ore", "refining",
                    1, 200, 0, [1.0, 0.0, 0.0]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Respawn seconds must be positive"));
    }

    [Fact]
    public void AValidResourceNodePasses()
    {
        Assert.Empty(ContentValidator.Validate(Pack(
            systems: [System()],
            bodies: AllHomeworlds(),
            resourceNodes:
            [
                new ResourceNodeContent(
                    "node_good", "body_terra", "ore", "refining",
                    1, 200, 1200, [1.0, 0.5, -0.2]),
            ])));
    }

    /// <summary>Asserts a specific message is present, naming it when it is not.</summary>
    private static void TestErrors(IReadOnlyList<ContentError> errors, string fragment)
    {
        Assert.True(HasError(errors, fragment), $"Expected an error mentioning '{fragment}'.");
    }

    // ── Style (task 187) ─────────────────────────────────────────────────────

    /// <summary>A pack with one material deposited on one body, and the four homeworlds.</summary>
    private static ContentPack OneMaterialOn(ItemContent material, string body, params BodyContent[] extraBodies) =>
        Pack(
            items: [material, Item("plate", ItemCategory.Refined)],
            systems: [System()],
            bodies: [.. AllHomeworlds(), .. extraBodies],
            resourceNodes:
            [
                new ResourceNodeContent(
                    "node_a", body, material.Key, "refining", 1, 150, 1800, [1.0, 0.0, 0.0]),
            ]);

    [Fact]
    public void AMaterialLockedToAHomeworldMustCarryThatWorldsStyle()
    {
        // The forgotten case: a fifth world's ore authored without a style makes Common goods, and
        // nothing about the world looks wrong while it does.
        ContentPack pack = OneMaterialOn(Item("slag", planetLocked: true), "body_grimhold");

        Assert.True(HasError(ContentValidator.Validate(pack), "its style must be Grimhold"));
    }

    [Fact]
    public void AMaterialStyledForAnotherWorldIsRefused()
    {
        ContentPack pack = OneMaterialOn(
            Item("slag", planetLocked: true) with { Style = ItemStyle.Terran }, "body_grimhold");

        Assert.True(HasError(ContentValidator.Validate(pack), "its style must be Grimhold, not Terran"));
    }

    [Fact]
    public void AMaterialStyledForItsOwnWorldIsAccepted()
    {
        ContentPack pack = OneMaterialOn(
            Item("slag", planetLocked: true) with { Style = ItemStyle.Grimhold }, "body_grimhold");

        Assert.False(HasError(ContentValidator.Validate(pack), "style"));
    }

    [Fact]
    public void AStyleOnAMaterialFoundEverywhereIsRefused()
    {
        // Scrap is on every world; a style on it would say one world made what all of them make.
        ContentPack pack = OneMaterialOn(
            Item("scrap") with { Style = ItemStyle.Terran }, "body_terra");

        Assert.True(HasError(ContentValidator.Validate(pack), "not planet-locked"));
    }

    [Fact]
    public void AStyleOnAMaterialFromNobodysHomeworldIsRefused()
    {
        ContentPack pack = OneMaterialOn(
            Item("dust", planetLocked: true) with { Style = ItemStyle.Martian },
            "body_capital",
            Body("body_capital", systemPosition: [5.0, 0.0, 0.0]));

        Assert.True(HasError(ContentValidator.Validate(pack), "nobody's homeworld"));
    }

    [Fact]
    public void OnlyRawMaterialsAuthorAStyle()
    {
        // A crafted good's style is decided when it is made. One authored on the item is a second
        // answer that nothing reads.
        ContentPack pack = Pack(
            items: [Item("ore"), Item("plate", ItemCategory.Refined) with { Style = ItemStyle.Verdant }]);

        Assert.True(HasError(ContentValidator.Validate(pack), "Only Raw items author a style"));
    }

    [Fact]
    public void AMainInputMustBeOneOfTheRecipesInputs()
    {
        ContentPack pack = Pack(recipes: [Recipe() with { MainInput = "plate" }]);

        Assert.True(HasError(ContentValidator.Validate(pack), "is not one of its inputs"));
    }

    [Fact]
    public void ARecipeWithOneStyledInputMustNameItAsTheMainInput()
    {
        // The accident: Terran plate going in and Common thrusters coming out.
        ContentPack pack = Pack(
            items: [Item("ore"), Item("plate", ItemCategory.Refined), Item("thruster", ItemCategory.Component)],
            recipes:
            [
                Recipe(output: "thruster", inputs: [new RecipeInputContent("plate", 2), new RecipeInputContent("ore", 4)]),
            ]);

        Assert.True(HasError(ContentValidator.Validate(pack), "'plate' is its only input that carries a style"));
    }

    [Fact]
    public void ARecipeNamingItsStyledInputIsAccepted()
    {
        ContentPack pack = Pack(
            items: [Item("ore"), Item("plate", ItemCategory.Refined), Item("thruster", ItemCategory.Component)],
            recipes:
            [
                Recipe(output: "thruster", inputs: [new RecipeInputContent("plate", 2), new RecipeInputContent("ore", 4)])
                    with { MainInput = "plate" },
            ]);

        Assert.Empty(ContentValidator.Validate(pack));
    }

    [Fact]
    public void ARecipeOfSeveralStyledInputsMayNameNone()
    {
        // The alloy frame: four worlds' ore with none in charge, deliberately Common. A rule that
        // forced a main input here would force a false answer.
        ContentPack pack = Pack(
            items:
            [
                Item("ore"),
                Item("plate", ItemCategory.Refined),
                Item("hull", ItemCategory.Component),
                Item("frame", ItemCategory.Component),
            ],
            recipes:
            [
                Recipe(output: "frame", inputs: [new RecipeInputContent("plate", 2), new RecipeInputContent("hull", 1)]),
            ]);

        Assert.False(HasError(ContentValidator.Validate(pack), "carries a style"));
    }

    // ── Faction space (task 104) ─────────────────────────────────────────────

    /// <summary>
    /// A capital at the origin and the four homeworlds 200 km out, Faction A's two on the +X/+Y side.
    /// </summary>
    private static ContentPack FactionSpacePack(FactionSpaceContent space, double homeDistance = 200.0) =>
        Pack(
            systems: [System()],
            bodies:
            [
                Body("body_capital", systemPosition: [0.0, 0.0, 0.0]),
                Body(Races.HomeBodyKeyFor(Race.Humanoid), systemPosition: [homeDistance, 0.0, 0.0], startDirection: [0.0, 0.0, 1.0]),
                Body(Races.HomeBodyKeyFor(Race.Martian), systemPosition: [0.0, homeDistance, 0.0], startDirection: [0.0, 0.0, 1.0]),
                Body(Races.HomeBodyKeyFor(Race.SpaceElf), systemPosition: [-homeDistance, 0.0, 0.0], startDirection: [0.0, 0.0, 1.0]),
                Body(Races.HomeBodyKeyFor(Race.SpaceOrc), systemPosition: [0.0, -homeDistance, 0.0], startDirection: [0.0, 0.0, 1.0]),
            ]) with { FactionSpace = space };

    private static FactionSpaceContent Fitting(double[]? direction = null) =>
        new("body_capital", 40.0, 120.0, direction ?? [1.0, 1.0, 0.0], 300.0);

    [Fact]
    public void AFactionSpaceThatFitsItsPlanetsIsAccepted() =>
        Assert.DoesNotContain(ContentValidator.Validate(FactionSpacePack(Fitting())), e => e.Scope == "factionSpace");

    [Fact]
    public void AHomeworldOnTheWrongSideOfTheDivideIsRefused()
    {
        // A divide pointing the wrong way puts Terra in Faction B's half, as the old +X default did to
        // the real Terra.
        ContentPack pack = FactionSpacePack(Fitting([-1.0, 0.0, 0.0]));

        Assert.True(HasError(ContentValidator.Validate(pack), "Humanoid's homeworld is in Faction B's half"));
    }

    [Fact]
    public void AHomeworldInsideTheContestedRingIsRefused()
    {
        // The old 500 km anchorage over a system 200 km across: every homeworld in it.
        ContentPack pack = FactionSpacePack(new FactionSpaceContent("body_capital", 500.0, 2_000.0, [1.0, 1.0, 0.0], 300.0));

        Assert.True(HasError(ContentValidator.Validate(pack), "inside the Anchorage"));
    }

    [Fact]
    public void FactionSpaceRadiiMustRiseOutward() =>
        Assert.True(HasError(
            ContentValidator.Validate(FactionSpacePack(new FactionSpaceContent("body_capital", 120.0, 40.0, [1.0, 1.0, 0.0], 300.0))),
            "Radii must rise"));

    [Fact]
    public void FactionSpaceIsCentredOnAPlacedBody() =>
        Assert.True(HasError(
            ContentValidator.Validate(FactionSpacePack(Fitting() with { Capital = "body_nowhere" })),
            "is not a body"));

    private static StarSystemContent System(string key = "system_origin") =>
        new(key, "Origin", 0, 0, 0, 42, SecurityLevel.Secure);

    private static BodyContent Body(
        string key,
        string system = "system_origin",
        double radiusKm = 637.1,
        double[]? systemPosition = null,
        double[]? startDirection = null) =>
        new(key, key, system, BodyKind.Planet, SecurityLevel.Secure, radiusKm,
            SystemPosition: systemPosition, StartDirection: startDirection);

    private static StationContent Station(string key, string? body) =>
        new(key, key, "system_origin", body, StationKind.TradingHub);

    /// <summary>A world with authored relief, so a pad has a ceiling to be checked against.</summary>
    private static BodyContent LevelledWorld() =>
        new("body_levelled", "Levelled", "system_origin", BodyKind.Planet, SecurityLevel.Secure, 700.0,
            Terrain: new BodyTerrainContent(20260805, 0.35, 6.0));

    private static StationContent CityOn(string body, GroundPadContent pad) =>
        new("station_city", "City", "system_origin", body, StationKind.Capital,
            Direction: [0.026, 0.0, 1.0], Pad: pad);

    /// <summary>The four starting bodies every race needs, so a test can add one more problem.</summary>
    private static IReadOnlyList<BodyContent> AllHomeworlds() =>
        [.. Enum.GetValues<Race>().Select(r => Body(Races.HomeBodyKeyFor(r), startDirection: [0.0, 0.0, 1.0]))];
}
