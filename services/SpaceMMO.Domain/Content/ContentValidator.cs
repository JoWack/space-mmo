using SpaceMMO.Domain.Characters;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Creatures;
using SpaceMMO.Domain.Items;
using SpaceMMO.Domain.Progression;
using SpaceMMO.Domain.Quests;
using SpaceMMO.Domain.Universe;

namespace SpaceMMO.Domain.Content;

/// <summary>One problem found in authored content.</summary>
/// <param name="Scope">Which kind of definition — <c>recipe</c>, <c>quest</c>, and so on.</param>
/// <param name="Key">The offending definition's key, or <c>*</c> for pack-wide problems.</param>
/// <param name="Message">What is wrong, phrased for whoever is editing the file.</param>
public sealed record ContentError(string Scope, string Key, string Message)
{
    public override string ToString() => $"[{Scope}:{Key}] {Message}";
}

/// <summary>
/// Checks authored content before it reaches the database.
/// </summary>
/// <remarks>
/// <para>
/// Returns <em>every</em> problem rather than throwing on the first. Content is edited in bulk,
/// and fixing twelve errors one server restart at a time is miserable in a way that fixing twelve
/// listed errors is not.
/// </para>
/// <para>
/// Pure, so content can be validated in a unit test and in CI rather than only at startup. A
/// broken balance edit should fail before anyone deploys it.
/// </para>
/// </remarks>
public static class ContentValidator
{
    /// <summary>Validates a pack, returning all problems found.</summary>
    public static IReadOnlyList<ContentError> Validate(ContentPack pack)
    {
        ArgumentNullException.ThrowIfNull(pack);

        var errors = new List<ContentError>();

        HashSet<string> skillKeys = CollectKeys(pack.Skills.Select(s => s.Key), "skill", errors);
        HashSet<string> itemKeys = CollectKeys(pack.Items.Select(i => i.Key), "item", errors);
        CollectKeys(pack.Recipes.Select(r => r.Key), "recipe", errors);
        HashSet<string> questKeys = CollectKeys(pack.Quests.Select(q => q.Key), "quest", errors);

        var toolKeys = pack.Items
            .Where(i => i.Category == ItemCategory.Tool)
            .Select(i => i.Key)
            .ToHashSet(StringComparer.Ordinal);

        HashSet<string> systemKeys = CollectKeys(pack.Systems.Select(s => s.Key), "system", errors);
        HashSet<string> bodyKeys = CollectKeys(pack.Bodies.Select(b => b.Key), "body", errors);
        CollectKeys(pack.Stations.Select(s => s.Key), "station", errors);

        ValidateItems(pack, errors);
        ValidateWeaponSkills(pack, errors);
        ValidateWeaponTrees(pack, errors);
        ValidatePoolSkill(pack, errors);
        ValidateRecipes(pack, skillKeys, itemKeys, toolKeys, errors);
        ValidateQuests(pack, skillKeys, questKeys, errors);
        ValidateUniverse(pack, systemKeys, bodyKeys, errors);
        ValidateFactionSpace(pack, errors);
        ValidateResourceNodes(pack, bodyKeys, itemKeys, skillKeys, errors);
        ValidateCreatures(pack, bodyKeys, errors);
        ValidateRecipeGraphIsAcyclic(pack, errors);
        ValidatePrerequisitesAreAcyclic(pack, errors);

        return errors;
    }

    /// <summary>Validates and throws if anything is wrong. For startup paths.</summary>
    /// <exception cref="InvalidOperationException">If the pack has any errors.</exception>
    public static void ValidateOrThrow(ContentPack pack)
    {
        IReadOnlyList<ContentError> errors = Validate(pack);

        if (errors.Count == 0)
        {
            return;
        }

        throw new InvalidOperationException(
            $"Content has {errors.Count} problem(s):{Environment.NewLine}"
            + string.Join(Environment.NewLine, errors.Select(e => $"  {e}")));
    }

    private static HashSet<string> CollectKeys(
        IEnumerable<string> keys, string scope, List<ContentError> errors)
    {
        var seen = new HashSet<string>(StringComparer.Ordinal);

        foreach (string key in keys)
        {
            if (string.IsNullOrWhiteSpace(key))
            {
                errors.Add(new ContentError(scope, "?", "Key is missing or blank."));
                continue;
            }

            if (!seen.Add(key))
            {
                // Duplicates would make an upsert silently pick a winner, so the content author
                // would never learn which of their two definitions is live.
                errors.Add(new ContentError(scope, key, "Duplicate key."));
            }
        }

        return seen;
    }

    /// <summary>
    /// Checks the universe: references resolve, radii are real, and every race can start.
    /// </summary>
    /// <remarks>
    /// The last of those is the one that matters. A missing homeworld is not a content typo that
    /// degrades something — it makes character creation fail outright for everyone who picks that
    /// race, and it fails at the API with a 500 rather than at load with an explanation. Checking
    /// it here turns a runtime outage into a startup error naming the missing key.
    /// </remarks>
    private static void ValidateUniverse(
        ContentPack pack,
        HashSet<string> systemKeys,
        HashSet<string> bodyKeys,
        List<ContentError> errors)
    {
        foreach (BodyContent body in pack.Bodies)
        {
            if (!systemKeys.Contains(body.System))
            {
                errors.Add(new ContentError("body", body.Key, $"Unknown system '{body.System}'."));
            }

            if (body.RadiusKm <= 0.0)
            {
                // A zero radius makes every gravity and altitude calculation degenerate, and a
                // negative one inverts "up".
                errors.Add(new ContentError("body", body.Key, "Radius must be positive."));
            }

            // A body with no position is a working state — it simply is not drawn. A malformed one
            // is not, and it would silently become null in the seeder rather than failing here.
            if (body.SystemPosition is not null && body.SystemPosition is not { Length: 3 })
            {
                errors.Add(new ContentError(
                    "body", body.Key, "System position must be three components."));
            }

            // Where a new character of this world's race first stands (task 145). A direction, like
            // a station's and a deposit's, so a zero one names no point on the sphere at all.
            if (body.StartDirection is not null
                && (body.StartDirection is not { Length: 3 }
                    || body.StartDirection.All(c => c == 0.0)))
            {
                errors.Add(new ContentError(
                    "body", body.Key, "Start direction must be three components, not all zero."));
            }
        }

        ValidateBodiesAreNotStacked(pack, errors);

        foreach (StationContent station in pack.Stations)
        {
            if (!systemKeys.Contains(station.System))
            {
                errors.Add(new ContentError(
                    "station", station.Key, $"Unknown system '{station.System}'."));
            }

            // A null body is a deep-space station and legitimate. A named one that does not exist
            // is not.
            if (station.Body is not null && !bodyKeys.Contains(station.Body))
            {
                errors.Add(new ContentError(
                    "station", station.Key, $"Unknown body '{station.Body}'."));
            }

            ValidateStationPosition(station, errors);
            ValidateStationPad(station, pack, errors);
        }

        // Only worth checking once any universe is authored at all — an empty pack is a valid
        // thing to validate, and demanding homeworlds of it would break every content unit test.
        if (pack.Bodies.Count == 0)
        {
            return;
        }

        foreach (Race race in Enum.GetValues<Race>())
        {
            string required = Races.HomeBodyKeyFor(race);

            if (!bodyKeys.Contains(required))
            {
                errors.Add(new ContentError(
                    "body",
                    required,
                    $"Missing starting body for {race}; characters of that race cannot be created."));

                continue;
            }

            // Task 145: a new character is put here, and without it they would stay wherever the
            // connection first spawned them -- the Capital -- with nothing saying why.
            if (pack.Bodies.Single(b => b.Key == required).StartDirection is null)
            {
                errors.Add(new ContentError(
                    "body",
                    required,
                    $"{race}'s home body has no startDirection; new characters of that race have "
                    + "nowhere to start."));
            }
        }
    }

