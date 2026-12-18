using System.Globalization;
using System.Text;
using SpaceMMO.Data.Content;
using SpaceMMO.Domain.Characters;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Universe;
using Xunit;

namespace SpaceMMO.Data.Tests.Combat;

/// <summary>
/// Writes the cases the game server's copy of the combat rules must agree with (ADR-0018 point 6, task 204).
/// </summary>
/// <remarks>
/// <para>
/// <c>Pvp.CanAttack</c>, <c>FactionSpace</c> and <c>Hits.Damage</c> are ported to C++ so the game server can judge a
/// fight within its tick. This C# stays the reference. This test asks it about the shipped faction space, plus one
/// built to put points exactly on a radius and on the divide, and writes every question and answer to
/// <see cref="CasesPath"/>. The client's <c>SpaceMMO.Combat.RulesAgreeWithTheServer</c> reads that file and must give
/// the same answer to every case.
/// </para>
/// <para>
/// <strong>A golden file.</strong> If the answers here change (a rule, or the authored faction space), the file on disk
/// no longer matches. This test then rewrites it and fails, saying so. Commit the new file, and the client's test says
/// whether the port still agrees. So neither copy can change without a red test somewhere.
/// </para>
/// <para>
/// Nothing here uses trigonometry or a random generator. Their last bits can differ between runtimes, which would make
/// the file churn on another machine. Square roots and the four operations are exact in IEEE arithmetic, so the same
/// file comes out everywhere.
/// </para>
/// </remarks>
public sealed class CombatRuleCasesTests
{
    /// <summary>Where the cases live, from the repository root: beside the C++ test that reads them.</summary>
    private static readonly string[] CasesPath =
        ["client", "Source", "SpaceMMOBackend", "Private", "Tests", "Cases", "CombatRules.json"];

    /// <summary>The clock every case is asked at: 12 December 2026, noon UTC.</summary>
    private static readonly DateTimeOffset Now = new(2026, 12, 12, 12, 0, 0, TimeSpan.Zero);

    [Fact]
    public async Task The_shared_cases_are_the_reference_rules_answers()
    {
        string root = RepositoryRoot();
        string generated = await GenerateAsync(Path.Combine(root, "data"));
        string path = Path.Combine([root, .. CasesPath]);

        string? existing = File.Exists(path) ? await File.ReadAllTextAsync(path) : null;

        if (existing?.ReplaceLineEndings("\n") == generated)
        {
            return;
        }

        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        await File.WriteAllTextAsync(path, generated, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));

