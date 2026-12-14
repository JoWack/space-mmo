using SpaceMMO.Domain.Characters;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Creatures;
using SpaceMMO.Domain.Universe;
using Xunit;

namespace SpaceMMO.Domain.Tests.Content;

/// <summary>Creature kinds and zones as content (task 216).</summary>
public sealed class CreatureContentTests
{
    /// <summary>Borlash's direction and pad, as origin.json has them: its ground reaches 570 m from its centre.</summary>
    private static readonly StationContent City = new(
        "station_city", "City", "system_origin", "body_terra", StationKind.Capital,
        Direction: [0.026, 0.0, 1.0], Pad: new GroundPadContent(0.42, 0.15, 0.172));

    private static CreatureContent Predator(CreatureTemper temper = CreatureTemper.Hostile) =>
        new("creature_predator", "Predator", "RooftopPredator", temper, 900, 0.8, 6.0, 20.0, 60.0, 300,
            KillXp: 110, Attack: new CreatureAttackContent("Rake", 50, 1.4));

    /// <summary>A zone whose centre is this many metres west of the city's, along the ground.</summary>
    private static CreatureZoneContent ZoneFromCity(double metres, string creature = "creature_predator")
    {
        // The city stands 0.026 rad east of the pole; turning a further metres/R west of it, in the XZ plane.
        double angle = 0.026 - (metres / 1000.0 / CreatureGround.DrawnRadiusKm);

        return new CreatureZoneContent(
            "zone_test", "body_terra", creature, 2, 120.0, [Math.Sin(angle), 0.0, Math.Cos(angle)]);
    }

    private static ContentPack Pack(CreatureContent creature, CreatureZoneContent zone) =>
        new ContentPack(
            [], [], [], [],
            [new StarSystemContent("system_origin", "Origin", 0, 0, 0, 42, SecurityLevel.Secure)],
            [.. Enum.GetValues<Race>().Select(r => new BodyContent(
                Races.HomeBodyKeyFor(r), "Home", "system_origin", BodyKind.Planet, SecurityLevel.Secure, 637.1,
                StartDirection: [0.0, 0.0, 1.0]))],
            [City],
            [])
        {
            Creatures = [creature],
            CreatureZones = [zone],
        };

    private static IReadOnlyList<ContentError> Errors(ContentPack pack) => ContentValidator.Validate(pack);

    [Fact]
    public void GroundDistanceIsAlongTheDrawnSphere()
    {
        // A quarter of the way round a 20 km world.
        Assert.Equal(Math.PI / 2.0 * 20.0, CreatureGround.GroundKilometres([0.0, 0.0, 1.0], [3.0, 0.0, 0.0]), 12);
        Assert.Equal(0.0, CreatureGround.GroundKilometres([0.0, 2.0, 0.0], [0.0, 5.0, 0.0]), 12);
    }

    [Fact]
    public void AHostileZoneWellClearOfTheCityIsValid()
    {
        Assert.Empty(Errors(Pack(Predator(), ZoneFromCity(1_120.0))));
    }

    [Fact]
    public void AHostileZoneWhoseChaseReachesTheCityIsRefused()
    {
        // 120 m of zone and 60 of chase, and the city's ground is 570 m: they need 750 m between centres.
        IReadOnlyList<ContentError> errors = Errors(Pack(Predator(), ZoneFromCity(740.0)));

        Assert.Contains(errors, e => e.Key == "zone_test" && e.Message.Contains("reaches station_city", StringComparison.Ordinal));
        Assert.Empty(Errors(Pack(Predator(), ZoneFromCity(760.0))));
    }

    [Fact]
    public void OnlyHostileZonesAreKeptOutOfTheCity()
    {
        // A neutral creature in the city is a creature that will not start anything there.
        Assert.Empty(Errors(Pack(Predator(CreatureTemper.Neutral), ZoneFromCity(0.0))));
        Assert.Empty(Errors(Pack(Predator(CreatureTemper.Skittish), ZoneFromCity(0.0))));
    }

    [Fact]
    public void AZoneOfAnUnknownCreatureIsRefused()
    {
        Assert.Contains(
            Errors(Pack(Predator(), ZoneFromCity(1_120.0, creature: "creature_nobody"))),
            e => e.Message.Contains("Unknown creature 'creature_nobody'", StringComparison.Ordinal));
    }

    [Theory]
    [InlineData(0, 0.8, 6.0, 20.0, 60.0, 300, "Health must be positive")]
    [InlineData(900, 0.8, 0.5, 20.0, 60.0, 300, "running at least as fast")]
    [InlineData(900, 0.0, 6.0, 20.0, 60.0, 300, "Walking must be positive")]
    [InlineData(900, 0.8, 6.0, 0.0, 60.0, 300, "Notice distance must be positive")]
    [InlineData(900, 0.8, 6.0, 20.0, -1.0, 300, "Chase distance cannot be negative")]
    [InlineData(900, 0.8, 6.0, 20.0, 60.0, 0, "Respawn seconds must be positive")]
    public void ACreatureWithImpossibleNumbersIsRefused(
        int health, double walk, double run, double notice, double chase, int respawn, string fragment)
    {
        CreatureContent creature = Predator() with
        {
            Health = health,
            WalkMetresPerSecond = walk,
            RunMetresPerSecond = run,
            NoticeMetres = notice,
            ChaseMetres = chase,
            RespawnSeconds = respawn,
        };

        Assert.Contains(Errors(Pack(creature, ZoneFromCity(1_120.0))), e => e.Message.Contains(fragment, StringComparison.Ordinal));
    }

    [Fact]
    public void ACreatureWithNoAttackIsRefused()
    {
        Assert.Contains(
            Errors(Pack(Predator() with { Attack = null }, ZoneFromCity(1_120.0))),
            e => e.Message.Contains("needs an attack", StringComparison.Ordinal));
    }

    [Theory]
    [InlineData("", 50, 1.4)]
    [InlineData("Rake Twice", 50, 1.4)]
    [InlineData("Rake", 0, 1.4)]
    [InlineData("Rake", 50, 0.0)]
    public void AnAttackWithImpossibleNumbersIsRefused(string clip, int damage, double every)
    {
        Assert.Contains(
            Errors(Pack(Predator() with { Attack = new CreatureAttackContent(clip, damage, every) }, ZoneFromCity(1_120.0))),
            e => e.Message.Contains("Its attack needs", StringComparison.Ordinal));
    }

    [Fact]
    public void NegativeKillXpIsRefused()
    {
        Assert.Contains(
            Errors(Pack(Predator() with { KillXp = -1 }, ZoneFromCity(1_120.0))),
            e => e.Message.Contains("Kill XP", StringComparison.Ordinal));
    }

    [Theory]
    [InlineData("")]
    [InlineData("Rooftop/Predator")]
    [InlineData("Rooftop Predator")]
    public void AnAssetThatCannotNameAnUnrealFolderIsRefused(string asset)
    {
        Assert.Contains(
            Errors(Pack(Predator() with { Asset = asset }, ZoneFromCity(1_120.0))),
            e => e.Message.Contains("letters and digits", StringComparison.Ordinal));
    }

    [Theory]
    [InlineData(0)]
    [InlineData(21)]
    public void AZoneHoldsOneToTwentyCreatures(int count)
    {
        Assert.Contains(
            Errors(Pack(Predator(), ZoneFromCity(1_120.0) with { Count = count })),
            e => e.Message.Contains("outside 1 to 20", StringComparison.Ordinal));
    }
}