    /// <summary>
    /// Checks the system's PvP geometry fits the system it is drawn over (task 104).
    /// </summary>
    /// <remarks>
    /// <para>
    /// <strong>The homeworlds are the check that matters.</strong> Each must lie in its own faction's
    /// half and out beyond the contested ring, in faction space proper. Until 14 October the geometry
    /// lived in code as defaults that put every planet in the anchorage and Terra on Faction B's side
    /// of the line, and every test passed, because each built its own. Moving a planet in the
    /// authoring panel could do the same again with nothing looking wrong.
    /// </para>
    /// <para>
    /// The planets' drawn size is a client constant, unknown here, so this checks centres. How far
    /// clear of the line each one is, against its drawn radius, is the shipped-content test's job.
    /// </para>
    /// </remarks>
    private static void ValidateFactionSpace(ContentPack pack, List<ContentError> errors)
    {
        if (pack.FactionSpace is not { } authored)
        {
            return;
        }

        const string Scope = "factionSpace";

        BodyContent? capital = pack.Bodies.FirstOrDefault(b => b.Key == authored.Capital);

        if (capital?.SystemPosition is not { Length: 3 } at)
        {
            errors.Add(new ContentError(
                Scope,
                authored.Capital,
                capital is null
                    ? $"Capital '{authored.Capital}' is not a body."
                    : $"Capital '{authored.Capital}' has no system position to centre the zones on."));

            return;
        }

        bool shaped = true;

        if (authored.SafeRadiusKm <= 0.0 || authored.ContestedRadiusKm <= authored.SafeRadiusKm)
        {
            errors.Add(new ContentError(
                Scope,
                authored.Capital,
                $"Radii must rise from the anchorage outward: safe {authored.SafeRadiusKm} km, "
                + $"contested {authored.ContestedRadiusKm} km."));

            shaped = false;
        }

        if (authored.FactionADirection is not { Length: 3 } d || (d[0] == 0.0 && d[1] == 0.0 && d[2] == 0.0))
        {
            errors.Add(new ContentError(
                Scope, authored.Capital, "Faction A's direction must be three components, not all zero."));

            shaped = false;
        }

        if (authored.RetaliationSeconds <= 0.0)
        {
            errors.Add(new ContentError(
                Scope, authored.Capital, "The retaliation window must be positive."));
        }

        if (!shaped)
        {
            return;
        }

        FactionSpace space = FactionSpace.FromContent(authored, new SystemPosition(at[0], at[1], at[2]));

        foreach (Race race in Enum.GetValues<Race>())
        {
            string homeKey = Races.HomeBodyKeyFor(race);

            if (pack.Bodies.FirstOrDefault(b => b.Key == homeKey)?.SystemPosition is not { Length: 3 } p)
            {
                continue;
            }

            var home = new SystemPosition(p[0], p[1], p[2]);
            Faction own = Races.FactionFor(race);

            if (space.TerritoryAt(home) != own)
            {
                errors.Add(new ContentError(
                    Scope,
                    homeKey,
                    $"{Races.DisplayName(race)}'s homeworld is in Faction {space.TerritoryAt(home)}'s half; "
                    + $"it must be in Faction {own}'s."));
            }

            if (space.ZoneAt(home) != PvpZone.FactionSpace)
            {
                errors.Add(new ContentError(
                    Scope,
                    homeKey,
                    $"{Races.DisplayName(race)}'s homeworld is {home.DistanceTo(space.Capital):0} km from the "
                    + $"Capital, inside the {space.ZoneAt(home)}; homeworlds belong in faction space, beyond "
                    + $"{authored.ContestedRadiusKm} km."));
            }
        }
    }

