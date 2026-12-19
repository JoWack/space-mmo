using System.Globalization;
using SpaceMMO.Api.Auth;
using SpaceMMO.Data.Combat;
using SpaceMMO.Domain.Characters;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Universe;

namespace SpaceMMO.Api.Endpoints;

/// <summary>A hit the game server traced (task 194). Position is the shooter's, in system kilometres.</summary>
public sealed record HitRequestBody(
    int AttackerCharacterId,
    int TargetCharacterId,
    HitZone Zone,
    HitFacing Facing,
    double X,
    double Y,
    double Z);

/// <summary>What a hit did. <c>Refusal</c> is null when it landed.</summary>
public sealed record HitResponse(
    bool Landed,
    string? Refusal,
    int Damage,
    int TargetHealth,
    int TargetMaxHealth,
    bool Killed,
    string? WeaponSkillKey,
    long WeaponXp);

public sealed record RespawnRequest(int CharacterId);

public sealed record RespawnResponse(int StationId, string StationKey, int Health, int MaxHealth);

/// <summary>A character's health now, and what they would fire: Weapon 1, or null.</summary>
/// <param name="SecondsSinceCombat">
/// How long ago they last dealt or took damage, or null if never: so the game server can replicate where health
/// stands in its regeneration, not only what it is this instant.
/// </param>
/// <param name="Faction">Their side, from their race, as the number <c>Faction</c> is (task 205).</param>
/// <param name="Protected">Whether new-player protection covers them (ADR-0008).</param>
/// <param name="RecentAttacks">Attacks by or on them still inside the retaliation window.</param>
public sealed record CombatStatusResponse(
    int CharacterId, int Health, int MaxHealth, WeaponResponse? Weapon, double? SecondsSinceCombat = null,
    int MaxStamina = StaminaPool.AtLevelOne, Faction Faction = Faction.A, bool Protected = false,
    IReadOnlyList<RecentAttackResponse>? RecentAttacks = null);

/// <summary>An attack on record, and how long ago it was, by the API's clock when it answered.</summary>
public sealed record RecentAttackResponse(int AttackerCharacterId, int TargetCharacterId, double SecondsAgo);

/// <summary>
/// Stamina a character spent since the game server's last report, in whole points (task 101), under the id the
/// server gave the report (task 203): sent again with the same id, it is awarded once.
/// </summary>
public sealed record StaminaSpentRequest(int CharacterId, int Spent, Guid? ReportId = null);

/// <summary>
/// The system's faction space, for a game server to judge hits by (ADR-0018 point 6, task 205): the C#'s
/// <c>FactionSpace</c>, field for field. The window is in .NET ticks, which are FTimespan's, so its edge compares
/// exactly as here.
/// </summary>
public sealed record CombatRulesResponse(
    double[] Capital,
    double SafeRadiusKm,
    double ContestedRadiusKm,
    double[] FactionADirection,
    long RetaliationTicks);

/// <summary>A hit the game server decided and applied. <c>At</c> is UTC, ISO 8601.</summary>
public sealed record FightReportHitBody(
    int AttackerCharacterId, int TargetCharacterId, string WeaponSkillKey, int Damage, bool Killed, DateTimeOffset At);

/// <summary>A fighter's health as the game server holds it, as of <c>LastCombatAt</c>.</summary>
public sealed record FightReportFighterBody(int CharacterId, int Health, DateTimeOffset LastCombatAt);

/// <summary>Someone a creature's kill pays, and the weapon skill they last hurt it with (task 218).</summary>
public sealed record FightReportPayeeBody(int CharacterId, string WeaponSkillKey);

/// <summary>A creature killed, and everyone who hurt it (task 218). <c>At</c> is UTC, ISO 8601.</summary>
public sealed record FightReportCreatureKillBody(string CreatureKey, DateTimeOffset At, IReadOnlyList<FightReportPayeeBody>? Payees);

/// <summary>A character a creature killed (task 218).</summary>
public sealed record FightReportKilledByCreatureBody(int CharacterId, string CreatureKey, DateTimeOffset At);