        Assert.Fail(
            $"{string.Join('/', CasesPath)} {(existing is null ? "did not exist" : "was out of date")} and has been "
            + "rewritten. The combat rules or the faction space changed: commit the file, then run the client's "
            + "SpaceMMO.Combat.RulesAgreeWithTheServer to check the C++ port still agrees.");
    }

    /// <summary>The cases file, exactly as it should be on disk (LF line endings).</summary>
    internal static async Task<string> GenerateAsync(string contentRoot)
    {
        ContentPack pack = await ContentLoader.ReadAsync(contentRoot);
        FactionSpaceContent authored = pack.FactionSpace
            ?? throw new InvalidOperationException("The shipped pack has no factionSpace.");

        SystemPosition capital = PositionOf(pack, authored.Capital);
        FactionSpace shipped = FactionSpace.FromContent(authored, capital);

        // The divide along +X through the same Capital, with whole-number radii: points on an axis land exactly on a
        // radius or on the plane, the knife edges where a copy that rounds differently would answer differently.
        FactionSpace knifeEdges = shipped with
        {
            SafeRadiusKilometres = 40.0,
            ContestedRadiusKilometres = 120.0,
            FactionADirection = (1.0, 0.0, 0.0),
        };

        var spaces = new (string Name, FactionSpace Space, List<SystemPosition> Points)[]
        {
            ("shipped", shipped, ShippedPoints(pack, shipped)),
            ("knife edges", knifeEdges, KnifeEdgePoints(knifeEdges)),
        };

        var text = new StringBuilder();
        text.Append("{\n");
        text.Append("  \"$comment\": \"Written by services/SpaceMMO.Data.Tests/Combat/CombatRuleCasesTests.cs from the C# ")
            .Append("rules (the reference) and data/universe/origin.json. Do not edit: run that test to rewrite it. ")
            .Append("SpaceMMO.Combat.RulesAgreeWithTheServer checks the C++ port against every case (task 204).\",\n");
        text.Append("  \"nowUnixMs\": ").Append(Now.ToUnixTimeMilliseconds().ToString(CultureInfo.InvariantCulture)).Append(",\n");

        text.Append("  \"markedTakenPercent\": ")
            .Append(Hits.MarkedTakenPercent.ToString(CultureInfo.InvariantCulture)).Append(",\n");

        text.Append("  \"spaces\": [\n");

        for (int s = 0; s < spaces.Length; s++)
        {
            FactionSpace space = spaces[s].Space;

            text.Append("    {\"name\": \"").Append(spaces[s].Name)
                .Append("\", \"capital\": ").Append(Vector(space.Capital))
                .Append(", \"safeRadiusKm\": ").Append(Number(space.SafeRadiusKilometres))
                .Append(", \"contestedRadiusKm\": ").Append(Number(space.ContestedRadiusKilometres))
                .Append(", \"factionADirection\": [")
                .Append(Number(space.FactionADirection.X)).Append(", ")
                .Append(Number(space.FactionADirection.Y)).Append(", ")
                .Append(Number(space.FactionADirection.Z)).Append(']')
                .Append(", \"retaliationTicks\": ").Append(space.RetaliationWindow.Ticks.ToString(CultureInfo.InvariantCulture))
                .Append('}').Append(s + 1 < spaces.Length ? ",\n" : "\n");
        }

        text.Append("  ],\n");

        var attacks = new List<string>();

        for (int s = 0; s < spaces.Length; s++)
        {
            FactionSpace space = spaces[s].Space;
            long windowMs = (long)space.RetaliationWindow.TotalMilliseconds;

            // Never, a second ago, exactly the window ago, a millisecond past it, and a millisecond in the future.
            long?[] rivalTimes = [null, 1_000, windowMs, windowMs + 1, -1];

            // Friendly fire is refused before anything else is asked, so two of those are enough for it.
            long?[] friendlyTimes = [null, 1_000];

            foreach (SystemPosition point in spaces[s].Points)
            {
                foreach ((Faction attacker, Faction target) in new[]
                {
                    (Faction.A, Faction.B), (Faction.B, Faction.A), (Faction.A, Faction.A), (Faction.B, Faction.B),
                })
                {
                    foreach (bool isProtected in new[] { false, true })
                    {
                        foreach (long? agoMs in attacker == target ? friendlyTimes : rivalTimes)
                        {
                            attacks.Add(Attack(s, space, point, attacker, target, isProtected, agoMs));
                        }
                    }
                }
            }
        }

        text.Append("  \"attacks\": [\n");
        text.Append(string.Join(",\n", attacks)).Append('\n');
        text.Append("  ],\n");

        // Every weapon damage up to 40, which covers every remainder the half-up rounding can meet, and some large ones.
        var weapons = Enumerable.Range(0, 41).Concat([99, 100, 101, 250, 333, 1_000, 12_345, 1_000_000]).ToList();
        var damage = new List<string>();

        foreach (int weapon in weapons)
        {
            foreach (HitZone zone in Enum.GetValues<HitZone>())
            {
                foreach (HitFacing facing in Enum.GetValues<HitFacing>())
                {
                    // On somebody as they are, and on somebody marked (task 233).
                    foreach (int taken in new[] { Hits.UnchangedTakenPercent, Hits.MarkedTakenPercent })
                    {
                        damage.Add(
                            $"    {{\"weapon\": {weapon.ToString(CultureInfo.InvariantCulture)}, \"zone\": \"{zone}\", "
                            + $"\"facing\": \"{facing}\", \"takenPercent\": {taken.ToString(CultureInfo.InvariantCulture)}, "
                            + $"\"damage\": {Hits.Damage(weapon, zone, facing, taken).ToString(CultureInfo.InvariantCulture)}}}");
                    }
                }
            }
        }

        text.Append("  \"damage\": [\n");
        text.Append(string.Join(",\n", damage)).Append('\n');
        text.Append("  ]\n");
        text.Append("}\n");

        return text.ToString();
    }

    private static string Attack(
        int spaceIndex,
        FactionSpace space,
        SystemPosition point,
        Faction attacker,
        Faction target,
        bool isProtected,
        long? agoMs)
    {
        var attempt = new AttackAttempt
        {
            AttackerFaction = attacker,
            TargetFaction = target,
            Position = point,
            TargetIsProtected = isProtected,
            TargetAttackedAttackerAt = agoMs is { } ago ? Now.AddMilliseconds(-ago) : null,
            Now = Now,
        };

        return $"    {{\"space\": {spaceIndex}, \"at\": {Vector(point)}, \"attacker\": \"{attacker}\", "
            + $"\"target\": \"{target}\", \"protected\": {Bool(isProtected)}, "
            + $"\"attackedAgoMs\": {(agoMs is { } ms ? ms.ToString(CultureInfo.InvariantCulture) : "null")}, "
            + $"\"zone\": \"{space.ZoneAt(point)}\", \"territory\": \"{space.TerritoryAt(point)}\", "
            + $"\"provoked\": {Bool(Pvp.WasProvoked(space, attempt))}, \"canAttack\": {Bool(Pvp.CanAttack(space, attempt))}}}";
    }

    /// <summary>
    /// The Capital, every authored body, and points along the way to each body just either side of both radii.
    /// </summary>
    private static List<SystemPosition> ShippedPoints(ContentPack pack, FactionSpace space)
    {
        var points = new List<SystemPosition> { space.Capital };

        foreach (BodyContent body in pack.Bodies.Where(b => b.SystemPosition is not null).OrderBy(b => b.Key, StringComparer.Ordinal))
        {
            SystemPosition at = PositionOf(pack, body.Key);
            points.Add(at);

            if (at.DistanceTo(space.Capital) == 0.0)
            {
                continue;
            }

            double safe = space.SafeRadiusKilometres;
            double contested = space.ContestedRadiusKilometres;

            foreach (double kilometres in new[] { 20.0, safe - 0.001, safe, safe + 0.001, 80.0, contested - 0.001, contested, contested + 0.001, 250.0 })
            {
                points.Add(Toward(space.Capital, at, kilometres));
            }
        }

        // Along the divide: a direction perpendicular to the shipped one, built so its dot product with it is
        // exactly zero (each product appears once with each sign).
        (double x, double y, _) = space.FactionADirection;

        foreach (double scale in new[] { 50.0, 200.0, -200.0 })
        {
            points.Add(new SystemPosition(
                space.Capital.XKilometres + (y * scale),
                space.Capital.YKilometres - (x * scale),
                space.Capital.ZKilometres));
        }

        return points;
    }

    /// <summary>Whole-number offsets from the Capital, on the radii and on the plane.</summary>
    private static List<SystemPosition> KnifeEdgePoints(FactionSpace space)
    {
        (double X, double Y, double Z)[] offsets =
        [
            (0, 0, 0),
            (40, 0, 0), (-40, 0, 0), (0, 40, 0), (0, 0, -40),
            (120, 0, 0), (-120, 0, 0), (0, 120, 0), (0, 0, 121),
            (0, 200, 0), (1, 200, 0), (-1, 200, 0), (0, -300, 0),
            (24, 32, 0), (-72, 0, 96), (72, 96, 0), (-73, 96, 0),
        ];

        return offsets
            .Select(o => new SystemPosition(
                space.Capital.XKilometres + o.X, space.Capital.YKilometres + o.Y, space.Capital.ZKilometres + o.Z))
            .ToList();
    }

    private static SystemPosition Toward(SystemPosition from, SystemPosition to, double kilometres)
    {
        double t = kilometres / from.DistanceTo(to);

        return new SystemPosition(
            from.XKilometres + ((to.XKilometres - from.XKilometres) * t),
            from.YKilometres + ((to.YKilometres - from.YKilometres) * t),
            from.ZKilometres + ((to.ZKilometres - from.ZKilometres) * t));
    }

    private static SystemPosition PositionOf(ContentPack pack, string bodyKey)
    {
        double[] p = pack.Bodies.Single(b => b.Key == bodyKey).SystemPosition!;

        return new SystemPosition(p[0], p[1], p[2]);
    }

    private static string Vector(SystemPosition p) =>
        $"[{Number(p.XKilometres)}, {Number(p.YKilometres)}, {Number(p.ZKilometres)}]";

    /// <summary>The shortest text that reads back as exactly this double ("R" since .NET Core 3.0).</summary>
    private static string Number(double value) => value.ToString("R", CultureInfo.InvariantCulture);

    private static string Bool(bool value) => value ? "true" : "false";

    private static string RepositoryRoot()
    {
        var directory = new DirectoryInfo(AppContext.BaseDirectory);

        while (directory is not null)
        {
            if (Directory.Exists(Path.Combine(directory.FullName, "data", "items"))
                && Directory.Exists(Path.Combine(directory.FullName, "client")))
            {
                return directory.FullName;
            }

            directory = directory.Parent;
        }

        throw new DirectoryNotFoundException($"Could not find the repository root from {AppContext.BaseDirectory}.");
    }
}