    /// <summary>
    /// Checks that every deposit sits on a real body, yields a real item, and has somewhere to be.
    /// </summary>
    /// <summary>Creature kinds and the zones they live in (task 216).</summary>
    private static void ValidateCreatures(ContentPack pack, HashSet<string> bodyKeys, List<ContentError> errors)
    {
        HashSet<string> creatureKeys = CollectKeys(pack.Creatures.Select(c => c.Key), "creature", errors);
        CollectKeys(pack.CreatureZones.Select(z => z.Key), "creature zone", errors);

        foreach (CreatureContent creature in pack.Creatures)
        {
            if (string.IsNullOrWhiteSpace(creature.Name))
            {
                errors.Add(new ContentError("creature", creature.Key, "Name is missing."));
            }

            // It names an Unreal folder and asset names, so nothing that could not be one.
            if (string.IsNullOrEmpty(creature.Asset) || !creature.Asset.All(char.IsAsciiLetterOrDigit))
            {
                errors.Add(new ContentError(
                    "creature", creature.Key, $"Asset '{creature.Asset}' must be letters and digits only."));
            }

            if (!Enum.IsDefined(creature.Temper))
            {
                errors.Add(new ContentError("creature", creature.Key, $"Unknown temper {(int)creature.Temper}."));
            }

            if (creature.Health <= 0)
            {
                errors.Add(new ContentError("creature", creature.Key, "Health must be positive."));
            }

            if (creature.WalkMetresPerSecond <= 0.0 || creature.RunMetresPerSecond < creature.WalkMetresPerSecond)
            {
                errors.Add(new ContentError(
                    "creature", creature.Key, "Walking must be positive, and running at least as fast."));
            }

            if (creature.NoticeMetres <= 0.0)
            {
                errors.Add(new ContentError("creature", creature.Key, "Notice distance must be positive."));
            }

            if (creature.ChaseMetres < 0.0)
            {
                errors.Add(new ContentError("creature", creature.Key, "Chase distance cannot be negative."));
            }

            if (creature.RespawnSeconds <= 0)
            {
                errors.Add(new ContentError("creature", creature.Key, "Respawn seconds must be positive."));
            }

            if (creature.KillXp < 0)
            {
                errors.Add(new ContentError("creature", creature.Key, "Kill XP cannot be negative."));
            }

            if (creature.Attack is not { } attack)
            {
                errors.Add(new ContentError("creature", creature.Key, "It needs an attack."));
            }
            else if (string.IsNullOrEmpty(attack.Clip) || !attack.Clip.All(char.IsAsciiLetterOrDigit)
                || attack.Damage <= 0 || attack.EverySeconds <= 0.0)
            {
                errors.Add(new ContentError(
                    "creature", creature.Key,
                    "Its attack needs a clip of letters and digits, damage above 0 and seconds between above 0."));
            }
        }

        foreach (CreatureZoneContent zone in pack.CreatureZones)
        {
            if (!bodyKeys.Contains(zone.Body))
            {
                errors.Add(new ContentError("creature zone", zone.Key, $"Unknown body '{zone.Body}'."));
            }

            CreatureContent? creature = pack.Creatures.FirstOrDefault(c => c.Key == zone.Creature);

            if (!creatureKeys.Contains(zone.Creature) || creature is null)
            {
                errors.Add(new ContentError("creature zone", zone.Key, $"Unknown creature '{zone.Creature}'."));
            }

            if (zone.Count is < 1 or > 20)
            {
                errors.Add(new ContentError("creature zone", zone.Key, $"Count {zone.Count} is outside 1 to 20."));
            }

            if (zone.RadiusMetres <= 0.0)
            {
                errors.Add(new ContentError("creature zone", zone.Key, "Radius must be positive."));
            }

            if (zone.Direction is not { Length: 3 }
                || (zone.Direction[0] == 0.0 && zone.Direction[1] == 0.0 && zone.Direction[2] == 0.0))
            {
                errors.Add(new ContentError(
                    "creature zone", zone.Key, "Direction must be three non-zero components."));

                continue;
            }

            if (creature is { Temper: CreatureTemper.Hostile })
            {
                ValidateHostileZoneIsClearOfStations(zone, creature, pack, errors);
            }
        }
    }

    /// <summary>
    /// Nothing hostile inside a settlement's walls (docs/worlds/capital.md): no hostile zone may reach a station's
    /// ground, counting as far as its creatures will chase.
    /// </summary>
    /// <remarks>
    /// A rule rather than a promise, because the leash is what stops a fight being dragged into the city, and the
    /// leash is the zone plus its chase. A station's ground is its pad, levelled and blended, or failing a pad its
    /// docking range.
    /// </remarks>
    private static void ValidateHostileZoneIsClearOfStations(
        CreatureZoneContent zone, CreatureContent creature, ContentPack pack, List<ContentError> errors)
    {
        double reachKm = (zone.RadiusMetres + creature.ChaseMetres) / 1000.0;

        foreach (StationContent station in pack.Stations.Where(s => s.Body == zone.Body && s.Direction is { Length: 3 }))
        {
            double groundKm = station.Pad is { } pad ? pad.FlatRadiusKm + pad.BlendKm : station.DockingRangeKm;
            double apartKm = CreatureGround.GroundKilometres(zone.Direction, station.Direction!);

            if (apartKm <= reachKm + groundKm)
            {
                errors.Add(new ContentError(
                    "creature zone",
                    zone.Key,
                    $"Hostile, and reaches {station.Key}: {apartKm * 1000.0:0} m from it, where its zone and chase "
                    + $"({reachKm * 1000.0:0} m) and the station's ground ({groundKm * 1000.0:0} m) need "
                    + $"{(reachKm + groundKm) * 1000.0:0} m."));
            }
        }
    }

    private static void ValidateResourceNodes(
        ContentPack pack,
        HashSet<string> bodyKeys,
        HashSet<string> itemKeys,
        HashSet<string> skillKeys,
        List<ContentError> errors)
    {
        foreach (ResourceNodeContent node in pack.ResourceNodes)
        {
            if (!bodyKeys.Contains(node.Body))
            {
                errors.Add(new ContentError("node", node.Key, $"Unknown body '{node.Body}'."));
            }

            if (!itemKeys.Contains(node.Item))
            {
                errors.Add(new ContentError("node", node.Key, $"Unknown item '{node.Item}'."));
            }

            if (!skillKeys.Contains(node.Skill))
            {
                errors.Add(new ContentError("node", node.Key, $"Unknown skill '{node.Skill}'."));
            }

            // A zero direction has no point on the sphere to correspond to, and normalising it
            // later would produce a NaN that ends up as a deposit at no position at all.
            if (node.Direction is not { Length: 3 }
                || (node.Direction[0] == 0.0 && node.Direction[1] == 0.0 && node.Direction[2] == 0.0))
            {
                errors.Add(new ContentError(
                    "node", node.Key, "Direction must be three non-zero components."));
            }

            if (node.QuantityMax <= 0)
            {
                errors.Add(new ContentError("node", node.Key, "Quantity must be positive."));
            }

            if (node.RespawnSeconds <= 0)
            {
                // Zero would make the deposit infinite, which removes the throttle the whole
                // material faucet depends on (economy-design §5b).
                errors.Add(new ContentError("node", node.Key, "Respawn seconds must be positive."));
            }

            if (node.RequiredLevel is < SkillCurve.MinLevel or > SkillCurve.MaxLevel)
            {
                errors.Add(new ContentError(
                    "node", node.Key, $"Required level {node.RequiredLevel} is outside the curve."));
            }
        }

        ValidatePlanetLockedMaterials(pack, errors);
    }