/// <summary>What a game server's fight did since its last report (ADR-0018 point 3), under its id.</summary>
public sealed record FightReportBody(
    Guid Id,
    IReadOnlyList<FightReportHitBody>? Hits,
    IReadOnlyList<FightReportFighterBody>? Fighters,
    IReadOnlyList<FightReportCreatureKillBody>? CreatureKills = null,
    IReadOnlyList<FightReportKilledByCreatureBody>? KilledByCreatures = null);

/// <summary>
/// What a report did: each fighter's maximum health after it, the deaths it recorded, characters it named that do not
/// exist, and kinds of creature it named that content does not have.
/// </summary>
public sealed record FightReportResponse(
    Guid Id,
    bool Repeat,
    IReadOnlyList<FighterAfterReportResponse> Fighters,
    IReadOnlyList<int> Deaths,
    IReadOnlyList<int> Unknown,
    IReadOnlyList<string> UnknownCreatures);

public sealed record FighterAfterReportResponse(int CharacterId, int MaxHealth);

/// <summary>What it earned, and the stamina level and pool it left, which the game server sizes the pool by.</summary>
public sealed record StaminaSpentResponse(int CharacterId, long XpAwarded, int Level, int MaxStamina);

/// <param name="Heat">How it heats, or null (task 232): the game server holds the heat itself, by these rates.</param>
/// <param name="Heavy">Its heavy attack, or null (task 232).</param>
/// <param name="Abilities">
/// The actives on Q, R and F by node key, null for an empty one, always three (task 231): what the game server grants.
/// </param>
public sealed record WeaponResponse(
    long ItemInstanceId, string ItemKey, string Name, string SkillKey, int Damage, int CooldownMs, int RangeMetres,
    WeaponHeatContent? Heat, WeaponHeavyContent? Heavy, IReadOnlyList<string?> Abilities);

/// <summary>
/// Hits, health and respawning (task 194).
/// </summary>
/// <remarks>
/// <strong>Service only, all of it.</strong> A hit is a fact about where two bodies were and which way a shot went,
/// which only the game server knows; a player claiming to have hit somebody is a player asserting a position
/// (ADR-0003), as docking's remarks put it. Health is read the same way, by the server that replicates it to
/// every client: a client sees it on the pawn, never by asking here.
/// </remarks>
public static class CombatEndpoints
{
    public static void MapCombatEndpoints(this IEndpointRouteBuilder routes)
    {
        RouteGroupBuilder group = routes.MapGroup("/combat").WithTags("Combat");

        group.MapPost("/hits", HitAsync);
        group.MapPost("/reports", ReportAsync);
        group.MapGet("/rules", RulesAsync);
        group.MapPost("/respawn", RespawnAsync);
        group.MapPost("/stamina", StaminaSpentAsync);
        group.MapGet("/{characterId:int}", StatusAsync);
    }

    /// <summary>
    /// The most one hit in a report may claim. A character has 1,000 health at level 1 and the curve takes it nowhere
    /// near this; like the stamina limit, it catches a counting bug rather than policing the server.
    /// </summary>
    private const int MostDamageInOneHit = 100_000;

    /// <summary>The most hits one report carries: 2 s of a large fight, with room to spare.</summary>
    private const int MostHitsInOneReport = 10_000;

