using Microsoft.EntityFrameworkCore;
using SpaceMMO.Data;
using SpaceMMO.Domain.Characters;

namespace SpaceMMO.Api.Endpoints;

/// <param name="LowColour">
/// What this body's ground looks like, or null throughout when nobody has painted it. Sent with the
/// body because a planet's look is content, the same as its radius — see BodyAppearanceContent.
/// </param>
/// <param name="SystemX">
/// Where the body sits in its system, in kilometres, or null for one nobody has placed. The client
/// draws a planet for each body that has a position and nothing for the rest, which is why four
/// stations had nowhere to stand before this was sent (task 157).
/// </param>
/// <param name="TerrainPads">
/// The ground this body's stations level under themselves (task 168). Sent with the body rather than
/// the stations because it is part of the terrain: the client shapes a planet from the bodies response
/// before anything is placed on it (task 129), and a pad arriving with the stations would put every
/// deposit and station near it on the unlevelled ground first.
/// </param>
/// <param name="StartX">
/// Where a new character of this body's race first stands, as a direction from its centre, or null
/// for a body that is nobody's home (task 145). Sent with the body because the game server stands the
/// character on the ground there with the height function, which needs the planet the body draws.
/// </param>
public sealed record BodyResponse(
    int Id,
    string Key,
    string Name,
    int StarSystemId,
    double RadiusKm,
    double? SystemX,
    double? SystemY,
    double? SystemZ,
    string? LowColour,
    string? HighColour,
    string? RockColour,
    double? HeightFrom,
    double? HeightTo,
    double? SlopeFrom,
    double? SlopeTo,
    long? TerrainSeed,
    double? MaxElevationKm,
    double? BaseFrequency,
    IReadOnlyList<TerrainPadResponse> TerrainPads,
    double? StartX,
    double? StartY,
    double? StartZ);

/// <summary>
/// One levelled patch of a body's ground, centred on the station that levels it.
/// </summary>
/// <remarks>
/// The station's direction, served again here so the client can shape the planet without waiting for
/// the stations response; it is the same column, so the two cannot disagree.
/// </remarks>
public sealed record TerrainPadResponse(
    string StationKey,
    double DirectionX,
    double DirectionY,
    double DirectionZ,
    double FlatRadiusKm,
    double BlendKm,
    double ElevationKm);

/// <param name="RequiredToolName">
/// Display name of the tool this deposit needs, or null for bare hands. Sent so a player can be
/// told what a rock demands before they swing at it: the refusal is correct but arrives after the
/// fact, and "you need a Crude Mining Laser" is worth knowing while there is still time to go and
/// craft one.
/// </param>
public sealed record ResourceNodeResponse(
    long Id,
    string Key,
    int BodyId,
    string ItemKey,
    string ItemName,
    string SkillKey,
    int RequiredLevel,
    int QuantityMax,
    double DirectionX,
    double DirectionY,
    double DirectionZ,
    string? RequiredToolKey = null,
    string? RequiredToolName = null);

/// <summary>
/// A station, and whichever way it is placed.
/// </summary>
/// <remarks>
/// Both position forms are on one record with nulls rather than split into two shapes, because a
/// client asking "where can I dock" wants one list. Exactly one of the pair is ever set — the
/// content validator refuses both, and refuses a direction without a body for it to be from.
/// </remarks>
public sealed record StationResponse(
    int Id,
    string Key,
    string Name,
    int StarSystemId,
    int? BodyId,
    string Kind,
    double? DirectionX,
    double? DirectionY,
    double? DirectionZ,
    double? SystemX,
    double? SystemY,
    double? SystemZ,
    double DockingRangeKm);

/// <summary>
/// A playable race, with the names a creation screen shows for it (task 110).
/// </summary>
/// <param name="HomeBodyKey">
/// The race's home world, by key, so a client can join it to <c>/world/bodies</c> for its palette.
/// </param>
/// <param name="HomeBodyName">
/// The home world's display name, or null if that body is not seeded.
/// </param>
public sealed record RaceResponse(
    Race Race,
    string Name,
    Faction Faction,
    string FactionName,
    string HomeBodyKey,
    string? HomeBodyName);