    /// <summary>
    /// A planet-locked material must occur on exactly one body (ADR-0008).
    /// </summary>
    /// <remarks>
    /// Both halves matter and they fail differently. A material on two planets is no longer
    /// locked, so hauling it stops being a trade and the faction line stops having anything to
    /// be a line between — and nothing about the world looks wrong while that is true. A
    /// material on no planet is worse in a quieter way: it is an input to a recipe that nobody
    /// can ever satisfy, which reads to a player as a broken game rather than as missing
    /// content.
    /// </remarks>
    /// <summary>
    /// A station must be placed the way its location allows, or not placed at all.
    /// </summary>
    /// <remarks>
    /// Being unplaced is legitimate — a station may be authored before anyone decides where it
    /// stands, and nothing can dock at one without a position. Being placed <em>both</em> ways is
    /// not: two answers to "where is it" mean whichever the code happens to read wins, and the
    /// other is a lie nobody notices until docking works from the wrong place.
    ///
    /// A body-relative direction on a station that orbits nothing has no centre to be relative to,
    /// and a system position on a station attached to a body would drift the moment the body did.
    /// </remarks>
    /// <summary>
    /// Catches two bodies authored at the same point in the same system.
    /// </summary>
    /// <remarks>
    /// <para>
    /// The copy-paste mistake, and the only overlap rule that can honestly be checked here. A real
    /// "do these planets intersect" test would need the radius they are <em>drawn</em> at, which is
    /// a compiled-in client constant and deliberately unrelated to <c>RadiusKm</c> — checking
    /// against the authored 1:10 radii would reject every position in the shipped pack, because
    /// Terra and the Capital are authored 637 and 700 km wide and placed 190 km apart.
    /// </para>
    /// <para>
    /// So this checks the thing that is unambiguously wrong at any scale: two worlds in one place.
    /// </para>
    /// </remarks>
    private static void ValidateBodiesAreNotStacked(ContentPack pack, List<ContentError> errors)
    {
        BodyContent[] placed = pack.Bodies
            .Where(b => b.SystemPosition is { Length: 3 })
            .ToArray();

        for (int i = 0; i < placed.Length; i++)
        {
            for (int j = i + 1; j < placed.Length; j++)
            {
                if (placed[i].System != placed[j].System)
                {
                    continue;
                }

                double[] a = placed[i].SystemPosition!;
                double[] b = placed[j].SystemPosition!;

                if (a[0] == b[0] && a[1] == b[1] && a[2] == b[2])
                {
                    errors.Add(new ContentError(
                        "body",
                        placed[j].Key,
                        $"Shares a system position with '{placed[i].Key}'."));
                }
            }
        }
    }

    private static void ValidateStationPosition(StationContent station, List<ContentError> errors)
    {
        bool hasDirection = station.Direction is not null;
        bool hasSystemPosition = station.SystemPosition is not null;

        if (hasDirection && hasSystemPosition)
        {
            errors.Add(new ContentError(
                "station",
                station.Key,
                "Placed by both a direction and a system position; it can only be in one place."));
        }

        if (hasDirection)
        {
            if (station.Body is null)
            {
                errors.Add(new ContentError(
                    "station",
                    station.Key,
                    "Placed by direction, but orbits no body for the direction to be from."));
            }

            // A zero direction names no point on the sphere, and normalising it later produces a
            // NaN — a station at no position rather than a visible mistake.
            if (station.Direction is not { Length: 3 }
                || (station.Direction[0] == 0.0
                    && station.Direction[1] == 0.0
                    && station.Direction[2] == 0.0))
            {
                errors.Add(new ContentError(
                    "station", station.Key, "Direction must be three non-zero components."));
            }
        }

        if (hasSystemPosition)
        {
            if (station.Body is not null)
            {
                errors.Add(new ContentError(
                    "station",
                    station.Key,
                    "Placed by system position, but attached to a body it would drift away from."));
            }

            if (station.SystemPosition is not { Length: 3 })
            {
                errors.Add(new ContentError(
                    "station", station.Key, "System position must be three components."));
            }
        }

        if (station.DockingRangeKm <= 0.0)
        {
            // Zero range makes a station impossible to dock at, which reads to a player as a
            // broken station rather than as unfinished content.
            errors.Add(new ContentError(
                "station", station.Key, "Docking range must be positive."));
        }
    }

    /// <summary>
    /// A levelled pad needs ground to level and a height the terrain can actually stand at.
    /// </summary>
    /// <remarks>
    /// The height function clamps to the body's relief, so a pad authored above it would be drawn
    /// lower than it says with nothing anywhere looking wrong; refused here instead, naming both.
    /// </remarks>
    private static void ValidateStationPad(StationContent station, ContentPack pack, List<ContentError> errors)
    {
        if (station.Pad is not { } pad)
        {
            return;
        }

        if (station.Body is null || station.Direction is null)
        {
            errors.Add(new ContentError(
                "station", station.Key, "Levels ground, but stands on no body for there to be ground."));

            return;
        }

        if (pad.FlatRadiusKm <= 0.0)
        {
            errors.Add(new ContentError("station", station.Key, "Pad flat radius must be positive."));
        }

        if (pad.BlendKm < 0.0)
        {
            errors.Add(new ContentError("station", station.Key, "Pad blend cannot be negative."));
        }

        BodyContent? body = pack.Bodies.FirstOrDefault(b => b.Key == station.Body);

        double relief = body?.Terrain?.MaxElevationKm ?? double.PositiveInfinity;

        if (pad.ElevationKm < 0.0 || pad.ElevationKm > relief)
        {
            errors.Add(new ContentError(
                "station",
                station.Key,
                $"Pad elevation {pad.ElevationKm} km is outside what '{station.Body}' can stand at "
                + $"(0 to {relief} km)."));
        }
    }

    private static void ValidatePlanetLockedMaterials(ContentPack pack, List<ContentError> errors)
    {
        foreach (ItemContent item in pack.Items.Where(i => i.PlanetLocked))
        {
            string[] bodies = pack.ResourceNodes
                .Where(n => n.Item == item.Key)
                .Select(n => n.Body)
                .Distinct()
                .Order(StringComparer.Ordinal)
                .ToArray();

            if (bodies.Length == 0)
            {
                errors.Add(new ContentError(
                    "item",
                    item.Key,
                    "Planet-locked, but no deposit anywhere produces it."));
            }
            else if (bodies.Length > 1)
            {
                errors.Add(new ContentError(
                    "item",
                    item.Key,
                    $"Planet-locked, but occurs on {bodies.Length} bodies: "
                        + $"{string.Join(", ", bodies)}."));
            }
        }
    }

    private static void ValidateItems(ContentPack pack, List<ContentError> errors)
    {
        foreach (ItemContent item in pack.Items)
        {
            if (item.VolumeM3 <= 0)
            {
                errors.Add(new ContentError(
                    "item", item.Key, $"Volume must be positive, got {item.VolumeM3}."));
            }

            ValidateItemStyle(item, pack, errors);
            ValidateEquipsAs(item, errors);
            ValidateWeapon(item, pack, errors);

            if (item.FactionBuyPrice is not { } price)
            {
                continue;
            }

            if (price <= 0)
            {
                // A zero or negative standing bid is not a cheap floor, it is a broken one: the
                // player hands over material and receives nothing, which reads as theft.
                errors.Add(new ContentError(
                    "item", item.Key, $"Faction buy price must be positive, got {price}."));
            }

            if (item.Category != ItemCategory.Raw)
            {
                // Raw material only, enforced here rather than trusted to whoever authors the file.
                // A standing bid on a manufactured good puts a price floor under exactly the things
                // players are meant to compete on, and nobody would notice until the market for that
                // item quietly stopped forming.
                errors.Add(new ContentError(
                    "item",
                    item.Key,
                    $"Only Raw items may have a faction buy price; this is {item.Category}."));
            }
        }
    }