    /// <summary>
    /// A game server's fight since its last report (ADR-0018, task 205): XP, attack records, health and deaths, applied
    /// once by the report's id. Service only, as hits are.
    /// </summary>
    private static async Task<IResult> ReportAsync(
        FightReportBody request,
        HttpContext context,
        ServiceCredential service,
        CombatService combat,
        CancellationToken cancellation)
    {
        ArgumentNullException.ThrowIfNull(request);

        if (!service.IsServiceCaller(context))
        {
            return NotTheServer();
        }

        IReadOnlyList<FightReportHitBody> hits = request.Hits ?? [];
        IReadOnlyList<FightReportFighterBody> fighters = request.Fighters ?? [];
        IReadOnlyList<FightReportCreatureKillBody> creatureKills = request.CreatureKills ?? [];
        IReadOnlyList<FightReportKilledByCreatureBody> killedByCreatures = request.KilledByCreatures ?? [];

        if (request.Id == Guid.Empty)
        {
            return Results.BadRequest(new { error = "A report needs an id, so that sending it twice counts once." });
        }

        if (hits.Count > MostHitsInOneReport
            || hits.Any(h => h.Damage is < 0 or > MostDamageInOneHit || string.IsNullOrWhiteSpace(h.WeaponSkillKey)
                || h.AttackerCharacterId == h.TargetCharacterId || h.At == default)
            || fighters.Any(f => f.Health < 0 || f.LastCombatAt == default)
            || fighters.GroupBy(f => f.CharacterId).Any(g => g.Count() > 1)
            || creatureKills.Count > MostHitsInOneReport
            || creatureKills.Any(k => string.IsNullOrWhiteSpace(k.CreatureKey) || k.At == default
                || (k.Payees ?? []).Any(p => string.IsNullOrWhiteSpace(p.WeaponSkillKey)))
            || killedByCreatures.Count > MostHitsInOneReport
            || killedByCreatures.Any(k => string.IsNullOrWhiteSpace(k.CreatureKey) || k.At == default))
        {
            return Results.BadRequest(new
            {
                error = $"A report carries up to {MostHitsInOneReport} hits of 0 to {MostDamageInOneHit} damage, each by "
                    + "one character on another with a weapon skill, and each fighter once with health of 0 or more; "
                    + "every hit and fighter dated; and each creature's kill and each death by one named, dated, and "
                    + "its payees with a weapon skill. A time missing reads as year 1, which would put the fight out "
                    + "of every window there is.",
            });
        }

        FightReportResult result = await combat.ReportFightAsync(
            new FightReport(
                request.Id,
                [.. hits.Select(h => new FightReportHit(
                    h.AttackerCharacterId, h.TargetCharacterId, h.WeaponSkillKey, h.Damage, h.Killed, h.At))],
                [.. fighters.Select(f => new FightReportFighter(f.CharacterId, f.Health, f.LastCombatAt))])
            {
                CreatureKills =
                [
                    .. creatureKills.Select(k => new FightReportCreatureKill(
                        k.CreatureKey, k.At, [.. (k.Payees ?? []).Select(p => new FightReportPayee(p.CharacterId, p.WeaponSkillKey))])),
                ],
                KilledByCreatures =
                [
                    .. killedByCreatures.Select(k => new FightReportKilledByCreature(k.CharacterId, k.CreatureKey, k.At)),
                ],
            },
            TimeProvider.System,
            cancellation);

        return Results.Ok(new FightReportResponse(
            request.Id,
            result.Repeat,
            [.. result.Fighters.Select(f => new FighterAfterReportResponse(f.CharacterId, f.MaxHealth))],
            result.Deaths,
            result.Unknown,
            result.UnknownCreatures));
    }

    /// <summary>The faction space hits are judged by, for the game server (task 205). 404 when content has none.</summary>
    private static async Task<IResult> RulesAsync(
        HttpContext context,
        ServiceCredential service,
        CombatService combat,
        CancellationToken cancellation)
    {
        if (!service.IsServiceCaller(context))
        {
            return NotTheServer();
        }

        FactionSpace? space = await combat.FactionSpaceAsync(cancellation);

        return space is null
            ? Results.Problem(title: "No faction space has been seeded.", statusCode: StatusCodes.Status404NotFound)
            : Results.Ok(new CombatRulesResponse(
                [space.Capital.XKilometres, space.Capital.YKilometres, space.Capital.ZKilometres],
                space.SafeRadiusKilometres,
                space.ContestedRadiusKilometres,
                [space.FactionADirection.X, space.FactionADirection.Y, space.FactionADirection.Z],
                space.RetaliationWindow.Ticks));
    }