/// <summary>
/// The shape of the world: bodies, the deposits on them, and the stations you can dock at.
/// </summary>
/// <remarks>
/// <para>
/// Read-only and unauthenticated, like the market book. Where a planet is and where its ore is are
/// things every player is meant to know, and putting them behind a login would only mean everyone
/// scrapes them with one.
/// </para>
/// <para>
/// <strong>The client asks rather than deciding.</strong> A deposit's position could be generated
/// client-side from a seed, and that would even be cheaper — but then two clients could disagree
/// about where the ore is, and the server would have no opinion at all. Positions live in content,
/// the server serves them, and the client places what it is told.
/// </para>
/// </remarks>
/// <summary>A kind of creature, as content authors it (task 216).</summary>
/// <param name="Temper">Hostile, Neutral or Skittish, by name.</param>
/// <param name="AttackClip">
/// Its plain attack (task 218): the clip, what each blow takes off, and seconds from one to the next. What its kill pays
/// is not here: XP is the API's to pay, not the game server's to say.
/// </param>
public sealed record CreatureKindResponse(
    string Key,
    string Name,
    string Asset,
    string Temper,
    int Health,
    double WalkMetresPerSecond,
    double RunMetresPerSecond,
    double NoticeMetres,
    double ChaseMetres,
    int RespawnSeconds,
    string AttackClip,
    int AttackDamage,
    double AttackEverySeconds);

/// <summary>Where creatures of one kind live (task 216).</summary>
/// <param name="BodyKey">The body, by key: what a planet actor knows itself by.</param>
/// <param name="DirectionX">The zone's centre, a unit direction from the body's centre.</param>
public sealed record CreatureZoneResponse(
    string Key,
    string BodyKey,
    string CreatureKey,
    int Count,
    double RadiusMetres,
    double DirectionX,
    double DirectionY,
    double DirectionZ);

/// <summary>Every kind of creature and every zone, in one answer, for the game server to spawn from.</summary>
/// <remarks>
/// No database ids: everything is referred to by key, so the same content gives the same answer on every database,
/// which is what lets the client's protocol test read one captured answer and keep it.
/// </remarks>
public sealed record CreaturesResponse(
    IReadOnlyList<CreatureKindResponse> Creatures,
    IReadOnlyList<CreatureZoneResponse> Zones);

public static class WorldEndpoints
{
    public static void MapWorldEndpoints(this IEndpointRouteBuilder routes)
    {
        RouteGroupBuilder group = routes.MapGroup("/world").WithTags("World");

        group.MapGet("/bodies", BodiesAsync);
        group.MapGet("/nodes", NodesAsync);
        group.MapGet("/stations", StationsAsync);
        group.MapGet("/races", RacesAsync);
        group.MapGet("/creatures", CreaturesAsync);
    }

    /// <summary>
    /// Every playable race, with its faction and home world named.
    /// </summary>
    /// <remarks>
    /// Served rather than written into the client a second time: which faction a race belongs to and
    /// where it comes from are rules <see cref="Races"/> already owns, and the names are Joe's to
    /// change. A client with its own copy would show the old faction names after a rename and say
    /// nothing about it.
    /// </remarks>
    /// <summary>
    /// What lives where (task 216). Read without signing in, like the bodies and deposits: the game server spawns
    /// from it holding nobody's session, and where the wildlife is is no secret.
    /// </summary>
    private static async Task<IResult> CreaturesAsync(
        SpaceMmoDbContext database, CancellationToken cancellation)
    {
        List<CreatureKindResponse> creatures = (await database.CreatureKinds
            .OrderBy(k => k.Key)
            .ToListAsync(cancellation))
            .Select(k => new CreatureKindResponse(
                k.Key,
                k.Name,
                k.Asset,
                k.Temper.ToString(),
                k.Health,
                k.WalkMetresPerSecond,
                k.RunMetresPerSecond,
                k.NoticeMetres,
                k.ChaseMetres,
                k.RespawnSeconds,
                k.AttackClip,
                k.AttackDamage,
                k.AttackEverySeconds))
            .ToList();

        List<CreatureZoneResponse> zones = await database.CreatureZones
            .OrderBy(z => z.Key)
            .Select(z => new CreatureZoneResponse(
                z.Key,
                z.Body!.Key,
                z.CreatureKind!.Key,
                z.Count,
                z.RadiusMetres,
                z.DirectionX,
                z.DirectionY,
                z.DirectionZ))
            .ToListAsync(cancellation);

        return Results.Ok(new CreaturesResponse(creatures, zones));
    }

    private static async Task<IResult> RacesAsync(
        SpaceMmoDbContext database, CancellationToken cancellation)
    {
        Dictionary<string, string> bodyNames = await database.Bodies
            .ToDictionaryAsync(b => b.Key, b => b.Name, cancellation);

        List<RaceResponse> races = Enum.GetValues<Race>()
            .Select(race =>
            {
                string homeKey = Races.HomeBodyKeyFor(race);
                Faction faction = Races.FactionFor(race);

                return new RaceResponse(
                    race,
                    Races.DisplayName(race),
                    faction,
                    Factions.DisplayName(faction),
                    homeKey,
                    bodyNames.GetValueOrDefault(homeKey));
            })
            .ToList();

        return Results.Ok(races);
    }