    /// <summary>
    /// A raw material's style is its world's, and only a raw material authors one (task 187).
    /// </summary>
    /// <remarks>
    /// <para>
    /// <strong>Only raw materials.</strong> A crafted good's style is decided when it is made, by what
    /// went into it; one authored on the item would be a second answer nothing reads.
    /// </para>
    /// <para>
    /// <strong>Held to the planet, both ways.</strong> A styled material must be locked to the home
    /// world its style names, or Terran plate could be refined from something found on Grimhold. And
    /// a material locked to a homeworld must carry that world's style, or a fifth world's ore
    /// authored without one would make Common goods with nothing looking wrong.
    /// </para>
    /// </remarks>
    private static void ValidateItemStyle(ItemContent item, ContentPack pack, List<ContentError> errors)
    {
        if (item.Category != ItemCategory.Raw)
        {
            if (item.Style != ItemStyle.Common)
            {
                errors.Add(new ContentError(
                    "item",
                    item.Key,
                    $"Only Raw items author a style; a {item.Category}'s comes from what it is made of."));
            }

            return;
        }

        string[] bodies = pack.ResourceNodes
            .Where(n => n.Item == item.Key)
            .Select(n => n.Body)
            .Distinct()
            .ToArray();

        // The planet-lock rule reports a locked material on several bodies or none; there is no one
        // world to compare against until that is fixed.
        ItemStyle? world = item.PlanetLocked && bodies.Length == 1
            ? ItemStyles.ForBody(bodies[0])
            : null;

        if (item.Style != ItemStyle.Common && !item.PlanetLocked)
        {
            errors.Add(new ContentError(
                "item",
                item.Key,
                $"Styled {item.Style}, but not planet-locked; a style belongs to one world's material."));
        }
        else if (world is { } expected && expected != item.Style)
        {
            errors.Add(new ContentError(
                "item",
                item.Key,
                expected == ItemStyle.Common
                    ? $"Styled {item.Style}, but found only on '{bodies[0]}', which is nobody's homeworld."
                    : $"Found only on '{bodies[0]}', so its style must be {expected}, not {item.Style}."));
        }
    }

    /// <summary>
    /// Everything worn says where, and nothing else claims a slot (task 193).
    /// </summary>
    /// <remarks>
    /// A tool must be equipped to work (Joe, 16 October), so a tool authored without a slot could never be used
    /// for anything; and a weapon claiming to be a helmet would be equipped somewhere it makes no sense.
    /// </remarks>
    /// <summary>
    /// A weapon says what it does and which skill it levels, and nothing else says either (task 194).
    /// </summary>
    /// <remarks>
    /// A weapon without numbers would equip and never fire; one naming a skill that is not a weapon's would
    /// fire and pay its XP to mining. Both are content mistakes that would otherwise show up as a fight in
    /// which nothing happens.
    /// </remarks>
    private static void ValidateWeapon(ItemContent item, ContentPack pack, List<ContentError> errors)
    {
        if (item.Weapon is not { } weapon)
        {
            if (item.Category == ItemCategory.Weapon)
            {
                errors.Add(new ContentError("item", item.Key, "A weapon must say what it does (weapon)."));
            }

            return;
        }

        if (item.Category != ItemCategory.Weapon)
        {
            errors.Add(new ContentError("item", item.Key, $"Only a weapon fires; this is a {item.Category}."));
        }

        SkillContent? skill = pack.Skills.FirstOrDefault(s => s.Key == weapon.Skill);

        if (skill?.Weapon is null)
        {
            errors.Add(new ContentError(
                "item", item.Key, $"Its weapon skill '{weapon.Skill}' is not a weapon's skill."));
        }

        if (weapon.Damage <= 0 || weapon.CooldownMs <= 0 || weapon.RangeMetres <= 0)
        {
            errors.Add(new ContentError(
                "item", item.Key, "A weapon's damage, cooldown and range must all be positive."));
        }

        if (weapon.Heat is { } heat)
        {
            if (heat.PerShot <= 0 || heat.PerShot > MaxHeat || heat.DrainPerSecond <= 0 || heat.DrainDelayMs < 0
                || heat.OverheatMs <= 0)
            {
                errors.Add(new ContentError("item", item.Key,
                    $"A weapon's heat must add between 1 and {MaxHeat} a shot, drain, and lock for a while when full."));
            }

            // Below the top, or the lock would end overheated and never fire again.
            if (heat.RestartAt < 0 || heat.RestartAt >= MaxHeat)
            {
                errors.Add(new ContentError("item", item.Key,
                    $"A weapon's heat must restart between 0 and {MaxHeat - 1}, not {heat.RestartAt}."));
            }
        }

        if (weapon.Heavy is { } heavy)
        {
            if (heavy.ChargeMs <= 0 || heavy.DamagePercent <= 0 || heavy.Pierces < 0 || heavy.Heat < 0
                || heavy.Heat > MaxHeat)
            {
                errors.Add(new ContentError("item", item.Key,
                    "A heavy attack must take time to charge, do damage, and pierce and heat by sensible amounts."));
            }

            // Heat on a heavy attack with no heat to add it to is a number nothing reads.
            if (heavy.Heat > 0 && weapon.Heat is null)
            {
                errors.Add(new ContentError("item", item.Key, "A heavy attack adds heat, but the weapon has none."));
            }
        }
    }

    /// <summary>Where a weapon overheats (task 232): heat is out of a hundred for every weapon that has it.</summary>
    public const int MaxHeat = 100;

    /// <summary>
    /// A weapon skill is on foot and Combat, or on a ship and Pilot, and earns something for damage; and where
    /// there are weapons there is constitution, which earns a third of what they do (ADR-0017).
    /// </summary>
    private static void ValidateWeaponSkills(ContentPack pack, List<ContentError> errors)
    {
        bool anyWeapon = false;

        foreach (SkillContent skill in pack.Skills)
        {
            if (skill.Weapon is not { } weapon)
            {
                continue;
            }

            anyWeapon = true;

            SkillCategory expected = weapon.Mount == WeaponMount.Ship ? SkillCategory.Pilot : SkillCategory.Combat;

            if (skill.Category != expected)
            {
                errors.Add(new ContentError(
                    "skill", skill.Key, $"A {weapon.Mount} weapon's skill is {expected}, not {skill.Category}."));
            }

            if (weapon.XpPerHundredDamage <= 0)
            {
                errors.Add(new ContentError(
                    "skill", skill.Key, "A weapon skill must earn something for damage (xpPerHundredDamage)."));
            }
        }

        if (anyWeapon && pack.Skills.All(s => s.Key != CombatXp.ConstitutionSkillKey))
        {
            errors.Add(new ContentError(
                "skill", CombatXp.ConstitutionSkillKey, "Weapons exist, so constitution must: it earns a third of their XP."));
        }
    }