    /// <summary>
    /// The most one report may claim. The pool refills at 20 a second, so a minute of spending is about 1,200 points
    /// with a full pool on top; this is far past that, to catch a counting bug rather than to police the server.
    /// </summary>
    private const int MostStaminaInOneReport = 10_000;

    private static IResult NotTheServer() =>
        Results.Problem(
            title: "Combat is decided by the game server.",
            detail: "Only the simulation knows what a shot hit.",
            statusCode: StatusCodes.Status401Unauthorized);

    /// <summary>
    /// One line per hit, saying where its time went (task 198): the game server waited 0.6–11 s for hits that took
    /// 20 ms with the game closed. "Between" is the API itself, between one round trip and the next.
    /// </summary>
    private static readonly Action<ILogger, int, int, string, string, Exception?> LogHitTiming =
        LoggerMessage.Define<int, int, string, string>(
            LogLevel.Information,
            new EventId(1, nameof(LogHitTiming)),
            "Hit by {Attacker} on {Target}, {Outcome}: {Breakdown}");

    private static async Task<IResult> HitAsync(
        HitRequestBody request,
        HttpContext context,
        ServiceCredential service,
        CombatService combat,
        ILoggerFactory loggers,
        CancellationToken cancellation)
    {
        ArgumentNullException.ThrowIfNull(request);

        if (!service.IsServiceCaller(context))
        {
            return NotTheServer();
        }

        if (!double.IsFinite(request.X) || !double.IsFinite(request.Y) || !double.IsFinite(request.Z)
            || !Enum.IsDefined(request.Zone) || !Enum.IsDefined(request.Facing))
        {
            return Results.BadRequest(new { error = "A hit needs a zone, a facing and a position." });
        }

        DateTimeOffset arrived = DateTimeOffset.UtcNow;

        HitResult result = await combat.HitAsync(
            new HitRequest(
                request.AttackerCharacterId,
                request.TargetCharacterId,
                request.Zone,
                request.Facing,
                new SystemPosition(request.X, request.Y, request.Z)),

            // A clock, read once the hit holds its lock: a hit that queued is judged when it is decided (task 198).
            TimeProvider.System,
            cancellation);

        if (result.Timing is { } timing)
        {
            LogHitTiming(
                loggers.CreateLogger("SpaceMMO.Combat"),
                request.AttackerCharacterId,
                request.TargetCharacterId,
                result.Refusal ?? "landed",
                Breakdown(timing, arrived),
                null);
        }

        // 200 either way: a refused hit is an answer the server acts on (no damage, no bolt flash), not a fault.
        return Results.Ok(new HitResponse(
            result.Landed,
            result.Refusal,
            result.Damage,
            result.TargetHealth,
            result.TargetMaxHealth,
            result.Killed,
            result.WeaponSkillKey,
            result.WeaponXp));
    }

    /// <summary>
    /// Where a hit's time went, as parts that add up to the whole: <c>30.0 ms in all = 8.0 reading first (4 round
    /// trips) + 2.0 taking the lock + 6.0 holding it (2 round trips) + connecting 0.0 + between 14.0</c>, then every
    /// round trip in order and when the hit arrived.
    /// </summary>
    private static string Breakdown(HitTiming timing, DateTimeOffset arrived) =>
        string.Create(
            CultureInfo.InvariantCulture,
            $"{timing.Total.TotalMilliseconds:0.0} ms in all = {timing.Reading.TotalMilliseconds:0.0} reading first"
            + $" ({timing.ReadsBeforeLock} round trips) + {timing.Locking.TotalMilliseconds:0.0} taking the lock"
            + $" + {timing.Holding.TotalMilliseconds:0.0} holding it ({timing.HoldingRoundTrips} round trips)"
            + $" + connecting {timing.Connecting.TotalMilliseconds:0.0} + between {timing.Between.TotalMilliseconds:0.0}."
            + $" Round trips, ms: {string.Join(' ', timing.RoundTrips.Select(Milliseconds))}."
            + $" Arrived {arrived:HH.mm.ss:fff}.");