    /// <summary>
    /// Every station in the system, with whichever position it has.
    /// </summary>
    /// <remarks>
    /// All of them at once rather than per body, because the ones that matter most to a pilot are
    /// the ones attached to no body at all, and a route keyed by body could never return those.
    /// A station with no position is still listed: the client draws nothing for it and docking
    /// refuses it, which is a station visibly missing rather than one silently absent.
    /// <para>
    /// <strong>A retired station is served that way</strong> (task 188): listed, so a hangar there
    /// still has a name, but with no position, so nothing draws it, the game server spawns nothing for
    /// it, and docking refuses it as it refuses any unplaced station.
    /// </para>
    /// </remarks>
    private static async Task<IResult> StationsAsync(
        SpaceMmoDbContext database, CancellationToken cancellation)
    {
        List<StationResponse> stations = await database.Stations
            .OrderBy(s => s.Key)
            .Select(s => new StationResponse(
                s.Id,
                s.Key,
                s.Name,
                s.StarSystemId,
                s.BodyId,
                s.Kind.ToString(),
                s.RetiredAt == null ? s.DirectionX : null,
                s.RetiredAt == null ? s.DirectionY : null,
                s.RetiredAt == null ? s.DirectionZ : null,
                s.RetiredAt == null ? s.SystemX : null,
                s.RetiredAt == null ? s.SystemY : null,
                s.RetiredAt == null ? s.SystemZ : null,
                s.DockingRangeKilometres))
            .ToListAsync(cancellation);

        return Results.Ok(stations);
    }

    private static async Task<IResult> BodiesAsync(
        SpaceMmoDbContext database, CancellationToken cancellation)
    {
        List<BodyResponse> bodies = await database.Bodies
            .OrderBy(b => b.Key)
            .Select(b => new BodyResponse(
                b.Id,
                b.Key,
                b.Name,
                b.StarSystemId,
                b.RadiusKm,
                b.SystemX,
                b.SystemY,
                b.SystemZ,
                b.LowColour,
                b.HighColour,
                b.RockColour,
                b.HeightFrom,
                b.HeightTo,
                b.SlopeFrom,
                b.SlopeTo,
                b.TerrainSeed,
                b.MaxElevationKm,
                b.BaseFrequency,
                b.Stations
                    // A retired station levels nothing: nothing stands there any more (task 188).
                    .Where(s => s.PadFlatRadiusKm != null && s.PadBlendKm != null && s.PadElevationKm != null
                        && s.DirectionX != null && s.DirectionY != null && s.DirectionZ != null
                        && s.RetiredAt == null)
                    .OrderBy(s => s.Key)
                    .Select(s => new TerrainPadResponse(
                        s.Key,
                        s.DirectionX!.Value,
                        s.DirectionY!.Value,
                        s.DirectionZ!.Value,
                        s.PadFlatRadiusKm!.Value,
                        s.PadBlendKm!.Value,
                        s.PadElevationKm!.Value))
                    .ToList(),
                b.StartX,
                b.StartY,
                b.StartZ))
            .ToListAsync(cancellation);

        return Results.Ok(bodies);
    }

    /// <summary>
    /// Every deposit in the system, each naming the body it is on and the direction from that
    /// body's centre that locates it.
    /// </summary>
    /// <remarks>
    /// <para>
    /// All of them at once rather than per body, the way stations are served. This was
    /// <c>/bodies/{id}/nodes</c> until 13 September, and the test on it said why: "the client asks
    /// per body because it only ever renders one at a time". That stopped being true when content
    /// placed five bodies (task 157) — the client draws all of them, a player can land on any of
    /// them, and the dedicated server hosts every player on every body at once, so the natural unit
    /// is the system. Asking five times would have been five responses racing to fill one list.
    /// </para>
    /// <para>
    /// Direction only, never a position. How high the ground is at that direction is a question the
    /// terrain function already answers on both sides, and sending an altitude would be a second
    /// answer free to disagree with it — the same mistake as letting a mesh diverge from the height
    /// field.
    /// </para>
    /// </remarks>
    private static async Task<IResult> NodesAsync(
        SpaceMmoDbContext database, CancellationToken cancellation)
    {
        List<ResourceNodeResponse> nodes = await database.ResourceNodes
            .Include(n => n.ItemDef)
            .Include(n => n.Skill)
            .Include(n => n.RequiredToolItemDef)
            .OrderBy(n => n.Key)
            .Select(n => new ResourceNodeResponse(
                n.Id,
                n.Key,
                n.BodyId,
                n.ItemDef!.Key,
                n.ItemDef.Name,
                n.Skill!.Key,
                n.RequiredLevel,
                n.QuantityMax,
                n.DirectionX,
                n.DirectionY,
                n.DirectionZ,
                n.RequiredToolItemDef!.Key,
                n.RequiredToolItemDef.Name))
            .ToListAsync(cancellation);

        return Results.Ok(nodes);
    }
}