    /// <summary>
    /// A weapon's trees are what ADR-0015 says they are: two, under a weapon's skill, each with a capstone that can be
    /// reached, every upgrade on an active beside it, and more nodes than there are points.
    /// </summary>
    private static void ValidateWeaponTrees(ContentPack pack, List<ContentError> errors)
    {
        CollectKeys(pack.WeaponTrees.Select(t => t.Skill), "weapon tree", errors);

        foreach (WeaponTreesContent weapon in pack.WeaponTrees)
        {
            void Wrong(string message) => errors.Add(new ContentError("weapon tree", weapon.Skill, message));

            if (pack.Skills.FirstOrDefault(s => s.Key == weapon.Skill)?.Weapon is null)
            {
                Wrong("Its skill is not a weapon's, so nothing would ever earn its points.");
            }

            if (weapon.Trees.Count != 2 || weapon.Trees[0].Key == weapon.Trees[1].Key)
            {
                Wrong("A weapon has two different trees (ADR-0015).");
            }

            WeaponNode[] nodes = [.. weapon.Nodes()];
            CollectKeys(nodes.Select(n => n.Key), $"weapon tree {weapon.Skill}", errors);

            if (nodes.Length <= WeaponTree.PointCount)
            {
                Wrong($"{nodes.Length} nodes for {WeaponTree.PointCount} points: both trees could be filled, so no two builds would differ.");
            }

            foreach (WeaponTreeContent tree in weapon.Trees)
            {
                int capstones = tree.Nodes.Count(n => n.Kind == WeaponNodeKind.Capstone);

                if (capstones != 1 || tree.Nodes.Count - capstones < WeaponBuilds.PointsBeforeCapstone)
                {
                    Wrong($"{tree.Key} needs one capstone and at least {WeaponBuilds.PointsBeforeCapstone} nodes before it.");
                }

                if (string.IsNullOrWhiteSpace(tree.Name) || string.IsNullOrWhiteSpace(tree.Theme))
                {
                    Wrong($"{tree.Key} needs a name and a theme.");
                }

                foreach (WeaponNodeContent node in tree.Nodes)
                {
                    if (string.IsNullOrWhiteSpace(node.Name) || string.IsNullOrWhiteSpace(node.Effect))
                    {
                        Wrong($"{node.Key} needs a name and what it does.");
                    }

                    bool onAnActive = tree.Nodes.Any(n => n.Key == node.Upgrades && n.Kind == WeaponNodeKind.Active);

                    if (node.Kind == WeaponNodeKind.Upgrade ? !onAnActive : node.Upgrades is not null)
                    {
                        Wrong($"{node.Key}: an upgrade, and only an upgrade, names an active in its own tree.");
                    }

                    if (node.Kind == WeaponNodeKind.Active ? node.CooldownSeconds is not > 0 : node.CooldownSeconds is not null)
                    {
                        Wrong($"{node.Key}: an active, and only an active, has a cooldown.");
                    }
                }
            }
        }
    }

    /// <summary>
    /// The stamina skill, and only it, says what spending the pool is worth, and it is worth something (ADR-0017).
    /// </summary>
    private static void ValidatePoolSkill(ContentPack pack, List<ContentError> errors)
    {
        foreach (SkillContent skill in pack.Skills)
        {
            bool isStamina = skill.Key == StaminaPool.SkillKey;

            if (skill.Pool is not { } pool)
            {
                if (isStamina)
                {
                    errors.Add(new ContentError(
                        "skill", skill.Key, "Stamina must say what spending it is worth (pool.xpPerHundredSpent)."));
                }

                continue;
            }

            if (!isStamina)
            {
                errors.Add(new ContentError(
                    "skill", skill.Key, $"Only {StaminaPool.SkillKey} sizes the stamina pool; this has a pool block."));
            }

            if (skill.Category != SkillCategory.Combat)
            {
                errors.Add(new ContentError(
                    "skill", skill.Key, $"The stamina pool's skill is Combat, not {skill.Category}."));
            }

            if (pool.XpPerHundredSpent <= 0)
            {
                errors.Add(new ContentError(
                    "skill", skill.Key, "Spending stamina must earn something (pool.xpPerHundredSpent)."));
            }
        }
    }

    private static void ValidateEquipsAs(ItemContent item, List<ContentError> errors)
    {
        if (item.EquipsAs is not { } kind)
        {
            if (Equipment.IsEquippable(item.Category))
            {
                errors.Add(new ContentError(
                    "item", item.Key, $"A {item.Category} must say what slot it equips as (equipsAs)."));
            }

            return;
        }

        if (!Equipment.CategoryMayBe(item.Category, kind))
        {
            errors.Add(new ContentError(
                "item", item.Key, $"A {item.Category} cannot equip as {kind}."));
        }
    }

    /// <summary>
    /// A recipe's main input must be one of its inputs, and cannot be left out by accident.
    /// </summary>
    /// <remarks>
    /// <para>
    /// The accident is the expensive case. A recipe with one input that can carry a style and no main
    /// input makes Common goods from Terran materials, which looks like nothing at all until somebody
    /// wonders why their plate has no tag. With two or more, leaving it out is a decision — the alloy
    /// frame takes four worlds' ore and belongs to none of them — so it is the author's to make.
    /// </para>
    /// <para>
    /// "Can carry a style": a styled raw material, or anything crafted, since crafted goods take a
    /// style when they are made.
    /// </para>
    /// </remarks>
    private static void ValidateMainInput(
        RecipeContent recipe, Dictionary<string, ItemContent> items, List<ContentError> errors)
    {
        if (recipe.MainInput is string main)
        {
            if (!recipe.Inputs.Any(i => string.Equals(i.Item, main, StringComparison.Ordinal)))
            {
                errors.Add(new ContentError(
                    "recipe", recipe.Key, $"Main input '{main}' is not one of its inputs."));
            }

            return;
        }

        string[] styled = [.. recipe.Inputs
            .Where(i => items.TryGetValue(i.Item, out ItemContent? item)
                && (item.Category != ItemCategory.Raw || item.Style != ItemStyle.Common))
            .Select(i => i.Item)];

        if (styled.Length == 1)
        {
            errors.Add(new ContentError(
                "recipe",
                recipe.Key,
                $"'{styled[0]}' is its only input that carries a style, but it is not named as the "
                + "main input; everything it makes would be Common."));
        }
    }