    private static string Milliseconds(TimeSpan span) =>
        span.TotalMilliseconds.ToString("0.0", CultureInfo.InvariantCulture);

    private static async Task<IResult> RespawnAsync(
        RespawnRequest request,
        HttpContext context,
        ServiceCredential service,
        CombatService combat,
        DeathCostService deaths,
        CancellationToken cancellation)
    {
        ArgumentNullException.ThrowIfNull(request);

        if (!service.IsServiceCaller(context))
        {
            return NotTheServer();
        }

        // A death the game server never costed -- it crashed, or the call failed -- is costed now, where they were
        // last seen, so no death goes free (task 103). Nothing, when it was.
        await deaths.ApplyAsync(request.CharacterId, null, TimeProvider.System, cancellation);

        try
        {
            RespawnResult result = await combat.RespawnAsync(request.CharacterId, DateTimeOffset.UtcNow, cancellation);

            return Results.Ok(new RespawnResponse(result.StationId, result.StationKey, result.Health, result.MaxHealth));
        }
        catch (RespawnException error)
        {
            return Results.Conflict(new { error = error.Message, reason = error.Reason });
        }
    }

    private static async Task<IResult> StatusAsync(
        int characterId,
        HttpContext context,
        ServiceCredential service,
        CombatService combat,
        CancellationToken cancellation)
    {
        if (!service.IsServiceCaller(context))
        {
            return NotTheServer();
        }

        DateTimeOffset now = DateTimeOffset.UtcNow;

        CombatStatus? status = await combat.StatusAsync(characterId, now, cancellation);

        if (status is null)
        {
            return Results.Problem(title: "No such character.", statusCode: StatusCodes.Status404NotFound);
        }

        WeaponResponse? weapon = status.Weapon is { } w
            ? new WeaponResponse(
                w.ItemInstanceId, w.ItemKey, w.Name, w.SkillKey, w.Damage, w.CooldownMs, w.RangeMetres, w.Heat, w.Heavy,
                status.Abilities)
            : null;

        double? since = status.LastCombatAt is { } at ? Math.Max(0.0, (now - at).TotalSeconds) : null;

        return Results.Ok(new CombatStatusResponse(
            characterId, status.Health, status.MaxHealth, weapon, since, status.MaxStamina,
            status.Faction,
            status.IsProtected,
            [.. status.RecentAttacks.Select(a => new RecentAttackResponse(
                a.AttackerCharacterId, a.TargetCharacterId, (now - a.AttackedAt).TotalSeconds))]));
    }

    /// <summary>
    /// Stamina XP for what a character spent sprinting and dodging (ADR-0017, task 101). Service only: the game
    /// server's walk model is what spends the pool, so it is the one that knows.
    /// </summary>
    private static async Task<IResult> StaminaSpentAsync(
        StaminaSpentRequest request,
        HttpContext context,
        ServiceCredential service,
        CombatService combat,
        CancellationToken cancellation)
    {
        ArgumentNullException.ThrowIfNull(request);

        if (!service.IsServiceCaller(context))
        {
            return Results.Problem(
                title: "Stamina is counted by the game server.",
                detail: "Only the simulation knows what a character spent.",
                statusCode: StatusCodes.Status401Unauthorized);
        }

        if (request.Spent is < 0 or > MostStaminaInOneReport)
        {
            return Results.BadRequest(new { error = $"A report spends 0 to {MostStaminaInOneReport} stamina." });
        }

        StaminaSpentResult? result = await combat.SpendStaminaAsync(
            request.CharacterId, request.Spent, request.ReportId, cancellation);

        return result is null
            ? Results.Problem(title: "No such character.", statusCode: StatusCodes.Status404NotFound)
            : Results.Ok(new StaminaSpentResponse(request.CharacterId, result.XpAwarded, result.Level, result.MaxStamina));
    }
}