    private static void ValidateRecipes(
        ContentPack pack,
        HashSet<string> skillKeys,
        HashSet<string> itemKeys,
        HashSet<string> toolKeys,
        List<ContentError> errors)
    {
        // First of each key: a duplicate is reported by CollectKeys, and must not throw here.
        var items = new Dictionary<string, ItemContent>(StringComparer.Ordinal);

        foreach (ItemContent item in pack.Items)
        {
            items.TryAdd(item.Key, item);
        }

        foreach (RecipeContent recipe in pack.Recipes)
        {
            ValidateMainInput(recipe, items, errors);

            if (!itemKeys.Contains(recipe.Output))
            {
                errors.Add(new ContentError(
                    "recipe", recipe.Key, $"Unknown output item '{recipe.Output}'."));
            }

            if (!skillKeys.Contains(recipe.Skill))
            {
                errors.Add(new ContentError(
                    "recipe", recipe.Key, $"Unknown skill '{recipe.Skill}'."));
            }

            if (recipe.OutputQuantity <= 0)
            {
                errors.Add(new ContentError(
                    "recipe", recipe.Key, $"Output quantity must be positive, got {recipe.OutputQuantity}."));
            }

            if (recipe.RequiredLevel is < SkillCurve.MinLevel or > SkillCurve.MaxLevel)
            {
                errors.Add(new ContentError(
                    "recipe",
                    recipe.Key,
                    $"Required level must be {SkillCurve.MinLevel}-{SkillCurve.MaxLevel}, got {recipe.RequiredLevel}."));
            }

            if (recipe.JobSeconds <= 0)
            {
                errors.Add(new ContentError(
                    "recipe", recipe.Key, $"Job duration must be positive, got {recipe.JobSeconds}."));
            }

            if (recipe.XpPerRun < 0)
            {
                errors.Add(new ContentError(
                    "recipe", recipe.Key, $"XP per run cannot be negative, got {recipe.XpPerRun}."));
            }

            if (recipe.RequiredTool is string tool)
            {
                if (!itemKeys.Contains(tool))
                {
                    errors.Add(new ContentError(
                        "recipe", recipe.Key, $"Unknown required tool '{tool}'."));
                }
                else if (!toolKeys.Contains(tool))
                {
                    // A gate on a non-tool would never be satisfiable, because the tool check
                    // looks for a tracked instance and stackable items have none.
                    errors.Add(new ContentError(
                        "recipe", recipe.Key, $"Required tool '{tool}' is not a tool-category item."));
                }
            }

            if (recipe.Inputs.Count == 0)
            {
                // A recipe with no inputs turns time into material from nothing, which is a
                // faucet outside the one place material is supposed to enter the economy.
                errors.Add(new ContentError(
                    "recipe", recipe.Key, "Recipe has no inputs, which would create material from nothing."));
            }

            var seenInputs = new HashSet<string>(StringComparer.Ordinal);

            foreach (RecipeInputContent input in recipe.Inputs)
            {
                if (!itemKeys.Contains(input.Item))
                {
                    errors.Add(new ContentError(
                        "recipe", recipe.Key, $"Unknown input item '{input.Item}'."));
                }

                if (input.Quantity <= 0)
                {
                    errors.Add(new ContentError(
                        "recipe", recipe.Key, $"Input '{input.Item}' quantity must be positive."));
                }

                if (!seenInputs.Add(input.Item))
                {
                    // The database keys inputs by (recipe, item), so a duplicate would silently
                    // drop one row rather than summing them.
                    errors.Add(new ContentError(
                        "recipe", recipe.Key, $"Input '{input.Item}' is listed more than once."));
                }

                if (string.Equals(input.Item, recipe.Output, StringComparison.Ordinal))
                {
                    errors.Add(new ContentError(
                        "recipe",
                        recipe.Key,
                        $"'{input.Item}' is both an input and the output, which is a conversion loop."));
                }
            }
        }
    }

    private static void ValidateQuests(
        ContentPack pack,
        HashSet<string> skillKeys,
        HashSet<string> questKeys,
        List<ContentError> errors)
    {
        foreach (QuestContent quest in pack.Quests)
        {
            if (quest.Prerequisite is string prerequisite && !questKeys.Contains(prerequisite))
            {
                errors.Add(new ContentError(
                    "quest", quest.Key, $"Unknown prerequisite '{prerequisite}'."));
            }

            if (quest.RewardSkill is string skill && !skillKeys.Contains(skill))
            {
                errors.Add(new ContentError("quest", quest.Key, $"Unknown reward skill '{skill}'."));
            }

            if (quest.RewardXp > 0 && quest.RewardSkill is null)
            {
                errors.Add(new ContentError(
                    "quest", quest.Key, "Awards XP but names no skill to award it to."));
            }

            if (quest.RewardCredits < 0)
            {
                errors.Add(new ContentError("quest", quest.Key, "Reward credits cannot be negative."));
            }

            // Only repeatable quests have a cooldown, and every repeatable quest needs one — a
            // repeatable with no cooldown is an unbounded faucet no matter what the daily cap says.
            bool repeatable = quest.Kind == QuestKind.Sidequest;

            if (repeatable && quest.CooldownSeconds is null)
            {
                errors.Add(new ContentError(
                    "quest", quest.Key, "Sidequests must define a cooldown."));
            }

            if (!repeatable && quest.CooldownSeconds is not null)
            {
                errors.Add(new ContentError(
                    "quest", quest.Key, $"{quest.Kind} quests are one-shot and cannot have a cooldown."));
            }

            if (quest.CooldownSeconds is int cooldown && cooldown <= 0)
            {
                errors.Add(new ContentError("quest", quest.Key, "Cooldown must be positive."));
            }

            ValidateQuestSteps(quest, pack, errors);
        }
    }

    private static void ValidateQuestSteps(QuestContent quest, ContentPack pack, List<ContentError> errors)
    {
        if (quest.Steps.Count == 0)
        {
            errors.Add(new ContentError("quest", quest.Key, "Quest has no steps."));
            return;
        }

        // Ordinals must run 1..n with no gaps: the engine advances by incrementing, so a gap
        // would leave a quest permanently stuck on a step that does not exist.
        var ordinals = quest.Steps.Select(s => s.Ordinal).OrderBy(o => o).ToList();

        for (int i = 0; i < ordinals.Count; i++)
        {
            if (ordinals[i] != i + 1)
            {
                errors.Add(new ContentError(
                    "quest",
                    quest.Key,
                    $"Step ordinals must run 1..{ordinals.Count} with no gaps or duplicates, got "
                    + $"[{string.Join(", ", ordinals)}]."));

                break;
            }
        }

        foreach (QuestStepContent step in quest.Steps)
        {
            if (step.Quantity <= 0)
            {
                errors.Add(new ContentError(
                    "quest", quest.Key, $"Step {step.Ordinal} quantity must be positive."));
            }

            ValidateStepTarget(quest, step, pack, errors);

            if (string.IsNullOrWhiteSpace(step.Description))
            {
                errors.Add(new ContentError(
                    "quest", quest.Key, $"Step {step.Ordinal} has no description."));
            }

            // Nothing raises these yet (16 October): an objective with no event behind it is a quest that can never
            // be finished, which is what Dock was until docking began raising it. Allowed back when something
            // raises it.
            if (step.Objective is ObjectiveType.Travel or ObjectiveType.Talk)
            {
                errors.Add(new ContentError(
                    "quest",
                    quest.Key,
                    $"Step {step.Ordinal} is a {step.Objective} objective, and nothing raises one yet: it could never be finished."));
            }

            // Travel, dock, and talk are singular actions; asking for three of them would never
            // complete, since each event carries a quantity of one.
            bool singular = step.Objective
                is ObjectiveType.Travel or ObjectiveType.Dock or ObjectiveType.Talk;

            if (singular && step.Quantity != 1)
            {
                errors.Add(new ContentError(
                    "quest",
                    quest.Key,
                    $"Step {step.Ordinal} is a {step.Objective} objective, which must have quantity 1."));
            }
        }
    }

    /// <summary>
    /// Checks a step names exactly one target, and that a family it names can be satisfied.
    /// </summary>
    /// <remarks>
    /// <para>
    /// <strong>A target or a family, never both and never neither (task 186).</strong> Both would mean
    /// whichever the engine happens to read wins, the same reason a station may not carry a
    /// direction and a system position at once.
    /// </para>
    /// <para>
    /// A family must have members, or the step is waiting for an item that does not exist. A gather
    /// step's family must have a member some deposit yields, or it is waiting for one nobody can
    /// pick up. Both read as a quest that never advances and says nothing.
    /// </para>
    /// </remarks>
    private static void ValidateStepTarget(
        QuestContent quest, QuestStepContent step, ContentPack pack, List<ContentError> errors)
    {
        bool hasTarget = !string.IsNullOrWhiteSpace(step.Target);
        bool hasFamily = !string.IsNullOrWhiteSpace(step.TargetFamily);

        if (!hasTarget && !hasFamily)
        {
            errors.Add(new ContentError(
                "quest", quest.Key, $"Step {step.Ordinal} has no target."));

            return;
        }

        if (hasTarget && hasFamily)
        {
            errors.Add(new ContentError(
                "quest",
                quest.Key,
                $"Step {step.Ordinal} names both a target and a target family; it must name one."));

            return;
        }

        if (!hasFamily)
        {
            return;
        }

        string[] members = [.. pack.Items
            .Where(i => string.Equals(i.Family, step.TargetFamily, StringComparison.Ordinal))
            .Select(i => i.Key)];

        if (members.Length == 0)
        {
            errors.Add(new ContentError(
                "quest",
                quest.Key,
                $"Step {step.Ordinal} asks for family '{step.TargetFamily}', which no item belongs to."));

            return;
        }

        if (step.Objective == ObjectiveType.Gather
            && !pack.ResourceNodes.Any(n => members.Contains(n.Item)))
        {
            errors.Add(new ContentError(
                "quest",
                quest.Key,
                $"Step {step.Ordinal} asks to gather family '{step.TargetFamily}', and no deposit "
                + $"yields any of {string.Join(", ", members)}."));
        }
    }

    /// <summary>
    /// Rejects cycles in the recipe dependency graph.
    /// </summary>
    /// <remarks>
    /// If A can be made from B and B from A, players can convert back and forth indefinitely. That
    /// is a free-material loop, and economy-design invariant 4 exists to keep them out. Catching it
    /// in content is far cheaper than discovering it from a price chart six months in.
    /// </remarks>
    private static void ValidateRecipeGraphIsAcyclic(ContentPack pack, List<ContentError> errors)
    {
        // output item -> the items it is made from
        var dependencies = new Dictionary<string, HashSet<string>>(StringComparer.Ordinal);

        foreach (RecipeContent recipe in pack.Recipes)
        {
            if (!dependencies.TryGetValue(recipe.Output, out HashSet<string>? inputs))
            {
                inputs = new HashSet<string>(StringComparer.Ordinal);
                dependencies[recipe.Output] = inputs;
            }

            foreach (RecipeInputContent input in recipe.Inputs)
            {
                inputs.Add(input.Item);
            }
        }

        var visiting = new HashSet<string>(StringComparer.Ordinal);
        var settled = new HashSet<string>(StringComparer.Ordinal);
        var reported = new HashSet<string>(StringComparer.Ordinal);

        foreach (string item in dependencies.Keys)
        {
            Walk(item, []);
        }

        void Walk(string item, List<string> path)
        {
            if (settled.Contains(item))
            {
                return;
            }

            if (!visiting.Add(item))
            {
                int start = path.IndexOf(item);
                IEnumerable<string> cycle = start >= 0 ? path.Skip(start) : path;
                string description = string.Join(" -> ", cycle.Append(item));

                if (reported.Add(description))
                {
                    errors.Add(new ContentError(
                        "recipe", item, $"Recipe dependency cycle: {description}."));
                }

                return;
            }

            path.Add(item);

            if (dependencies.TryGetValue(item, out HashSet<string>? inputs))
            {
                foreach (string input in inputs)
                {
                    Walk(input, path);
                }
            }

            path.RemoveAt(path.Count - 1);
            visiting.Remove(item);
            settled.Add(item);
        }
    }

    /// <summary>
    /// Rejects cycles in quest prerequisites, which would make every quest in the loop unreachable.
    /// </summary>
    private static void ValidatePrerequisitesAreAcyclic(ContentPack pack, List<ContentError> errors)
    {
        var prerequisites = pack.Quests
            .Where(q => q.Prerequisite is not null)
            .ToDictionary(q => q.Key, q => q.Prerequisite!, StringComparer.Ordinal);

        foreach (string questKey in prerequisites.Keys)
        {
            var seen = new HashSet<string>(StringComparer.Ordinal) { questKey };
            string current = questKey;

            while (prerequisites.TryGetValue(current, out string? next))
            {
                if (!seen.Add(next))
                {
                    errors.Add(new ContentError(
                        "quest", questKey, $"Prerequisite cycle involving '{next}'."));

                    break;
                }

                current = next;
            }
        }
    }
}
